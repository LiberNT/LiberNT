/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for ...
 * PROGRAMMERS:     Timo Kreuzer
 */

#include "precomp.h"

void Test_GetDIBColorTable()
{
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        ULONG bmiColors[8];
    } bmibuffer;
    BITMAPINFO *pbmi = (PVOID)&bmibuffer;
    HBITMAP hbmp, hbmpOld;
    HDC hdc;
    PBYTE pjBits;
    UINT cColors;
    ULONG aulColors[257];

    hdc = CreateCompatibleDC(0);
    ok(hdc != 0, "failed\n");

    SetLastError(0);
    cColors = GetDIBColorTable(hdc, 0, 257, (RGBQUAD*)aulColors);
    ok_long(cColors, 2);
    ok_err(0);
    ok_long(aulColors[0], 0x000000);
    ok_long(aulColors[1], 0xffffff);

    hbmp = CreateBitmap(1, 1, 1, 1, NULL);
    ok(hbmp != 0, "\n");
    hbmpOld = SelectObject(hdc, hbmp);
    ok(hbmpOld != 0, "Failed to select bitmap\n");
    cColors = GetDIBColorTable(hdc, 0, 257, (RGBQUAD*)aulColors);
    ok_long(cColors, 2);
    ok_err(0);
    ok_long(aulColors[0], 0x000000);
    ok_long(aulColors[1], 0xffffff);
    SelectObject(hdc, hbmpOld);
    DeleteObject(hbmp);

    /* Initialize a BITMAPINFO */
    pbmi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    pbmi->bmiHeader.biWidth = 2;
    pbmi->bmiHeader.biHeight = 2;
    pbmi->bmiHeader.biPlanes = 1;
    pbmi->bmiHeader.biBitCount = 8;
    pbmi->bmiHeader.biCompression = BI_RGB;
    pbmi->bmiHeader.biSizeImage = 0;
    pbmi->bmiHeader.biXPelsPerMeter = 1;
    pbmi->bmiHeader.biYPelsPerMeter = 1;
    pbmi->bmiHeader.biClrUsed = 3;
    pbmi->bmiHeader.biClrImportant = 0;
    bmibuffer.bmiColors[0] = 0xff0000;
    bmibuffer.bmiColors[1] = 0x00ff00;
    bmibuffer.bmiColors[2] = 0x0000ff;

    hbmp = CreateDIBSection(hdc, pbmi, DIB_RGB_COLORS, (PVOID*)&pjBits, 0, 0 );
    ok( hbmp != NULL, "error=%ld\n", GetLastError() );
    SelectObject(hdc, hbmp);

    cColors = GetDIBColorTable(hdc, 0, 257, (RGBQUAD*)aulColors);
    ok_long(cColors, 256);
    ok_long(aulColors[0], 0xff0000);
    ok_long(aulColors[1], 0x00ff00);
    ok_long(aulColors[2], 0x0000ff);
    ok_long(aulColors[3], 0x000000);


    cColors = SetDIBColorTable(hdc, 0, 4, (RGBQUAD*)aulColors);
    ok_long(cColors, 4);

    aulColors[3] = 0x000F0F;
    cColors = SetDIBColorTable(hdc, 0, 4, (RGBQUAD*)aulColors);
    ok_long(cColors, 4);

    cColors = GetDIBColorTable(hdc, 0, 257, (RGBQUAD*)aulColors);
    ok_long(cColors, 256);
    ok_long(aulColors[0], 0xff0000);
    ok_long(aulColors[1], 0x00ff00);
    ok_long(aulColors[2], 0x0000ff);
    ok_long(aulColors[3], 0x000F0F);


    SelectObject(hdc, GetStockObject(21));
    DeleteObject(hbmp);

    bmibuffer.bmiColors[0] = 1;
    bmibuffer.bmiColors[1] = 2;
    bmibuffer.bmiColors[2] = 3;

    hbmp = CreateDIBSection(hdc, pbmi, DIB_PAL_COLORS, (PVOID*)&pjBits, 0, 0 );
    ok( hbmp != NULL, "error=%ld\n", GetLastError() );
    SelectObject(hdc, hbmp);


}

typedef LONG (NTAPI *PFN_NTGDIDOPALETTE)(HGDIOBJ, WORD, WORD, PVOID, DWORD, BOOL);

static void Test_DoPaletteColorTableCodes(void)
{
    static const RGBQUAD Initial[2] = { { 0x10, 0x20, 0x30, 0 }, { 0x40, 0x50, 0x60, 0 } };
    static const RGBQUAD Replacement = { 0x77, 0x88, 0x99, 0 };
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        RGBQUAD bmiColors[2];
    } bmi;
    PFN_NTGDIDOPALETTE pNtGdiDoPalette;
    RGBQUAD Colors[2], Check;
    HBITMAP hbmp, hbmpOld;
    HMODULE hWin32u;
    PVOID pvBits;
    LONG ret;
    HDC hdc;

    hWin32u = LoadLibraryW(L"win32u.dll");
    pNtGdiDoPalette = hWin32u ? (PFN_NTGDIDOPALETTE)GetProcAddress(hWin32u, "NtGdiDoPalette") : NULL;
    if (pNtGdiDoPalette == NULL)
    {
        skip("win32u!NtGdiDoPalette is not available\n");
        return;
    }

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 4;
    bmi.bmiHeader.biHeight = 4;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 8;
    bmi.bmiHeader.biCompression = BI_RGB;
    bmi.bmiHeader.biClrUsed = 2;
    CopyMemory(bmi.bmiColors, Initial, sizeof(Initial));
    hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    hbmp = CreateDIBSection(hdc, (BITMAPINFO *)&bmi, DIB_RGB_COLORS, &pvBits, NULL, 0);
    ok(hbmp != NULL, "CreateDIBSection failed, error %lu\n", GetLastError());
    hbmpOld = SelectObject(hdc, hbmp);

    ZeroMemory(Colors, sizeof(Colors));
    ret = pNtGdiDoPalette(hdc, 0, 2, Colors, 4, FALSE);
    ok_long(ret, 2);
    ok(memcmp(Colors, Initial, sizeof(Initial)) == 0, "code 4 read %08lx %08lx\n",
       *(DWORD *)&Colors[0], *(DWORD *)&Colors[1]);

    Check = Replacement;
    ret = pNtGdiDoPalette(hdc, 1, 1, &Check, 5, TRUE);
    ok_long(ret, 1);
    ZeroMemory(&Check, sizeof(Check));
    ok_int(GetDIBColorTable(hdc, 1, 1, &Check), 1);
    ok(memcmp(&Check, &Replacement, sizeof(Check)) == 0, "code 5 left entry 1 as %08lx\n", *(DWORD *)&Check);

    SelectObject(hdc, hbmpOld);
    DeleteObject(hbmp);
    DeleteDC(hdc);
    FreeLibrary(hWin32u);
}

START_TEST(GetDIBColorTable)
{
    Test_GetDIBColorTable();
    Test_DoPaletteColorTableCodes();
}

