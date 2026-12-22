/*
 * PROJECT:     LiberNT SMB client tools
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Write-path proof of the SMB redirector on a share: create, write, set the end
 *              of the file, an exclusive lock a second handle cannot take, flush, rename, delete
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * usage: smb-wtest \\server\share\dir        the write-path steps
 *        smb-wtest volinfo \\server\share  GetVolumeInformationW/GetDiskFreeSpaceExW on the root
 *        smb-wtest drain \\server\share    a blocking lock held by the server until the driver fails it, with
 *                                           wall-clock stamps before and after (an engine death in between)
 *        smb-wtest lockclose \\server\share  two locked ranges released by closing the handle, checked from
 *                                           a second handle
 *        smb-wtest fileid <file>            the 64-bit file index GetFileInformationByHandle reports
 * Every file it makes is <dir>\lane-a-*.bin and it removes them. Exit code 0 when every step
 * passed, otherwise the number of the step that failed; the steps that depend on RDBSS shells
 * (the end of file, locks, flush) are reported but do not stop the run, and when only those
 * fail the exit code is 100 plus their number. Not shipped.
 */
#include <windows.h>
#include <stdio.h>

static int Step, SoftFails;

/* a hard step: a failure ends the run */
#define STEP(n, cond) do { Step = (n); if (!(cond)) { \
    printf("FAIL step %d: %s (err %lu)\n", Step, #cond, GetLastError()); goto done; } \
    printf("ok step %d: %s\n", Step, #cond); } while (0)

/* a soft step: a failure is reported and counted, the run goes on */
#define STEPS(n, cond) do { Step = (n); if (!(cond)) { \
    SoftFails++; printf("SOFT-FAIL step %d: %s (err %lu)\n", Step, #cond, GetLastError()); } \
    else printf("ok step %d: %s\n", Step, #cond); } while (0)

/* the guest's wall clock with milliseconds, for the serial log's timing of an engine death */
static void Stamp(const char *What, DWORD Error)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    printf("%02u:%02u:%02u.%03u %s (err %lu)\n", (unsigned)t.wHour, (unsigned)t.wMinute, (unsigned)t.wSecond,
           (unsigned)t.wMilliseconds, What, Error);
    fflush(stdout);
}

/* volinfo: the volume queries the shell's `dir` needs, on the share root */
static int VolInfo(const wchar_t *Root)
{
    wchar_t name[MAX_PATH + 1], fsname[MAX_PATH + 1];
    DWORD serial = 0, maxlen = 0, flags = 0, err1, err2;
    ULARGE_INTEGER freebytes, totalbytes, totalfree;
    int ok;

    RtlZeroMemory(name, sizeof(name));
    RtlZeroMemory(fsname, sizeof(fsname));
    SetLastError(0);
    ok = GetVolumeInformationW(Root, name, MAX_PATH + 1, &serial, &maxlen, &flags, fsname, MAX_PATH + 1);
    err1 = ok ? 0 : GetLastError();
    printf("GetVolumeInformationW: %s err %lu name \"%ls\" serial %08lx maxlen %lu flags %lx fs \"%ls\"\n",
           ok ? "ok" : "FAILED", err1, name, serial, maxlen, flags, fsname);
    SetLastError(0);
    ok = GetDiskFreeSpaceExW(Root, &freebytes, &totalbytes, &totalfree);
    err2 = ok ? 0 : GetLastError();
    printf("GetDiskFreeSpaceExW: %s err %lu free %I64u total %I64u totalfree %I64u\n",
           ok ? "ok" : "FAILED", err2, freebytes.QuadPart, totalbytes.QuadPart, totalfree.QuadPart);
    return (err1 == 0 && err2 == 0) ? 0 : 1;
}

/* drain: a blocking lock on a range another handle holds, so that the server keeps the request and the
 * engine can be killed while an upcall of this process is in flight; the stamp after the wait tells how
 * fast the driver failed it. <root>\hello.txt is locked for the duration */
static int Drain(const wchar_t *Root)
{
    wchar_t path[MAX_PATH];
    HANDLE Holder = INVALID_HANDLE_VALUE, Waiter = INVALID_HANDLE_VALUE, Event = NULL;
    OVERLAPPED ov;
    DWORD dummy = 0, err;
    BOOL ok;

    _snwprintf(path, MAX_PATH, L"%ls\\hello.txt", Root);
    Holder = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    Waiter = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (Holder == INVALID_HANDLE_VALUE || Waiter == INVALID_HANDLE_VALUE)
    {
        Stamp("drain: CreateFileW(hello.txt) failed", GetLastError());
        goto done;
    }
    ZeroMemory(&ov, sizeof(ov));
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ov.hEvent = Event;
    if (!LockFileEx(Holder, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 16, 0, &ov))
    {
        Stamp("drain: the holding lock failed", GetLastError());
        goto done;
    }
    ResetEvent(Event);
    Stamp("drain: blocking lock requested", 0);
    ok = LockFileEx(Waiter, LOCKFILE_EXCLUSIVE_LOCK, 0, 16, 0, &ov);
    err = ok ? 0 : GetLastError();
    Stamp(ok ? "drain: blocking lock granted" : "drain: blocking lock returned", err);
    if (ok || err != ERROR_IO_PENDING)
        goto unlock;
    ok = GetOverlappedResult(Waiter, &ov, &dummy, TRUE);
    err = ok ? 0 : GetLastError();
    Stamp("drain: blocking lock completed", err);
unlock:
    UnlockFileEx(Holder, 0, 16, 0, &ov);
done:
    if (Holder != INVALID_HANDLE_VALUE)
        CloseHandle(Holder);
    if (Waiter != INVALID_HANDLE_VALUE)
        CloseHandle(Waiter);
    if (Event != NULL)
        CloseHandle(Event);
    Stamp("drain: done", 0);
    return 0;
}

/* lockclose: a handle takes two exclusive ranges and is closed without unlocking them. RDBSS's cleanup
 * hands the saved list to the driver as UNLOCK_MULTIPLE, so a second handle must get both ranges at
 * once; the second range is tried first so that a one-range release shows */
static int LockClose(const wchar_t *Root)
{
    static const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    static const DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY;
    wchar_t path[MAX_PATH];
    HANDLE A = INVALID_HANDLE_VALUE, B = INVALID_HANDLE_VALUE, Event = NULL;
    OVERLAPPED ov;
    int ret = 1;

    _snwprintf(path, MAX_PATH, L"%ls\\hello.txt", Root);
    A = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    B = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, share, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (A == INVALID_HANDLE_VALUE || B == INVALID_HANDLE_VALUE)
    {
        Stamp("lockclose: CreateFileW(hello.txt) failed", GetLastError());
        goto done;
    }
    ZeroMemory(&ov, sizeof(ov));
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ov.hEvent = Event;
    if (!LockFileEx(A, flags, 0, 16, 0, &ov))
    {
        Stamp("lockclose: A's lock on the first range failed", GetLastError());
        goto done;
    }
    ov.Offset = 16;
    if (!LockFileEx(A, flags, 0, 16, 0, &ov))
    {
        Stamp("lockclose: A's lock on the second range failed", GetLastError());
        goto unlock;
    }
    Stamp("lockclose: A holds two ranges; closing it without unlocking", 0);
    CloseHandle(A);
    A = INVALID_HANDLE_VALUE;
    Stamp("lockclose: A closed", 0);
    ov.Offset = 16;
    if (!LockFileEx(B, flags, 0, 16, 0, &ov))
    {
        Stamp("lockclose: B's lock on the second range FAILED (not released on the server)", GetLastError());
        goto done;
    }
    Stamp("lockclose: B took the second range", 0);
    ov.Offset = 0;
    if (!LockFileEx(B, flags, 0, 16, 0, &ov))
    {
        Stamp("lockclose: B's lock on the first range FAILED (not released on the server)", GetLastError());
        goto unlock;
    }
    Stamp("lockclose: B took the first range: both released by the close", 0);
    ov.Offset = 0;
    UnlockFileEx(B, 0, 16, 0, &ov);
    ov.Offset = 16;
    UnlockFileEx(B, 0, 16, 0, &ov);
    ret = 0;
    goto done;
unlock:
    if (A != INVALID_HANDLE_VALUE)
    {
        ov.Offset = 0;
        UnlockFileEx(A, 0, 16, 0, &ov);
        ov.Offset = 16;
        UnlockFileEx(A, 0, 16, 0, &ov);
    }
    else
    {
        ov.Offset = 16;
        UnlockFileEx(B, 0, 16, 0, &ov);
    }
done:
    if (A != INVALID_HANDLE_VALUE)
        CloseHandle(A);
    if (B != INVALID_HANDLE_VALUE)
        CloseHandle(B);
    if (Event != NULL)
        CloseHandle(Event);
    Stamp("lockclose: done", 0);
    return ret;
}

/* fileid: the 64-bit index GetFileInformationByHandle reports (FileInternalInformation), to compare
 * across opens and across an engine restart */
static int FileId(const wchar_t *Path)
{
    BY_HANDLE_FILE_INFORMATION info;
    HANDLE h = CreateFileW(Path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
    {
        Stamp("fileid: CreateFileW failed", GetLastError());
        return 1;
    }
    if (!GetFileInformationByHandle(h, &info))
    {
        Stamp("fileid: GetFileInformationByHandle failed", GetLastError());
        CloseHandle(h);
        return 1;
    }
    printf("fileid: %ls index %08lx%08lx (attrs %08lx size %lu)\n", Path, info.nFileIndexHigh,
           info.nFileIndexLow, info.dwFileAttributes, info.nFileSizeLow);
    CloseHandle(h);
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    static const char payload[] = "lane A write path proof: CreateFileW WriteFile SetEndOfFile LockFileEx MoveFileExW DeleteFileW";
    wchar_t path[MAX_PATH], path2[MAX_PATH];
    HANDLE h = INVALID_HANDLE_VALUE, h2 = INVALID_HANDLE_VALUE, Event;
    DWORD written, attr;
    OVERLAPPED ov;
    int ret = 1;

    if (argc == 3 && (!wcscmp(argv[1], L"volinfo") || !wcscmp(argv[1], L"drain") || !wcscmp(argv[1], L"lockclose") ||
                      !wcscmp(argv[1], L"fileid")))
    {
        if (!wcscmp(argv[1], L"volinfo"))
            return VolInfo(argv[2]);
        if (!wcscmp(argv[1], L"fileid"))
            return FileId(argv[2]);
        return !wcscmp(argv[1], L"drain") ? Drain(argv[2]) : LockClose(argv[2]);
    }

    if (argc != 2)
    {
        printf("usage: smb-wtest \\\\server\\share\\dir | volinfo|drain|lockclose \\\\server\\share | fileid <file>\n");
        return 2;
    }
    _snwprintf(path, MAX_PATH, L"%s\\lane-a-test.bin", argv[1]);
    _snwprintf(path2, MAX_PATH, L"%s\\lane-a-renamed.bin", argv[1]);
    DeleteFileW(path);
    DeleteFileW(path2);

    STEP(1, (h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)) != INVALID_HANDLE_VALUE);
    STEP(2, WriteFile(h, payload, sizeof(payload) - 1, &written, NULL) && written == sizeof(payload) - 1);
    STEP(3, WriteFile(h, payload, sizeof(payload) - 1, &written, NULL) && written == sizeof(payload) - 1);
    STEPS(4, SetEndOfFile(h)); /* the file ends at the current position: two payloads */
    STEP(5, SetFilePointer(h, 4096, NULL, FILE_BEGIN) != INVALID_SET_FILE_POINTER);
    STEPS(6, SetEndOfFile(h)); /* extended with zeroes to 4096 bytes */
    ZeroMemory(&ov, sizeof(ov));
    Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ov.hEvent = Event;
    STEPS(7, LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 16, 0, &ov));
    STEP(8, (h2 = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, 0, NULL)) != INVALID_HANDLE_VALUE);
    SetLastError(0);
    STEPS(9, !LockFileEx(h2, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 16, 0, &ov) && GetLastError() == ERROR_LOCK_VIOLATION);
    STEPS(10, UnlockFileEx(h, 0, 16, 0, &ov));
    STEPS(11, LockFileEx(h2, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 16, 0, &ov)); /* free now: it must succeed */
    UnlockFileEx(h2, 0, 16, 0, &ov);
    STEPS(12, GetFileSize(h, NULL) == 4096);
    STEPS(13, FlushFileBuffers(h));
    CloseHandle(h);
    CloseHandle(h2);
    h = h2 = INVALID_HANDLE_VALUE;
    STEP(14, MoveFileExW(path, path2, MOVEFILE_REPLACE_EXISTING));
    SetLastError(0);
    attr = GetFileAttributesW(path);
    STEP(15, attr == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND);
    STEP(16, GetFileAttributesW(path2) != INVALID_FILE_ATTRIBUTES);
    STEP(17, DeleteFileW(path2));
    STEP(18, GetFileAttributesW(path2) == INVALID_FILE_ATTRIBUTES);
    ret = SoftFails ? 100 + SoftFails : 0;
done:
    if (h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
    if (h2 != INVALID_HANDLE_VALUE)
        CloseHandle(h2);
    printf("%s (soft failures %d)\n", ret == 0 ? "PASS" : ret >= 100 ? "PASS with RDBSS-shell gaps" : "FAIL", SoftFails);
    return ret;
}
