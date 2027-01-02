/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Brushes on two-color surfaces: solid colors and patterns become a dithered pattern of two entries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "draw.h"

typedef struct _W32K_SCRATCH_PATTERN
{
    struct _W32K_SCRATCH_PATTERN *Next;
    SURFOBJ SurfObj;
    ULONG Bits[ANYSIZE_ARRAY];
} W32K_SCRATCH_PATTERN;

static const UCHAR W32kBayer8[8][8] =
{
    {  0, 32,  8, 40,  2, 34, 10, 42 },
    { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44,  4, 36, 14, 46,  6, 38 },
    { 60, 28, 52, 20, 62, 30, 54, 22 },
    {  3, 35, 11, 43,  1, 33,  9, 41 },
    { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47,  7, 39, 13, 45,  5, 37 },
    { 63, 31, 55, 23, 61, 29, 53, 21 },
};

/* clip((i / 255 - 0.055) / 0.915) ^ 1.325 in millionths, the halftone transfer of a two-color target */
static const ULONG W32kHalftoneTransfer[256] =
{
          0,       0,       0,       0,       0,       0,       0,       0,
          0,       0,       0,       0,       0,       0,       0,     704,
       1794,    3089,    4534,    6105,    7782,    9553,   11409,   13342,
      15346,   17417,   19550,   21742,   23990,   26290,   28642,   31042,
      33487,   35978,   38511,   41087,   43702,   46357,   49049,   51777,
      54543,   57342,   60175,   63041,   65941,   68871,   71832,   74825,
      77845,   80896,   83975,   87082,   90216,   93377,   96565,   99778,
     103017,  106282,  109571,  112885,  116223,  119584,  122968,  126377,
     129807,  133259,  136734,  140231,  143749,  147288,  150849,  154430,
     158031,  161654,  165295,  168957,  172638,  176339,  180058,  183797,
     187555,  191331,  195125,  198937,  202768,  206616,  210482,  214366,
     218267,  222185,  226120,  230072,  234040,  238026,  242027,  246045,
     250080,  254130,  258196,  262277,  266376,  270488,  274616,  278760,
     282919,  287093,  291281,  295486,  299703,  303936,  308185,  312446,
     316722,  321012,  325317,  329635,  333968,  338315,  342674,  347048,
     351434,  355836,  360249,  364677,  369119,  373572,  378039,  382519,
     387011,  391516,  396035,  400566,  405109,  409666,  414234,  418815,
     423408,  428015,  432631,  437261,  441904,  446558,  451224,  455900,
     460591,  465291,  470004,  474730,  479465,  484213,  488971,  493743,
     498524,  503317,  508123,  512937,  517764,  522600,  527450,  532309,
     537180,  542062,  546953,  551856,  556770,  561695,  566629,  571574,
     576531,  581497,  586474,  591461,  596459,  601466,  606485,  611514,
     616551,  621601,  626659,  631728,  636806,  641896,  646993,  652102,
     657221,  662349,  667487,  672633,  677792,  682958,  688134,  693322,
     698516,  703721,  708936,  714160,  719393,  724636,  729889,  735149,
     740420,  745700,  750989,  756286,  761595,  766912,  772236,  777570,
     782914,  788267,  793627,  798998,  804378,  809765,  815163,  820567,
     825982,  831403,  836837,  842277,  847725,  853184,  858649,  864124,
     869606,  875099,  880599,  886107,  891625,  897150,  902684,  908226,
     913776,  919334,  924901,  930478,  936060,  941652,  947252,  952860,
     958475,  964100,  969732,  975371,  981020,  986676,  992340,  998011,
    1000000, 1000000, 1000000, 1000000, 1000000, 1000000, 1000000, 1000000,
};

static const UCHAR W32kHalftoneCell[16][16] =
{
    {255, 127, 223,  95, 246, 119, 215,  87, 253, 125, 221,  93, 244, 117, 212,  85},
    { 63, 191,  31, 159,  55, 183,  23, 151,  61, 189,  29, 157,  53, 181,  21, 149},
    {207,  79, 239, 111, 199,  71, 231, 103, 205,  77, 237, 109, 197,  69, 228, 101},
    { 15, 143,  47, 175,   7, 135,  39, 167,  13, 141,  45, 173,   5, 133,  37, 165},
    {242, 115, 210,  83, 251, 123, 219,  91, 240, 113, 208,  81, 249, 121, 217,  89},
    { 51, 178,  19, 147,  59, 187,  27, 155,  49, 176,  17, 144,  57, 185,  25, 153},
    {194,  67, 226,  99, 203,  75, 235, 107, 192,  65, 224,  97, 201,  73, 233, 105},
    {  3, 131,  35, 163,  11, 139,  43, 171,   1, 129,  33, 160,   9, 137,  41, 169},
    {252, 124, 220,  92, 243, 116, 211,  84, 254, 126, 222,  94, 245, 118, 214,  86},
    { 60, 188,  28, 156,  52, 180,  20, 148,  62, 190,  30, 158,  54, 182,  22, 150},
    {204,  76, 236, 108, 195,  68, 227, 100, 206,  78, 238, 110, 198,  70, 229, 102},
    { 12, 140,  44, 172,   4, 132,  36, 164,  14, 142,  46, 174,   6, 134,  38, 166},
    {240, 112, 208,  80, 248, 120, 216,  88, 241, 114, 209,  82, 250, 122, 218,  90},
    { 48, 176,  16, 144,  56, 184,  24, 152,  50, 177,  18, 146,  58, 186,  26, 154},
    {192,  64, 224,  96, 200,  72, 232, 104, 193,  66, 225,  98, 202,  74, 234, 106},
    {  1, 128,  32, 160,   8, 136,  40, 168,   2, 130,  34, 161,  10, 138,  42, 170},
};

/* Four 8 x 8 cells of a quarter threshold each make the 16 x 16 cell */
static
ULONG
W32kBayer16(
    _In_ ULONG X,
    _In_ ULONG Y)
{
    static const UCHAR Quadrant[2][2] = { { 0, 2 }, { 3, 1 } };

    X %= 16;
    Y %= 16;
    return 4 * (ULONG)W32kBayer8[Y % 8][X % 8] + Quadrant[Y / 8][X / 8];
}

static
ULONG
W32kGray(
    _In_ COLORREF Rgb)
{
    return 77 * (ULONG)GetRValue(Rgb) + 151 * (ULONG)GetGValue(Rgb) + 28 * (ULONG)GetBValue(Rgb);
}

static
PW32K_SCRATCH_PATTERN
W32kCreateScratchPattern(
    _Inout_ PW32K_DRAW Draw,
    _In_ LONG Width,
    _In_ LONG Height)
{
    PW32K_SCRATCH_PATTERN Pattern;
    ULONGLONG Stride, Size;

    PAGED_CODE();
    ASSERT(Draw->Active);
    if (Width <= 0 || Height <= 0)
        return NULL;
    Stride = (((ULONGLONG)Width + 31) / 32) * sizeof(ULONG);
    Size = Stride * (ULONGLONG)Height;
    if (Size > MAXLONG)
        return NULL;
    Pattern = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(W32K_SCRATCH_PATTERN, Bits) + (SIZE_T)Size, W32K_TAG_GDIFULL);
    if (Pattern == NULL)
        return NULL;
    RtlZeroMemory(Pattern, FIELD_OFFSET(W32K_SCRATCH_PATTERN, Bits) + (SIZE_T)Size);
    Pattern->SurfObj.sizlBitmap.cx = Width;
    Pattern->SurfObj.sizlBitmap.cy = Height;
    Pattern->SurfObj.cjBits = (ULONG)Size;
    Pattern->SurfObj.pvBits = Pattern->Bits;
    Pattern->SurfObj.pvScan0 = Pattern->Bits;
    Pattern->SurfObj.lDelta = (LONG)Stride;
    Pattern->SurfObj.iBitmapFormat = BMF_1BPP;
    Pattern->SurfObj.iType = STYPE_BITMAP;
    Pattern->SurfObj.fjBitmap = BMF_TOPDOWN;
    Pattern->Next = Draw->Scratch;
    Draw->Scratch = Pattern;
    return Pattern;
}

VOID
W32kFreeScratchPatterns(
    _Inout_ PW32K_DRAW Draw)
{
    PW32K_SCRATCH_PATTERN Pattern;

    while ((Pattern = Draw->Scratch) != NULL)
    {
        Draw->Scratch = Pattern->Next;
        ExFreePoolWithTag(Pattern, W32K_TAG_GDIFULL);
    }
}

static
VOID
W32kSetScratchBit(
    _Inout_ PW32K_SCRATCH_PATTERN Pattern,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ ULONG Index)
{
    ASSERT(X >= 0 && X < Pattern->SurfObj.sizlBitmap.cx);
    ASSERT(Y >= 0 && Y < Pattern->SurfObj.sizlBitmap.cy);
    if (Index & 1)
        ((PUCHAR)Pattern->Bits)[(SIZE_T)Y * Pattern->SurfObj.lDelta + X / 8] |= (UCHAR)(0x80 >> (X % 8));
}

static
VOID
W32kUseScratchPattern(
    _In_ PW32K_SCRATCH_PATTERN Pattern,
    _Inout_ PW32K_BRUSH Realized)
{
    Realized->Pattern = &Pattern->SurfObj;
    Realized->PatternXlate.XlateObj.flXlate = XO_TRIVIAL;
    Realized->PatternXlate.SourcePalette = NULL;
    Realized->PatternXlate.DestinationPalette = NULL;
    Realized->BrushObj.iSolidColor = 0xFFFFFFFF;
}

/* A solid brush color a monochrome bitmap does not have */
BOOLEAN
W32kDitherSolidBrush(
    _Inout_ PW32K_DRAW Draw,
    _In_ COLORREF Rgb,
    _Inout_ PW32K_BRUSH Realized)
{
    PW32K_SCRATCH_PATTERN Pattern;
    ULONG White, Black, Level;
    LONG X, Y;

    ASSERT(Draw->Surface->iBitmapFormat == BMF_1BPP);
    Pattern = W32kCreateScratchPattern(Draw, 8, 8);
    if (Pattern == NULL)
        return FALSE;
    White = W32kDrawColor(Draw, RGB(0xFF, 0xFF, 0xFF));
    Black = W32kDrawColor(Draw, RGB(0, 0, 0));
    Level = ((W32kGray(Rgb) >> 8) + 1) >> 2;
    for (Y = 0; Y < 8; Y++)
    {
        for (X = 0; X < 8; X++)
            W32kSetScratchBit(Pattern, X, Y, Level + W32kBayer8[7 - Y][X] > 63 ? White : Black);
    }
    W32kUseScratchPattern(Pattern, Realized);
    return TRUE;
}

/* A pattern with colors of its own; Colors holds them when the pattern has indices of the DC palette */
BOOLEAN
W32kDitherPatternBrush(
    _Inout_ PW32K_DRAW Draw,
    _In_ SURFOBJ *Source,
    _In_opt_ PW32K_PALETTE Palette,
    _In_reads_opt_(Count) const COLORREF *Colors,
    _In_ ULONG Count,
    _Inout_ PW32K_BRUSH Realized)
{
    PW32K_SCRATCH_PATTERN Pattern;
    ULONG White, Black, Pixel;
    COLORREF Rgb;
    LONG X, Y;

    ASSERT(Draw->Surface->iBitmapFormat == BMF_1BPP);
    ASSERT(Palette != NULL || Colors != NULL);
    Pattern = W32kCreateScratchPattern(Draw, Source->sizlBitmap.cx, Source->sizlBitmap.cy);
    if (Pattern == NULL)
        return FALSE;
    White = W32kDrawColor(Draw, RGB(0xFF, 0xFF, 0xFF));
    Black = W32kDrawColor(Draw, RGB(0, 0, 0));
    for (Y = 0; Y < Source->sizlBitmap.cy; Y++)
    {
        for (X = 0; X < Source->sizlBitmap.cx; X++)
        {
            Pixel = W32kEngGetPixel(Source, X, Y);
            if (Colors != NULL)
                Rgb = Pixel < Count ? Colors[Pixel] : 0;
            else
                Rgb = W32kEngPaletteToRgb(Palette, Pixel);
            W32kSetScratchBit(Pattern, X, Y,
                              W32kGray(Rgb) + 255 * W32kBayer16((ULONG)X, (ULONG)Y) > 255 * 255 ? White : Black);
        }
    }
    W32kUseScratchPattern(Pattern, Realized);
    return TRUE;
}

static
UCHAR
W32kHalftoneGray(
    _In_ COLORREF Rgb)
{
    static const ULONG Weight[3] = { 19595, 38469, 7471 };
    ULONG Index, Level = 0;

    C_ASSERT(19595 + 38469 + 7471 == 0xFFFF);
    for (Index = 0; Index < 3; Index++)
        Level += (ULONG)(((ULONGLONG)W32kHalftoneTransfer[(Rgb >> (Index * 8)) & 0xFF] * Weight[Index] + 500000) / 1000000);
    ASSERT(Level <= 0xFFFF);
    return (UCHAR)(Level >> 8);
}

/* The rows around the pattern mirror those inside it */
static
const UCHAR *
W32kHalftoneRow(
    _In_ const UCHAR *Gray,
    _In_ SIZE_T RowSize,
    _In_ LONG Height,
    _In_ LONG Y)
{
    ASSERT(Height >= 2);
    ASSERT(Y >= -1 && Y <= Height + 1);
    if (Y < 0)
        Y = -Y;
    else if (Y >= Height)
        Y = Y == Height ? Height - 2 : Height - 1;
    ASSERT(Y >= 0 && Y < Height);
    return Gray + (SIZE_T)Y * RowSize;
}

/* Two diagonal pixels against two of another gray: a checkerboard takes the mean, a lone corner a softer step */
static
VOID
W32kSmoothHalftone(
    _In_ const UCHAR *Gray,
    _Inout_ PUCHAR Out,
    _In_ LONG Width,
    _In_ LONG Height)
{
    SIZE_T RowSize = (SIZE_T)Width + 2;
    LONG X, Y;

    ASSERT(Width >= 2);
    ASSERT(Height >= 2);
    for (Y = 0; Y < Height; Y++)
    {
        const UCHAR *Up = W32kHalftoneRow(Gray, RowSize, Height, Y - 1);
        const UCHAR *First = W32kHalftoneRow(Gray, RowSize, Height, Y);
        const UCHAR *Second = W32kHalftoneRow(Gray, RowSize, Height, Y + 1);
        const UCHAR *Down = W32kHalftoneRow(Gray, RowSize, Height, Y + 2);
        PUCHAR OutFirst = Out + (SIZE_T)Y * RowSize;
        PUCHAR OutSecond = OutFirst + RowSize;

        if (Y + 1 == Height)
            RtlCopyMemory(OutSecond, Second, RowSize);
        for (X = 1; X < Width; X++)
        {
            ULONG A = First[X], B = First[X + 1];

            if (A == B || Second[X] != B || Second[X + 1] != A)
                continue;
            if ((First[X - 1] == B && First[X + 2] == A && Second[X - 1] == A && Second[X + 2] == B) ||
                (Up[X] == B && Up[X + 1] == A && Down[X] == A && Down[X + 1] == B))
            {
                OutFirst[X] = OutFirst[X + 1] = OutSecond[X] = OutSecond[X + 1] = (UCHAR)((A + B + 1) / 2);
            }
            else if (A < B)
            {
                OutFirst[X + 1] = (UCHAR)((12 * OutFirst[X + 1] + 2 * A + First[X - 1] + Down[X + 1] + 8) / 16);
                OutSecond[X] = (UCHAR)((12 * OutSecond[X] + 2 * A + Second[X + 2] + Up[X] + 8) / 16);
            }
            else
            {
                OutFirst[X] = (UCHAR)((12 * OutFirst[X] + 2 * B + First[X + 2] + Down[X] + 8) / 16);
                OutSecond[X + 1] = (UCHAR)((12 * OutSecond[X + 1] + 2 * B + Second[X - 1] + Up[X + 1] + 8) / 16);
            }
        }
    }
}

/* A monochrome pattern: the text and background colors on a DIB, black and white on a monochrome bitmap */
BOOLEAN
W32kHalftoneMonoBrush(
    _Inout_ PW32K_DRAW Draw,
    _In_ SURFOBJ *Source,
    _Inout_ PW32K_BRUSH Realized)
{
    LONG Width = Source->sizlBitmap.cx, Height = Source->sizlBitmap.cy, X, Y;
    PW32K_SCRATCH_PATTERN Pattern;
    ULONG White, Black, Shift;
    PUCHAR Gray, Out, Row;
    ULONGLONG Size;
    SIZE_T RowSize;
    UCHAR Level[2];

    ASSERT(Draw->Surface->iBitmapFormat == BMF_1BPP);
    ASSERT(Source->iBitmapFormat == BMF_1BPP);
    if (Width <= 0 || Height <= 0)
        return FALSE;
    RowSize = (SIZE_T)Width + 2;
    Size = (ULONGLONG)RowSize * (2 * (ULONGLONG)Height + 1);
    if (Size > MAXLONG)
        return FALSE;
    Pattern = W32kCreateScratchPattern(Draw, Width, Height);
    if (Pattern == NULL)
        return FALSE;
    Gray = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Size, W32K_TAG_GDIFULL);
    if (Gray == NULL)
        return FALSE;
    Out = Gray + RowSize * (SIZE_T)Height;

    Level[0] = W32kHalftoneGray(W32kDrawIsMonoDdb(Draw) ? RGB(0, 0, 0) : Draw->Attr.TextColor);
    Level[1] = W32kHalftoneGray(W32kDrawIsMonoDdb(Draw) ? RGB(0xFF, 0xFF, 0xFF) : Draw->Attr.BackgroundColor);
    for (Y = 0; Y < Height; Y++)
    {
        Row = Gray + (SIZE_T)Y * RowSize;
        for (X = 0; X < Width; X++)
            Row[X + 1] = Level[W32kEngGetPixel(Source, X, Y) & 1];
        Row[0] = Row[Width >= 2 ? 2 : 1];
        Row[Width + 1] = Row[Width >= 2 ? Width - 1 : 1];
    }
    RtlCopyMemory(Out, Gray, RowSize * (SIZE_T)Height);
    if (Width >= 2 && Height >= 2)
        W32kSmoothHalftone(Gray, Out, Width, Height);

    White = W32kDrawColor(Draw, RGB(0xFF, 0xFF, 0xFF));
    Black = W32kDrawColor(Draw, RGB(0, 0, 0));
    /* FIXME: the cell alignment is known only for patterns 8 and 16 pixels wide */
    Shift = (ULONG)(16 - Width % 16);
    for (Y = 0; Y < Height; Y++)
    {
        Row = Out + (SIZE_T)Y * RowSize + 1;
        for (X = 0; X < Width; X++)
            W32kSetScratchBit(Pattern, X, Y, Row[X] >= W32kHalftoneCell[Y % 16][((ULONG)X + Shift) % 16] ? White : Black);
    }
    ExFreePoolWithTag(Gray, W32K_TAG_GDIFULL);
    W32kUseScratchPattern(Pattern, Realized);
    return TRUE;
}
