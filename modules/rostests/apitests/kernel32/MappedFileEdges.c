/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Uncached writes to parts of pages, past the end and into gaps of mapped files, also sparse, compressed and small ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winioctl.h>

#define PAGE 0x1000u
#define PAGES 64u
#define LIMIT (96u * PAGE)

typedef enum _FILE_KIND { KindPlain, KindSparse, KindCompressed } FILE_KIND;

static const char *const KindNames[] = { "plain", "sparse", "compressed" };
static const DWORD WriteFlags[] = { FILE_FLAG_NO_BUFFERING, FILE_FLAG_WRITE_THROUGH, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH };

static WCHAR Path[MAX_PATH];
static PUCHAR Model, Buffer;
static DWORD ModelSize;
static UCHAR Seed;

typedef struct _MAPPED_FILE
{
    HANDLE Cached, Direct, Section;
    PUCHAR View;
    DWORD ViewSize;
} MAPPED_FILE;

static HANDLE
Open(_In_ DWORD Flags, _In_ DWORD Disposition)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, Disposition, Flags, NULL);

    ok(File != INVALID_HANDLE_VALUE, "no file, error %lu\n", GetLastError());
    return File;
}

static VOID
Fill(_Out_writes_(Length) PUCHAR Data, _In_ DWORD Length)
{
    DWORD i;

    Seed += 37;
    for (i = 0; i < Length; i++)
        Data[i] = (UCHAR)(Seed + i * 7 + (i >> 8)) | 1;
}

static BOOL
Begin(_Out_ MAPPED_FILE *File, _In_ FILE_KIND Kind, _In_ DWORD Flags, _In_ DWORD Size, _In_ DWORD Written)
{
    FILE_END_OF_FILE_INFO End;
    DWORD Done;

    ZeroMemory(File, sizeof(*File));
    ZeroMemory(Model, LIMIT);
    DeleteFileW(Path);
    File->Cached = Open(0, CREATE_ALWAYS);
    if (File->Cached == INVALID_HANDLE_VALUE)
        return FALSE;
    if (Kind == KindSparse)
        ok(DeviceIoControl(File->Cached, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &Done, NULL), "not sparse, error %lu\n", GetLastError());
    if (Kind == KindCompressed)
    {
        USHORT Format = COMPRESSION_FORMAT_DEFAULT;

        ok(DeviceIoControl(File->Cached, FSCTL_SET_COMPRESSION, &Format, sizeof(Format), NULL, 0, &Done, NULL), "not compressed, error %lu\n", GetLastError());
    }
    if (Written != 0)
    {
        Fill(Model, Written);
        ok(WriteFile(File->Cached, Model, Written, &Done, NULL) && Done == Written, "wrote %lu, error %lu\n", Done, GetLastError());
        ok(FlushFileBuffers(File->Cached), "not flushed, error %lu\n", GetLastError());
    }
    End.EndOfFile.QuadPart = Size;
    ok(SetFileInformationByHandle(File->Cached, FileEndOfFileInfo, &End, sizeof(End)), "no size, error %lu\n", GetLastError());
    ModelSize = Size;
    File->Direct = Open(Flags, OPEN_EXISTING);
    File->Section = CreateFileMappingW(File->Cached, NULL, PAGE_READWRITE, 0, 0, NULL);
    File->View = File->Section ? MapViewOfFile(File->Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    File->ViewSize = Size;
    ok(File->View != NULL, "not mapped, error %lu\n", GetLastError());
    return File->View != NULL;
}

static VOID
ViewWrite(_In_ MAPPED_FILE *File, _In_ DWORD Offset, _In_ DWORD Length)
{
    Fill(Model + Offset, Length);
    CopyMemory(File->View + Offset, Model + Offset, Length);
}

static VOID
DirectWrite(_In_ const char *What, _In_ MAPPED_FILE *File, _In_ DWORD Offset, _In_ DWORD Length)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Done = 0;
    BOOL Written;

    Fill(Model + Offset, Length);
    CopyMemory(Buffer, Model + Offset, Length);
    Overlapped.Offset = Offset;
    Written = WriteFile(File->Direct, Buffer, Length, &Done, &Overlapped);
    ok(Written && Done == Length, "%s: wrote %lu of %lu bytes at %lx, error %lu\n", What, Done, Length, Offset, GetLastError());
    ModelSize = max(ModelSize, Offset + Length);
}

static VOID
Same(_In_ const char *What, _In_ const char *How, _In_ const UCHAR *Data, _In_ DWORD Size)
{
    DWORD i;

    for (i = 0; i < Size && Data[i] == Model[i]; i++);
    ok(i == Size, "%s: %s has %02x at %lx, not %02x\n", What, How, i < Size ? Data[i] : 0, i, i < Size ? Model[i] : 0);
}

static VOID
ReadBack(_In_ const char *What, _In_ const char *How, _In_ HANDLE File)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Done = 0;
    BOOL Read;

    FillMemory(Buffer, LIMIT, 0xEE);
    Read = ReadFile(File, Buffer, LIMIT, &Done, &Overlapped);
    ok(Read && Done == ModelSize, "%s: %s read %lu of %lu bytes, error %lu\n", What, How, Done, ModelSize, GetLastError());
    Same(What, How, Buffer, ModelSize);
}

static VOID
Check(_In_ const char *What, _In_ MAPPED_FILE *File)
{
    Same(What, "the view", File->View, min(File->ViewSize, ModelSize));
    ReadBack(What, "a cached read", File->Cached);
    ReadBack(What, "an uncached read", File->Direct);
}

static VOID
End(_In_ const char *What, _Inout_ MAPPED_FILE *File)
{
    HANDLE Again;

    if (File->View != NULL)
        UnmapViewOfFile(File->View);
    if (File->Section != NULL)
        CloseHandle(File->Section);
    CloseHandle(File->Direct);
    CloseHandle(File->Cached);
    Again = Open(FILE_FLAG_NO_BUFFERING, OPEN_EXISTING);
    if (Again != INVALID_HANDLE_VALUE)
    {
        ReadBack(What, "the file after it was closed", Again);
        CloseHandle(Again);
    }
    ok(DeleteFileW(Path), "not deleted, error %lu\n", GetLastError());
}

static VOID
TestParts(_In_ FILE_KIND Kind, _In_ DWORD Flags)
{
    static const struct { DWORD Offset, Length; } Writes[] =
    {
        { 0x200, 0x200 }, { 7 * PAGE + 0x200, 0x1C00 }, { 15 * PAGE + 0xE00, 0x400 }, { 16 * PAGE, 0x200 },
        { 31 * PAGE + 0xE00, 3 * PAGE }, { 62 * PAGE + 0x600, PAGE + 0xA00 },
    };
    MAPPED_FILE File;
    DWORD i, Page;

    if (Begin(&File, Kind, Flags, PAGES * PAGE, PAGES * PAGE))
    {
        for (i = 0; i < _countof(Writes); i++)
        {
            /* Every page has a change of the view that no write covers whole */
            for (Page = 0; Page < PAGES; Page++)
                ViewWrite(&File, Page * PAGE + 0x1F1 + i, 0xD03);
            DirectWrite("part", &File, Writes[i].Offset, Writes[i].Length);
            Check("part", &File);
        }
        for (Page = 0; Page < PAGES; Page += 3)
            ViewWrite(&File, Page * PAGE + 5, 0x777);
        DirectWrite("last part", &File, 20 * PAGE + 0x200, 0x200);
    }
    End("parts", &File);
}

static VOID
TestPastEnd(_In_ FILE_KIND Kind, _In_ DWORD Flags)
{
    MAPPED_FILE File;
    DWORD Page;

    if (Begin(&File, Kind, Flags, PAGES * PAGE, PAGES * PAGE))
    {
        for (Page = 0; Page < PAGES; Page += 5)
            ViewWrite(&File, Page * PAGE + 9, 0x801);
        DirectWrite("across the end", &File, (PAGES - 1) * PAGE + 0x400, 2 * PAGE);
        Check("across the end", &File);
        ViewWrite(&File, (PAGES - 1) * PAGE + 3, 0x155);
        DirectWrite("at the end", &File, ModelSize, 0x600);
        Check("at the end", &File);
        ViewWrite(&File, 2 * PAGE + 3, 0x155);
        DirectWrite("after the end", &File, (PAGES + 9) * PAGE + 0x200, 0x400);
        Check("after the end", &File);
    }
    End("past the end", &File);
}

static VOID
TestGap(_In_ FILE_KIND Kind, _In_ DWORD Flags)
{
    MAPPED_FILE File;

    if (Begin(&File, Kind, Flags, PAGES * PAGE, 2 * PAGE))
    {
        ViewWrite(&File, PAGE + 1, 0x33);
        ViewWrite(&File, 10 * PAGE + 7, 0x1000);
        ViewWrite(&File, 30 * PAGE + 7, 0x20);
        DirectWrite("in a gap", &File, 20 * PAGE + 0x200, 0x400);
        Check("in a gap", &File);
        ViewWrite(&File, 25 * PAGE + 0x300, 0x20);
        ViewWrite(&File, 40 * PAGE + 0xF00, 0x20);
        DirectWrite("on a changed page of a gap", &File, 40 * PAGE + 0x200, 0x200);
        Check("on a changed page of a gap", &File);
        ViewWrite(&File, 3 * PAGE, 0x20);
        DirectWrite("before the gap", &File, 0, 0x200);
        Check("before the gap", &File);
    }
    End("gap", &File);

    if (Begin(&File, Kind, Flags, PAGES * PAGE, 0))
    {
        ViewWrite(&File, 63 * PAGE + 0xFFF, 1);
        ViewWrite(&File, 5 * PAGE, 1);
        DirectWrite("into an empty file", &File, 9 * PAGE, PAGE);
        Check("into an empty file", &File);
    }
    End("empty", &File);
}

static VOID
TestSmall(_In_ FILE_KIND Kind, _In_ DWORD Flags)
{
    MAPPED_FILE File;

    if (Begin(&File, Kind, Flags, 0x200, 0x200))
    {
        ViewWrite(&File, 0x11, 0x33);
        DirectWrite("small", &File, 0, 0x200);
        Check("small", &File);
        ViewWrite(&File, 0x55, 0x33);
        DirectWrite("small, longer", &File, 0x200, 0x200);
        Check("small, longer", &File);
        ViewWrite(&File, 0x99, 0x33);
        DirectWrite("small to large", &File, 3 * PAGE + 0x200, 0x200);
        Check("small to large", &File);
        ViewWrite(&File, 0x1C1, 0x3F);
        DirectWrite("no longer small", &File, 0x400, 0x200);
        Check("no longer small", &File);
    }
    End("small", &File);
}

START_TEST(MappedFileEdges)
{
    WCHAR Folder[MAX_PATH];
    DWORD Kind, Mode;

    Model = VirtualAlloc(NULL, LIMIT, MEM_COMMIT, PAGE_READWRITE);
    Buffer = VirtualAlloc(NULL, LIMIT, MEM_COMMIT, PAGE_READWRITE);
    ok(Model != NULL && Buffer != NULL, "no memory\n");
    if (Model == NULL || Buffer == NULL)
        return;
    GetTempPathW(_countof(Folder), Folder);
    GetTempFileNameW(Folder, L"mfe", 0, Path);
    for (Kind = KindPlain; Kind <= KindCompressed; Kind++)
    {
        for (Mode = 0; Mode < _countof(WriteFlags); Mode++)
        {
            winetest_push_context("%s, flags %lx", KindNames[Kind], WriteFlags[Mode]);
            TestParts(Kind, WriteFlags[Mode]);
            TestPastEnd(Kind, WriteFlags[Mode]);
            TestGap(Kind, WriteFlags[Mode]);
            TestSmall(Kind, WriteFlags[Mode]);
            winetest_pop_context();
        }
    }
    VirtualFree(Model, 0, MEM_RELEASE);
    VirtualFree(Buffer, 0, MEM_RELEASE);
}
