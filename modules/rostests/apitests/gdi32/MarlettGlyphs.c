/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the characters of the Marlett symbol font used by the caption buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MARLETT_TABLE_CMAP 0x70616d63
#define MARLETT_TABLE_NAME 0x656d616e

static USHORT
ReadBigEndian16(const BYTE *Data)
{
    return (USHORT)((Data[0] << 8) | Data[1]);
}

static PBYTE
ReadTable(HDC Dc, DWORD Table, PDWORD Size)
{
    PBYTE Data;

    *Size = GetFontData(Dc, Table, 0, NULL, 0);
    if (*Size == GDI_ERROR || *Size < 4)
        return NULL;
    Data = HeapAlloc(GetProcessHeap(), 0, *Size);
    if (Data && GetFontData(Dc, Table, 0, Data, *Size) != *Size)
    {
        HeapFree(GetProcessHeap(), 0, Data);
        Data = NULL;
    }
    return Data;
}

static VOID
TestSymbolEncoding(HDC Dc)
{
    DWORD Size, Index, Count, Records;
    BOOL Symbol = FALSE, Unicode = FALSE;
    PBYTE Data;

    Data = ReadTable(Dc, MARLETT_TABLE_CMAP, &Size);
    ok(Data != NULL, "Marlett has no character map table\n");
    if (Data)
    {
        Count = ReadBigEndian16(Data + 2);
        ok(4 + Count * 8 <= Size, "The character map table holds %lu maps in %lu bytes\n", Count, Size);
        for (Index = 0; Index < Count && 4 + Index * 8 + 8 <= Size; Index++)
        {
            if (ReadBigEndian16(Data + 4 + Index * 8) != 3)
                continue;
            if (ReadBigEndian16(Data + 6 + Index * 8) == 0)
                Symbol = TRUE;
            else if (ReadBigEndian16(Data + 6 + Index * 8) == 1)
                Unicode = TRUE;
        }
        ok(Symbol, "Marlett has no Windows symbol character map\n");
        ok(!Unicode, "Marlett has a Windows Unicode character map\n");
        HeapFree(GetProcessHeap(), 0, Data);
    }

    Data = ReadTable(Dc, MARLETT_TABLE_NAME, &Size);
    ok(Data != NULL, "Marlett has no name table\n");
    if (Data)
    {
        Count = ReadBigEndian16(Data + 2);
        Records = 0;
        ok(6 + Count * 12 <= Size, "The name table holds %lu names in %lu bytes\n", Count, Size);
        for (Index = 0; Index < Count && 6 + Index * 12 + 12 <= Size; Index++)
        {
            if (ReadBigEndian16(Data + 6 + Index * 12) != 3)
                continue;
            Records++;
            ok(ReadBigEndian16(Data + 8 + Index * 12) == 0, "The Windows name %u is in the encoding %u\n",
               ReadBigEndian16(Data + 12 + Index * 12), ReadBigEndian16(Data + 8 + Index * 12));
        }
        ok(Records != 0, "Marlett has no Windows names\n");
        HeapFree(GetProcessHeap(), 0, Data);
    }
}

static VOID
TestGlyph(HDC Dc, WCHAR Character)
{
    WCHAR Alias = (WCHAR)(0xF000 | Character);
    WORD Glyph = 0, AliasGlyph = 0;

    ok(GetGlyphIndicesW(Dc, &Character, 1, &Glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1, "U+%04X: no answer\n", Character);
    ok(Glyph != 0xffff, "U+%04X has no glyph\n", Character);
    ok(GetGlyphIndicesW(Dc, &Alias, 1, &AliasGlyph, GGI_MARK_NONEXISTING_GLYPHS) == 1, "U+%04X: no answer\n", Alias);
    ok(AliasGlyph != 0xffff, "U+%04X has no glyph\n", Alias);
    ok(Glyph == AliasGlyph, "U+%04X has the glyph %u and U+%04X the glyph %u\n", Character, Glyph, Alias, AliasGlyph);
}

START_TEST(MarlettGlyphs)
{
    WCHAR Face[LF_FACESIZE];
    TEXTMETRICW Metrics;
    LOGFONTW Logical;
    HFONT Font;
    HGDIOBJ Old;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    if (!Dc)
        return;

    ZeroMemory(&Logical, sizeof(Logical));
    Logical.lfHeight = -13;
    Logical.lfWeight = FW_NORMAL;
    Logical.lfCharSet = SYMBOL_CHARSET;
    Logical.lfPitchAndFamily = FIXED_PITCH | FF_DONTCARE;
    lstrcpyW(Logical.lfFaceName, L"Marlett");
    Font = CreateFontIndirectW(&Logical);
    ok(Font != NULL, "CreateFontIndirectW failed\n");
    if (!Font)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Font);

    ZeroMemory(Face, sizeof(Face));
    ok(GetTextFaceW(Dc, LF_FACESIZE, Face) != 0, "GetTextFaceW failed\n");
    ok(lstrcmpW(Face, L"Marlett") == 0, "the font is %ls\n", Face);
    ok(GetTextMetricsW(Dc, &Metrics), "GetTextMetricsW failed\n");
    ok(Metrics.tmCharSet == SYMBOL_CHARSET, "Marlett has the charset %u\n", Metrics.tmCharSet);

    TestGlyph(Dc, L'0');
    TestGlyph(Dc, L'1');
    TestGlyph(Dc, L'2');
    TestGlyph(Dc, L'r');
    TestSymbolEncoding(Dc);

    SelectObject(Dc, Old);
    DeleteObject(Font);
    DeleteDC(Dc);
}
