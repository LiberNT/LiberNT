/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a cut took from a file or its clusters held before does not show after a growth or beside a partly used sector
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winbase.h>
#include <strsafe.h>

#define FILE_BYTES  0x4000
#define LARGE_BYTES 0x90000
#define SHARE_ALL   (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static PUCHAR Buffer;

static BOOL
SetEnd(_In_ HANDLE File, _In_ DWORD Size)
{
    return SetFilePointer(File, Size, NULL, FILE_BEGIN) == Size && SetEndOfFile(File);
}

static VOID
CheckContent(_In_ HANDLE File, _In_ DWORD Size, _In_ DWORD Kept, _In_ BOOL ByWrite, _In_ PCSTR How, _In_ PCSTR What)
{
    DWORD Read = 0, Wrong = 0, First = 0, i;

    memset(Buffer, 0xCC, LARGE_BYTES);
    ok(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && ReadFile(File, Buffer, LARGE_BYTES, &Read, NULL) && Read == Size,
       "%s, %s, %lu bytes left: %lu bytes read, error %lu\n", What, How, Kept, Read, GetLastError());
    for (i = 0; i < Read; i++)
    {
        UCHAR Expected = i < Kept ? 'D' : ByWrite && i == Size - 1 ? 'W' : 0;

        if (Buffer[i] != Expected && Wrong++ == 0)
            First = i;
    }
    ok(Wrong == 0, "%s, %s, %lu bytes left: %lu bytes are wrong, the first is %lu with %#x\n", What, How, Kept, Wrong, First, Buffer[First]);
}

static VOID
CheckUncached(_In_ PCWSTR Path, _In_ DWORD Size, _In_ DWORD Kept, _In_ BOOL ByWrite, _In_ PCSTR What)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, SHARE_ALL, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%s: not opened again, error %lu\n", What, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    CheckContent(File, Size, Kept, ByWrite, "not cached", What);
    CloseHandle(File);
}

static VOID
TestCut(_In_ PCWSTR Path, _In_ DWORD Size, _In_ DWORD Kept, _In_ BOOL Flushed, _In_ BOOL ByWrite)
{
    PCSTR What = Flushed ? (ByWrite ? "flushed, grown by a write" : "flushed, grown by its size")
                         : (ByWrite ? "grown by a write" : "grown by its size");
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Done = 0;

    ok(File != INVALID_HANDLE_VALUE, "%S not created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    memset(Buffer, 'D', Size);
    ok(WriteFile(File, Buffer, Size, &Done, NULL) && Done == Size, "not written, error %lu\n", GetLastError());
    if (Flushed)
        ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());

    ok(SetEnd(File, Kept), "%s: not cut to %lu bytes, error %lu\n", What, Kept, GetLastError());
    ok(GetFileSize(File, NULL) == Kept, "%s: %lu bytes and not %lu\n", What, GetFileSize(File, NULL), Kept);
    if (ByWrite)
    {
        ok(SetFilePointer(File, Size - 1, NULL, FILE_BEGIN) == Size - 1 && WriteFile(File, "W", 1, &Done, NULL) && Done == 1,
           "%s: not written behind the end, error %lu\n", What, GetLastError());
    }
    else
    {
        ok(SetEnd(File, Size), "%s: not grown, error %lu\n", What, GetLastError());
    }
    CheckContent(File, Size, Kept, ByWrite, "cached", What);

    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    CheckUncached(Path, Size, Kept, ByWrite, What);
    CloseHandle(File);
}

static VOID
TestPartialSector(_In_ PCWSTR Path, _In_ DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, SHARE_ALL, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Done = 0;

    ok(File != INVALID_HANDLE_VALUE, "%S not created, error %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    memset(Buffer, 'X', FILE_BYTES);
    ok(WriteFile(File, Buffer, FILE_BYTES, &Done, NULL) && Done == FILE_BYTES, "not written, error %lu\n", GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    ok(SetEnd(File, Size), "not cut to %lu bytes, error %lu\n", Size, GetLastError());

    memset(Buffer, 'D', Size);
    ok(SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && WriteFile(File, Buffer, Size, &Done, NULL) && Done == Size,
       "%lu bytes not written, error %lu\n", Size, GetLastError());
    ok(FlushFileBuffers(File), "not flushed, error %lu\n", GetLastError());
    CheckUncached(Path, Size, Size, FALSE, "partly used last sector");
    CloseHandle(File);
}

static VOID
TestFolder(_In_ PCWSTR Folder, _In_ PCWSTR FileSystem)
{
    static const DWORD Sizes[] = { 0, 100, 0x1000, 0x1064, 0x3001 };
    static const DWORD LargeSizes[] = { 0x9C05, 0x2DDD7, 0x44CE5 };
    static const DWORD Partial[] = { 100, 3000, 0xFFF, 0x1BB8 };
    WCHAR Path[MAX_PATH];
    ULONG i;

    trace("%S has %S\n", Folder, FileSystem);
    StringCchPrintfW(Path, _countof(Path), L"%scut_cached_%lu.tmp", Folder, GetCurrentProcessId());
    for (i = 0; i < _countof(Sizes) * 4; i++)
        TestCut(Path, FILE_BYTES, Sizes[i / 4], (i & 1) != 0, (i & 2) != 0);
    for (i = 0; i < _countof(LargeSizes) * 2; i++)
        TestCut(Path, LARGE_BYTES, LargeSizes[i / 2], (i & 1) != 0, FALSE);
    for (i = 0; i < _countof(Partial); i++)
        TestPartialSector(Path, Partial[i]);
    ok(DeleteFileW(Path), "%S not deleted, error %lu\n", Path, GetLastError());
}

START_TEST(CutCachedFile)
{
    WCHAR Temp[MAX_PATH], Root[] = L"A:\\", FileSystem[32];
    DWORD Drives = GetLogicalDrives(), Flags;

    Buffer = VirtualAlloc(NULL, LARGE_BYTES, MEM_COMMIT, PAGE_READWRITE);
    ok(Buffer != NULL, "no memory, error %lu\n", GetLastError());
    if (Buffer == NULL)
        return;

    GetTempPathW(_countof(Temp), Temp);
    TestFolder(Temp, L"the temporary folder");

    for (; Drives != 0; Drives >>= 1, Root[0]++)
    {
        if (!(Drives & 1) || GetDriveTypeW(Root) == DRIVE_REMOTE ||
            !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, FileSystem, _countof(FileSystem)))
        {
            continue;
        }
        if (!(Flags & FILE_READ_ONLY_VOLUME) && wcscmp(FileSystem, L"NTFS") != 0 && wcscmp(FileSystem, L"CDFS") != 0 &&
            wcscmp(FileSystem, L"UDF") != 0)
        {
            TestFolder(Root, FileSystem);
        }
    }
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
