/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that an EMF+ record whose count does not fit its data draws nothing and playback goes on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <pseh/pseh2.h>

#define SIZE 32
#define RECORDS_MAX 1024
#define EMFPLUS_VERSION 0xDBC01002
#define WHITE 0xFFFFFFFF
#define BLUE 0xFF0000FF
#define RED 0xFFFF0000
#define SOLID_COLOR 0x8000
#define COMPRESSED 0x4000
#define RELATIVE_POINTS 0x800
#define NO_ATTRIBUTES 0xFFFFFFFF

static BYTE Records[RECORDS_MAX];
static UINT RecordsSize;
static GpMetafile *Playing;
static UINT Exceptions;

static void AddRecord(EmfPlusRecordType Type, WORD Flags, const void *Data, UINT DataSize)
{
    BYTE *Record = Records + RecordsSize;
    UINT Padded = (DataSize + 3) & ~3;

    ((WORD *)Record)[0] = (WORD)Type;
    ((WORD *)Record)[1] = Flags;
    ((DWORD *)Record)[1] = 12 + Padded;
    ((DWORD *)Record)[2] = Padded;
    memset(Record + 12, 0, Padded);
    memcpy(Record + 12, Data, DataSize);
    RecordsSize += 12 + Padded;
}

static void StartRecords(void)
{
    static const DWORD Header[4] = { EMFPLUS_VERSION, 0, 96, 96 };

    memcpy(Records, "EMF+", 4);
    RecordsSize = 4;
    AddRecord(EmfPlusRecordTypeHeader, 0, Header, sizeof(Header));
}

static BOOL CALLBACK PlayRecord(EmfPlusRecordType Type, UINT Flags, UINT DataSize, const BYTE *Data, VOID *Context)
{
    _SEH2_TRY
    {
        GdipPlayMetafileRecord(Playing, Type, Flags, DataSize, Data);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exceptions++;
    }
    _SEH2_END;
    return TRUE;
}

static ARGB PlayRecords(const char *Name)
{
    static const RECT Frame = { 0, 0, 10000, 10000 };
    static const GpRect Target = { 0, 0, SIZE, SIZE };
    GpBitmap *Bitmap = NULL;
    GpGraphics *Graphics = NULL;
    HENHMETAFILE Emf;
    ARGB Color = 0;
    GpStatus Status;
    HDC Dc;

    AddRecord(EmfPlusRecordTypeEndOfFile, 0, NULL, 0);
    Dc = CreateEnhMetaFileW(NULL, NULL, &Frame, NULL);
    ok(Dc != NULL, "%s: no metafile\n", Name);
    ok(GdiComment(Dc, RecordsSize, Records), "%s: the records were not added\n", Name);
    Emf = CloseEnhMetaFile(Dc);
    Playing = NULL;
    Exceptions = 0;
    Status = GdipCreateMetafileFromEmf(Emf, TRUE, &Playing);
    ok(Status == Ok, "%s: GdipCreateMetafileFromEmf returned %d\n", Name, Status);
    Status = GdipCreateBitmapFromScan0(SIZE, SIZE, 0, PixelFormat32bppARGB, NULL, &Bitmap);
    ok(Status == Ok, "%s: GdipCreateBitmapFromScan0 returned %d\n", Name, Status);
    Status = GdipGetImageGraphicsContext((GpImage *)Bitmap, &Graphics);
    ok(Status == Ok, "%s: GdipGetImageGraphicsContext returned %d\n", Name, Status);
    if (Playing && Graphics)
    {
        GdipGraphicsClear(Graphics, WHITE);
        Status = GdipEnumerateMetafileDestRectI(Graphics, Playing, &Target, PlayRecord, NULL, NULL);
        ok(Status == Ok, "%s: GdipEnumerateMetafileDestRectI returned %d\n", Name, Status);
        ok(Exceptions == 0, "%s: %u records raised an exception\n", Name, Exceptions);
        GdipBitmapGetPixel(Bitmap, SIZE / 2, SIZE / 2, &Color);
    }
    GdipDeleteGraphics(Graphics);
    GdipDisposeImage((GpImage *)Bitmap);
    GdipDisposeImage((GpImage *)Playing);
    return Color;
}

static void AddPath(DWORD Count, BOOL Compressed)
{
    static const REAL Corners[4][2] = { { -1000, -1000 }, { 5000, -1000 }, { 5000, 5000 }, { -1000, 5000 } };
    static const BYTE Types[4] = { PathPointTypeStart, PathPointTypeLine, PathPointTypeLine,
                                   PathPointTypeLine | PathPointTypeCloseSubpath };
    static const DWORD Color = BLUE;
    BYTE Data[12 + sizeof(Corners) + sizeof(Types)];
    UINT i, PointsSize = Compressed ? 4 * 2 * sizeof(SHORT) : sizeof(Corners);

    ((DWORD *)Data)[0] = EMFPLUS_VERSION;
    ((DWORD *)Data)[1] = Count;
    ((DWORD *)Data)[2] = Compressed ? COMPRESSED : 0;
    if (Compressed)
        for (i = 0; i < 4 * 2; i++)
            ((SHORT *)(Data + 12))[i] = (SHORT)Corners[i / 2][i % 2];
    else
        memcpy(Data + 12, Corners, sizeof(Corners));
    memcpy(Data + 12 + PointsSize, Types, sizeof(Types));
    AddRecord(EmfPlusRecordTypeObject, ObjectTypePath << 8, Data, 12 + PointsSize + sizeof(Types));
    AddRecord(EmfPlusRecordTypeFillPath, SOLID_COLOR, &Color, sizeof(Color));
}

static void AddCurve(DWORD Count, WORD Flags)
{
    static const SHORT Corners[4][2] = { { -1000, -1000 }, { 5000, -1000 }, { 5000, 5000 }, { -1000, 5000 } };
    BYTE Data[12 + 4 * sizeof(PointF)];
    UINT i, PointSize = (Flags & RELATIVE_POINTS) ? 2 : (Flags & COMPRESSED) ? 4 : sizeof(PointF);

    memset(Data, 0, sizeof(Data));
    ((DWORD *)Data)[0] = BLUE;
    ((DWORD *)Data)[2] = Count;
    for (i = 0; i < 4 * 2; i++)
    {
        if (Flags & RELATIVE_POINTS)
            Data[12 + i] = (BYTE)i;
        else if (Flags & COMPRESSED)
            ((SHORT *)(Data + 12))[i] = Corners[i / 2][i % 2];
        else
            ((REAL *)(Data + 12))[i] = Corners[i / 2][i % 2];
    }
    AddRecord(EmfPlusRecordTypeFillClosedCurve, SOLID_COLOR | Flags, Data, 12 + 4 * PointSize);
}

static void AddString(DWORD Count, UINT TextSize)
{
    struct { DWORD Version; REAL EmSize; DWORD Unit; INT Style; DWORD Reserved, Length; WCHAR Name[6]; } Font =
        { EMFPLUS_VERSION, 12, UnitPixel, FontStyleRegular, 0, 5, L"Arial" };
    struct { DWORD Color, Options, MatrixPresent, Count; WORD Text[4]; PointF Positions[4]; } String =
        { BLUE, 1, 0, 0, { 'T', 'e', 's', 't' } };

    String.Count = Count;
    AddRecord(EmfPlusRecordTypeObject, (ObjectTypeFont << 8) | 1, &Font, FIELD_OFFSET(__typeof__(Font), Name) + 5 * sizeof(WCHAR));
    AddRecord(EmfPlusRecordTypeDrawDriverString, SOLID_COLOR | 1, &String, FIELD_OFFSET(__typeof__(String), Text) + TextSize);
}

static void AddAttributes(BYTE Id)
{
    static const struct { DWORD Version, Reserved1, WrapMode, ClampColor, ObjectClamp, Reserved2; } Attributes =
        { EMFPLUS_VERSION, 0, WrapModeTile, 0, 0, 0 };

    AddRecord(EmfPlusRecordTypeObject, (ObjectTypeImageAttributes << 8) | Id, &Attributes, sizeof(Attributes));
}

static void AddBitmap(DWORD Width, DWORD Height, REAL Source, DWORD Attributes, BOOL Points)
{
    struct { DWORD Version, ImageType, Width, Height, Stride, Format, BitmapType; ARGB Pixels[4][4]; } Image =
        { EMFPLUS_VERSION, 1, 0, 0, 4 * sizeof(ARGB), PixelFormat32bppARGB, 0 };
    struct { DWORD Attributes; DWORD Unit; GpRectF Source, Target; } Draw =
        { Attributes, UnitPixel, { Source, Source, 4, 4 }, { -1000, -1000, 6000, 6000 } };
    struct { DWORD Attributes; DWORD Unit; GpRectF Source; DWORD Count; PointF Target[3]; } DrawPoints =
        { Attributes, UnitPixel, { Source, Source, 4, 4 }, 3, { { -1000, -1000 }, { 5000, -1000 }, { -1000, 5000 } } };
    UINT i;

    Image.Width = Width;
    Image.Height = Height;
    for (i = 0; i < 16; i++)
        Image.Pixels[i / 4][i % 4] = BLUE;
    AddRecord(EmfPlusRecordTypeObject, (ObjectTypeImage << 8) | 2, &Image, sizeof(Image));
    if (Points)
        AddRecord(EmfPlusRecordTypeDrawImagePoints, 2, &DrawPoints, sizeof(DrawPoints));
    else
        AddRecord(EmfPlusRecordTypeDrawImage, 2, &Draw, sizeof(Draw));
}

static void AddRedFill(void)
{
    struct { DWORD Color, Count; GpRectF Rect; } Fill = { RED, 1, { -1000, -1000, 6000, 6000 } };

    AddRecord(EmfPlusRecordTypeFillRects, SOLID_COLOR, &Fill, sizeof(Fill));
}

static const struct
{
    const char *Name;
    enum { Path, CompressedPath, Curve, CompressedCurve, RelativeCurve, String, BitmapHeight, BitmapWidth } Kind;
    DWORD Count;
    BOOL Fits;
} Tests[] =
{
    { "path", Path, 4, TRUE },
    { "path, one point short", Path, 5, FALSE },
    { "path, size wraps to 1 byte", Path, 0x38E38E39, FALSE },
    { "compressed path", CompressedPath, 4, TRUE },
    { "compressed path, size wraps to 4 bytes", CompressedPath, 0x33333334, FALSE },
    { "curve", Curve, 4, TRUE },
    { "curve, size wraps to 32 bytes", Curve, 0x20000004, FALSE },
    { "compressed curve", CompressedCurve, 4, TRUE },
    { "compressed curve, size wraps to 16 bytes", CompressedCurve, 0x40000004, FALSE },
    { "relative curve, size wraps to 8 bytes", RelativeCurve, 0x80000004, FALSE },
    { "string, size wraps to 4 bytes", String, 0x1999999A, FALSE },
    { "bitmap", BitmapHeight, 4, TRUE },
    { "bitmap, size wraps to 64 bytes", BitmapHeight, 0x10000004, FALSE },
    { "bitmap, rows longer than its data", BitmapWidth, 0x1000, FALSE },
};

static void AddTest(UINT Index)
{
    DWORD Count = Tests[Index].Count;

    switch (Tests[Index].Kind)
    {
        case Path: AddPath(Count, FALSE); break;
        case CompressedPath: AddPath(Count, TRUE); break;
        case Curve: AddCurve(Count, 0); break;
        case CompressedCurve: AddCurve(Count, COMPRESSED); break;
        case RelativeCurve: AddCurve(Count, RELATIVE_POINTS); break;
        case String: AddString(Count, 4); break;
        case BitmapHeight: AddBitmap(4, Count, 0, NO_ATTRIBUTES, FALSE); break;
        case BitmapWidth: AddBitmap(Count, 4, 0, NO_ATTRIBUTES, FALSE); break;
    }
}

/* Image attributes are optional. The ones in slot 3 repeat the image, so they show in the space next to it */
static void CheckImageAttributes(void)
{
    static const DWORD Ids[] = { 3, NO_ATTRIBUTES, 0xFFFF0003, 0x103, 64, 63, 5, 2 };
    char Name[64];
    ARGB Color;
    UINT i;

    for (i = 0; i < 2 * ARRAYSIZE(Ids); i++)
    {
        DWORD Id = Ids[i / 2];

        sprintf(Name, "%s with attributes 0x%lX", i % 2 ? "image points" : "image", Id);
        StartRecords();
        AddAttributes(3);
        AddBitmap(4, 4, 0, Id, i % 2);
        Color = PlayRecords(Name);
        ok(Color == BLUE, "%s: the image left 0x%08lX\n", Name, Color);

        StartRecords();
        AddAttributes(3);
        AddBitmap(4, 4, 8, Id, i % 2);
        Color = PlayRecords(Name);
        ok(Color == (Id == 3 ? BLUE : WHITE), "%s: the space next to the image left 0x%08lX\n", Name, Color);
    }
}

START_TEST(MetafileRecordCount)
{
    struct GdiplusStartupInput Input = { 1, NULL, FALSE, FALSE };
    ULONG_PTR Token;
    ARGB Color;
    UINT i;

    if (GdiplusStartup(&Token, &Input, NULL) != Ok)
    {
        skip("GDI+ did not start\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        StartRecords();
        AddTest(i);
        Color = PlayRecords(Tests[i].Name);
        ok(Color == (Tests[i].Fits ? BLUE : WHITE), "%s: the record left 0x%08lX\n", Tests[i].Name, Color);

        StartRecords();
        AddTest(i);
        AddRedFill();
        Color = PlayRecords(Tests[i].Name);
        ok(Color == RED, "%s: the record after it left 0x%08lX\n", Tests[i].Name, Color);
    }
    CheckImageAttributes();
    GdiplusShutdown(Token);
}
