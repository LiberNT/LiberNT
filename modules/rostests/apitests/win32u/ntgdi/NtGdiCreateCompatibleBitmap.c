/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for NtGdiCreateCompatibleBitmap
 * PROGRAMMERS:
 */

#include "../win32nt.h"

static void
CheckBitmap(HBITMAP hbm, LONG cx, LONG cy, WORD cBitsPixel)
{
    BITMAP bm;

    ok(hbm != NULL, "no bitmap\n");
    if (!hbm)
        return;
    ok_int(GetObjectW(hbm, sizeof(bm), &bm), sizeof(bm));
    ok_long(bm.bmWidth, cx);
    ok_long(bm.bmHeight, cy);
    ok_int(bm.bmBitsPixel, cBitsPixel);
    ok_int(bm.bmPlanes, 1);
    ok(hbm != GetStockObject(DEFAULT_BITMAP), "got the stock bitmap\n");
    ok(DeleteObject(hbm), "DeleteObject failed\n");
}

static void
CheckRejected(HDC hdc, INT cx, INT cy)
{
    HBITMAP hbm;

    SetLastError(0xdeadbeef);
    hbm = NtGdiCreateCompatibleBitmap(hdc, cx, cy);
    ok(hbm == NULL, "%d x %d: got %p\n", cx, cy, hbm);
    ok_err(ERROR_INVALID_PARAMETER);
    if (hbm)
        DeleteObject(hbm);
}

START_TEST(NtGdiCreateCompatibleBitmap)
{
    HDC hdcScreen, hdcMem;
    HBITMAP hbm;
    WORD cScreenBits;

    hdcScreen = GetDC(NULL);
    ok(hdcScreen != NULL, "GetDC failed\n");
    hdcMem = CreateCompatibleDC(NULL);
    ok(hdcMem != NULL, "CreateCompatibleDC failed\n");
    cScreenBits = (WORD)(GetDeviceCaps(hdcScreen, BITSPIXEL) * GetDeviceCaps(hdcScreen, PLANES));

    SetLastError(0xdeadbeef);
    hbm = NtGdiCreateCompatibleBitmap(hdcScreen, 10, 20);
    ok_err(0xdeadbeef);
    CheckBitmap(hbm, 10, 20, cScreenBits);

    SetLastError(0xdeadbeef);
    hbm = NtGdiCreateCompatibleBitmap(hdcMem, 10, 20);
    ok_err(0xdeadbeef);
    CheckBitmap(hbm, 10, 20, 1);

    SetLastError(0xdeadbeef);
    hbm = NtGdiCreateCompatibleBitmap(NULL, 10, 20);
    ok_err(0xdeadbeef);
    CheckBitmap(hbm, 10, 20, 1);

    CheckRejected(hdcMem, 0, 0);
    CheckRejected(hdcMem, 0, 5);
    CheckRejected(hdcMem, 5, 0);
    CheckRejected(hdcMem, -1, 5);
    CheckRejected(hdcMem, 5, -1);
    CheckRejected(hdcMem, 0x7fffffff, 1);
    CheckRejected(hdcScreen, 0x10000, 0x10000);

    SetLastError(0xdeadbeef);
    hbm = NtGdiCreateCompatibleBitmap((HDC)(ULONG_PTR)0x1234, 10, 20);
    ok(hbm == NULL, "got %p for an invalid DC\n", hbm);
    ok_err(0xdeadbeef);
    if (hbm)
        DeleteObject(hbm);

    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);
}
