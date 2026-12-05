/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests StretchDIBits with coordinates and extents at the limits of the device space
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(StretchDIBitsLimits)
{
    static const struct
    {
        int xDest, yDest, cxDest, cyDest;
        int xSrc, ySrc, cxSrc, cySrc;
        int ret;
        BOOL todo;
    } tests[] =
    {
        { -2132278524, 0, -1295743626, 10, 0, 0, 2, 2, 0 },
        { INT_MAX, 0, 10, 10, 0, 0, 2, 2, 2 },
        { INT_MAX, INT_MAX, INT_MAX, INT_MAX, 0, 0, 2, 2, 2 },
        { INT_MIN, INT_MIN, -10, -10, 0, 0, 2, 2, 2 },
        { INT_MIN, INT_MIN, INT_MIN, INT_MIN, 0, 0, 2, 2, 2 },
        { 0, 0, INT_MAX, INT_MAX, 0, 0, 2, 2, 0 },
        { 0, 0, INT_MIN, INT_MIN, 0, 0, 2, 2, 0 },
        { -10, -10, INT_MAX, INT_MAX, 0, 0, 2, 2, 0 },
        { 0, 0, 4, 4, INT_MAX, 0, 2, 2, 0 },
        { 0, 0, 4, 4, INT_MAX, INT_MAX, INT_MAX, INT_MAX, 0 },
        { 0, 0, 4, 4, INT_MIN, INT_MIN, INT_MIN, INT_MIN, 0 },
        { 0, 0, 4, 4, -2132278524, 0, -1295743626, 10, 2 },
        { 0, 0, 4, 4, 0, 0, INT_MAX, INT_MAX, 0 },
        { 0, 0, 4, 4, 0, 0, INT_MIN, INT_MIN, 2 },
        { 134217727, 0, 4, 4, 0, 0, 2, 2, 2 },
        { 134217728, 0, 4, 4, 0, 0, 2, 2, 2 },
        { -134217728, 0, 4, 4, 0, 0, 2, 2, 2 },
        { -134217729, 0, 4, 4, 0, 0, 2, 2, 2 },
        { 0, 0, 128000000, 4, 0, 0, 2, 2, 0 },
        { 0, 0, -128000000, 4, 0, 0, 2, 2, 0 },
        { 0, 0, 4, 128000000, 0, 0, 2, 2, 0 },
        { 0, 0, 4, 4, 0, 0, 134217727, 2, 0 },
        { 0, 0, 4, 4, 134217728, 0, 2, 2, 0 },
        { 0, 0, 4, 4, -134217729, 0, 2, 2, 0 },
        { 134217728, 0, -1073741824, 4, 0, 0, 2, 2, 0 },
        { 134217728, 0, 1073741824, 4, 0, 0, 2, 2, 2 },
        { 2147483646, 0, 128000000, 4, 0, 0, 2, 2, 0 },
        { -10, 0, -128000000, 4, 0, 0, 2, 2, 2 },
        { INT_MIN, 0, INT_MAX, 4, 0, 0, 2, 2, 2 },
        { INT_MIN, 0, -128000000, 4, 0, 0, 2, 2, 0 },
        { 0, 0, 4, 4, -10, 0, 10, 2, 0 },
        { 0, 0, 4, 4, 0, 0, -10, 2, 2 },
    };
    BITMAPINFO bmiTarget = { { sizeof(BITMAPINFOHEADER), 16, -16, 1, 32, BI_RGB } };
    BITMAPINFO bmiSource = { { sizeof(BITMAPINFOHEADER), 2, 2, 1, 32, BI_RGB } };
    ULONG bits[4] = { 0x00010101, 0x00020202, 0x00030303, 0x00040404 };
    HDC hdc = CreateCompatibleDC(NULL);
    HBITMAP hbm, hbmOld;
    ULONG *target;
    UINT i, j, changed;
    DWORD error;
    int ret;

    hbm = CreateDIBSection(hdc, &bmiTarget, DIB_RGB_COLORS, (PVOID *)&target, NULL, 0);
    ok(hbm != NULL, "CreateDIBSection failed\n");
    if (hbm == NULL)
    {
        DeleteDC(hdc);
        return;
    }
    hbmOld = SelectObject(hdc, hbm);

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        for (j = 0; j < 256; j++)
            target[j] = 0x00111111;

        SetLastError(0xdeadbeef);
        ret = StretchDIBits(hdc, tests[i].xDest, tests[i].yDest, tests[i].cxDest, tests[i].cyDest,
                            tests[i].xSrc, tests[i].ySrc, tests[i].cxSrc, tests[i].cySrc,
                            bits, &bmiSource, DIB_RGB_COLORS, SRCCOPY);
        error = GetLastError();
        for (j = 0, changed = 0; j < 256; j++)
        {
            if (target[j] != 0x00111111)
                changed++;
        }

        todo_ros_if(tests[i].todo)
        ok(ret == tests[i].ret, "%u: StretchDIBits returned %d\n", i, ret);
        ok(error == 0xdeadbeef, "%u: last error is %lu\n", i, error);
        ok(changed == 0, "%u: %u pixels were drawn\n", i, changed);
    }

    ret = StretchDIBits(hdc, 0, 0, 127999999, 4, 0, 0, 2, 2, bits, &bmiSource, DIB_RGB_COLORS, SRCCOPY);
    ok(ret == 2, "StretchDIBits returned %d below the extent limit\n", ret);

    SelectObject(hdc, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}
