/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for the character widths of scalable fonts in measured and drawn text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define LETTERS     8
#define GLYPHS      (LETTERS + 2)
#define DEVICE_PPEM 15

typedef struct _FONT_SPEC
{
    PCWSTR Name;
    USHORT UnitsPerEm;
    USHORT HeadFlags;
    BOOL Program;
    BOOL DeviceWidths;
    BOOL Strike;
    USHORT Widths[LETTERS + 1];
} FONT_SPEC;

typedef struct _FONT_TABLE
{
    ULONG Tag;
    ULONG Offset;
    ULONG Length;
} FONT_TABLE;

static const FONT_SPEC s_Specs[] =
{
    { L"LntWidthLinear", 2048, 0x0001, FALSE, FALSE, FALSE, { 512, 1038, 1126, 751, 1137, 682, 2047, 1500, 341 } },
    { L"LntWidthThousand", 1000, 0x0001, FALSE, FALSE, FALSE, { 250, 500, 350, 525, 333, 750, 900, 1000, 501 } },
    { L"LntWidthHinted", 2048, 0x0011, TRUE, FALSE, FALSE, { 512, 1038, 1126, 751, 1137, 682, 2047, 1500, 341 } },
    { L"LntWidthPointSize", 1000, 0x0005, TRUE, FALSE, FALSE, { 250, 500, 350, 525, 333, 750, 900, 1000, 501 } },
    { L"LntWidthDevice", 2048, 0x0011, TRUE, TRUE, FALSE, { 512, 1038, 1126, 751, 1137, 682, 2047, 1500, 341 } },
    { L"LntWidthStrike", 2048, 0x0011, TRUE, FALSE, TRUE, { 512, 1038, 1126, 751, 1137, 682, 2047, 1500, 341 } },
};

static BYTE s_Font[8192];
static ULONG s_Size;
static FONT_TABLE s_Tables[16];
static ULONG s_TableCount;

static void Put8(ULONG Value)
{
    s_Font[s_Size++] = (BYTE)Value;
}

static void Put16(ULONG Value)
{
    Put8(Value >> 8);
    Put8(Value);
}

static void Put32(ULONG Value)
{
    Put16(Value >> 16);
    Put16(Value);
}

static void Set32(ULONG Offset, ULONG Value)
{
    ULONG Size = s_Size;

    s_Size = Offset;
    Put32(Value);
    s_Size = Size;
}

static void BeginTable(PCSTR Tag)
{
    while (s_Size & 3)
        Put8(0);
    s_Tables[s_TableCount].Tag = (Tag[0] << 24) | (Tag[1] << 16) | (Tag[2] << 8) | Tag[3];
    s_Tables[s_TableCount].Offset = s_Size;
}

static void EndTable(void)
{
    s_Tables[s_TableCount].Length = s_Size - s_Tables[s_TableCount].Offset;
    s_TableCount++;
}

static INT DeviceWidth(const FONT_SPEC *Spec, INT Letter)
{
    return Spec->Widths[Letter] * DEVICE_PPEM / Spec->UnitsPerEm + 2 + (Letter & 1);
}

static ULONG GlyphWidth(const FONT_SPEC *Spec, ULONG Glyph)
{
    return Glyph ? Spec->Widths[Glyph - 1] : Spec->UnitsPerEm / 2;
}

static void BuildFont(const FONT_SPEC *Spec)
{
    static const USHORT NameIds[] = { 1, 2, 3, 4, 6 };
    ULONG TableCount = 10 + Spec->Program + Spec->DeviceWidths + 2 * Spec->Strike;
    ULONG Em = Spec->UnitsPerEm, NameLength = lstrlenW(Spec->Name), Index, i, Sum;

    ZeroMemory(s_Font, sizeof(s_Font));
    s_TableCount = 0;
    s_Size = 12 + 16 * TableCount;

    if (Spec->Strike)
    {
        BeginTable("EBDT");
        Put32(0x00020000);
        for (Index = 1; Index < GLYPHS; Index++)
        {
            Put8(8);
            Put8(3);
            Put8(1);
            Put8(8);
            Put8(DeviceWidth(Spec, Index - 1));
            for (i = 0; i < 8; i++)
                Put8(Index == 1 ? 0 : 0xE0);
        }
        EndTable();
        BeginTable("EBLC");
        Put32(0x00020000);
        Put32(1);
        Put32(56);
        Put32(8 + 8 + 4 * GLYPHS);
        Put32(1);
        Put32(0);
        for (i = 0; i < 2; i++)
        {
            Put8(12);
            Put8(-3);
            Put8(20);
            Put8(1);
            Put8(0);
            Put8(0);
            Put8(0);
            Put8(0);
            Put8(12);
            Put8(-3);
            Put16(0);
        }
        Put16(1);
        Put16(GLYPHS - 1);
        Put8(DEVICE_PPEM);
        Put8(DEVICE_PPEM);
        Put8(1);
        Put8(1);
        Put16(1);
        Put16(GLYPHS - 1);
        Put32(8);
        Put16(1);
        Put16(1);
        Put32(4);
        for (Index = 0; Index < GLYPHS; Index++)
            Put32(Index * 13);
        EndTable();
    }

    BeginTable("OS/2");
    Put16(3);
    Put16(Em / 2);
    Put16(FW_NORMAL);
    Put16(5);
    Put16(0);
    for (i = 0; i < 10; i++)
        Put16(Em / 10);
    Put16(0);
    for (i = 0; i < 10; i++)
        Put8(0);
    Put32(1);
    Put32(0);
    Put32(0);
    Put32(0);
    Put32(0x4C6E7420);
    Put16(0x40);
    Put16(0x20);
    Put16('A' + LETTERS - 1);
    Put16(Em * 8 / 10);
    Put16(-(LONG)(Em * 2 / 10));
    Put16(0);
    Put16(Em * 8 / 10);
    Put16(Em * 2 / 10);
    Put32(1);
    Put32(0);
    Put16(Em / 2);
    Put16(Em * 7 / 10);
    Put16(0);
    Put16(0x20);
    Put16(1);
    EndTable();

    BeginTable("cmap");
    Put16(0);
    Put16(1);
    Put16(3);
    Put16(1);
    Put32(12);
    Put16(4);
    Put16(16 + 8 * 3);
    Put16(0);
    Put16(6);
    Put16(4);
    Put16(1);
    Put16(2);
    Put16(0x20);
    Put16('A' + LETTERS - 1);
    Put16(0xFFFF);
    Put16(0);
    Put16(0x20);
    Put16('A');
    Put16(0xFFFF);
    Put16(1 - 0x20);
    Put16(2 - 'A');
    Put16(1);
    Put16(0);
    Put16(0);
    Put16(0);
    EndTable();

    BeginTable("glyf");
    for (Index = 0; Index < GLYPHS - 1; Index++)
    {
        LONG Right = GlyphWidth(Spec, Index ? Index + 1 : 0) - Em / 16, Left = Em / 16;

        Put16(1);
        Put16(Left);
        Put16(0);
        Put16(Right);
        Put16(Em * 7 / 10);
        Put16(3);
        Put16(0);
        for (i = 0; i < 4; i++)
            Put8(1);
        Put16(Left);
        Put16(0);
        Put16(Right - Left);
        Put16(0);
        Put16(0);
        Put16(Em * 7 / 10);
        Put16(0);
        Put16(-(LONG)(Em * 7 / 10));
        Put16(0);
    }
    EndTable();

    if (Spec->DeviceWidths)
    {
        BeginTable("hdmx");
        Put16(0);
        Put16(1);
        Put32((2 + GLYPHS + 3) & ~3);
        Put8(DEVICE_PPEM);
        Put8(20);
        Put8(8);
        for (Index = 1; Index < GLYPHS; Index++)
            Put8(DeviceWidth(Spec, Index - 1));
        while (s_Size & 3)
            Put8(0);
        EndTable();
    }

    BeginTable("head");
    Put32(0x00010000);
    Put32(0x00010000);
    Put32(0);
    Put32(0x5F0F3CF5);
    Put16(Spec->HeadFlags);
    Put16(Em);
    for (i = 0; i < 4; i++)
        Put32(0);
    Put16(0);
    Put16(0);
    Put16(Em);
    Put16(Em * 7 / 10);
    Put16(0);
    Put16(6);
    Put16(2);
    Put16(0);
    Put16(0);
    EndTable();

    BeginTable("hhea");
    Put32(0x00010000);
    Put16(Em * 8 / 10);
    Put16(-(LONG)(Em * 2 / 10));
    Put16(0);
    Put16(Em);
    Put16(0);
    Put16(0);
    Put16(Em);
    Put16(1);
    for (i = 0; i < 7; i++)
        Put16(0);
    Put16(GLYPHS);
    EndTable();

    BeginTable("hmtx");
    for (Index = 0; Index < GLYPHS; Index++)
    {
        Put16(GlyphWidth(Spec, Index));
        Put16(Index == 1 ? 0 : Em / 16);
    }
    EndTable();

    BeginTable("loca");
    for (Index = 0; Index <= GLYPHS; Index++)
        Put16((Index > 1 ? Index - 1 : Index) * 36 / 2);
    EndTable();

    BeginTable("maxp");
    Put32(0x00010000);
    Put16(GLYPHS);
    Put16(4);
    Put16(1);
    Put16(0);
    Put16(0);
    Put16(2);
    Put16(4);
    Put16(8);
    Put16(8);
    Put16(0);
    Put16(16);
    Put16(16);
    Put16(0);
    Put16(0);
    EndTable();

    BeginTable("name");
    Put16(0);
    Put16(ARRAYSIZE(NameIds));
    Put16(6 + 12 * ARRAYSIZE(NameIds));
    for (i = 0; i < ARRAYSIZE(NameIds); i++)
    {
        Put16(3);
        Put16(1);
        Put16(0x409);
        Put16(NameIds[i]);
        Put16(NameIds[i] == 2 ? 14 : NameLength * 2);
        Put16(NameIds[i] == 2 ? NameLength * 2 : 0);
    }
    for (i = 0; i < NameLength; i++)
        Put16(Spec->Name[i]);
    for (i = 0; i < 7; i++)
        Put16("Regular"[i]);
    EndTable();

    BeginTable("post");
    Put32(0x00030000);
    Put32(0);
    Put16(-(LONG)(Em / 10));
    Put16(Em / 20);
    for (i = 0; i < 5; i++)
        Put32(0);
    EndTable();

    if (Spec->Program)
    {
        BeginTable("prep");
        Put8(0xB0);
        Put8(0);
        Put8(0x21);
        EndTable();
    }
    while (s_Size & 3)
        Put8(0);

    ok(s_TableCount == TableCount, "%ls: %lu tables\n", Spec->Name, s_TableCount);
    Set32(0, 0x00010000);
    Set32(4, (TableCount << 16) | 128);
    Set32(8, (3 << 16) | (TableCount * 16 - 128));
    for (Index = 0; Index < s_TableCount; Index++)
    {
        for (Sum = 0, i = s_Tables[Index].Offset; i < s_Tables[Index].Offset + s_Tables[Index].Length; i += 4)
            Sum += (s_Font[i] << 24) | (s_Font[i + 1] << 16) | (s_Font[i + 2] << 8) | s_Font[i + 3];
        Set32(12 + Index * 16, s_Tables[Index].Tag);
        Set32(16 + Index * 16, Sum);
        Set32(20 + Index * 16, s_Tables[Index].Offset);
        Set32(24 + Index * 16, s_Tables[Index].Length);
    }
}

static INT ExpectedWidth(const FONT_SPEC *Spec, INT Letter, INT Ppem)
{
    LONGLONG Em = Spec->UnitsPerEm, Scale, Width = Spec->Widths[Letter];

    if ((Spec->DeviceWidths || Spec->Strike) && Ppem == DEVICE_PPEM)
        return DeviceWidth(Spec, Letter);
    if (Spec->HeadFlags & 0x14)
    {
        Scale = (((LONGLONG)Ppem << 23) / Em + 1) / 2;
        return (INT)((((Width * Scale + 0x8000) >> 16) + 32) >> 6);
    }
    Scale = (((LONGLONG)Ppem << 17) / Em + 1) / 2;
    return (INT)((Width * Scale + 0x8000) >> 16);
}

static HFONT SelectFont(HDC Dc, const FONT_SPEC *Spec, INT Height, INT Escapement, BYTE Quality)
{
    LOGFONTW Logical = { Height, 0, Escapement, Escapement, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                         CLIP_DEFAULT_PRECIS, Quality, DEFAULT_PITCH | FF_DONTCARE };
    WCHAR Face[LF_FACESIZE] = L"";
    HFONT Font;

    lstrcpyW(Logical.lfFaceName, Spec->Name);
    Font = CreateFontIndirectW(&Logical);
    SelectObject(Dc, Font);
    GetTextFaceW(Dc, ARRAYSIZE(Face), Face);
    ok(!lstrcmpW(Face, Spec->Name), "%ls: selected %ls\n", Spec->Name, Face);
    return Font;
}

static void TestWidths(HDC Dc, const FONT_SPEC *Spec, BYTE Quality)
{
    static const WCHAR Text[] = L" ABCDEFGH";
    INT Ppem, Letter, Expected, Total, Width, Dx[LETTERS + 1], Fit, Wrong;
    WCHAR Char;
    POINT Pen;
    SIZE Size;
    ABC Abc;

    for (Ppem = 6; Ppem <= 40; Ppem++)
    {
        HFONT Font = SelectFont(Dc, Spec, -Ppem, 0, Quality);

        for (Letter = Total = 0; Letter <= LETTERS; Letter++)
        {
            Char = Text[Letter];
            Expected = ExpectedWidth(Spec, Letter, Ppem);
            Total += Expected;
            Width = -1;
            GetCharWidth32W(Dc, Char, Char, &Width);
            ok(Width == Expected, "%ls %d q%u '%c': width %d, expected %d\n", Spec->Name, Ppem, Quality, Char, Width, Expected);
            GetCharABCWidthsW(Dc, Char, Char, &Abc);
            Width = Abc.abcA + (INT)Abc.abcB + Abc.abcC;
            ok(Width == Expected, "%ls %d q%u '%c': ABC width %d, expected %d\n", Spec->Name, Ppem, Quality, Char, Width, Expected);
            GetTextExtentPoint32W(Dc, &Char, 1, &Size);
            ok(Size.cx == Expected, "%ls %d q%u '%c': extent %ld, expected %d\n", Spec->Name, Ppem, Quality, Char, Size.cx, Expected);
            SetTextAlign(Dc, TA_UPDATECP);
            MoveToEx(Dc, 10, 10, NULL);
            TextOutW(Dc, 0, 0, &Char, 1);
            GetCurrentPositionEx(Dc, &Pen);
            ok(Pen.x == 10 + Expected, "%ls %d q%u '%c': pen moved %ld, expected %d\n", Spec->Name, Ppem, Quality, Char, Pen.x - 10, Expected);
            SetTextAlign(Dc, 0);
        }
        GetTextExtentPoint32W(Dc, Text, LETTERS + 1, &Size);
        ok(Size.cx == Total, "%ls %d q%u: extent of all %ld, expected %d\n", Spec->Name, Ppem, Quality, Size.cx, Total);
        GetTextExtentExPointW(Dc, Text, LETTERS + 1, 0x7FFF, &Fit, Dx, &Size);
        for (Letter = Total = Wrong = 0; Letter <= LETTERS; Letter++)
        {
            Total += ExpectedWidth(Spec, Letter, Ppem);
            Wrong += Dx[Letter] != Total;
        }
        ok(!Wrong && Fit == LETTERS + 1, "%ls %d q%u: %d wrong positions, %d fit\n", Spec->Name, Ppem, Quality, Wrong, Fit);
        SelectObject(Dc, GetStockObject(SYSTEM_FONT));
        DeleteObject(Font);
    }
}

static void CheckPen(HDC Dc, PCSTR What, UINT Align, UINT Options, const INT *Dx, INT ExpectedX, INT ExpectedY)
{
    static const WCHAR Text[] = L"AB CD";
    RECT Clip = { 0, 0, 120, 90 };
    POINT Pen;

    SetTextAlign(Dc, Align | TA_UPDATECP);
    MoveToEx(Dc, 100, 80, NULL);
    ok(ExtTextOutW(Dc, 3, 4, Options, &Clip, Text, 5, Dx), "%s: draw failed\n", What);
    GetCurrentPositionEx(Dc, &Pen);
    ok(Pen.x == ExpectedX && Pen.y == ExpectedY, "%s align 0x%x options 0x%x: pen %ld,%ld, expected %d,%d\n", What, Align,
       Options, Pen.x, Pen.y, ExpectedX, ExpectedY);
    SetTextAlign(Dc, 0);
}

static void TestPen(HDC Dc, const FONT_SPEC *Spec)
{
    static const INT Dx[] = { 9, 12, 4, 7, 11 };
    static const INT Pairs[] = { 9, 0, 12, 0, 4, 0, 7, 0, 11, 0 };
    HFONT Font = SelectFont(Dc, Spec, -DEVICE_PPEM, 0, DEFAULT_QUALITY);
    INT Total = 0, Letter;
    POINT Pen;

    for (Letter = 0; Letter <= 4; Letter++)
        Total += ExpectedWidth(Spec, Letter, DEVICE_PPEM);
    CheckPen(Dc, "plain", TA_LEFT, 0, NULL, 100 + Total, 80);
    CheckPen(Dc, "plain", TA_RIGHT, 0, NULL, 100 - Total, 80);
    CheckPen(Dc, "plain", TA_CENTER, 0, NULL, 100, 80);
    CheckPen(Dc, "plain", TA_LEFT | TA_BASELINE, 0, NULL, 100 + Total, 80);
    CheckPen(Dc, "clipped", TA_LEFT, ETO_CLIPPED, NULL, 100 + Total, 80);
    CheckPen(Dc, "opaque", TA_LEFT, ETO_OPAQUE, NULL, 100 + Total, 80);
    CheckPen(Dc, "spaced", TA_LEFT, 0, Dx, 143, 80);
    CheckPen(Dc, "spaced", TA_RIGHT, 0, Dx, 57, 80);
    CheckPen(Dc, "spaced", TA_LEFT, ETO_CLIPPED, Dx, 143, 80);
    SetBkMode(Dc, TRANSPARENT);
    CheckPen(Dc, "transparent", TA_LEFT, 0, NULL, 100 + Total, 80);
    SetBkMode(Dc, OPAQUE);
    SetTextCharacterExtra(Dc, 3);
    CheckPen(Dc, "extra", TA_LEFT, 0, NULL, 100 + Total + 15, 80);
    CheckPen(Dc, "extra", TA_RIGHT, 0, NULL, 100 - Total - 15, 80);
    CheckPen(Dc, "extra, spaced", TA_LEFT, 0, Dx, 158, 80);
    CheckPen(Dc, "extra, spaced", TA_RIGHT, 0, Dx, 42, 80);
    CheckPen(Dc, "extra, pairs", TA_LEFT, ETO_PDY, Pairs, 158, 80);
    SetTextCharacterExtra(Dc, -2);
    CheckPen(Dc, "negative extra", TA_LEFT, 0, NULL, 100 + Total - 10, 80);
    SetTextCharacterExtra(Dc, 0);
    SetTextJustification(Dc, 11, 1);
    CheckPen(Dc, "justified", TA_LEFT, 0, NULL, 100 + Total + 11, 80);
    CheckPen(Dc, "justified", TA_RIGHT, 0, NULL, 100 - Total - 11, 80);
    CheckPen(Dc, "justified, spaced", TA_LEFT, 0, Dx, 143, 80);
    SetTextCharacterExtra(Dc, 3);
    CheckPen(Dc, "justified, extra", TA_LEFT, 0, NULL, 100 + Total + 26, 80);
    SetTextCharacterExtra(Dc, 0);
    SetTextJustification(Dc, 0, 0);
    SetViewportOrgEx(Dc, 5, 7, NULL);
    CheckPen(Dc, "origin", TA_LEFT, 0, NULL, 100 + Total, 80);
    SetViewportOrgEx(Dc, 0, 0, NULL);

    SetTextAlign(Dc, TA_UPDATECP);
    MoveToEx(Dc, 100, 80, NULL);
    TextOutW(Dc, 0, 0, L"A", 0);
    GetCurrentPositionEx(Dc, &Pen);
    ok(Pen.x == 100 && Pen.y == 80, "no text: pen %ld,%ld\n", Pen.x, Pen.y);
    TextOutW(Dc, 0, 0, L"AB", 2);
    TextOutW(Dc, 0, 0, L" CD", 3);
    GetCurrentPositionEx(Dc, &Pen);
    ok(Pen.x == 100 + Total, "in two parts: pen %ld, expected %d\n", Pen.x, 100 + Total);
    SetTextAlign(Dc, 0);
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    DeleteObject(Font);

    Font = SelectFont(Dc, Spec, -DEVICE_PPEM, 1800, DEFAULT_QUALITY);
    CheckPen(Dc, "turned by 180 degrees, spaced", TA_LEFT, 0, Dx, 57, 80);
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    DeleteObject(Font);
    Font = SelectFont(Dc, Spec, -DEVICE_PPEM, 900, DEFAULT_QUALITY);
    CheckPen(Dc, "turned by 90 degrees, spaced", TA_LEFT, 0, Dx, 100, 37);
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    DeleteObject(Font);
}

static void CheckInk(HDC Dc, PCSTR What, PCWSTR Text, INT Second, INT Expected)
{
    INT Width = ExpectedWidth(&s_Specs[0], 1, 20), Left = 10 + Width / 2;

    PatBlt(Dc, 0, 0, 400, 100, WHITENESS);
    TextOutW(Dc, 10, 10, Text, lstrlenW(Text));
    SetTextCharacterExtra(Dc, 0);
    SetTextJustification(Dc, 0, 0);
    ok(GetPixel(Dc, Left, 22) == RGB(0, 0, 0), "%s: no first letter\n", What);
    ok(GetPixel(Dc, Left + Expected, 22) == RGB(0, 0, 0), "%s: no second letter at %d\n", What, Expected);
    if (Expected != Second)
    {
        ok(GetPixel(Dc, Left + Expected - Width / 2 - 2, 22) == RGB(255, 255, 255), "%s: ink before the second letter\n", What);
        ok(GetPixel(Dc, Left + Second, 22) == RGB(255, 255, 255), "%s: second letter at %d\n", What, Second);
    }
}

static void TestSpacing(HDC Dc)
{
    const FONT_SPEC *Spec = &s_Specs[0];
    HFONT Font = SelectFont(Dc, Spec, -20, 0, ANTIALIASED_QUALITY);
    INT Width = ExpectedWidth(Spec, 1, 20), Space = ExpectedWidth(Spec, 0, 20);

    CheckInk(Dc, "plain", L"AA", Width, Width);
    SetTextCharacterExtra(Dc, 40);
    CheckInk(Dc, "extra", L"AA", Width, Width + 40);
    SetTextJustification(Dc, 50, 1);
    CheckInk(Dc, "justified", L"A A", Width + Space, Width + Space + 50);
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    DeleteObject(Font);
}

START_TEST(TextAdvance)
{
    static const BYTE Qualities[] = { NONANTIALIASED_QUALITY, ANTIALIASED_QUALITY, CLEARTYPE_QUALITY };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 400, -100, 1, 32, BI_RGB } };
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, NULL, NULL, 0);
    HANDLE Loaded;
    DWORD Count;
    ULONG i, j;

    SelectObject(Dc, Bitmap);
    for (i = 0; i < ARRAYSIZE(s_Specs); i++)
    {
        BuildFont(&s_Specs[i]);
        Count = 0;
        Loaded = AddFontMemResourceEx(s_Font, s_Size, NULL, &Count);
        ok(Loaded && Count == 1, "%ls: added %lu fonts\n", s_Specs[i].Name, Count);
        if (!Loaded)
            continue;
        for (j = 0; j < ARRAYSIZE(Qualities); j++)
            TestWidths(Dc, &s_Specs[i], Qualities[j]);
        TestPen(Dc, &s_Specs[i]);
        if (!i)
            TestSpacing(Dc);
        RemoveFontMemResourceEx(Loaded);
    }
    DeleteDC(Dc);
    DeleteObject(Bitmap);
}
