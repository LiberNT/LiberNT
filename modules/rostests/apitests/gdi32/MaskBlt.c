/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for MaskBlt
 * PROGRAMMERS:     Timo Kreuzer
 */

#include "precomp.h"

#include <gditools.h>

void Test_MaskBlt_1bpp()
{
    HDC hdcDst, hdcSrc;
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        ULONG aulColors[2];
    } bmiData = {{sizeof(BITMAPINFOHEADER), 8, 1, 1, 1, BI_RGB, 0, 10, 10, 2,0}, {0, 0xFFFFFF}};
    PBITMAPINFO pbmi = (PBITMAPINFO)&bmiData;
    HBITMAP hbmDst, hbmSrc, hbmMsk;
    PUCHAR pjBitsDst, pjBitsSrc, pjBitsMsk;
    BOOL ret;

    /* Create a dest dc and bitmap */
    hdcDst = CreateCompatibleDC(NULL);
    hbmDst = CreateDIBSection(hdcDst, pbmi, DIB_RGB_COLORS, (PVOID*)&pjBitsDst, NULL, 0);
    SelectObject(hdcDst, hbmDst);

    /* Create a source dc and bitmap */
    hdcSrc = CreateCompatibleDC(NULL);
    hbmSrc = CreateDIBSection(hdcSrc, pbmi, DIB_RGB_COLORS, (PVOID*)&pjBitsSrc, NULL, 0);
    SelectObject(hdcSrc, hbmSrc);

    /* Create a 1 bpp mask bitmap */
    hbmMsk = CreateDIBSection(hdcDst, pbmi, DIB_RGB_COLORS, (PVOID*)&pjBitsMsk, NULL, 0);

    /* Do the masking (SRCCOPY / NOOP) */
    pjBitsDst[0] = 0xAA;
    pjBitsSrc[0] = 0xCC;
    pjBitsMsk[0] = 0xF0;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pjBitsDst[0] == 0xCA, "pjBitsDst[0] == 0x%x\n", pjBitsDst[0]);

    pjBitsDst[0] = 0x00;
    pjBitsSrc[0] = 0xFF;
    pjBitsMsk[0] = 0xF0;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pjBitsDst[0] == 0xF0, "pjBitsDst[0] == 0x%x\n", pjBitsDst[0]);

    /* Do the masking (NOTSRCERASE / SRCINVERT) */
    pjBitsDst[0] = 0xF0; // 11110000
    pjBitsSrc[0] = 0xCC; // 11001100
    pjBitsMsk[0] = 0xAA; // 10101010

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(NOTSRCERASE, SRCINVERT)); // 22
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pjBitsDst[0] == 0x16, "pjBitsDst[0] == 0x%x\n", pjBitsDst[0]);

    /* Do the masking (MERGEPAINT / DSxn) */
    pjBitsDst[0] = 0xF0;
    pjBitsSrc[0] = 0xCC;
    pjBitsMsk[0] = 0xAA;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(MERGEPAINT, 0x990000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pjBitsDst[0] == 0xE3, "pjBitsDst[0] == 0x%x\n", pjBitsDst[0]);

    /* Try a ROP that needs a mask with a NULL mask bitmap handle */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pjBitsDst[0] == 0xCC, "pjBitsDst[0] == 0x%x\n", pjBitsDst[0]);

    /* Try a ROP that needs a mask with an invalid mask bitmap handle */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, (HBITMAP)0x123456, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(ERROR_INVALID_HANDLE);
    ok(ret == 0, "MaskBlt should fail, but succeeded (%d)\n", ret);

    /* Try a ROP that needs a mask with an invalid mask bitmap */
    ok(ghbmp24 != NULL, "ghbmp24 is NULL!\n");
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, ghbmp24, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(ERROR_INVALID_HANDLE);
    ok(ret == 0, "MaskBlt should fail, but succeeded (%d)\n", ret);

    /* Try a ROP that needs no mask with an invalid mask bitmap */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, (HBITMAP)0x123456, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);

    /* Try (PATCOPY / NOOP) with a NULL source mask and bitmap */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, NULL, 0, 0, NULL, 0, 0, MAKEROP4(PATCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 0, "MaskBlt should fail, but succeeded (%d)\n", ret);

    /* a source DC is required even by a ROP4 that uses no source */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, NULL, 0, 0, NULL, 0, 0, MAKEROP4(PATCOPY, PATCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 0, "MaskBlt (PATCOPY / PATCOPY) without a source returned %d\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, NULL, 0, 0, hbmMsk, 0, 0, MAKEROP4(PATCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 0, "MaskBlt (PATCOPY / NOOP) with a mask and without a source returned %d\n", ret);

    /* Try with a mask that is smaller than the rect */
    DeleteObject(hbmMsk);
    pbmi->bmiHeader.biWidth = 4;
    hbmMsk = CreateDIBSection(hdcDst, pbmi, DIB_RGB_COLORS, (PVOID*)&pjBitsMsk, NULL, 0);

    /* Do the masking (SRCCOPY / NOOP) */
    pjBitsDst[0] = 0xAA; // 10101010
    pjBitsSrc[0] = 0xCC; // 11001100
    pjBitsMsk[0] = 0x33; // 00110011

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 5, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(ERROR_INVALID_PARAMETER);
    ok(ret == 0, "MaskBlt should fail, but succeeded (%d)\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 4, 1, hdcSrc, 0, 0, hbmMsk, 1, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(ERROR_INVALID_PARAMETER);
    ok(ret == 0, "MaskBlt should fail, but succeeded (%d)\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 4, 1, hdcSrc, 0, 0, hbmMsk, 0, 1, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(ERROR_INVALID_PARAMETER);
    ok(ret == 0, "MaskBlt should fail, but succeeded (%d)\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 4, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pjBitsDst[0] == 0x8A, "pjBitsDst[0] == 0x%x\n", pjBitsDst[0]);
}

void Test_MaskBlt_16bpp()
{
    HDC hdcDst, hdcSrc;
    BITMAPINFO bmi1 = {{sizeof(BITMAPINFOHEADER), 8, 1, 1, 1, BI_RGB, 0, 10, 10, 0,0}};
    BITMAPINFO bmi32 = {{sizeof(BITMAPINFOHEADER), 8, 1, 1, 16, BI_RGB, 0, 10, 10, 0,0}};
    HBITMAP hbmDst, hbmSrc, hbmMsk;
    PUCHAR pjBitsMsk;
    PUSHORT pusBitsDst, pusBitsSrc;
    BOOL ret;

    /* Create a dest dc and bitmap */
    hdcDst = CreateCompatibleDC(NULL);
    hbmDst = CreateDIBSection(hdcDst, &bmi32, DIB_RGB_COLORS, (PVOID*)&pusBitsDst, NULL, 0);
    SelectObject(hdcDst, hbmDst);

    /* Create a source dc and bitmap */
    hdcSrc = CreateCompatibleDC(NULL);
    hbmSrc = CreateDIBSection(hdcSrc, &bmi32, DIB_RGB_COLORS, (PVOID*)&pusBitsSrc, NULL, 0);
    SelectObject(hdcSrc, hbmSrc);
    ok(hdcSrc && hbmSrc, "\n");

    /* Create a 1 bpp mask bitmap */
    hbmMsk = CreateDIBSection(hdcDst, &bmi1, DIB_RGB_COLORS, (PVOID*)&pjBitsMsk, NULL, 0);
    ok(hbmMsk != 0, "CreateDIBSection failed\n");

    /* Do the masking */
    pusBitsDst[0] = 0x1234;
    pusBitsDst[1] = 0x5678;
    pusBitsSrc[0] = 0x4321;
    pusBitsSrc[1] = 0x8765;
    pjBitsMsk[0] = 0x80;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok (pusBitsDst[0] == 0x4321, "pusBitsDst[0] == 0x%x\n", pusBitsDst[0]);
    ok (pusBitsDst[1] == 0x5678, "pusBitsDst[0] == 0x%x\n", pusBitsDst[1]);

    pusBitsDst[0] = 0x1234;
    pusBitsDst[1] = 0x5678;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCPAINT, MERGEPAINT));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok (pusBitsDst[0] == 0x5335, "pusBitsDst[0] == 0x%x\n", pusBitsDst[0]);
    ok (pusBitsDst[1] == 0x7efa, "pusBitsDst[0] == 0x%x\n", pusBitsDst[1]);
}

void Test_MaskBlt_32bpp()
{
    HDC hdcDst, hdcSrc;
    BITMAPINFO bmi1 = {{sizeof(BITMAPINFOHEADER), 8, 1, 1, 1, BI_RGB, 0, 10, 10, 0,0}};
    BITMAPINFO bmi32 = {{sizeof(BITMAPINFOHEADER), 8, 1, 1, 32, BI_RGB, 0, 10, 10, 0,0}};
    HBITMAP hbmDst, hbmSrc, hbmMsk;
    PUCHAR pjBitsMsk;
    PULONG pulBitsDst, pulBitsSrc;
    BOOL ret;

    /* Create a dest dc and bitmap */
    hdcDst = CreateCompatibleDC(NULL);
    hbmDst = CreateDIBSection(hdcDst, &bmi32, DIB_RGB_COLORS, (PVOID*)&pulBitsDst, NULL, 0);
    SelectObject(hdcDst, hbmDst);

    /* Create a source dc and bitmap */
    hdcSrc = CreateCompatibleDC(NULL);
    hbmSrc = CreateDIBSection(hdcSrc, &bmi32, DIB_RGB_COLORS, (PVOID*)&pulBitsSrc, NULL, 0);
    SelectObject(hdcSrc, hbmSrc);
    ok(hdcSrc && hbmSrc, "\n");

    /* Create a 1 bpp mask bitmap */
    hbmMsk = CreateDIBSection(hdcDst, &bmi1, DIB_RGB_COLORS, (PVOID*)&pjBitsMsk, NULL, 0);
    ok(hbmMsk != 0, "CreateDIBSection failed\n");

    /* Do the masking */
    pulBitsDst[0] = 0x12345678;
    pulBitsDst[1] = 0x9abcdef0;
    pulBitsSrc[0] = 0x87684321;
    pulBitsSrc[1] = 0x0fedcba9;
    pjBitsMsk[0] = 0x80;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok (pulBitsDst[0] == 0x87684321, "pulBitsDst[0] == 0x%lx\n", pulBitsDst[0]);
    ok (pulBitsDst[1] == 0x9abcdef0, "pulBitsDst[0] == 0x%lx\n", pulBitsDst[1]);

    pulBitsDst[0] = 0x12345678;
    pulBitsDst[1] = 0x9abcdef0;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, hbmMsk, 0, 0, MAKEROP4(SRCPAINT, MERGEPAINT));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok (pulBitsDst[0] == 0x977c5779, "pulBitsDst[0] == 0x%lx\n", pulBitsDst[0]);
    ok (pulBitsDst[1] == 0xfabefef6, "pulBitsDst[0] == 0x%lx\n", pulBitsDst[1]);
}

void Test_MaskBlt_Brush()
{
    HDC hdcDst, hdcSrc;
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        ULONG aulColors[2];
    } bmiData = {{sizeof(BITMAPINFOHEADER), 16, 16, 1, 1, BI_RGB, 0, 10, 10, 2,0}, {0, 0xFFFFFF}};
    PBITMAPINFO pbmi = (PBITMAPINFO)&bmiData;
    HBITMAP hbmDst, hbmSrc, hbmMsk;
    PULONG pulBitsDst, pulBitsSrc, pulBitsMsk;
    BOOL ret;
    HBRUSH hbr;

    /* Create a dest dc and bitmap */
    hdcDst = CreateCompatibleDC(NULL);
    hbmDst = CreateDIBSection(hdcDst, pbmi, DIB_RGB_COLORS, (PVOID*)&pulBitsDst, NULL, 0);
    SelectObject(hdcDst, hbmDst);

    /* Create a source dc and bitmap */
    hdcSrc = CreateCompatibleDC(NULL);
    hbmSrc = CreateDIBSection(hdcSrc, pbmi, DIB_RGB_COLORS, (PVOID*)&pulBitsSrc, NULL, 0);
    SelectObject(hdcSrc, hbmSrc);

    hbr = CreateHatchBrush(HS_CROSS, 0);
    ok(hbr != 0, "failed to create brush\n");
    ok(SelectObject(hdcDst, hbr) != 0, "failed to select brush\n");

    /* Do the masking (SRCCOPY / NOOP) */
    pulBitsDst[0] = 0x00000000;
    pulBitsSrc[0] = 0xFFFFFFFF;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 8, 1, hdcSrc, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pulBitsDst[0] == 0, "pulBitsDst[0] == 0x%lx\n", pulBitsDst[0]);

    /* Create a 1 bpp pattern brush */
    pbmi->bmiHeader.biWidth = 8;
    hbmMsk = CreateDIBSection(hdcDst, pbmi, DIB_RGB_COLORS, (PVOID*)&pulBitsMsk, NULL, 0);
    ok(hbmMsk != 0, "CreateDIBSection failed\n");
    hbr = CreatePatternBrush(hbmMsk);
    ok(hbr != 0, "CreatePatternBrush failed\n");
    ok(SelectObject(hdcDst, hbr) != 0, "failed to select brush\n");

    /* Do the masking (SRCCOPY / NOOP) */
    pulBitsDst[0] = 0x00000000;
    pulBitsSrc[0] = 0xFFFFFFFF;
    pulBitsMsk[0] = 0xCCAAFF00;
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDst, 0, 0, 16, 1, hdcSrc, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, 0xAA0000));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt failed (%d)\n", ret);
    ok(pulBitsDst[0] == 0, "pulBitsDst[0] == 0x%lx\n", pulBitsDst[0]);
}

void Test_MaskBlt_DefaultBitmap()
{
    HDC hdcDib, hdcMem;
    HBITMAP hbmDib, hbmOld;
    struct
    {
        BITMAPINFOHEADER bmiHeader;
        ULONG aulColors[2];
    } bmiData = {{sizeof(BITMAPINFOHEADER), 8, 1, 1, 1, BI_RGB, 0, 10, 10, 2,0}, {0, 0xFFFFFF}};
    BITMAPINFO bmi32 = {{sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB}};
    HDC hdcDib32;
    HBITMAP hbmDib32, hbmDib32Old, hbmMono, hbmMemOld;
    PVOID pvBits32;
    PUCHAR pjBits;
    BOOL ret;

    hdcDib32 = CreateCompatibleDC(NULL);
    hbmDib32 = CreateDIBSection(hdcDib32, &bmi32, DIB_RGB_COLORS, &pvBits32, NULL, 0);
    ok(hbmDib32 != NULL, "CreateDIBSection failed\n");
    hbmDib32Old = SelectObject(hdcDib32, hbmDib32);

    hdcMem = CreateCompatibleDC(NULL);
    ok(hdcMem != NULL, "CreateCompatibleDC failed\n");
    hdcDib = CreateCompatibleDC(NULL);
    hbmDib = CreateDIBSection(hdcDib, (PBITMAPINFO)&bmiData, DIB_RGB_COLORS, (PVOID*)&pjBits, NULL, 0);
    ok(hbmDib != NULL, "CreateDIBSection failed\n");
    hbmOld = SelectObject(hdcDib, hbmDib);
    ok(hbmOld != NULL, "SelectObject failed\n");

    /* The memory DC still holds its initial 1x1 bitmap */
    SetLastError(0xDEADBEEF);
    ret = BitBlt(hdcDib, 0, 0, 8, 1, hdcMem, 0, 0, SRCCOPY);
    ok_err(0xDEADBEEF);
    ok(ret == 1, "BitBlt from the default bitmap failed (%d)\n", ret);

    SetLastError(0xDEADBEEF);
    ret = BitBlt(hdcMem, 4, 4, 8, 1, hdcDib, 0, 0, SRCCOPY);
    ok_err(0xDEADBEEF);
    ok(ret == 1, "BitBlt to the default bitmap failed (%d)\n", ret);

    /* unlike BitBlt, MaskBlt fails without an error from a DC that still holds its default bitmap */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDib, 0, 0, 8, 1, hdcMem, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 0, "MaskBlt from the default bitmap returned %d\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDib, 0, 0, 1, 1, hdcMem, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 0, "MaskBlt of the default bitmap's pixel returned %d\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDib32, 0, 0, 1, 1, hdcMem, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 0, "MaskBlt of the default bitmap to 32 bpp returned %d\n", ret);

    hbmMono = CreateBitmap(8, 1, 1, 1, NULL);
    hbmMemOld = SelectObject(hdcMem, hbmMono);
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcDib, 0, 0, 8, 1, hdcMem, 0, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt from a monochrome bitmap returned %d\n", ret);
    SelectObject(hdcMem, hbmMemOld);
    DeleteObject(hbmMono);

    /* the source rectangle is not checked against the source bitmap */
    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcMem, 0, 0, 2, 1, hdcDib, 7, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt past the source's right edge returned %d\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcMem, 0, 0, 1, 1, hdcDib, -1, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt left of the source returned %d\n", ret);

    SetLastError(0xDEADBEEF);
    ret = MaskBlt(hdcMem, 0, 0, 1, 1, hdcDib, 7, 0, NULL, 0, 0, MAKEROP4(SRCCOPY, SRCCOPY));
    ok_err(0xDEADBEEF);
    ok(ret == 1, "MaskBlt of the source's last pixel returned %d\n", ret);

    SelectObject(hdcDib32, hbmDib32Old);
    DeleteObject(hbmDib32);
    DeleteDC(hdcDib32);
    SelectObject(hdcDib, hbmOld);
    DeleteObject(hbmDib);
    DeleteDC(hdcDib);
    DeleteDC(hdcMem);
}

void Test_MaskBlt_MaskOrigin()
{
    static const struct
    {
        LONG x, y, cx, cy;
        BOOL Result;
    } Tests[] =
    {
        { 0, 0, 32, 32, TRUE },
        { 32, 32, 32, 32, TRUE },
        { 33, 0, 32, 32, FALSE },
        { 0, 33, 32, 32, FALSE },
        { 64, 0, 32, 32, FALSE },
        { -1, 0, 32, 32, FALSE },
        { 0, -1, 32, 32, FALSE },
        { -8, 0, 8, 8, FALSE },
        { 0, -8, 8, 8, FALSE },
        { -0x10000000, 0, 32, 32, FALSE },
        { 0, -0x1000000, 32, 32, FALSE },
        { MAXLONG - 15, 0, 32, 32, FALSE },
        { 0, MAXLONG - 15, 32, 32, FALSE },
        { MAXLONG, MAXLONG, 32, 32, FALSE },
        { MINLONG, 0, 32, 32, FALSE },
        { 0, MINLONG, 32, 32, FALSE },
        { 0, 0, -8, 8, TRUE },
        { 0, 0, 0, 0, TRUE },
        { 100, 0, 0, 0, TRUE },
    };
    HDC hdcDst, hdcSrc;
    HBITMAP hbmDst, hbmSrc, hbmMsk;
    BYTE ajMask[64 * 8];
    ULONG i;
    BOOL ret;

    FillMemory(ajMask, sizeof(ajMask), 0xFF);
    hdcDst = CreateCompatibleDC(NULL);
    hdcSrc = CreateCompatibleDC(NULL);
    hbmDst = CreateBitmap(64, 64, 1, 32, NULL);
    hbmSrc = CreateBitmap(64, 64, 1, 32, NULL);
    hbmMsk = CreateBitmap(64, 64, 1, 1, ajMask);
    ok(hbmDst && hbmSrc && hbmMsk, "CreateBitmap failed\n");
    hbmDst = SelectObject(hdcDst, hbmDst);
    hbmSrc = SelectObject(hdcSrc, hbmSrc);

    for (i = 0; i < _countof(Tests); i++)
    {
        SetLastError(0xDEADBEEF);
        ret = MaskBlt(hdcDst, 0, 0, Tests[i].cx, Tests[i].cy, hdcSrc, 0, 0, hbmMsk, Tests[i].x, Tests[i].y,
                      MAKEROP4(WHITENESS, SRCCOPY));
        ok(ret == Tests[i].Result, "%ld,%ld %ldx%ld: returned %d\n",
           Tests[i].x, Tests[i].y, Tests[i].cx, Tests[i].cy, ret);
        ok(GetLastError() == (Tests[i].Result ? 0xDEADBEEF : ERROR_INVALID_PARAMETER), "%ld,%ld %ldx%ld: error %lu\n",
           Tests[i].x, Tests[i].y, Tests[i].cx, Tests[i].cy, GetLastError());
    }

    DeleteObject(SelectObject(hdcDst, hbmDst));
    DeleteObject(SelectObject(hdcSrc, hbmSrc));
    DeleteObject(hbmMsk);
    DeleteDC(hdcDst);
    DeleteDC(hdcSrc);
}

START_TEST(MaskBlt)
{
    ok(GdiToolsInit(), "GdiToolsInit failed\n");

    Test_MaskBlt_1bpp();
    Test_MaskBlt_16bpp();
    Test_MaskBlt_32bpp();
    Test_MaskBlt_Brush();
    Test_MaskBlt_DefaultBitmap();
    Test_MaskBlt_MaskOrigin();
}
