/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Play enhanced metafiles whose records do not fit together
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>

#define HANDLES 3
#define BACKGROUND 0x777777
#define DRAWN RGB(0x60, 0x40, 0x20)

static BYTE File[0x10000];
static ULONG FileSize, Records;
static PCSTR Name;

static struct
{
    HENHMETAFILE MetaFile;
    BOOL Played;
    COLORREF First, Second;
    DWORD Exception;
} Result;

static PVOID
Add(DWORD Type, DWORD Size)
{
    PENHMETARECORD Record = (PENHMETARECORD)(File + FileSize);

    Record->iType = Type;
    Record->nSize = Size;
    FileSize += Size;
    Records++;
    return Record;
}

static void
Begin(PCSTR What)
{
    PENHMETAHEADER Header;

    Name = What;
    ZeroMemory(File, sizeof(File));
    FileSize = Records = 0;
    Header = Add(EMR_HEADER, sizeof(*Header));
    Header->rclBounds.right = Header->rclBounds.bottom = 31;
    Header->rclFrame.right = Header->rclFrame.bottom = 1000;
    Header->dSignature = ENHMETA_SIGNATURE;
    Header->nVersion = 0x10000;
    Header->nHandles = HANDLES;
    Header->szlDevice.cx = 1024;
    Header->szlDevice.cy = 768;
    Header->szlMillimeters.cx = 320;
    Header->szlMillimeters.cy = 240;
    Header->szlMicrometers.cx = 320000;
    Header->szlMicrometers.cy = 240000;
}

static void
SetBitmap(PBYTE Record, DWORD Offset)
{
    PBITMAPINFOHEADER Header = (PBITMAPINFOHEADER)(Record + Offset);
    PDWORD Pixels = (PDWORD)(Header + 1);
    ULONG i;

    Header->biSize = sizeof(*Header);
    Header->biWidth = Header->biHeight = 16;
    Header->biPlanes = 1;
    Header->biBitCount = 32;
    for (i = 0; i < 16 * 16; i++)
        Pixels[i] = 0xff604020;
}

static PEMRSTRETCHDIBITS
AddStretchDIBits(LONG Left)
{
    const DWORD Head = sizeof(EMRSTRETCHDIBITS), Info = sizeof(BITMAPINFOHEADER), Bits = 16 * 16 * 4;
    PEMRSTRETCHDIBITS Record = Add(EMR_STRETCHDIBITS, Head + Info + Bits);

    Record->xDest = Left;
    Record->cxDest = Record->cyDest = Record->cxSrc = Record->cySrc = 16;
    Record->rclBounds.left = Left;
    Record->rclBounds.right = Left + 15;
    Record->rclBounds.bottom = 15;
    Record->offBmiSrc = Head;
    Record->cbBmiSrc = Info;
    Record->offBitsSrc = Head + Info;
    Record->cbBitsSrc = Bits;
    Record->dwRop = SRCCOPY;
    SetBitmap((PBYTE)Record, Head);
    return Record;
}

/* The records of BitBlt, StretchBlt, AlphaBlend and TransparentBlt begin alike */
static PEMRSTRETCHBLT
AddBlt(DWORD Type)
{
    const DWORD Head = Type == EMR_BITBLT ? sizeof(EMRBITBLT) : sizeof(EMRSTRETCHBLT), Info = sizeof(BITMAPINFOHEADER), Bits = 16 * 16 * 4;
    PEMRSTRETCHBLT Record = Add(Type, Head + Info + Bits);

    Record->cxDest = Record->cyDest = 16;
    if (Type != EMR_BITBLT)
        Record->cxSrc = Record->cySrc = 16;
    Record->rclBounds.right = Record->rclBounds.bottom = 15;
    Record->xformSrc.eM11 = Record->xformSrc.eM22 = 1;
    Record->offBmiSrc = Head;
    Record->cbBmiSrc = Info;
    Record->offBitsSrc = Head + Info;
    Record->cbBitsSrc = Bits;
    Record->dwRop = Type == EMR_ALPHABLEND ? 0x00ff0000 : SRCCOPY;
    SetBitmap((PBYTE)Record, Head);
    return Record;
}

static PEMRSETDIBITSTODEVICE
AddSetDIBits(void)
{
    const DWORD Head = sizeof(EMRSETDIBITSTODEVICE), Info = sizeof(BITMAPINFOHEADER), Bits = 16 * 16 * 4;
    PEMRSETDIBITSTODEVICE Record = Add(EMR_SETDIBITSTODEVICE, Head + Info + Bits);

    Record->cxSrc = Record->cySrc = Record->cScans = 16;
    Record->rclBounds.right = Record->rclBounds.bottom = 15;
    Record->offBmiSrc = Head;
    Record->cbBmiSrc = Info;
    Record->offBitsSrc = Head + Info;
    Record->cbBitsSrc = Bits;
    SetBitmap((PBYTE)Record, Head);
    return Record;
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
    RECT Rect = { 0, 0, 32, 32 };
    HDC Context = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    PVOID Bits;

    Bitmap = CreateDIBSection(Context, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    SelectObject(Context, Bitmap);
    FillMemory(Bits, 32 * 32 * 4, 0x77);
    Result.Played = PlayEnhMetaFile(Context, Result.MetaFile, &Rect);
    Result.First = GetPixel(Context, 4, 4);
    Result.Second = GetPixel(Context, 20, 4);
    DeleteDC(Context);
    DeleteObject(Bitmap);
    return 0;
}

static void
Play(BOOL Plays, BOOL First, BOOL Second)
{
    PENHMETAHEADER Header = (PENHMETAHEADER)File;
    PDWORD End;
    HANDLE Thread;
    PVOID Handler;
    BOOL Ends;

    AddStretchDIBits(16);
    End = Add(EMR_EOF, 5 * sizeof(DWORD));
    End[3] = 4 * sizeof(DWORD);
    End[4] = 5 * sizeof(DWORD);
    Header->nBytes = FileSize;
    Header->nRecords = Records;

    ZeroMemory(&Result, sizeof(Result));
    Result.First = Result.Second = BACKGROUND;
    Result.MetaFile = SetEnhMetaFileBits(FileSize, File);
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
        ok(!Result.Played == !Plays, "%s: PlayEnhMetaFile returned %d\n", Name, Result.Played);
        ok(Result.First == (First ? DRAWN : BACKGROUND), "%s: the record drew %06lx\n", Name, Result.First);
        ok(Result.Second == (Second ? DRAWN : BACKGROUND), "%s: the next record drew %06lx\n", Name, Result.Second);
        DeleteEnhMetaFile(Result.MetaFile);
    }
}

static void
TestObjects(void)
{
    static const DWORD Wrong[] = { 0, HANDLES, 0x1000, 0x7fffffff };
    ULONG i;

    Begin("pen with handle 1");
    ((PEMRCREATEPEN)Add(EMR_CREATEPEN, sizeof(EMRCREATEPEN)))->ihPen = 1;
    ((PEMRSELECTOBJECT)Add(EMR_SELECTOBJECT, sizeof(EMRSELECTOBJECT)))->ihObject = 1;
    Play(TRUE, FALSE, TRUE);
    Begin("stock brush");
    ((PEMRSELECTOBJECT)Add(EMR_SELECTOBJECT, sizeof(EMRSELECTOBJECT)))->ihObject = 0x80000000 | BLACK_BRUSH;
    Play(TRUE, FALSE, TRUE);

    for (i = 0; i < _countof(Wrong); i++)
    {
        PEMREXTCREATEFONTINDIRECTW Font;
        PEMRCREATEPALETTE Palette;
        PEMREXTCREATEPEN Pen;

        Begin("selected object");
        ((PEMRSELECTOBJECT)Add(EMR_SELECTOBJECT, sizeof(EMRSELECTOBJECT)))->ihObject = Wrong[i];
        Play(FALSE, FALSE, TRUE);
        Begin("deleted object");
        ((PEMRDELETEOBJECT)Add(EMR_DELETEOBJECT, sizeof(EMRDELETEOBJECT)))->ihObject = Wrong[i];
        Play(FALSE, FALSE, TRUE);
        Begin("new pen");
        ((PEMRCREATEPEN)Add(EMR_CREATEPEN, sizeof(EMRCREATEPEN)))->ihPen = Wrong[i];
        Play(FALSE, FALSE, TRUE);
        Begin("new extended pen");
        Pen = Add(EMR_EXTCREATEPEN, sizeof(EMREXTCREATEPEN));
        Pen->ihPen = Wrong[i];
        Pen->elp.elpWidth = 1;
        Play(FALSE, FALSE, TRUE);
        Begin("new brush");
        ((PEMRCREATEBRUSHINDIRECT)Add(EMR_CREATEBRUSHINDIRECT, sizeof(EMRCREATEBRUSHINDIRECT)))->ihBrush = Wrong[i];
        Play(FALSE, FALSE, TRUE);
        Begin("new font");
        Font = Add(EMR_EXTCREATEFONTINDIRECTW, sizeof(*Font));
        Font->ihFont = Wrong[i];
        Play(FALSE, FALSE, TRUE);
        Begin("new palette");
        Palette = Add(EMR_CREATEPALETTE, sizeof(*Palette));
        Palette->ihPal = Wrong[i];
        Palette->lgpl.palVersion = 0x300;
        Palette->lgpl.palNumEntries = 1;
        Play(FALSE, FALSE, TRUE);
    }
}

static void
TestCounts(void)
{
    PEMRPOLYPOLYLINE16 Polys16;
    PEMRPOLYPOLYLINE Polys;
    PEMRCREATEPALETTE Palette;
    PEMREXTTEXTOUTW Text;
    PEMRFILLRGN Region;
    PEMRGRADIENTFILL Gradient;
    static const DWORD Types[] = { EMR_POLYBEZIER, EMR_POLYGON, EMR_POLYLINE, EMR_POLYBEZIERTO, EMR_POLYLINETO };
    static const DWORD Types16[] = { EMR_POLYBEZIER16, EMR_POLYGON16, EMR_POLYLINE16, EMR_POLYBEZIERTO16, EMR_POLYLINETO16 };
    ULONG i;

    for (i = 0; i < _countof(Types); i++)
    {
        Begin("points");
        ((PEMRPOLYLINE)Add(Types[i], sizeof(EMRPOLYLINE)))->cptl = 0x10000000;
        Play(FALSE, FALSE, FALSE);
        Begin("small points");
        ((PEMRPOLYLINE16)Add(Types16[i], sizeof(EMRPOLYLINE16)))->cpts = 0x10000000;
        Play(FALSE, FALSE, FALSE);
    }

    Begin("more polygons than the record");
    Polys16 = Add(EMR_POLYPOLYGON16, sizeof(*Polys16) + 4 * sizeof(POINTS));
    Polys16->nPolys = 0x10000000;
    Polys16->cpts = 4;
    Play(FALSE, FALSE, FALSE);
    Begin("more points than the polygons");
    Polys16 = Add(EMR_POLYPOLYGON16, sizeof(*Polys16) + 4 * sizeof(POINTS));
    Polys16->nPolys = 1;
    Polys16->cpts = 4;
    Polys16->aPolyCounts[0] = 0x10000;
    Play(FALSE, FALSE, FALSE);
    Begin("more points than the record");
    Polys = Add(EMR_POLYPOLYLINE, sizeof(*Polys) + 4 * sizeof(POINTL));
    Polys->nPolys = 1;
    Polys->cptl = 0x10000;
    Polys->aPolyCounts[0] = 0x10000;
    Play(FALSE, FALSE, FALSE);

    Begin("palette with more entries than the record");
    Palette = Add(EMR_CREATEPALETTE, sizeof(*Palette));
    Palette->ihPal = 1;
    Palette->lgpl.palVersion = 0x300;
    Palette->lgpl.palNumEntries = 0x400;
    Play(FALSE, FALSE, FALSE);

    for (i = 0; i < 3; i++)
    {
        static const PCSTR Names[] = { "text outside", "text longer than the record", "distances outside" };

        Begin(Names[i]);
        Text = Add(EMR_EXTTEXTOUTW, sizeof(*Text) + 16);
        Text->iGraphicsMode = GM_COMPATIBLE;
        Text->exScale = Text->eyScale = 1;
        Text->emrtext.nChars = i == 1 ? 0x10000 : 1;
        Text->emrtext.offString = i == 0 ? 0x10000000 : sizeof(*Text);
        Text->emrtext.offDx = i == 2 ? 0x10000000 : sizeof(*Text) + 8;
        Play(FALSE, FALSE, FALSE);
    }

    for (i = 0; i < 2; i++)
    {
        PRGNDATAHEADER Header;

        Begin(i ? "region with more rectangles than the record" : "region larger than the record");
        Region = Add(EMR_PAINTRGN, FIELD_OFFSET(EMRINVERTRGN, RgnData) + sizeof(RGNDATAHEADER) + sizeof(RECT));
        ((PEMRINVERTRGN)Region)->cbRgnData = i ? sizeof(RGNDATAHEADER) + sizeof(RECT) : 0x10000000;
        Header = (PRGNDATAHEADER)((PEMRINVERTRGN)Region)->RgnData;
        Header->dwSize = sizeof(*Header);
        Header->iType = RDH_RECTANGLES;
        Header->nCount = i ? 0x1000000 : 1;
        Header->nRgnSize = sizeof(RECT);
        Play(FALSE, FALSE, i);
    }

    Begin("gradient with more corners than the record");
    Gradient = Add(EMR_GRADIENTFILL, sizeof(*Gradient));
    Gradient->nVer = 0x10000000;
    Gradient->nTri = 1;
    Play(FALSE, FALSE, FALSE);
}

static void
TestBitmaps(void)
{
    static const struct { DWORD Type; PCSTR Name; } Types[] =
    {
        { EMR_BITBLT, "BitBlt" }, { EMR_STRETCHBLT, "StretchBlt" }, { EMR_ALPHABLEND, "AlphaBlend" },
        { EMR_SETDIBITSTODEVICE, "SetDIBitsToDevice" }, { EMR_STRETCHDIBITS, "StretchDIBits" }
    };
    static const PCSTR Damages[] = { "whole", "bits outside", "bits before the record", "header outside", "width" };
    ULONG i, k;

    for (i = 0; i < _countof(Types); i++)
    {
        for (k = 0; k < _countof(Damages); k++)
        {
            PDWORD OffBmi, OffBits;
            PBITMAPINFOHEADER Header;
            CHAR What[64];
            PBYTE Record;

            sprintf(What, "%s, %s", Types[i].Name, Damages[k]);
            Begin(What);
            if (Types[i].Type == EMR_STRETCHDIBITS)
            {
                PEMRSTRETCHDIBITS Dib = AddStretchDIBits(0);
                Record = (PBYTE)Dib; OffBmi = &Dib->offBmiSrc; OffBits = &Dib->offBitsSrc;
            }
            else if (Types[i].Type == EMR_SETDIBITSTODEVICE)
            {
                PEMRSETDIBITSTODEVICE Dib = AddSetDIBits();
                Record = (PBYTE)Dib; OffBmi = &Dib->offBmiSrc; OffBits = &Dib->offBitsSrc;
            }
            else
            {
                PEMRSTRETCHBLT Blt = AddBlt(Types[i].Type);
                Record = (PBYTE)Blt; OffBmi = &Blt->offBmiSrc; OffBits = &Blt->offBitsSrc;
            }
            Header = (PBITMAPINFOHEADER)(Record + *OffBmi);
            switch (k)
            {
                case 1: *OffBits = 0x10000000; break;
                case 2: *OffBits = 0xfffffff0; break;
                case 3: *OffBmi = 0x10000000; break;
                case 4: Header->biWidth = 100000; break;
            }
            if (Types[i].Type == EMR_STRETCHDIBITS && k >= 4)
                continue;
            Play(k == 0, k == 0, TRUE);
        }
    }
}

static void
TestSizes(void)
{
    static const DWORD Sizes[] = { 0, 4, 8, 10, 81, 0x7ffffff0 };
    ULONG i;

    for (i = 0; i < _countof(Sizes); i++)
    {
        CHAR What[64];

        sprintf(What, "record of %lu bytes", Sizes[i]);
        Begin(What);
        AddStretchDIBits(0)->emr.nSize = Sizes[i];
        Play(FALSE, FALSE, FALSE);
    }

    Begin("no handles");
    ((PENHMETAHEADER)File)->nHandles = 0;
    ((PENHMETAHEADER)File)->nBytes = FileSize;
    Result.MetaFile = SetEnhMetaFileBits(FileSize, File);
    ok(Result.MetaFile == NULL, "A metafile without handles was loaded\n");
    Result.MetaFile = SetEnhMetaFileBits(16, File);
    ok(Result.MetaFile == NULL, "A metafile of 16 bytes was loaded\n");
}

static void
TestPalette(void)
{
    static const struct { PCSTR Name; DWORD Header, Count, Offset, Wanted; UINT Asked, Got; } Palettes[] =
    {
        { "whole palette", 4, 4, 16, 4, 4, 4 },
        { "part of a palette", 4, 4, 16, 2, 4, 2 },
        { "more than a palette", 4, 4, 16, 9, 4, 4 },
        { "no palette", 0, 0, 16, 4, 0, 0 },
        { "palette that the header does not know", 0, 4, 16, 4, 0, 0 },
        { "palette with more entries than the record", 4, 0x100, 16, 9, 4, 4 },
        { "palette outside", 4, 4, 0x10000, 4, GDI_ERROR, GDI_ERROR }
    };
    ULONG i, k;

    for (i = 0; i < _countof(Palettes); i++)
    {
        PALETTEENTRY Entries[16];
        PENHMETAHEADER Header = (PENHMETAHEADER)File;
        HENHMETAFILE MetaFile;
        PDWORD End;
        UINT Count;

        Begin(Palettes[i].Name);
        Header->nPalEntries = Palettes[i].Header;
        End = Add(EMR_EOF, 9 * sizeof(DWORD));
        End[2] = Palettes[i].Count;
        End[3] = Palettes[i].Offset;
        for (k = 4; k < 8; k++)
            End[k] = k;
        End[8] = 9 * sizeof(DWORD);
        Header->nBytes = FileSize;
        Header->nRecords = Records;

        MetaFile = SetEnhMetaFileBits(FileSize, File);
        ok(MetaFile != NULL, "%s: no metafile, error %lu\n", Name, GetLastError());
        Count = GetEnhMetaFilePaletteEntries(MetaFile, 0, NULL);
        ok(Count == Palettes[i].Asked, "%s: %d entries instead of %d\n", Name, (int)Count, (int)Palettes[i].Asked);
        FillMemory(Entries, sizeof(Entries), 0xcc);
        Count = GetEnhMetaFilePaletteEntries(MetaFile, Palettes[i].Wanted, Entries);
        ok(Count == Palettes[i].Got, "%s: got %d entries instead of %d\n", Name, (int)Count, (int)Palettes[i].Got);
        for (k = 0; k < 4; k++)
        {
            DWORD Expected = Palettes[i].Got != GDI_ERROR && k < Palettes[i].Got ? 4 + k : 0xcccccccc;

            ok(*(PDWORD)&Entries[k] == Expected, "%s: entry %lu is %08lx instead of %08lx\n", Name, k, *(PDWORD)&Entries[k], Expected);
        }
        DeleteEnhMetaFile(MetaFile);
    }
}

static int CALLBACK
OnRecord(HDC Context, HANDLETABLE *Table, const ENHMETARECORD *Record, int Handles, LPARAM Parameter)
{
    return TRUE;
}

static void
TestDescription(void)
{
    static const struct { PCSTR Name; DWORD Length, Offset; UINT Expected; } Descriptions[] =
    {
        { "whole description", 5, sizeof(ENHMETAHEADER), 5 },
        { "description longer than the header", 0x100, sizeof(ENHMETAHEADER), GDI_ERROR },
        { "length that wraps", 0x80000001, sizeof(ENHMETAHEADER), GDI_ERROR },
        { "description outside", 5, 0x10000000, GDI_ERROR }
    };
    HENHMETAFILE MetaFile;
    ULONG i;

    for (i = 0; i < _countof(Descriptions); i++)
    {
        PENHMETAHEADER Head = (PENHMETAHEADER)File;
        CHAR TextA[8] = "";
        WCHAR Text[8] = L"";
        PDWORD End;
        UINT Count;

        Begin(Descriptions[i].Name);
        CopyMemory(Head + 1, L"abcd", sizeof(L"abcd"));
        Head->nSize += 12;
        FileSize += 12;
        Head->nDescription = Descriptions[i].Length;
        Head->offDescription = Descriptions[i].Offset;
        End = Add(EMR_EOF, 5 * sizeof(DWORD));
        End[3] = 4 * sizeof(DWORD);
        End[4] = 5 * sizeof(DWORD);
        Head->nBytes = FileSize;
        Head->nRecords = Records;

        MetaFile = SetEnhMetaFileBits(FileSize, File);
        ok(MetaFile != NULL, "%s: no metafile, error %lu\n", Name, GetLastError());
        Count = GetEnhMetaFileDescriptionW(MetaFile, 0, NULL);
        ok(Count == Descriptions[i].Expected, "%s: %d characters instead of %d\n", Name, (int)Count, (int)Descriptions[i].Expected);
        Count = GetEnhMetaFileDescriptionW(MetaFile, _countof(Text), Text);
        ok(Count == Descriptions[i].Expected, "%s: got %d characters instead of %d\n", Name, (int)Count, (int)Descriptions[i].Expected);
        ok(!wcscmp(Text, Descriptions[i].Expected == GDI_ERROR ? L"" : L"abcd"), "%s: got another text\n", Name);
        Count = GetEnhMetaFileDescriptionA(MetaFile, _countof(TextA), TextA);
        ok(Count == Descriptions[i].Expected, "%s: got %d ANSI characters instead of %d\n", Name, (int)Count, (int)Descriptions[i].Expected);
        ok(!strcmp(TextA, Descriptions[i].Expected == GDI_ERROR ? "" : "abcd"), "%s: got another ANSI text\n", Name);
        DeleteEnhMetaFile(MetaFile);
    }

    Begin("header longer than the file");
    ((PENHMETAHEADER)File)->nSize = 0x10000000;
    ((PENHMETAHEADER)File)->nBytes = FileSize;
    MetaFile = SetEnhMetaFileBits(FileSize, File);
    ok(MetaFile != NULL, "%s: no metafile, error %lu\n", Name, GetLastError());
    ok(!EnumEnhMetaFile(NULL, MetaFile, OnRecord, NULL, NULL), "%s: all records were enumerated\n", Name);
    DeleteEnhMetaFile(MetaFile);
}

START_TEST(PlayDamagedMetaFile)
{
    TestObjects();
    TestCounts();
    TestBitmaps();
    TestSizes();
    TestPalette();
    TestDescription();
}
