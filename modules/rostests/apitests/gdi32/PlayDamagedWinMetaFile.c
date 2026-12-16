/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Play Windows metafiles whose records do not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>

#define OBJECTS 3
#define BACKGROUND 0x777777
#define DRAWN RGB(0x60, 0x40, 0x20)
#define HEADER_WORDS (sizeof(METAHEADER) / sizeof(WORD))
#define RECORD_WORDS 3

static WORD File[0x4000];
static ULONG Words;
static PCSTR Name;

static struct
{
    HMETAFILE MetaFile;
    BOOL Played, Enumerated;
    COLORREF First, Second;
    DWORD Exception;
    ULONG Calls;
} Result;

static PWORD
Add(WORD Function, ULONG Parameters)
{
    METARECORD *Record = (METARECORD *)(File + Words);

    Record->rdSize = Parameters + RECORD_WORDS;
    Record->rdFunction = Function;
    Words += Parameters + RECORD_WORDS;
    return Record->rdParm;
}

static PWORD
AddStretchDib(WORD Left)
{
    const ULONG Head = 11, Info = sizeof(BITMAPINFOHEADER) / sizeof(WORD);
    PWORD Record = Add(META_STRETCHDIB, Head + Info + 16 * 16 * 2);
    PBITMAPINFOHEADER Header = (PBITMAPINFOHEADER)(Record + Head);
    ULONG i;

    Record[0] = LOWORD(SRCCOPY);
    Record[1] = HIWORD(SRCCOPY);
    Record[3] = Record[4] = Record[7] = Record[8] = 16;
    Record[10] = Left;
    Header->biSize = sizeof(*Header);
    Header->biWidth = Header->biHeight = 16;
    Header->biPlanes = 1;
    Header->biBitCount = 32;
    for (i = 0; i < 16 * 16; i++)
    {
        Record[Head + Info + 2 * i] = 0x4020;
        Record[Head + Info + 2 * i + 1] = 0xff60;
    }
    return Record;
}

static void
Begin(PCSTR What)
{
    METAHEADER *Header = (METAHEADER *)File;

    Name = What;
    ZeroMemory(File, sizeof(File));
    Header->mtType = 1;
    Header->mtHeaderSize = HEADER_WORDS;
    Header->mtVersion = 0x300;
    Header->mtNoObjects = OBJECTS;
    Header->mtMaxRecord = 2000;
    Words = HEADER_WORDS;
}

static int CALLBACK
OnRecord(HDC Context, HANDLETABLE *Table, METARECORD *Record, int Objects, LPARAM Parameter)
{
    return ++Result.Calls < 100;
}

static LONG CALLBACK
OnException(PEXCEPTION_POINTERS Pointers)
{
    Result.Exception = Pointers->ExceptionRecord->ExceptionCode;
    ExitThread(0);
    return EXCEPTION_CONTINUE_SEARCH;
}

static DWORD CALLBACK
Player(PVOID Parameter)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 32, 32, 1, 32, BI_RGB } };
    HDC Context = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    PVOID Bits;

    Bitmap = CreateDIBSection(Context, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    SelectObject(Context, Bitmap);
    FillMemory(Bits, 32 * 32 * 4, 0x77);
    Result.Played = PlayMetaFile(Context, Result.MetaFile);
    Result.First = GetPixel(Context, 4, 4);
    Result.Second = GetPixel(Context, 20, 4);
    Result.Enumerated = EnumMetaFile(Context, Result.MetaFile, OnRecord, 0);
    DeleteDC(Context);
    DeleteObject(Bitmap);
    return 0;
}

/* A record that can be told from its neighbours is left out, one with an impossible size ends the file */
static void
Play(BOOL Plays, BOOL First, ULONG Calls)
{
    METAHEADER *Header = (METAHEADER *)File;
    HANDLE Thread;
    PVOID Handler;
    BOOL Ends;

    AddStretchDib(16);
    Add(0, 0);
    Header->mtSize = Words;

    ZeroMemory(&Result, sizeof(Result));
    Result.MetaFile = SetMetaFileBitsEx(Words * sizeof(WORD), (PBYTE)File);
    ok(Result.MetaFile != NULL, "%s: no metafile, error %lu\n", Name, GetLastError());
    if (!Result.MetaFile)
        return;

    Handler = AddVectoredExceptionHandler(1, OnException);
    Thread = CreateThread(NULL, 0, Player, NULL, 0, NULL);
    Ends = WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0;
    if (!Ends)
        TerminateThread(Thread, 0);
    CloseHandle(Thread);
    RemoveVectoredExceptionHandler(Handler);

    ok(Ends, "%s: still playing after 5 seconds\n", Name);
    ok(!Result.Exception, "%s: exception %08lx\n", Name, Result.Exception);
    if (Ends && !Result.Exception)
    {
        ok(!Result.Played == !Plays, "%s: PlayMetaFile returned %d\n", Name, Result.Played);
        ok(Result.First == (First ? DRAWN : BACKGROUND), "%s: the record drew %06lx\n", Name, Result.First);
        ok(Result.Second == (Plays ? DRAWN : BACKGROUND), "%s: the next record drew %06lx\n", Name, Result.Second);
        ok(!Result.Enumerated == !Plays, "%s: EnumMetaFile returned %d\n", Name, Result.Enumerated);
        ok(Result.Calls == Calls, "%s: %lu calls instead of %lu\n", Name, Result.Calls, Calls);
        DeleteMetaFile(Result.MetaFile);
    }
}

static void
TestObjects(void)
{
    static const WORD Wrong[] = { OBJECTS, 0x1000, 0xffff };
    static const struct { PCSTR Name; WORD Function, Parameters; } Uses[] =
    {
        { "selected object", META_SELECTOBJECT, 1 }, { "deleted object", META_DELETEOBJECT, 1 },
        { "palette", META_SELECTPALETTE, 1 }, { "painted region", META_PAINTREGION, 1 },
        { "inverted region", META_INVERTREGION, 1 }, { "clip region", META_SELECTCLIPREGION, 1 },
        { "filled region", META_FILLREGION, 2 }, { "framed region", META_FRAMEREGION, 4 }
    };
    ULONG i, k, n;

    for (i = 0; i < _countof(Uses); i++)
    {
        for (k = 0; k < _countof(Wrong); k++)
        {
            PWORD Record;

            Begin(Uses[i].Name);
            Record = Add(Uses[i].Function, Uses[i].Parameters);
            for (n = 0; n < Uses[i].Parameters; n++)
                Record[n] = Wrong[k];
            Play(TRUE, FALSE, 2);
        }
    }

    Begin("more new objects than the table has");
    for (i = 0; i < 2 * OBJECTS; i++)
        Add(META_CREATEPENINDIRECT, 5);
    Play(TRUE, FALSE, 2 * OBJECTS + 1);
}

static void
TestCounts(void)
{
    PBITMAPINFOHEADER Header;
    PWORD Record;

    Begin("whole");
    AddStretchDib(0);
    Play(TRUE, TRUE, 2);
    Begin("polygon");
    Add(META_POLYGON, 5)[0] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("lines");
    Add(META_POLYLINE, 5)[0] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("points of a polygon");
    Record = Add(META_POLYPOLYGON, 10);
    Record[0] = 1;
    Record[1] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("number of polygons");
    Add(META_POLYPOLYGON, 10)[0] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("text");
    Add(META_TEXTOUT, 6)[0] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("text with options");
    Add(META_EXTTEXTOUT, 8)[2] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("palette entries");
    Record = Add(META_CREATEPALETTE, 4);
    Record[0] = 0x300;
    Record[1] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("bands of a region");
    Record = Add(META_CREATEREGION, 12);
    Record[1] = 6;
    Record[5] = 0x7000;
    Play(TRUE, FALSE, 2);
    Begin("rectangle without its corners");
    Add(META_RECTANGLE, 0);
    Play(TRUE, FALSE, 2);

    Begin("width of a bitmap");
    Record = AddStretchDib(0);
    ((PBITMAPINFOHEADER)(Record + 11))->biWidth = 30000;
    Play(TRUE, FALSE, 2);
    Begin("bitmap without a header");
    Add(META_STRETCHDIB, 20);
    Play(TRUE, FALSE, 2);
    Begin("old bitmap");
    Record = Add(META_BITBLT, 20);
    Record[7] = Record[8] = 0x1000;
    Record[9] = 0x200;
    Record[10] = Record[11] = 1;
    Play(TRUE, FALSE, 2);
    Begin("pattern of a brush");
    Record = Add(META_DIBCREATEPATTERNBRUSH, 22);
    Record[0] = BS_DIBPATTERN;
    Header = (PBITMAPINFOHEADER)(Record + 2);
    Header->biSize = sizeof(*Header);
    Header->biWidth = Header->biHeight = 0x1000;
    Header->biPlanes = 1;
    Header->biBitCount = 24;
    Play(TRUE, FALSE, 2);
}

static void
TestSizes(void)
{
    static const struct { DWORD Size; ULONG Calls; } Sizes[] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 0x7ffffff0, 0 }, { 0xffffffff, 0 } };
    METAHEADER *Header = (METAHEADER *)File;
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    HMETAFILE MetaFile;
    DWORD Written;
    HANDLE Handle;
    ULONG i;

    for (i = 0; i < _countof(Sizes); i++)
    {
        CHAR What[64];

        sprintf(What, "record of %lx words", Sizes[i].Size);
        Begin(What);
        AddStretchDib(0);
        ((METARECORD *)(File + HEADER_WORDS))->rdSize = Sizes[i].Size;
        Play(FALSE, FALSE, Sizes[i].Calls);
    }

    Begin("header");
    AddStretchDib(0);
    Add(0, 0);
    ok(SetMetaFileBitsEx(4, (PBYTE)File) == NULL, "A metafile of 4 bytes was loaded\n");

    GetTempPathW(_countof(Folder), Folder);
    GetTempFileNameW(Folder, L"wmf", 0, Path);
    Header->mtSize = 5;
    Handle = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(Handle, File, Words * sizeof(WORD), &Written, NULL);
    CloseHandle(Handle);
    /* Windows 11 loads such a file, which is not needed here: the heap has to be whole afterwards */
    MetaFile = GetMetaFileW(Path);
    if (MetaFile)
        DeleteMetaFile(MetaFile);
    ok(HeapValidate(GetProcessHeap(), 0, NULL), "A file that says it is smaller than its header broke the heap\n");
    DeleteFileW(Path);
}

static void
TestPalette(void)
{
    static const struct { ULONG Size; WORD Index, Next; BOOL Plays; } Records[] = { { 4, 1, 0, TRUE }, { 4, 0, 1, TRUE }, { 5, 1, 0, TRUE }, { 4, 2, 0, FALSE }, { 3, 1, 0, FALSE } };
    LOGPALETTE Palette = { 0x300, 1 };
    HDC Context = CreateCompatibleDC(NULL);
    HPALETTE Old = GetCurrentObject(Context, OBJ_PAL);
    HGDIOBJ Objects[2];
    ULONG i;

    Objects[0] = CreatePalette(&Palette);
    Objects[1] = CreatePalette(&Palette);
    for (i = 0; i < _countof(Records); i++)
    {
        WORD Buffer[8] = { 0 };
        METARECORD *Record = (METARECORD *)Buffer;
        HGDIOBJ Selected;
        BOOL Played;

        Record->rdSize = Records[i].Size;
        Record->rdFunction = META_SELECTPALETTE;
        Record->rdParm[0] = Records[i].Index;
        Buffer[4] = Records[i].Next;
        Played = PlayMetaFileRecord(Context, (HANDLETABLE *)Objects, Record, _countof(Objects));
        Selected = GetCurrentObject(Context, OBJ_PAL);
        ok(!Played == !Records[i].Plays, "palette record %lu: returned %d\n", i, Played);
        ok(Selected == (Records[i].Plays ? Objects[Records[i].Index] : Old), "palette record %lu: selected %p of %p and %p\n", i, Selected, Objects[0], Objects[1]);
        SelectPalette(Context, Old, FALSE);
    }
    DeleteDC(Context);
    DeleteObject(Objects[0]);
    DeleteObject(Objects[1]);
}

START_TEST(PlayDamagedWinMetaFile)
{
    TestObjects();
    TestCounts();
    TestPalette();
    TestSizes();
}
