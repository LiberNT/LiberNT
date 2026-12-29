/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the colors of a monochrome paint buffer
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>

#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>

static const RECT Target = { 3, 2, 11, 6 };

static VOID
CheckColor(_In_ HDC Dc, _In_ const RGBQUAD *Bits, _In_ COLORREF Expected, _In_ BYTE ExpectedBits, _In_ PCSTR Step)
{
    COLORREF Color = GetPixel(Dc, Target.left, Target.top);

    GdiFlush();
    ok(Color == Expected, "%s: color %#lx, expected %#lx\n", Step, Color, Expected);
    ok(*(const BYTE *)Bits == ExpectedBits, "%s: bits %#x, expected %#x\n", Step, *(const BYTE *)Bits, ExpectedBits);
}

START_TEST(BufferedPaintMono)
{
    RGBQUAD Colors[2], *Bits;
    HPAINTBUFFER Buffer;
    HDC TargetDc, Dc = NULL;
    HRESULT Result;
    UINT Count;
    INT Stride;

    Result = BufferedPaintInit();
    ok(Result == S_OK, "BufferedPaintInit returned %#lx\n", Result);

    TargetDc = CreateCompatibleDC(NULL);
    Buffer = BeginBufferedPaint(TargetDc, &Target, BPBF_TOPDOWNMONODIB, NULL, &Dc);
    Result = GetBufferedPaintBits(Buffer, &Bits, &Stride);
    ok(Result == S_OK, "GetBufferedPaintBits returned %#lx\n", Result);
    if (Buffer == NULL || Dc == NULL || Result != S_OK)
    {
        skip("no monochrome buffer\n");
        DeleteDC(TargetDc);
        BufferedPaintUnInit();
        return;
    }

    ZeroMemory(Colors, sizeof(Colors));
    Count = GetDIBColorTable(Dc, 0, 2, Colors);
    ok(Count == 2, "GetDIBColorTable returned %u\n", Count);
    ok(*(DWORD *)&Colors[0] == 0xFFFFFF, "color 0 is %#lx\n", *(DWORD *)&Colors[0]);
    ok(*(DWORD *)&Colors[1] == 0, "color 1 is %#lx\n", *(DWORD *)&Colors[1]);

    FillRect(Dc, &Target, GetStockObject(BLACK_BRUSH));
    CheckColor(Dc, Bits, RGB(0, 0, 0), 0xFF, "black");
    FillRect(Dc, &Target, GetStockObject(WHITE_BRUSH));
    CheckColor(Dc, Bits, RGB(255, 255, 255), 0, "white");

    FillRect(Dc, &Target, GetStockObject(BLACK_BRUSH));
    Result = BufferedPaintClear(Buffer, NULL);
    ok(Result == S_OK, "BufferedPaintClear returned %#lx\n", Result);
    CheckColor(Dc, Bits, RGB(255, 255, 255), 0, "clear");

    Result = EndBufferedPaint(Buffer, FALSE);
    ok(Result == S_OK, "EndBufferedPaint returned %#lx\n", Result);
    DeleteDC(TargetDc);
    BufferedPaintUnInit();
}
