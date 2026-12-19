/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test CopyFileW behaviour with byte-range locks beyond the end of file
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include "precomp.h"

#define COPY_REGION_SIZE 0x40000

static WCHAR TestDir[MAX_PATH];

static HANDLE
OpenShared(
    _In_ PCWSTR Path)
{
    return CreateFileW(Path,
                       GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
}

static BOOL
WriteSourceFile(
    _In_ PCWSTR Path,
    _In_ ULONG Size)
{
    HANDLE File;
    BYTE Buffer[512];
    ULONG Written;
    ULONG Total = 0;
    ULONG i;

    for (i = 0; i < sizeof(Buffer); i++)
        Buffer[i] = (BYTE)(i * 7 + 3);

    File = CreateFileW(Path,
                       GENERIC_WRITE,
                       0,
                       NULL,
                       CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    while (Total < Size)
    {
        ULONG Chunk = min(sizeof(Buffer), Size - Total);
        if (!WriteFile(File, Buffer, Chunk, &Written, NULL) || Written != Chunk)
        {
            CloseHandle(File);
            return FALSE;
        }
        Total += Chunk;
    }

    CloseHandle(File);
    return TRUE;
}

static BOOL
LockBytes(
    _In_ HANDLE File,
    _In_ DWORD OffsetLow,
    _In_ DWORD OffsetHigh,
    _In_ DWORD Length)
{
    return LockFile(File, OffsetLow, OffsetHigh, Length, 0);
}

static void
UnlockBytes(
    _In_ HANDLE File,
    _In_ DWORD OffsetLow,
    _In_ DWORD OffsetHigh,
    _In_ DWORD Length)
{
    UnlockFile(File, OffsetLow, OffsetHigh, Length, 0);
}

static BOOL
VerifyContent(
    _In_ PCWSTR Path,
    _In_ ULONG Size)
{
    HANDLE File;
    BYTE Buffer[512];
    BYTE Expected[512];
    ULONG Total = 0;
    ULONG i;
    DWORD Got;
    BOOL Match = TRUE;

    for (i = 0; i < sizeof(Expected); i++)
        Expected[i] = (BYTE)(i * 7 + 3);

    File = CreateFileW(Path,
                       GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL,
                       OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    while (Total < Size)
    {
        ULONG Chunk = min(sizeof(Buffer), Size - Total);
        if (!ReadFile(File, Buffer, Chunk, &Got, NULL) || Got != Chunk)
        {
            Match = FALSE;
            break;
        }
        if (memcmp(Buffer, Expected, Chunk) != 0)
        {
            Match = FALSE;
            break;
        }
        Total += Chunk;
    }

    if (GetFileSize(File, NULL) != Size)
        Match = FALSE;

    CloseHandle(File);
    return Match;
}

/*
 * Copy a file whose size is Size while a byte-range lock of one byte is held
 * at LockOffset on a separate handle to the same file. CopyFileW never reads
 * past the end of the source, so locks entirely beyond EOF must not disturb
 * the copy; locks covering real content must fail it.
 */
static void
TestCopyWithLock(
    _In_ ULONG Size,
    _In_ DWORD LockOffset,
    _In_ BOOL ExpectSuccess,
    _In_ PCSTR What)
{
    WCHAR Source[MAX_PATH];
    WCHAR Dest[MAX_PATH];
    HANDLE LockHandle;
    BOOL Locked;
    BOOL Success;
    DWORD Error;

    swprintf(Source, MAX_PATH, L"%ls\\cf-src.bin", TestDir);
    swprintf(Dest, MAX_PATH, L"%ls\\cf-dst.bin", TestDir);

    if (!WriteSourceFile(Source, Size))
    {
        ok(0, "%s: could not write source file\n", What);
        return;
    }

    LockHandle = OpenShared(Source);
    ok(LockHandle != INVALID_HANDLE_VALUE, "%s: lock handle open failed with %lu\n", What, GetLastError());
    if (LockHandle == INVALID_HANDLE_VALUE)
        return;

    Locked = LockBytes(LockHandle, LockOffset, 0, 1);
    ok(Locked, "%s: LockFile at %#lx failed with %lu\n", What, LockOffset, GetLastError());
    if (!Locked)
    {
        CloseHandle(LockHandle);
        return;
    }

    DeleteFileW(Dest);
    SetLastError(0xdeadbeef);
    Success = CopyFileW(Source, Dest, FALSE);
    Error = GetLastError();

    if (ExpectSuccess)
    {
        ok(Success, "%s: CopyFileW failed with %lu\n", What, Error);
        if (Success)
            ok(VerifyContent(Dest, Size), "%s: destination content mismatch\n", What);
    }
    else
    {
        ok(!Success, "%s: CopyFileW unexpectedly succeeded\n", What);
        if (!Success)
            trace("%s: CopyFileW error %lu\n", What, Error);
    }

    UnlockBytes(LockHandle, LockOffset, 0, 1);
    CloseHandle(LockHandle);
    DeleteFileW(Source);
    DeleteFileW(Dest);
}

/*
 * Pin the contrast the fix relies on: a read through another handle whose
 * range overlaps a beyond-EOF lock fails with ERROR_LOCK_VIOLATION, while
 * CopyFileW of the same file succeeds.
 */
static BOOL
ReadAt(
    _In_ HANDLE File,
    _In_ DWORD Offset,
    _In_ DWORD Length,
    _Out_ PDWORD Got,
    _Out_ PDWORD Error)
{
    BYTE Buffer[8192];
    OVERLAPPED Overlapped;
    BOOL Success;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.Offset = Offset;
    *Got = 0xdeadbeef;
    SetLastError(0);
    Success = ReadFile(File, Buffer, min(Length, sizeof(Buffer)), Got, &Overlapped);
    *Error = GetLastError();
    return Success;
}

static void
TestDirectReadLockedBeyondEnd(
    _In_ PCSTR What)
{
    WCHAR Source[MAX_PATH];
    HANDLE File;
    HANDLE Reader;
    DWORD Got;
    BOOL Success;
    DWORD Error;

    swprintf(Source, MAX_PATH, L"%ls\\cf-src.bin", TestDir);
    if (!WriteSourceFile(Source, 100))
    {
        ok(0, "%s: could not write source file\n", What);
        return;
    }

    File = OpenShared(Source);
    ok(File != INVALID_HANDLE_VALUE, "%s: open failed with %lu\n", What, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ok(LockBytes(File, 4096, 0, 1), "%s: lock failed with %lu\n", What, GetLastError());

    Success = ReadAt(File, 0, 8192, &Got, &Error);
    ok(Success && Got == 100, "%s: read through the locking handle returned %d, %lu bytes, error %lu\n", What, Success, Got, Error);

    Reader = OpenShared(Source);
    ok(Reader != INVALID_HANDLE_VALUE, "%s: second open failed with %lu\n", What, GetLastError());
    if (Reader != INVALID_HANDLE_VALUE)
    {
        Success = ReadAt(Reader, 0, 8192, &Got, &Error);
        ok(!Success && Error == ERROR_LOCK_VIOLATION, "%s: read across the lock returned %d, %lu bytes, error %lu\n", What, Success, Got, Error);

        Success = ReadAt(Reader, 4000, 200, &Got, &Error);
        ok(!Success && Error == ERROR_LOCK_VIOLATION, "%s: read of the lock past the end returned %d, %lu bytes, error %lu\n", What, Success, Got, Error);

        Success = ReadAt(Reader, 200, 100, &Got, &Error);
        ok(!Success && Error == ERROR_HANDLE_EOF, "%s: read past the end returned %d, %lu bytes, error %lu\n", What, Success, Got, Error);

        ok(LockBytes(File, 50, 0, 1), "%s: second lock failed with %lu\n", What, GetLastError());
        Success = ReadAt(Reader, 0, 8192, &Got, &Error);
        ok(!Success && Error == ERROR_LOCK_VIOLATION, "%s: read across a lock inside the file returned %d, %lu bytes, error %lu\n", What, Success, Got, Error);
        UnlockBytes(File, 50, 0, 1);
        CloseHandle(Reader);
    }

    UnlockBytes(File, 4096, 0, 1);
    CloseHandle(File);
    DeleteFileW(Source);
}

START_TEST(CopyFile)
{
    WCHAR TempPath[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(MAX_PATH, TempPath);
    if (Length == 0 || Length >= MAX_PATH)
    {
        skip("no temporary path\n");
        return;
    }
    swprintf(TestDir, MAX_PATH, L"%lscflock%lu", TempPath, GetCurrentProcessId());
    if (!CreateDirectoryW(TestDir, NULL))
    {
        skip("could not create %ls: %lu\n", TestDir, GetLastError());
        return;
    }

    /* lock entirely inside the overread tail of a small file: copy must succeed */
    TestCopyWithLock(100, 4096, TRUE, "small file, tail lock");

    /* lock at the first byte past EOF of a file exactly one region large */
    TestCopyWithLock(COPY_REGION_SIZE, COPY_REGION_SIZE, TRUE, "exact region, EOF lock");

    /* lock one byte past EOF of a file one byte over a region boundary */
    TestCopyWithLock(COPY_REGION_SIZE + 1, COPY_REGION_SIZE + 1, TRUE, "region+1, EOF lock");

    /* lock far beyond EOF in the SQLite pending-byte style */
    TestCopyWithLock(100, 0x40000000, TRUE, "small file, pending-byte lock");

    /* direct reads still fail over the same beyond-EOF lock */
    TestDirectReadLockedBeyondEnd("direct read");

    /* negative control: a lock covering real content fails the copy everywhere */
    TestCopyWithLock(100, 50, FALSE, "content lock");

    RemoveDirectoryW(TestDir);
}
