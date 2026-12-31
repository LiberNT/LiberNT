/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LockFileEx and UnlockFileEx on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT.
 *   Byte range locks. A scratch
 *   file is created in the share root, locked through two handles, and
 *   deleted. The test skips when the share is read-only.
 */

#include "precomp.h"
#include <uncshare.h>
#include "../include/waitlimit.h"

#define FILE_SIZE 4096
#define LOCK_LENGTH 16

static
BOOL
LockRange(
    _In_ HANDLE File,
    _In_ DWORD Flags,
    _In_ DWORD Offset,
    _In_ DWORD Length)
{
    OVERLAPPED Overlapped;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.Offset = Offset;
    return LockFileEx(File, Flags, 0, Length, 0, &Overlapped);
}

static
BOOL
UnlockRange(
    _In_ HANDLE File,
    _In_ DWORD Offset,
    _In_ DWORD Length)
{
    OVERLAPPED Overlapped;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.Offset = Offset;
    return UnlockFileEx(File, 0, Length, 0, &Overlapped);
}

static
BOOL
ReadAt(
    _In_ HANDLE File,
    _In_ DWORD Offset,
    _In_ DWORD Length,
    _In_ LPDWORD Error)
{
    OVERLAPPED Overlapped;
    BYTE Buffer[LOCK_LENGTH];
    DWORD Read = 0;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.Offset = Offset;
    SetLastError(0xdeadbeef);
    *Error = 0;
    if (!ReadFile(File, Buffer, Length, &Read, &Overlapped))
    {
        *Error = GetLastError();
        return FALSE;
    }
    return Read == Length;
}

static
BOOL
WriteAt(
    _In_ HANDLE File,
    _In_ DWORD Offset,
    _In_ DWORD Length,
    _In_ LPDWORD Error)
{
    OVERLAPPED Overlapped;
    BYTE Buffer[LOCK_LENGTH];
    DWORD Written = 0;

    ZeroMemory(Buffer, sizeof(Buffer));
    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.Offset = Offset;
    SetLastError(0xdeadbeef);
    *Error = 0;
    if (!WriteFile(File, Buffer, Length, &Written, &Overlapped))
    {
        *Error = GetLastError();
        return FALSE;
    }
    return Written == Length;
}

typedef struct _BLOCKED_LOCK
{
    HANDLE File;
    HANDLE Started;
    HANDLE Done;
    BOOL Result;
} BLOCKED_LOCK, *PBLOCKED_LOCK;

static
DWORD WINAPI
BlockingLockThread(
    _In_ LPVOID Context)
{
    PBLOCKED_LOCK Lock = Context;

    SetEvent(Lock->Started);
    Lock->Result = LockRange(Lock->File, LOCKFILE_EXCLUSIVE_LOCK, 0, LOCK_LENGTH);
    SetEvent(Lock->Done);
    return 0;
}

static
HANDLE
OpenShared(
    _In_ PCWSTR Path,
    _In_ DWORD Flags)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, Flags, NULL);

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Path, GetLastError());
    return File;
}

/* While a program waits for a range, the one that has it goes on with the file */
static
void
Test_Waiting(
    _In_ PCWSTR Path,
    _In_ BOOL Closes)
{
    BLOCKED_LOCK Blocked;
    HANDLE Owner, Thread;
    BYTE Buffer[LOCK_LENGTH] = { 0 };
    DWORD Error, Wait;
    ULONGLONG End;
    BOOL Pending = FALSE;

    Owner = OpenShared(Path, 0);
    Blocked.File = OpenShared(Path, 0);
    Blocked.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Blocked.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Blocked.Result = FALSE;
    ok(LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "LockFileEx failed: %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, BlockingLockThread, &Blocked, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        End = GetTickCount64() + WAIT_LIMIT;
        while (!Pending && GetTickCount64() < End && WaitForSingleObject(Blocked.Done, 0) == WAIT_TIMEOUT)
        {
            SwitchToThread();
            if (!GetThreadIOPendingFlag(Thread, &Pending))
                break;
        }
        ok(Pending, "the blocking lock is not on its way\n");
        /* the server answers this one after it has the other */
        ok(!UnlockRange(Owner, 100, LOCK_LENGTH), "UnlockFileEx of an unlocked range succeeded\n");
        if (!Closes)
        {
            ok(WriteAt(Owner, 2 * FILE_SIZE, sizeof(Buffer), &Error), "a longer file: error %lu\n", Error);
            ok(WaitForSingleObject(Blocked.Done, 0) == WAIT_TIMEOUT, "the lock ended while the file was written\n");
            ok(UnlockRange(Owner, 0, LOCK_LENGTH), "UnlockFileEx failed: %lu\n", GetLastError());
        }
        else
        {
            ok(CloseHandle(Owner), "CloseHandle failed: %lu\n", GetLastError());
            Owner = NULL;
        }
        /* only a test that fails waits this long */
        Wait = WaitForSingleObject(Blocked.Done, 300000);
        ok(Wait == WAIT_OBJECT_0, "WaitForSingleObject(done) returned %lu\n", Wait);
        if (Wait != WAIT_OBJECT_0)
            CancelIoEx(Blocked.File, NULL);
        AwaitThread(Thread);
        ok(Blocked.Result != FALSE, "the lock was not given to who waited for it, the owner %s\n", Closes ? "closed" : "wrote");
        CloseHandle(Thread);
    }
    if (Owner != NULL)
        CloseHandle(Owner);
    CloseHandle(Blocked.File);
    CloseHandle(Blocked.Started);
    CloseHandle(Blocked.Done);
}

/* A handle for overlapped I/O: the call returns and the lock comes later, or is taken back */
static
void
Test_Overlapped(
    _In_ PCWSTR Path)
{
    OVERLAPPED Overlapped = { 0 };
    HANDLE Owner, Waiter;
    DWORD Bytes, Error;
    BOOL Result;

    Owner = OpenShared(Path, 0);
    Waiter = OpenShared(Path, FILE_FLAG_OVERLAPPED);
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "LockFileEx failed: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Result = LockFileEx(Waiter, LOCKFILE_EXCLUSIVE_LOCK, 0, LOCK_LENGTH, 0, &Overlapped);
    Error = GetLastError();
    ok(!Result && Error == ERROR_IO_PENDING, "an overlapped lock: %d, error %lu\n", Result, Error);
    ok(!GetOverlappedResult(Waiter, &Overlapped, &Bytes, FALSE) && GetLastError() == ERROR_IO_INCOMPLETE,
       "the lock ended while the range was locked: error %lu\n", GetLastError());
    ok(UnlockRange(Owner, 0, LOCK_LENGTH), "UnlockFileEx failed: %lu\n", GetLastError());
    ok(Error != ERROR_IO_PENDING || GetOverlappedResult(Waiter, &Overlapped, &Bytes, TRUE), "the lock did not come: error %lu\n", GetLastError());
    ok(!LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "the range is not locked\n");

    /* now the other way round, and taken back */
    ok(UnlockFileEx(Waiter, 0, LOCK_LENGTH, 0, &Overlapped) || GetLastError() == ERROR_IO_PENDING, "UnlockFileEx failed: %lu\n", GetLastError());
    GetOverlappedResult(Waiter, &Overlapped, &Bytes, TRUE);
    ok(LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "LockFileEx failed: %lu\n", GetLastError());
    ResetEvent(Overlapped.hEvent);
    Result = LockFileEx(Waiter, LOCKFILE_EXCLUSIVE_LOCK, 0, LOCK_LENGTH, 0, &Overlapped);
    Error = GetLastError();
    ok(!Result && Error == ERROR_IO_PENDING, "an overlapped lock: %d, error %lu\n", Result, Error);
    ok(CancelIoEx(Waiter, &Overlapped), "CancelIoEx failed: %lu\n", GetLastError());
    if (Error == ERROR_IO_PENDING)
    {
        SetLastError(0xdeadbeef);
        ok(!GetOverlappedResult(Waiter, &Overlapped, &Bytes, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED,
           "a cancelled lock: error %lu\n", GetLastError());
    }
    ok(UnlockRange(Owner, 0, LOCK_LENGTH), "UnlockFileEx failed: %lu\n", GetLastError());
    ok(LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "a cancelled lock was given: error %lu\n", GetLastError());

    CloseHandle(Waiter);
    CloseHandle(Owner);
    CloseHandle(Overlapped.hEvent);
}

/* A lock that waits ends with the last handle of its file, and nobody gets the range */
static
void
Test_Closed(
    _In_ PCWSTR Path,
    _In_ BOOL Duplicate)
{
    OVERLAPPED Overlapped = { 0 };
    HANDLE Owner, Waiter, Other = NULL;
    DWORD Error, Wait;
    BOOL Result;

    Owner = OpenShared(Path, 0);
    Waiter = OpenShared(Path, FILE_FLAG_OVERLAPPED);
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "LockFileEx failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = LockFileEx(Waiter, LOCKFILE_EXCLUSIVE_LOCK, 0, LOCK_LENGTH, 0, &Overlapped);
    Error = GetLastError();
    ok(!Result && Error == ERROR_IO_PENDING, "an overlapped lock: %d, error %lu\n", Result, Error);
    if (Duplicate)
    {
        ok(DuplicateHandle(GetCurrentProcess(), Waiter, GetCurrentProcess(), &Other, 0, FALSE, DUPLICATE_SAME_ACCESS),
           "DuplicateHandle failed: %lu\n", GetLastError());
        ok(CloseHandle(Waiter), "CloseHandle failed: %lu\n", GetLastError());
        Waiter = Other;
        /* the server answers this one after it has the other */
        ok(!UnlockRange(Owner, 100, LOCK_LENGTH), "UnlockFileEx of an unlocked range succeeded\n");
        ok(WaitForSingleObject(Overlapped.hEvent, 0) == WAIT_TIMEOUT, "the lock ended while a handle was open\n");
    }
    ok(CloseHandle(Waiter), "CloseHandle failed: %lu\n", GetLastError());
    /* only a test that fails waits this long */
    Wait = Error == ERROR_IO_PENDING ? WaitForSingleObject(Overlapped.hEvent, 300000) : WAIT_OBJECT_0;
    ok(Wait == WAIT_OBJECT_0, "the lock of a closed file waits on: %lu\n", Wait);
    ok(Overlapped.Internal == (ULONG)STATUS_RANGE_NOT_LOCKED, "the lock of a closed file ended with %lx\n", (ULONG)Overlapped.Internal);
    ok(UnlockRange(Owner, 0, LOCK_LENGTH), "UnlockFileEx failed: %lu\n", GetLastError());
    ok(LockRange(Owner, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH), "the lock of a closed file was given: error %lu\n", GetLastError());
    CloseHandle(Owner);
    if (Wait == WAIT_OBJECT_0)
        CloseHandle(Overlapped.hEvent);
}

START_TEST(UncLockFileEx)
{
    static const struct { DWORD Offset, Length; BOOL Expected; } Reads[] =
    {
        { 8, LOCK_LENGTH, FALSE }, { 0, LOCK_LENGTH, FALSE }, { 8 + LOCK_LENGTH - 1, 1, FALSE }, { 7, 2, FALSE },
        { 0, 8, TRUE }, { 8 + LOCK_LENGTH, LOCK_LENGTH, TRUE },
    };
    static const struct { DWORD Offset, Length; BOOL Expected; } Around[] =
    {
        { 0, LOCK_LENGTH, FALSE }, { 7, 2, FALSE }, { 8, 1, TRUE }, { 8, LOCK_LENGTH, TRUE }, { 0, 8, TRUE }, { 9, 4, TRUE },
    };
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    BLOCKED_LOCK Blocked;
    HANDLE First, Second, Thread;
    BYTE Buffer[FILE_SIZE];
    DWORD Error, Wait, i, Written;
    BOOL Pending;
    ULONGLONG End;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }

    ok(UncScratchPath(Path, _countof(Path), L"lock"), "build the scratch path\n");
    for (i = 0; i < FILE_SIZE; i++)
        Buffer[i] = (BYTE)i;

    First = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(First != INVALID_HANDLE_VALUE, "CreateFileW(scratch) failed: %lu\n", GetLastError());
    if (First == INVALID_HANDLE_VALUE)
        return;
    ok(WriteFile(First, Buffer, FILE_SIZE, &Written, NULL) && Written == FILE_SIZE, "WriteFile failed: %lu\n", GetLastError());

    Second = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Second != INVALID_HANDLE_VALUE, "second CreateFileW(scratch) failed: %lu\n", GetLastError());
    if (Second == INVALID_HANDLE_VALUE)
    {
        CloseHandle(First);
        DeleteFileW(Path);
        return;
    }

    /* an exclusive, non-blocking lock on the first handle */
    SetLastError(0xdeadbeef);
    Result = LockRange(First, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH);
    Error = GetLastError();
    ok(Result != FALSE, "LockFileEx(exclusive) failed: %lu\n", Error);

    /* the same range cannot be locked again through the second handle */
    SetLastError(0xdeadbeef);
    Result = LockRange(Second, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH);
    Error = GetLastError();
    ok(Result == FALSE, "LockFileEx(exclusive) on a locked range succeeded\n");
    ok(Error == ERROR_LOCK_VIOLATION, "LockFileEx(exclusive) on a locked range returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", Error);

    /* the locked range cannot be read or written through the second handle */
    Result = ReadAt(Second, 0, LOCK_LENGTH, &Error);
    ok(Result == FALSE, "ReadFile of a locked range succeeded\n");
    ok(Error == ERROR_LOCK_VIOLATION, "ReadFile of a locked range returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", Error);
    Result = ReadAt(Second, 8, LOCK_LENGTH, &Error);
    ok(Result == FALSE, "ReadFile overlapping a locked range succeeded\n");
    ok(Error == ERROR_LOCK_VIOLATION, "ReadFile overlapping a locked range returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", Error);
    Result = WriteAt(Second, 0, LOCK_LENGTH, &Error);
    ok(Result == FALSE, "WriteFile to a locked range succeeded\n");
    ok(Error == ERROR_LOCK_VIOLATION, "WriteFile to a locked range returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", Error);

    /* the range outside the lock is unaffected */
    Result = ReadAt(Second, LOCK_LENGTH, LOCK_LENGTH, &Error);
    ok(Result != FALSE, "ReadFile outside the locked range failed: %lu\n", Error);
    Result = WriteAt(Second, LOCK_LENGTH, LOCK_LENGTH, &Error);
    ok(Result != FALSE, "WriteFile outside the locked range failed: %lu\n", Error);

    /* the owning handle reads its own locked range */
    Result = ReadAt(First, 0, LOCK_LENGTH, &Error);
    ok(Result != FALSE, "ReadFile of its own locked range failed: %lu\n", Error);

    /* a shared lock on the same range is refused too */
    Result = LockRange(Second, LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH);
    ok(Result == FALSE, "shared LockFileEx on an exclusively locked range succeeded\n");
    ok(GetLastError() == ERROR_LOCK_VIOLATION, "shared LockFileEx on an exclusively locked range returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", GetLastError());

    /* a blocking lock waits for the unlock */
    Blocked.File = Second;
    Blocked.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    Blocked.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Blocked.Result = FALSE;
    Thread = CreateThread(NULL, 0, BlockingLockThread, &Blocked, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        Pending = FALSE;
        End = GetTickCount64() + WAIT_LIMIT;
        while (!Pending && GetTickCount64() < End && WaitForSingleObject(Blocked.Done, 0) == WAIT_TIMEOUT)
        {
            SwitchToThread();
            if (!GetThreadIOPendingFlag(Thread, &Pending))
                break;
        }
        ok(Pending, "the blocking lock is not on its way\n");
    }

    /* a range that is not locked is ERROR_NOT_LOCKED */
    SetLastError(0xdeadbeef);
    Result = UnlockRange(First, 100, LOCK_LENGTH);
    Error = GetLastError();
    ok(Result == FALSE, "UnlockFileEx of an unlocked range succeeded\n");
    ok(Error == ERROR_NOT_LOCKED, "UnlockFileEx of an unlocked range returned error %lu, expected ERROR_NOT_LOCKED(158)\n", Error);
    /* the server has answered this one, which was sent after the blocking lock */
    if (Thread != NULL)
        ok(WaitForSingleObject(Blocked.Done, 0) == WAIT_TIMEOUT, "the blocking lock completed while the range was locked\n");

    /* the unlock releases the range and completes the blocked lock */
    SetLastError(0xdeadbeef);
    Result = UnlockRange(First, 0, LOCK_LENGTH);
    Error = GetLastError();
    ok(Result != FALSE, "UnlockFileEx failed: %lu\n", Error);
    if (Thread != NULL)
    {
        /* only a test that fails waits this long */
        Wait = WaitForSingleObject(Blocked.Done, 300000);
        ok(Wait == WAIT_OBJECT_0, "WaitForSingleObject(done) returned %lu\n", Wait);
        if (Wait != WAIT_OBJECT_0)
            CancelIoEx(Second, NULL);
        AwaitThread(Thread);
        ok(Blocked.Result != FALSE, "the blocked LockFileEx failed\n");
        /* the range is the second handle's now */
        Result = LockRange(First, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, LOCK_LENGTH);
        ok(Result == FALSE, "LockFileEx on the range the second handle locked succeeded\n");
        ok(GetLastError() == ERROR_LOCK_VIOLATION, "LockFileEx on the range the second handle locked returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", GetLastError());
        Result = UnlockRange(Second, 0, LOCK_LENGTH);
        ok(Result != FALSE, "UnlockFileEx(second handle) failed: %lu\n", GetLastError());
        CloseHandle(Thread);
    }
    if (Blocked.Started)
        CloseHandle(Blocked.Started);
    if (Blocked.Done)
        CloseHandle(Blocked.Done);

    /* two shared locks on the same range coexist, an exclusive one does not */
    Result = LockRange(First, LOCKFILE_FAIL_IMMEDIATELY, 32, LOCK_LENGTH);
    ok(Result != FALSE, "shared LockFileEx(first handle) failed: %lu\n", GetLastError());
    Result = LockRange(Second, LOCKFILE_FAIL_IMMEDIATELY, 32, LOCK_LENGTH);
    ok(Result != FALSE, "shared LockFileEx(second handle) on the same range failed: %lu\n", GetLastError());
    Result = LockRange(Second, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 32, LOCK_LENGTH);
    ok(Result == FALSE, "exclusive LockFileEx on a shared range succeeded\n");
    ok(GetLastError() == ERROR_LOCK_VIOLATION, "exclusive LockFileEx on a shared range returned error %lu, expected ERROR_LOCK_VIOLATION(33)\n", GetLastError());
    /* a shared lock lets nobody write, not even its owner */
    ok(!WriteAt(First, 32, LOCK_LENGTH, &Error) && Error == ERROR_LOCK_VIOLATION, "WriteFile by an owner of a shared lock: error %lu\n", Error);
    ok(!WriteAt(Second, 40, LOCK_LENGTH, &Error) && Error == ERROR_LOCK_VIOLATION, "WriteFile by the other owner: error %lu\n", Error);
    Result = UnlockRange(First, 32, LOCK_LENGTH);
    ok(Result != FALSE, "UnlockFileEx(first shared) failed: %lu\n", GetLastError());
    ok(!WriteAt(First, 32, LOCK_LENGTH, &Error) && Error == ERROR_LOCK_VIOLATION, "WriteFile to the other handle's shared range: error %lu\n", Error);
    Result = UnlockRange(Second, 32, LOCK_LENGTH);
    ok(Result != FALSE, "UnlockFileEx(second shared) failed: %lu\n", GetLastError());

    CloseHandle(Second);
    CloseHandle(First);

    /* handles that only read: the server may leave their locks to the client */
    First = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    Second = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(First != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE, "CreateFileW(read only) failed: %lu\n", GetLastError());
    ok(ReadAt(Second, 0, LOCK_LENGTH, &Error), "ReadFile failed: %lu\n", Error);
    ok(LockRange(First, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 8, LOCK_LENGTH), "LockFileEx failed: %lu\n", GetLastError());
    for (i = 0; i < _countof(Reads); i++)
    {
        Result = ReadAt(Second, Reads[i].Offset, Reads[i].Length, &Error);
        ok(Result == Reads[i].Expected, "read %lu: %d\n", i, Result);
        ok(Result || Error == ERROR_LOCK_VIOLATION, "read %lu: error %lu\n", i, Error);
        ok(ReadAt(First, Reads[i].Offset, Reads[i].Length, &Error), "read %lu by the owner: error %lu\n", i, Error);
    }
    ok(UnlockRange(First, 8, LOCK_LENGTH), "UnlockFileEx failed: %lu\n", GetLastError());
    ok(ReadAt(Second, 8, LOCK_LENGTH, &Error), "ReadFile of a range that was unlocked failed: %lu\n", Error);

    ok(LockRange(First, LOCKFILE_FAIL_IMMEDIATELY, 8, LOCK_LENGTH), "shared LockFileEx failed: %lu\n", GetLastError());
    ok(ReadAt(Second, 8, LOCK_LENGTH, &Error), "ReadFile of a shared range failed: %lu\n", Error);
    ok(UnlockRange(First, 8, LOCK_LENGTH), "UnlockFileEx failed: %lu\n", GetLastError());

    ok(LockRange(First, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 8, 0), "LockFileEx(no bytes) failed: %lu\n", GetLastError());
    for (i = 0; i < _countof(Around); i++)
        ok(ReadAt(Second, Around[i].Offset, Around[i].Length, &Error) == Around[i].Expected, "read %lu around a lock of no bytes: error %lu\n", i, Error);
    ok(UnlockRange(First, 8, 0), "UnlockFileEx(no bytes) failed: %lu\n", GetLastError());

    /* the lock ends with its handle, although the server may still have the file open */
    ok(LockRange(First, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 8, LOCK_LENGTH), "LockFileEx failed: %lu\n", GetLastError());
    CloseHandle(First);
    ok(ReadAt(Second, 8, LOCK_LENGTH, &Error), "ReadFile after the owner closed failed: %lu\n", Error);
    CloseHandle(Second);

    Test_Waiting(Path, FALSE);
    Test_Waiting(Path, TRUE);
    Test_Overlapped(Path);
    Test_Closed(Path, FALSE);
    Test_Closed(Path, TRUE);
    DeleteFileW(Path);
}
