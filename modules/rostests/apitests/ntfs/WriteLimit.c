/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Writes that end behind the largest file offset
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

#define SECTOR 4096
#define HEAD 100

static NTSTATUS
WriteAt(HANDLE File, PVOID Buffer, ULONG Length, LONGLONG Offset, PIO_STATUS_BLOCK IoStatus)
{
    LARGE_INTEGER ByteOffset;

    ByteOffset.QuadPart = Offset;
    IoStatus->Status = 0x55555555;
    IoStatus->Information = 0x55;
    return NtWriteFile(File, NULL, NULL, NULL, IoStatus, Buffer, Length, &ByteOffset, NULL);
}

static VOID
CheckLimit(PCWSTR Path, DWORD Flags, PCSTR Kind)
{
    LONGLONG Last = MAXLONGLONG - MAXLONGLONG % SECTOR;
    BOOL Uncached = (Flags & FILE_FLAG_NO_BUFFERING) != 0;
    ULONG Length = Uncached ? SECTOR : 4;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Size;
    NTSTATUS Status;
    PUCHAR Buffer;
    HANDLE File;
    DWORD Done;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: creating the file failed with %lu\n", Kind, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Buffer = VirtualAlloc(NULL, SECTOR, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ok(Buffer != NULL, "%s: no memory\n", Kind);
    if (Buffer)
    {
        memset(Buffer, 0x41, SECTOR);
        ok(WriteFile(File, Buffer, HEAD, &Done, NULL) && Done == HEAD, "%s: writing failed with %lu\n", Kind, GetLastError());
    }
    CloseHandle(File);
    if (!Buffer)
        return;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, Flags, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%s: opening the file failed with %lu\n", Kind, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Status = WriteAt(File, Buffer, Length, Uncached ? Last : MAXLONGLONG, &IoStatus);
        ok(Status == STATUS_INVALID_PARAMETER, "%s: a write behind the limit returned 0x%lx\n", Kind, Status);
        ok(GetFileSizeEx(File, &Size) && Size.QuadPart == HEAD, "%s: the file has %I64d bytes\n", Kind, Size.QuadPart);

        Status = WriteAt(File, Buffer, 0, Uncached ? Last : MAXLONGLONG, &IoStatus);
        ok(Status == STATUS_SUCCESS && IoStatus.Information == 0, "%s: an empty write at the limit returned 0x%lx\n", Kind, Status);
        ok(GetFileSizeEx(File, &Size) && Size.QuadPart == HEAD, "%s: the file has %I64d bytes\n", Kind, Size.QuadPart);

        Status = WriteAt(File, Buffer, Length, 0, &IoStatus);
        ok(Status == STATUS_SUCCESS && IoStatus.Information == Length, "%s: the next write returned 0x%lx\n", Kind, Status);
        CloseHandle(File);
    }
    VirtualFree(Buffer, 0, MEM_RELEASE);
}

START_TEST(WriteLimit)
{
    WCHAR Directory[MAX_PATH], Root[MAX_PATH], Format[32], Path[MAX_PATH];
    DWORD Length = GetTempPathW(ARRAYSIZE(Directory), Directory);

    if (!Length || Length >= ARRAYSIZE(Directory) || !GetVolumePathNameW(Directory, Root, ARRAYSIZE(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, Format, ARRAYSIZE(Format)) || _wcsicmp(Format, L"NTFS"))
    {
        skip("An NTFS temporary directory is required\n");
        return;
    }
    if (!GetTempFileNameW(Directory, L"lim", 0, Path))
    {
        ok(FALSE, "Creating a temporary file failed with %lu\n", GetLastError());
        return;
    }
    CheckLimit(Path, 0, "cached");
    CheckLimit(Path, FILE_FLAG_WRITE_THROUGH, "write-through");
    CheckLimit(Path, FILE_FLAG_NO_BUFFERING, "uncached");
    DeleteFileW(Path);
}
