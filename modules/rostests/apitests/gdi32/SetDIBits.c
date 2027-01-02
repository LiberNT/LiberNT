/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for SetDIBits
 * PROGRAMMERS:     Jérôme Gardou
 */

#include "precomp.h"

void Test_SetDIBits()
{
    char buffer[sizeof(BITMAPINFOHEADER)+2*sizeof(RGBQUAD)];
    ULONG* dibBuffer;
    BITMAPINFO* pBMI = (BITMAPINFO*)buffer;
    char bits1bpp[] = {0x80, 0, 0, 0};
    HBITMAP hbmp;
    int ret;

    ZeroMemory(buffer, sizeof(buffer));

    pBMI->bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    pBMI->bmiHeader.biWidth=2;
    pBMI->bmiHeader.biHeight=1;
    pBMI->bmiHeader.biPlanes=1;
    pBMI->bmiHeader.biBitCount=32;
    pBMI->bmiHeader.biCompression=BI_RGB;
    pBMI->bmiHeader.biSizeImage=0;
    pBMI->bmiHeader.biXPelsPerMeter=0;
    pBMI->bmiHeader.biYPelsPerMeter=0;
    pBMI->bmiHeader.biClrUsed=0;
    pBMI->bmiHeader.biClrImportant=0;

    hbmp = CreateDIBSection(NULL, pBMI, DIB_RGB_COLORS, (PVOID*)&dibBuffer, NULL, 0);
    ok(hbmp!=NULL, "Failed to create a DIB section\n");

    pBMI->bmiHeader.biBitCount = 1;
    pBMI->bmiColors[0].rgbBlue = 0xFF;
    pBMI->bmiColors[0].rgbGreen = 0;
    pBMI->bmiColors[0].rgbRed = 0xFF;

    ret = SetDIBits(NULL, hbmp, 0, 1, bits1bpp, pBMI, DIB_RGB_COLORS);
    ok(ret == 1, "Copied %i scanlines\n", ret);

    ok(dibBuffer[0] == 0, "Wrong color 0x%08x after SetDIBits\n", (unsigned int)dibBuffer[0]);
    ok(dibBuffer[1] == 0xFF00FF, "Wrong color 0x%08x after SetDIBits\n", (unsigned int)dibBuffer[1]);

    DeleteObject(hbmp);
}

void Test_SetDIBits_1bpp()
{
    char buffer[sizeof(BITMAPINFOHEADER)+2*sizeof(RGBQUAD)];
    HDC hdc;
    BITMAPINFO* pBMI = (BITMAPINFO*)buffer;
    char bits1bpp[] = {0x80, 0, 0, 0};
    HBITMAP hbmp;
    int ret;
    COLORREF color;

    hdc = CreateCompatibleDC(0);
    if(!hdc)
    {
        trace("No device contexr !?\n");
        return;
    }

    ZeroMemory(buffer, sizeof(buffer));

    pBMI->bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    pBMI->bmiHeader.biWidth=2;
    pBMI->bmiHeader.biHeight=1;
    pBMI->bmiHeader.biPlanes=1;
    pBMI->bmiHeader.biBitCount=1;
    pBMI->bmiHeader.biCompression=BI_RGB;
    pBMI->bmiHeader.biSizeImage=0;
    pBMI->bmiHeader.biXPelsPerMeter=0;
    pBMI->bmiHeader.biYPelsPerMeter=0;
    pBMI->bmiHeader.biClrUsed=2;
    pBMI->bmiHeader.biClrImportant=0;
    pBMI->bmiColors[0].rgbBlue = 0xFF;
    pBMI->bmiColors[0].rgbGreen = 0xFF;
    pBMI->bmiColors[0].rgbRed = 0xFF;

    hbmp = CreateBitmap(2, 1, 1, 1, NULL);
    ok(hbmp!=NULL, "Failed to create a monochrome bitmap\n");

    ret = SetDIBits(NULL, hbmp, 0, 1, bits1bpp, pBMI, DIB_RGB_COLORS);
    ok(ret == 1, "Copied %i scanlines\n", ret);

    hbmp = SelectObject(hdc, hbmp);
    ok(hbmp != NULL, "Could not select the bitmap into the context.\n");
    color = GetPixel(hdc, 0,0);
    ok(color == 0, "Wrong color at 0,0 : 0x%08x\n", (UINT)color);
    color = GetPixel(hdc, 1,0);
    ok(color == 0xFFFFFF, "Wrong color at 1,0 : 0x%08x\n", (UINT)color);

    hbmp = SelectObject(hdc, hbmp);

    /* Try something else than 0xFFFFFF */
    pBMI->bmiColors[0].rgbBlue = 0xFF;
    pBMI->bmiColors[0].rgbGreen = 0;
    pBMI->bmiColors[0].rgbRed = 0;

    ret = SetDIBits(NULL, hbmp, 0, 1, bits1bpp, pBMI, DIB_RGB_COLORS);
    ok(ret == 1, "Copied %i scanlines\n", ret);

    hbmp = SelectObject(hdc, hbmp);
    ok(hbmp != NULL, "Could not select the bitmap into the context.\n");
    color = GetPixel(hdc, 0,0);
    ok(color == 0, "Wrong color at 0,0 : 0x%08x\n", (UINT)color);
    color = GetPixel(hdc, 1,0);
    ok(color == 0xFFFFFF, "Wrong color at 1,0 : 0x%08x\n", (UINT)color);

    hbmp = SelectObject(hdc, hbmp);

    /* Special : try 0 */
    pBMI->bmiColors[0].rgbBlue = 0;
    pBMI->bmiColors[0].rgbGreen = 0;
    pBMI->bmiColors[0].rgbRed = 0;

    ret = SetDIBits(NULL, hbmp, 0, 1, bits1bpp, pBMI, DIB_RGB_COLORS);
    ok(ret == 1, "Copied %i scanlines\n", ret);

    hbmp = SelectObject(hdc, hbmp);
    ok(hbmp != NULL, "Could not select the bitmap into the context.\n");
    color = GetPixel(hdc, 0,0);
    ok(color == 0, "Wrong color at 0,0 : 0x%08x\n", (UINT)color);
    color = GetPixel(hdc, 1,0);
    ok(color == 0xFFFFFF, "Wrong color at 1,0 : 0x%08x\n", (UINT)color);

    hbmp = SelectObject(hdc, hbmp);
    DeleteObject(hbmp);
    DeleteDC(hdc);
}

void Test_SetDIBits_Selected()
{
    BITMAPINFO bmi;
    ULONG bits[2] = {0x00123456, 0x00654321};
    HBITMAP hbmp;
    HGDIOBJ old;
    HDC hdc;
    int ret;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 2;
    bmi.bmiHeader.biHeight = 1;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    hbmp = CreateBitmap(2, 1, 1, 32, NULL);
    ok(hbmp != NULL, "CreateBitmap failed\n");
    old = SelectObject(hdc, hbmp);
    ok(old != NULL, "SelectObject failed\n");

    SetLastError(0xdeadbeef);
    ret = SetDIBits(NULL, hbmp, 0, 1, bits, &bmi, DIB_RGB_COLORS);
    ok(ret == 1, "Copied %i scanlines into a selected bitmap\n", ret);
    ok_err(0xdeadbeef);

    SetLastError(0xdeadbeef);
    ret = SetDIBits(hdc, hbmp, 0, 1, bits, &bmi, DIB_RGB_COLORS);
    ok(ret == 1, "Copied %i scanlines through the DC holding the bitmap\n", ret);
    ok_err(0xdeadbeef);
    ok(GetPixel(hdc, 0, 0) == 0x563412, "Pixel is 0x%08lx\n", GetPixel(hdc, 0, 0));

    SelectObject(hdc, old);

    SetLastError(0xdeadbeef);
    ret = SetDIBits((HDC)(ULONG_PTR)0x0badf00d, hbmp, 0, 1, bits, &bmi, DIB_RGB_COLORS);
    ok(ret == 0, "Copied %i scanlines through an invalid DC\n", ret);
    ok_err(0xdeadbeef);

    DeleteObject(hbmp);
    DeleteDC(hdc);
}

void Test_SetDIBits_1bppTable()
{
    static const struct
    {
        COLORREF Color0;
        COLORREF Color1;
        COLORREF Pixel0;
        COLORREF Pixel1;
    } Tests[] =
    {
        { RGB(0x00, 0x00, 0x00), RGB(0xFF, 0xFF, 0xFF), 0xFFFFFF, 0x000000 },
        { RGB(0xFF, 0xFF, 0xFF), RGB(0xFF, 0xFF, 0xFF), 0x000000, 0xFFFFFF },
        { RGB(0x00, 0x00, 0xFF), RGB(0xFF, 0xFF, 0xFF), 0xFFFFFF, 0x000000 },
        { RGB(0x80, 0x80, 0x80), RGB(0x7F, 0x7F, 0x7F), 0x000000, 0xFFFFFF },
        { RGB(0xFF, 0x00, 0x00), RGB(0x00, 0xFF, 0x00), 0x000000, 0xFFFFFF },
        { RGB(0x00, 0xFF, 0x00), RGB(0xFF, 0x00, 0x00), 0x000000, 0xFFFFFF },
        { RGB(0x40, 0x40, 0x40), RGB(0x60, 0x60, 0x60), 0xFFFFFF, 0x000000 },
        { RGB(0xA0, 0xA0, 0xA0), RGB(0xC0, 0xC0, 0xC0), 0xFFFFFF, 0x000000 },
        { RGB(0x7F, 0x80, 0x7F), RGB(0x80, 0x7F, 0x80), 0xFFFFFF, 0x000000 },
    };
    char buffer[sizeof(BITMAPINFOHEADER) + 2 * sizeof(RGBQUAD)];
    BITMAPINFO *pBMI = (BITMAPINFO *)buffer;
    char bits1bpp[] = {0x80, 0, 0, 0};
    HBITMAP hbmp, old;
    HDC hdc;
    UINT i;
    int ret;

    hdc = CreateCompatibleDC(NULL);
    ok(hdc != NULL, "CreateCompatibleDC failed\n");
    hbmp = CreateBitmap(2, 1, 1, 1, NULL);
    ok(hbmp != NULL, "CreateBitmap failed\n");
    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        ZeroMemory(buffer, sizeof(buffer));
        pBMI->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        pBMI->bmiHeader.biWidth = 2;
        pBMI->bmiHeader.biHeight = 1;
        pBMI->bmiHeader.biPlanes = 1;
        pBMI->bmiHeader.biBitCount = 1;
        pBMI->bmiHeader.biCompression = BI_RGB;
        pBMI->bmiHeader.biClrUsed = 2;
        pBMI->bmiColors[0].rgbRed = GetRValue(Tests[i].Color0);
        pBMI->bmiColors[0].rgbGreen = GetGValue(Tests[i].Color0);
        pBMI->bmiColors[0].rgbBlue = GetBValue(Tests[i].Color0);
        pBMI->bmiColors[1].rgbRed = GetRValue(Tests[i].Color1);
        pBMI->bmiColors[1].rgbGreen = GetGValue(Tests[i].Color1);
        pBMI->bmiColors[1].rgbBlue = GetBValue(Tests[i].Color1);
        ret = SetDIBits(NULL, hbmp, 0, 1, bits1bpp, pBMI, DIB_RGB_COLORS);
        ok(ret == 1, "%u: Copied %i scanlines\n", i, ret);
        old = SelectObject(hdc, hbmp);
        ok(GetPixel(hdc, 0, 0) == Tests[i].Pixel0, "%u: pixel 0 is 0x%08lx\n", i, GetPixel(hdc, 0, 0));
        ok(GetPixel(hdc, 1, 0) == Tests[i].Pixel1, "%u: pixel 1 is 0x%08lx\n", i, GetPixel(hdc, 1, 0));
        SelectObject(hdc, old);
    }
    DeleteObject(hbmp);
    DeleteDC(hdc);
}

START_TEST(SetDIBits)
{
    Test_SetDIBits();
    Test_SetDIBits_1bpp();
    Test_SetDIBits_Selected();
    Test_SetDIBits_1bppTable();
}
