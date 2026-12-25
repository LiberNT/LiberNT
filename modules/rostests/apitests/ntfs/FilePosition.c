/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check synchronous file positions on empty transfers and short reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

static const CHAR Data[] = "abcdefgh";

static VOID
CheckRead(HANDLE File, ULONG Length, ULONG Start, NTSTATUS Expected, ULONG Bytes, ULONG Position)
{
    LARGE_INTEGER Offset, Current, Zero;
    IO_STATUS_BLOCK IoStatus;
    CHAR Buffer[4];
    NTSTATUS Status;
    BOOL Result;

    Zero.QuadPart = 0;
    Offset.QuadPart = 3;
    Result = SetFilePointerEx(File, Offset, NULL, FILE_BEGIN);
    ok(Result, "Seeking to 3 failed with %lu\n", GetLastError());
    if (!Result)
        return;

    Offset.QuadPart = Start;
    memset(&IoStatus, 0xcc, sizeof(IoStatus));
    Status = NtReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, Length, &Offset, NULL);
    ok(Status == Expected, "Reading %lu at %lu returned 0x%lx, expected 0x%lx\n", Length, Start, Status, Expected);
    ok(IoStatus.Status == Expected && IoStatus.Information == Bytes,
       "Reading %lu at %lu completed with 0x%lx and %Iu bytes\n", Length, Start, IoStatus.Status, (size_t)IoStatus.Information);
    if (Bytes && NT_SUCCESS(Status) && IoStatus.Information == Bytes)
        ok(!memcmp(Buffer, Data + Start, Bytes), "Reading %lu at %lu returned unexpected data\n", Length, Start);

    Result = SetFilePointerEx(File, Zero, &Current, FILE_CURRENT);
    ok(Result, "Querying the current position failed with %lu\n", GetLastError());
    if (Result)
    {
        ok(Current.QuadPart == Position, "Reading %lu at %lu left the position at %I64d, expected %lu\n",
           Length, Start, Current.QuadPart, Position);
    }
}

static HANDLE
CreateDataFile(PWSTR Path, DWORD Flags)
{
    WCHAR Directory[MAX_PATH], Root[MAX_PATH], Format[32];
    HANDLE File;
    DWORD Length, Written = 0;
    BOOL Result;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    if (!Length || Length >= ARRAYSIZE(Directory) ||
        !GetVolumePathNameW(Directory, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, Format, ARRAYSIZE(Format)) ||
        _wcsicmp(Format, L"NTFS") != 0)
    {
        skip("An NTFS temporary directory is required\n");
        return INVALID_HANDLE_VALUE;
    }

    if (!GetTempFileNameW(Directory, L"pos", 0, Path))
    {
        ok(FALSE, "Creating a temporary file failed with %lu\n", GetLastError());
        return INVALID_HANDLE_VALUE;
    }
    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE | DELETE, 0, NULL,
                       OPEN_EXISTING, Flags, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening the temporary file failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return INVALID_HANDLE_VALUE;
    }
    Result = WriteFile(File, Data, sizeof(Data) - 1, &Written, NULL);
    ok(Result && Written == sizeof(Data) - 1, "Writing the test data returned %d and %lu bytes\n", Result, Written);
    if (!Result || Written != sizeof(Data) - 1)
    {
        CloseHandle(File);
        if (!(Flags & FILE_FLAG_DELETE_ON_CLOSE))
            DeleteFileW(Path);
        return INVALID_HANDLE_VALUE;
    }
    return File;
}

START_TEST(ReadPosition)
{
    WCHAR Path[MAX_PATH];
    HANDLE File = CreateDataFile(Path, FILE_FLAG_DELETE_ON_CLOSE);

    if (File != INVALID_HANDLE_VALUE)
    {
        CheckRead(File, 0, 1, STATUS_SUCCESS, 0, 3);
        CheckRead(File, 0, 6, STATUS_SUCCESS, 0, 3);
        CheckRead(File, 0, 12, STATUS_SUCCESS, 0, 3);
        CheckRead(File, 4, 1, STATUS_SUCCESS, 4, 5);
        CheckRead(File, 4, 6, STATUS_SUCCESS, 2, 8);
        CheckRead(File, 4, 12, STATUS_END_OF_FILE, 0, 3);
        CheckRead(File, 0, 1, STATUS_SUCCESS, 0, 3);
        CloseHandle(File);
    }
}

static VOID
CheckEmptyWrite(HANDLE File, LONGLONG Start)
{
    LARGE_INTEGER Offset, Current, Zero, Size;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    BOOL Result;
    CHAR Byte = 'x';

    Zero.QuadPart = 0;
    Offset.QuadPart = 3;
    Result = SetFilePointerEx(File, Offset, NULL, FILE_BEGIN);
    ok(Result, "Seeking to 3 failed with %lu\n", GetLastError());
    if (!Result)
        return;

    Offset.QuadPart = Start;
    memset(&IoStatus, 0xcc, sizeof(IoStatus));
    Status = NtWriteFile(File, NULL, NULL, NULL, &IoStatus, &Byte, 0, &Offset, NULL);
    ok(Status == STATUS_SUCCESS, "Empty write at %I64d returned 0x%lx\n", Start, Status);
    ok(IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == 0,
       "Empty write at %I64d completed with 0x%lx and %Iu bytes\n", Start, IoStatus.Status, (size_t)IoStatus.Information);
    Result = SetFilePointerEx(File, Zero, &Current, FILE_CURRENT);
    ok(Result, "Querying the current position failed with %lu\n", GetLastError());
    if (Result)
        ok(Current.QuadPart == 3, "Empty write at %I64d left the position at %I64d\n", Start, Current.QuadPart);
    Result = GetFileSizeEx(File, &Size);
    ok(Result, "Querying the file size failed with %lu\n", GetLastError());
    if (Result)
        ok(Size.QuadPart == sizeof(Data) - 1, "Empty write at %I64d left a size of %I64d\n", Start, Size.QuadPart);
}

START_TEST(WritePosition)
{
    WCHAR Path[MAX_PATH];
    CHAR Buffer[sizeof(Data)];
    WIN32_FILE_ATTRIBUTE_DATA Before, After;
    HANDLE File = CreateDataFile(Path, FILE_ATTRIBUTE_NORMAL);
    DWORD Read;
    BOOL Result;

    if (File == INVALID_HANDLE_VALUE)
        return;
    CloseHandle(File);
    Result = SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    ok(Result, "Resetting the attributes failed with %lu\n", GetLastError());
    if (!Result)
        goto Cleanup;
    Result = GetFileAttributesExW(Path, GetFileExInfoStandard, &Before);
    ok(Result, "Reading the initial attributes failed with %lu\n", GetLastError());
    if (!Result)
        goto Cleanup;
    ok(Before.dwFileAttributes == FILE_ATTRIBUTE_NORMAL, "Initial attributes 0x%lx\n", Before.dwFileAttributes);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Reopening for write failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    CheckEmptyWrite(File, 1);
    CheckEmptyWrite(File, 6);
    CheckEmptyWrite(File, 12);
    CheckEmptyWrite(File, -1);
    CloseHandle(File);

    File = CreateFileW(Path, GENERIC_READ | FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Reopening for append failed with %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        CheckEmptyWrite(File, 1);
        CloseHandle(File);
    }
    Result = GetFileAttributesExW(Path, GetFileExInfoStandard, &After);
    ok(Result, "Reading the final attributes failed with %lu\n", GetLastError());
    if (Result)
    {
        ok(After.dwFileAttributes == Before.dwFileAttributes, "Final attributes 0x%lx\n", After.dwFileAttributes);
        ok(!CompareFileTime(&After.ftLastWriteTime, &Before.ftLastWriteTime), "The write time changed\n");
    }
    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Reopening for read failed with %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Result = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
        ok(Result && Read == sizeof(Data) - 1 && !memcmp(Buffer, Data, sizeof(Data) - 1),
           "The file contents changed after an empty write\n");
        CloseHandle(File);
    }
Cleanup:
    ok(DeleteFileW(Path), "Deleting the temporary file failed with %lu\n", GetLastError());
}
