/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the writes and size changes that break an oplock and those that do not
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <winioctl.h>

#ifndef FSCTL_REQUEST_OPLOCK_LEVEL_2
/* TODO: winioctl.h lacks FSCTL_REQUEST_OPLOCK_LEVEL_2 */
#define FSCTL_REQUEST_OPLOCK_LEVEL_2 CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 1, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#ifndef FSCTL_OPLOCK_BREAK_ACK_NO_2
/* TODO: winioctl.h lacks FSCTL_OPLOCK_BREAK_ACK_NO_2 */
#define FSCTL_OPLOCK_BREAK_ACK_NO_2 CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 20, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#ifndef FILE_OPLOCK_BROKEN_TO_NONE
#define FILE_OPLOCK_BROKEN_TO_NONE 0x00000008
#endif
#ifndef FILE_OPLOCK_BROKEN_TO_LEVEL_2
#define FILE_OPLOCK_BROKEN_TO_LEVEL_2 0x00000007
#endif

typedef enum _BREAKER
{
    BreakByWrite,
    BreakByLock,
    BreakByEndOfFile,
    BreakerCount
} BREAKER;

static OVERLAPPED Requests[BreakerCount];

static
VOID
TestBreaker(
    _In_ PCWSTR Path,
    _In_ BREAKER Breaker)
{
    OVERLAPPED *Request = &Requests[Breaker];
    HANDLE Holder, Other;
    DWORD Written;
    BOOL Ok;

    Holder = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED, NULL);
    ok(Holder != INVALID_HANDLE_VALUE, "breaker %d: holder open failed %lu\n", Breaker, GetLastError());
    if (Holder == INVALID_HANDLE_VALUE)
        return;

    Request->hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetLastError(0xdeadbeef);
    Ok = DeviceIoControl(Holder, FSCTL_REQUEST_OPLOCK_LEVEL_2, NULL, 0, NULL, 0, NULL, Request);
    ok(!Ok && GetLastError() == ERROR_IO_PENDING, "breaker %d: level 2 request %d error %lu\n", Breaker, Ok,
       GetLastError());

    Other = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, 0, NULL);
    ok(Other != INVALID_HANDLE_VALUE, "breaker %d: second open failed %lu\n", Breaker, GetLastError());
    ok(!HasOverlappedIoCompleted(Request), "breaker %d: the second open broke the level 2 oplock\n", Breaker);
    if (Other != INVALID_HANDLE_VALUE)
    {
        switch (Breaker)
        {
            case BreakByWrite:
                ok(WriteFile(Other, "x", 1, &Written, NULL), "write failed %lu\n", GetLastError());
                break;

            case BreakByLock:
                ok(LockFile(Other, 0, 0, 1, 0), "lock failed %lu\n", GetLastError());
                break;

            default:
                ok(SetFilePointer(Other, 16, NULL, FILE_BEGIN) == 16, "seek failed %lu\n", GetLastError());
                ok(SetEndOfFile(Other), "set end of file failed %lu\n", GetLastError());
                break;
        }
        if (Breaker == BreakByLock)
            ok(!HasOverlappedIoCompleted(Request), "the lock broke the level 2 oplock\n");
        else
            ok(HasOverlappedIoCompleted(Request), "breaker %d: the level 2 oplock was not broken\n", Breaker);
        if (Breaker != BreakByLock && HasOverlappedIoCompleted(Request))
        {
            ok(Request->Internal == STATUS_SUCCESS, "breaker %d: break status 0x%lx\n", Breaker,
               (ULONG)Request->Internal);
            ok(Request->InternalHigh == FILE_OPLOCK_BROKEN_TO_NONE, "breaker %d: broken to %lu\n", Breaker,
               (ULONG)Request->InternalHigh);
        }
        CloseHandle(Other);
    }
    CloseHandle(Holder);
}

static
BOOL
OwnerWrite(
    _In_ HANDLE Holder)
{
    OVERLAPPED Write = { 0 };
    DWORD Written = 0;
    BOOL Ok;

    Write.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Ok = WriteFile(Holder, "y", 1, NULL, &Write);
    if (!Ok && GetLastError() == ERROR_IO_PENDING)
        Ok = GetOverlappedResult(Holder, &Write, &Written, TRUE);
    else
        Written = (DWORD)Write.InternalHigh;
    CloseHandle(Write.hEvent);
    return Ok && Written == 1;
}

static PCWSTR OpenerPath;

static
DWORD
WINAPI
OpenerThread(
    _In_ PVOID Parameter)
{
    HANDLE File = CreateFileW(OpenerPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, 0, NULL);

    UNREFERENCED_PARAMETER(Parameter);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    CloseHandle(File);
    return ERROR_SUCCESS;
}

static OVERLAPPED OwnerRequests[2];

static
VOID
TestOwner(
    _In_ PCWSTR Path,
    _In_ BOOL DuringBreak)
{
    OVERLAPPED *Request = &OwnerRequests[DuringBreak];
    OVERLAPPED Ack = { 0 };
    HANDLE Holder, Thread = NULL;
    DWORD Transferred, ExitCode;
    BOOL Ok;

    Holder = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED, NULL);
    ok(Holder != INVALID_HANDLE_VALUE, "owner %d: holder open failed %lu\n", DuringBreak, GetLastError());
    if (Holder == INVALID_HANDLE_VALUE)
        return;

    Request->hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    SetLastError(0xdeadbeef);
    Ok = DeviceIoControl(Holder, FSCTL_REQUEST_OPLOCK_LEVEL_1, NULL, 0, NULL, 0, NULL, Request);
    ok(!Ok && GetLastError() == ERROR_IO_PENDING, "owner %d: level 1 request %d error %lu\n", DuringBreak, Ok,
       GetLastError());

    if (DuringBreak)
    {
        OpenerPath = Path;
        Thread = CreateThread(NULL, 0, OpenerThread, NULL, 0, NULL);
        ok(Thread != NULL, "CreateThread failed %lu\n", GetLastError());
        ok(GetOverlappedResult(Holder, Request, &Transferred, TRUE), "break notification failed %lu\n",
           GetLastError());
        ok_long(Transferred, FILE_OPLOCK_BROKEN_TO_LEVEL_2);
    }

    ok(OwnerWrite(Holder), "owner %d: the holder's own write failed %lu\n", DuringBreak, GetLastError());
    if (!DuringBreak)
        ok(!HasOverlappedIoCompleted(Request), "the holder's own write broke its level 1 oplock\n");

    if (Thread)
    {
        Ack.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        Ok = DeviceIoControl(Holder, FSCTL_OPLOCK_BREAK_ACK_NO_2, NULL, 0, NULL, 0, NULL, &Ack);
        if (!Ok && GetLastError() == ERROR_IO_PENDING)
            Ok = GetOverlappedResult(Holder, &Ack, &Transferred, TRUE);
        ok(Ok, "acknowledge failed %lu\n", GetLastError());
        WaitForSingleObject(Thread, INFINITE);
        ok(GetExitCodeThread(Thread, &ExitCode) && ExitCode == ERROR_SUCCESS, "the opener failed %lu\n", ExitCode);
        CloseHandle(Thread);
        CloseHandle(Ack.hEvent);
    }
    CloseHandle(Holder);
}

START_TEST(OplockLevel2Break)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], FileSystem[32];
    WCHAR Root[4] = L"?:\\";
    BREAKER Breaker;

    GetTempPathW(ARRAYSIZE(Directory), Directory);
    Root[0] = Directory[0];
    if (!GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) ||
        _wcsicmp(FileSystem, L"NTFS"))
    {
        skip("The temporary directory is not on NTFS\n");
        return;
    }

    for (Breaker = 0; Breaker < BreakerCount; Breaker++)
    {
        GetTempFileNameW(Directory, L"op2", 0, Path);
        TestBreaker(Path, Breaker);
        DeleteFileW(Path);
    }
    GetTempFileNameW(Directory, L"op2", 0, Path);
    TestOwner(Path, FALSE);
    TestOwner(Path, TRUE);
    DeleteFileW(Path);
}
