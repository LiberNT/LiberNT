/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for NtGdiPolyPatBlt
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "../win32nt.h"

typedef struct _POLYPATBLT
{
    INT nXLeft;
    INT nYLeft;
    INT nWidth;
    INT nHeight;
    HBRUSH hBrush;
} POLYPATBLT, *PPOLYPATBLT;

W32KAPI BOOL WINAPI NtGdiPolyPatBlt(HDC hdc, DWORD rop, PPOLYPATBLT polys, DWORD count, DWORD mode);

static void
Test_NoSurface(void)
{
    POLYPATBLT Poly;
    HDC hdc;

    Poly.nXLeft = 0;
    Poly.nYLeft = 0;
    Poly.nWidth = 4;
    Poly.nHeight = 4;
    Poly.hBrush = GetStockObject(WHITE_BRUSH);

    hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    if (hdc)
    {
        SetLastError(0xdeadbeef);
        ok_int(NtGdiPolyPatBlt(hdc, PATCOPY, &Poly, 1, 0), TRUE);
        ok_err(0xdeadbeef);
        DeleteDC(hdc);
    }

    hdc = CreateICW(L"DISPLAY", NULL, NULL, NULL);
    ok(hdc != NULL, "CreateICW failed\n");
    if (hdc)
    {
        SetLastError(0xdeadbeef);
        ok_int(NtGdiPolyPatBlt(hdc, PATCOPY, &Poly, 1, 0), TRUE);
        ok_err(0xdeadbeef);
        DeleteDC(hdc);
    }
}

START_TEST(NtGdiPolyPatBlt)
{
    BITMAPINFO Info;
    POLYPATBLT Poly[2];
    PULONG Bits = NULL;
    HBITMAP Bitmap, OldBitmap;
    HBRUSH White, Red;
    HDC hdc;

    hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    if (!hdc) return;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 8;
    Info.bmiHeader.biHeight = -8;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    ok(Bitmap != NULL && Bits != NULL, "CreateDIBSection failed\n");
    if (!Bitmap || !Bits)
    {
        DeleteDC(hdc);
        return;
    }
    OldBitmap = SelectObject(hdc, Bitmap);
    ZeroMemory(Bits, 8 * 8 * sizeof(ULONG));

    White = GetStockObject(WHITE_BRUSH);
    Red = CreateSolidBrush(RGB(255, 0, 0));
    Poly[0].nXLeft = 0;
    Poly[0].nYLeft = 0;
    Poly[0].nWidth = 4;
    Poly[0].nHeight = 8;
    Poly[0].hBrush = White;
    Poly[1].nXLeft = 4;
    Poly[1].nYLeft = 0;
    Poly[1].nWidth = 4;
    Poly[1].nHeight = 8;
    Poly[1].hBrush = Red;

    ok(NtGdiPolyPatBlt(hdc, PATCOPY, Poly, RTL_NUMBER_OF(Poly), 0), "NtGdiPolyPatBlt failed\n");
    GdiFlush();
    ok_hex(Bits[0] & 0xFFFFFF, 0xFFFFFF);
    ok_hex(Bits[7 * 8 + 3] & 0xFFFFFF, 0xFFFFFF);
    ok_hex(Bits[4] & 0xFFFFFF, 0xFF0000);
    ok_hex(Bits[7 * 8 + 7] & 0xFFFFFF, 0xFF0000);

    SelectObject(hdc, OldBitmap);
    DeleteObject(Red);
    DeleteObject(Bitmap);
    DeleteDC(hdc);

    Test_NoSurface();
}
