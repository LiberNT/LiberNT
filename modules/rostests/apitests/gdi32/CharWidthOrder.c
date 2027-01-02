/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A character is as wide in a string as it is alone, whichever is asked first
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TEXT_LENGTH 60

static HFONT CreateTestFont(PCWSTR Face, LONG Height, BYTE ClipPrecision)
{
    LOGFONTW LogFont = { 0 };

    LogFont.lfHeight = Height;
    LogFont.lfWeight = FW_NORMAL;
    LogFont.lfCharSet = DEFAULT_CHARSET;
    LogFont.lfClipPrecision = ClipPrecision;
    lstrcpynW(LogFont.lfFaceName, Face, LF_FACESIZE);
    return CreateFontIndirectW(&LogFont);
}

static void FillText(PWSTR Text, ULONG Kind)
{
    static const WCHAR Mixed[] = { 'A', 0x4E00, 'b', 0xE123, 'A', 0x00E9, 0x0416, ' ', 0x4E00, 0x3042, 'q', 'A' };
    ULONG Index;

    for (Index = 0; Index < TEXT_LENGTH; Index++)
    {
        if (Kind == 0)
            Text[Index] = (WCHAR)(' ' + Index);
        else if (Kind == 1)
            Text[Index] = (WCHAR)('a' + Index % 3);
        else
            Text[Index] = Mixed[Index % _countof(Mixed)];
    }
}

static void CheckFont(HDC hdc, PCWSTR Face, LONG Height, ULONG Kind)
{
    WCHAR Text[TEXT_LENGTH];
    INT Alone[TEXT_LENGTH], Partial[TEXT_LENGTH], Together[TEXT_LENGTH], Fit = 0, Sum = 0, Wrong = 0;
    ABC Abc[TEXT_LENGTH];
    HFONT First, Second;
    SIZE Size = { 0 };
    ULONG Index;

    FillText(Text, Kind);
    First = CreateTestFont(Face, Height, CLIP_DEFAULT_PRECIS);
    Second = CreateTestFont(Face, Height, CLIP_LH_ANGLES);

    SelectObject(hdc, First);
    ok(GetTextExtentExPointW(hdc, Text, TEXT_LENGTH, MAXLONG, &Fit, Partial, &Size), "%S %ld/%lu: no extent\n", Face, Height, Kind);
    ok(Fit == TEXT_LENGTH, "%S %ld/%lu: %d characters fit\n", Face, Height, Kind, Fit);
    SelectObject(hdc, Second);
    for (Index = TEXT_LENGTH; Index-- != 0;)
        ok(GetCharWidth32W(hdc, Text[Index], Text[Index], &Alone[Index]), "%S %ld/%lu: no width %lu\n", Face, Height, Kind, Index);
    for (Index = 0; Index < TEXT_LENGTH; Index++)
    {
        Sum += Alone[Index];
        Wrong += Partial[Index] != Sum;
    }
    ok(Wrong == 0, "%S %ld/%lu: %d of the partial extents are not the sum of the widths\n", Face, Height, Kind, Wrong);
    ok(Size.cx == Sum, "%S %ld/%lu: the extent is %ld, the widths make %d\n", Face, Height, Kind, Size.cx, Sum);

    if (Kind == 0)
    {
        ok(GetCharWidth32W(hdc, ' ', ' ' + TEXT_LENGTH - 1, Together), "%S %ld: no widths\n", Face, Height);
        ok(!memcmp(Together, Alone, sizeof(Alone)), "%S %ld: the widths of a range differ\n", Face, Height);
        if (GetCharABCWidthsW(hdc, ' ', ' ' + TEXT_LENGTH - 1, Abc))
        {
            for (Index = 0, Wrong = 0; Index < TEXT_LENGTH; Index++)
                Wrong += Abc[Index].abcA + (INT)Abc[Index].abcB + Abc[Index].abcC != Alone[Index];
            ok(Wrong == 0, "%S %ld: %d ABC widths differ\n", Face, Height, Wrong);
        }
    }

    SelectObject(hdc, GetStockObject(SYSTEM_FONT));
    DeleteObject(First);
    DeleteObject(Second);
}

START_TEST(CharWidthOrder)
{
    static const PCWSTR Faces[] = { L"Tahoma", L"Courier New", L"Marlett", L"Microsoft Sans Serif" };
    static const LONG Heights[] = { -11, -16, 23, -61 };
    HDC hdc = CreateCompatibleDC(NULL);
    ULONG Face, Height, Kind;

    for (Face = 0; Face < _countof(Faces); Face++)
        for (Height = 0; Height < _countof(Heights); Height++)
            for (Kind = 0; Kind < 3; Kind++)
                CheckFont(hdc, Faces[Face], Heights[Height], Kind);
    DeleteDC(hdc);
}
