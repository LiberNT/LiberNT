/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for unbuffered reads of a file that a cached write made larger
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#include <winioctl.h>

#define PAGE_BYTES 4096
#define READ_PAGES 16
#define OLD_PAGES 16
#define LAST_PAGE 40

typedef enum { PlainFile, MappedFile, SparseFile, CompressedFile } FILE_KIND;

static const char *const KindNames[] = { "plain", "mapped", "sparse", "compressed" };

static BYTE
ExpectedByte(_In_ DWORD Page)
{
    return Page < OLD_PAGES ? 'A' : Page < LAST_PAGE ? 0 : 'B';
}

static VOID
CheckRead(_In_ HANDLE File, _Out_writes_(READ_PAGES * PAGE_BYTES) PBYTE Buffer, _In_ const char *Name, _In_ DWORD Page, _In_ DWORD Pages)
{
    DWORD Expected = Page > LAST_PAGE ? 0 : min(Pages, LAST_PAGE + 1 - Page) * PAGE_BYTES;
    OVERLAPPED Where = { 0 };
    DWORD Read = 0, Error, i;
    BOOL Success;

    FillMemory(Buffer, READ_PAGES * PAGE_BYTES, 0xEE);
    Where.Offset = Page * PAGE_BYTES;
    SetLastError(0xdeadbeef);
    Success = ReadFile(File, Buffer, Pages * PAGE_BYTES, &Read, &Where);
    Error = GetLastError();
    if (Expected != 0)
        ok(Success, "%s, page %lu: %lu pages not read, error %lu\n", Name, Page, Pages, Error);
    else
        ok(!Success && Error == ERROR_HANDLE_EOF, "%s, page %lu: read returned %d, error %lu\n", Name, Page, Success, Error);
    ok(Read == Expected, "%s, page %lu: %lu bytes read, not %lu\n", Name, Page, Read, Expected);
    for (i = 0; i < Read && Buffer[i] == ExpectedByte(Page + i / PAGE_BYTES); i++)
        ;
    ok(i == Read, "%s, page %lu: byte %#lx is %#x, not %#x\n", Name, Page, i,
       i < Read ? Buffer[i] : 0, i < Read ? ExpectedByte(Page + i / PAGE_BYTES) : 0);
}

static VOID
TestKind(_In_ PCWSTR Path, _In_ PBYTE Buffer, _In_ FILE_KIND Kind, _In_ DWORD First, _In_ DWORD Pages)
{
    static const DWORD Places[] = { 0, 15, 16, 20, 39, 40, 41, 60 };
    USHORT Format = COMPRESSION_FORMAT_LZNT1;
    HANDLE Cached, Uncached, Section = NULL;
    OVERLAPPED Where = { 0 };
    PBYTE View = NULL;
    LARGE_INTEGER Size;
    DWORD Bytes, i;

    Cached = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
    Uncached = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                           FILE_FLAG_NO_BUFFERING, NULL);
    ok(Cached != INVALID_HANDLE_VALUE && Uncached != INVALID_HANDLE_VALUE, "%s: not opened, error %lu\n", KindNames[Kind], GetLastError());
    if (Kind == SparseFile)
        ok(DeviceIoControl(Cached, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Bytes, NULL), "not sparse, error %lu\n", GetLastError());
    if (Kind == CompressedFile)
        ok(DeviceIoControl(Cached, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Bytes, NULL), "not compressed, error %lu\n", GetLastError());

    FillMemory(Buffer, OLD_PAGES * PAGE_BYTES, 'A');
    ok(WriteFile(Cached, Buffer, OLD_PAGES * PAGE_BYTES, &Bytes, NULL), "%s: not written, error %lu\n", KindNames[Kind], GetLastError());
    ok(FlushFileBuffers(Cached), "%s: not flushed, error %lu\n", KindNames[Kind], GetLastError());
    if (Kind == MappedFile)
    {
        Section = CreateFileMappingW(Cached, NULL, PAGE_READWRITE, 0, 0, NULL);
        View = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
        ok(View != NULL && View[0] == 'A', "not mapped, error %lu\n", GetLastError());
    }

    FillMemory(Buffer, PAGE_BYTES, 'B');
    Where.Offset = LAST_PAGE * PAGE_BYTES;
    ok(WriteFile(Cached, Buffer, PAGE_BYTES, &Bytes, &Where), "%s: not written after the end, error %lu\n", KindNames[Kind], GetLastError());
    CheckRead(Uncached, Buffer, KindNames[Kind], First, Pages);
    ok(GetFileSizeEx(Uncached, &Size) && Size.QuadPart == (LAST_PAGE + 1) * PAGE_BYTES, "%s: size %#I64x\n", KindNames[Kind], Size.QuadPart);
    for (i = 0; i < _countof(Places); i++)
        CheckRead(Uncached, Buffer, KindNames[Kind], Places[i], Pages);

    if (View)
        UnmapViewOfFile(View);
    if (Section)
        CloseHandle(Section);
    CloseHandle(Uncached);
    CloseHandle(Cached);
}

START_TEST(UncachedReadAfterGrowth)
{
    static const DWORD First[] = { 15, 16, 25, 39, 40, 41 };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Root[MAX_PATH], System[16] = L"";
    PBYTE Buffer = VirtualAlloc(NULL, READ_PAGES * PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD Flags = 0, i;
    int Kind;

    GetTempPathW(_countof(Directory), Directory);
    ok(Buffer != NULL && GetTempFileNameW(Directory, L"unc", 0, Path), "no file, error %lu\n", GetLastError());
    ok(GetVolumePathNameW(Path, Root, _countof(Root)) && GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, System, _countof(System)),
       "no volume, error %lu\n", GetLastError());
    for (Kind = PlainFile; Kind <= CompressedFile; Kind++)
    {
        if ((Kind == SparseFile && !(Flags & FILE_SUPPORTS_SPARSE_FILES)) || (Kind == CompressedFile && !(Flags & FILE_FILE_COMPRESSION)))
        {
            skip("%ls has no %s files\n", System, KindNames[Kind]);
            continue;
        }
        for (i = 0; i < _countof(First); i++)
        {
            TestKind(Path, Buffer, Kind, First[i], 1);
            TestKind(Path, Buffer, Kind, First[i], READ_PAGES);
        }
    }
    DeleteFileW(Path);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
