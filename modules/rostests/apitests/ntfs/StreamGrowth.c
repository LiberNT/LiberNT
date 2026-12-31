/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Named streams keep their data while the unnamed stream changes size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define STREAM_SIZE 65536
#define SMALL_LIMIT 240

static PBYTE Buffer;

static
BOOL
WriteStream(
    _In_ HANDLE Stream,
    _In_ BYTE Value)
{
    DWORD Written = 0;

    FillMemory(Buffer, STREAM_SIZE, Value);
    return SetFilePointer(Stream, 0, NULL, FILE_BEGIN) == 0 &&
           WriteFile(Stream, Buffer, STREAM_SIZE, &Written, NULL) && Written == STREAM_SIZE;
}

static
VOID
CheckStream(
    _In_ HANDLE Stream,
    _In_ BYTE Value,
    _In_ DWORD Size)
{
    DWORD Read = 0, Index;

    FillMemory(Buffer, STREAM_SIZE, (BYTE)~Value);
    ok(SetFilePointer(Stream, 0, NULL, FILE_BEGIN) == 0 && ReadFile(Stream, Buffer, STREAM_SIZE, &Read, NULL),
       "Size %lu: stream %02x was not read, error %lu\n", Size, Value, GetLastError());
    for (Index = 0; Index < Read && Buffer[Index] == Value; Index++)
        ;
    ok(Read == STREAM_SIZE && Index == STREAM_SIZE, "Size %lu: stream %02x read %lu bytes and differs at %lu\n",
       Size, Value, Read, Index);
}

static
VOID
CheckResize(
    _In_ PCWSTR Path,
    _In_ LONG Step)
{
    HANDLE Main, Streams[2];
    WCHAR Name[MAX_PATH + 8];
    LONG Size;
    UINT Index;

    Main = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Main != INVALID_HANDLE_VALUE, "Creating %ls failed with %lu\n", Path, GetLastError());
    if (Main == INVALID_HANDLE_VALUE)
        return;
    for (Index = 0; Index < _countof(Streams); Index++)
    {
        swprintf(Name, _countof(Name), L"%ls:%c", Path, L'a' + Index);
        Streams[Index] = CreateFileW(Name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                     CREATE_ALWAYS, FILE_FLAG_NO_BUFFERING, NULL);
        ok(Streams[Index] != INVALID_HANDLE_VALUE, "Creating %ls failed with %lu\n", Name, GetLastError());
        ok(WriteStream(Streams[Index], (BYTE)(0xA1 + Index)), "Writing %ls failed with %lu\n", Name, GetLastError());
    }
    CheckStream(Streams[0], 0xA1, 0);
    CheckStream(Streams[1], 0xA2, 0);
    for (Size = Step; Size <= SMALL_LIMIT; Size += Step)
    {
        ok(SetFilePointer(Main, Size, NULL, FILE_BEGIN) == (DWORD)Size && SetEndOfFile(Main),
           "Size %ld was not set, error %lu\n", Size, GetLastError());
        CheckStream(Streams[0], 0xA1, Size);
        CheckStream(Streams[1], 0xA2, Size);
    }
    for (Size -= 2 * Step; Size >= 0; Size -= Step)
    {
        ok(SetFilePointer(Main, Size, NULL, FILE_BEGIN) == (DWORD)Size && SetEndOfFile(Main),
           "Size %ld was not set, error %lu\n", Size, GetLastError());
        CheckStream(Streams[0], 0xA1, Size);
        CheckStream(Streams[1], 0xA2, Size);
    }
    CloseHandle(Streams[0]);
    CloseHandle(Streams[1]);
    CloseHandle(Main);
    ok(DeleteFileW(Path), "Deleting %ls failed with %lu\n", Path, GetLastError());
}

START_TEST(StreamGrowth)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Root[] = L"?:\\", FileSystem[MAX_PATH] = L"";

    GetTempPathW(_countof(Directory), Directory);
    Root[0] = Directory[0];
    GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, _countof(FileSystem));
    if (wcscmp(FileSystem, L"NTFS"))
    {
        skip("%ls is on %ls, not NTFS\n", Directory, FileSystem);
        return;
    }
    Buffer = VirtualAlloc(NULL, STREAM_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Buffer || !GetTempFileNameW(Directory, L"str", 0, Path))
    {
        skip("No temporary file, error %lu\n", GetLastError());
        return;
    }
    CheckResize(Path, 8);
    CheckResize(Path, 80);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
