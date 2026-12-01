/*
 * PROJECT:     LiberNT SMB client tools
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Write-path proof of the SMB redirector on a share: create, write, set the end
 *              of the file, an exclusive lock a second handle cannot take, flush, rename, delete
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * usage: smb-wtest \\server\share\dir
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

int wmain(int argc, wchar_t **argv)
{
    static const char payload[] = "lane A write path proof: CreateFileW WriteFile SetEndOfFile LockFileEx MoveFileExW DeleteFileW";
    wchar_t path[MAX_PATH], path2[MAX_PATH];
    HANDLE h = INVALID_HANDLE_VALUE, h2 = INVALID_HANDLE_VALUE, Event;
    DWORD written, attr;
    OVERLAPPED ov;
    int ret = 1;

    if (argc != 2)
    {
        printf("usage: smb-wtest \\\\server\\share\\dir\n");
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
