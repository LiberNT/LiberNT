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
CheckRead(_In_ HANDLE File, _Out_writes_(READ_PAGES * PAGE_BYTES) PBYTE Buffer, _In_ const char *Name, _In_ DWORD Page,
          _In_ DWORD Pages, _In_ DWORD FilePages)
{
    DWORD Expected = Page >= FilePages ? 0 : min(Pages, FilePages - Page) * PAGE_BYTES;
    OVERLAPPED Where = { 0 };
    DWORD Read = 0, Error, i;
    BOOL Success;

    FillMemory(Buffer, READ_PAGES * PAGE_BYTES, 0xEE);
    Where.Offset = Page * PAGE_BYTES;
    SetLastError(0xdeadbeef);
    Success = ReadFile(File, Buffer, Pages * PAGE_BYTES, &Read, &Where);
    Error = GetLastError();
    if (Expected != 0 || Pages == 0)
        ok(Success, "%s, page %lu: %lu pages not read, error %lu\n", Name, Page, Pages, Error);
    else
        ok(!Success && Error == ERROR_HANDLE_EOF, "%s, page %lu: read returned %d, error %lu\n", Name, Page, Success, Error);
    ok(Read == Expected, "%s, page %lu: %lu bytes read, not %lu\n", Name, Page, Read, Expected);
    for (i = 0; i < Read && i < READ_PAGES * PAGE_BYTES && Buffer[i] == ExpectedByte(Page + i / PAGE_BYTES); i++)
        ;
    ok(i == Read, "%s, page %lu: byte %#lx is not %#x\n", Name, Page, i, ExpectedByte(Page + i / PAGE_BYTES));
}

static BOOL
WritePages(_In_ HANDLE File, _Out_writes_(READ_PAGES * PAGE_BYTES) PBYTE Buffer, _In_ const char *Name, _In_ DWORD Page,
           _In_ DWORD Pages)
{
    OVERLAPPED Where = { 0 };
    DWORD Written = 0;
    BOOL Success;

    FillMemory(Buffer, Pages * PAGE_BYTES, ExpectedByte(Page));
    Where.Offset = Page * PAGE_BYTES;
    Success = WriteFile(File, Buffer, Pages * PAGE_BYTES, &Written, &Where);
    ok(Success && Written == Pages * PAGE_BYTES, "%s, page %lu: write returned %d with %lu bytes, error %lu\n", Name, Page,
       Success, Written, GetLastError());
    return Success && Written == Pages * PAGE_BYTES;
}

static BOOL
SetKind(_In_ HANDLE File, _In_ FILE_KIND Kind, _In_ DWORD VolumeFlags)
{
    USHORT Format = COMPRESSION_FORMAT_LZNT1;
    DWORD Bytes, Flag;
    BOOL Success;

    if (Kind == SparseFile)
    {
        Flag = FILE_SUPPORTS_SPARSE_FILES;
        Success = DeviceIoControl(File, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Bytes, NULL);
    }
    else if (Kind == CompressedFile)
    {
        Flag = FILE_FILE_COMPRESSION;
        Success = DeviceIoControl(File, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Bytes, NULL);
    }
    else
        return TRUE;
    if (!Success && !(VolumeFlags & Flag))
        skip("the volume has no %s files\n", KindNames[Kind]);
    else
        ok(Success, "%s: not set, error %lu\n", KindNames[Kind], GetLastError());
    return Success;
}

/* FALSE when this kind of file cannot be tested */
static BOOL
TestKind(_In_ PCWSTR Path, _In_ PBYTE Buffer, _In_ FILE_KIND Kind, _In_ DWORD VolumeFlags, _In_ DWORD First, _In_ DWORD Pages)
{
    static const DWORD Places[] = { 0, 15, 16, 20, 39, 40, 41, 60 };
    HANDLE Cached, Uncached = INVALID_HANDLE_VALUE, Section = NULL;
    const char *Name = KindNames[Kind];
    PBYTE View = NULL;
    LARGE_INTEGER Size;
    BOOL Ready = FALSE;
    DWORD i, Pass;

    Cached = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Cached != INVALID_HANDLE_VALUE, "%s: not opened, error %lu\n", Name, GetLastError());
    if (Cached == INVALID_HANDLE_VALUE)
        return FALSE;
    Uncached = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                           FILE_FLAG_NO_BUFFERING, NULL);
    ok(Uncached != INVALID_HANDLE_VALUE, "%s: not opened without the cache, error %lu\n", Name, GetLastError());
    if (Uncached == INVALID_HANDLE_VALUE || !SetKind(Cached, Kind, VolumeFlags) ||
        !WritePages(Cached, Buffer, Name, 0, OLD_PAGES))
        goto Done;
    Ready = FlushFileBuffers(Cached);
    ok(Ready, "%s: not flushed, error %lu\n", Name, GetLastError());
    if (Ready && Kind == MappedFile)
    {
        Section = CreateFileMappingW(Cached, NULL, PAGE_READWRITE, 0, 0, NULL);
        View = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
        ok(View != NULL, "not mapped, error %lu\n", GetLastError());
        Ready = View != NULL;
        if (Ready)
            ok(View[0] == 'A', "the view starts with %#x\n", View[0]);
    }
    if (!Ready)
        goto Done;

    /* the size does not change here */
    CheckRead(Uncached, Buffer, Name, 0, 1, OLD_PAGES);
    CheckRead(Uncached, Buffer, Name, OLD_PAGES - 1, 1, OLD_PAGES);
    CheckRead(Uncached, Buffer, Name, OLD_PAGES, 1, OLD_PAGES);
    CheckRead(Uncached, Buffer, Name, 0, 0, OLD_PAGES);

    Ready = WritePages(Cached, Buffer, Name, LAST_PAGE, 1);
    if (!Ready)
        goto Done;
    CheckRead(Uncached, Buffer, Name, First, Pages, LAST_PAGE + 1);
    for (Pass = 0; Pass < 2; Pass++)
    {
        Size.QuadPart = -1;
        ok(GetFileSizeEx(Uncached, &Size) && Size.QuadPart == (LAST_PAGE + 1) * PAGE_BYTES, "%s: size %#I64x\n", Name,
           Size.QuadPart);
        for (i = 0; i < _countof(Places); i++)
            CheckRead(Uncached, Buffer, Name, Places[i], Pages, LAST_PAGE + 1);
        /* the second time with nothing left to write */
        if (Pass == 0)
        {
            Ready = FlushFileBuffers(Cached);
            ok(Ready, "%s: not flushed after the growth, error %lu\n", Name, GetLastError());
            if (!Ready)
                break;
        }
    }

Done:
    if (View)
        UnmapViewOfFile(View);
    if (Section)
        CloseHandle(Section);
    if (Uncached != INVALID_HANDLE_VALUE)
        CloseHandle(Uncached);
    CloseHandle(Cached);
    return Ready;
}

START_TEST(UncachedReadAfterGrowth)
{
    static const DWORD First[] = { 15, 16, 25, 39, 40, 41 };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH], Root[MAX_PATH], System[16] = L"";
    DWORD Flags = 0, Length, i;
    PBYTE Buffer;
    int Kind;

    Length = GetTempPathW(_countof(Directory), Directory);
    if (!Length || Length >= _countof(Directory) || !GetTempFileNameW(Directory, L"unc", 0, Path))
    {
        ok(FALSE, "no file, error %lu\n", GetLastError());
        return;
    }
    Buffer = VirtualAlloc(NULL, READ_PAGES * PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Buffer != NULL, "no buffer, error %lu\n", GetLastError());
    if (!Buffer)
        goto Done;
    if (!GetVolumePathNameW(Path, Root, _countof(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, &Flags, System, _countof(System)))
    {
        ok(FALSE, "no volume, error %lu\n", GetLastError());
        goto Done;
    }
    trace("%ls, volume flags %#lx\n", System, Flags);
    for (Kind = PlainFile; Kind <= CompressedFile; Kind++)
    {
        for (i = 0; i < _countof(First); i++)
        {
            if (!TestKind(Path, Buffer, Kind, Flags, First[i], 1) || !TestKind(Path, Buffer, Kind, Flags, First[i], READ_PAGES) ||
                !TestKind(Path, Buffer, Kind, Flags, First[i], 0))
                break;
        }
        if (i == _countof(First))
            trace("%s files tested\n", KindNames[Kind]);
    }

Done:
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    ok(DeleteFileW(Path), "the file stays, error %lu\n", GetLastError());
}
