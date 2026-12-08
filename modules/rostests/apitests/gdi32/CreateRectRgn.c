/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for CreateRectRgn
 * PROGRAMMERS:     Timo Kreuzer
 */

#include "precomp.h"

static void
CheckRegion(INT left, INT top, INT right, INT bottom,
            INT iType, LONG lLeft, LONG lTop, LONG lRight, LONG lBottom)
{
    HRGN hrgn;
    RECT rc;

    SetLastError(0xdeadbeef);
    hrgn = CreateRectRgn(left, top, right, bottom);
    ok(hrgn != NULL, "(%d,%d,%d,%d): no region\n", left, top, right, bottom);
    ok(GetLastError() == 0xdeadbeef, "(%d,%d,%d,%d): last error %lu\n", left, top, right, bottom, GetLastError());
    if (!hrgn)
        return;
    SetRect(&rc, -1, -1, -1, -1);
    ok(GetRgnBox(hrgn, &rc) == iType, "(%d,%d,%d,%d): wrong region type\n", left, top, right, bottom);
    ok(rc.left == lLeft && rc.top == lTop && rc.right == lRight && rc.bottom == lBottom,
       "(%d,%d,%d,%d): box %ld,%ld,%ld,%ld\n", left, top, right, bottom, rc.left, rc.top, rc.right, rc.bottom);
    DeleteObject(hrgn);
}

static void
CheckRejected(INT left, INT top, INT right, INT bottom)
{
    HRGN hrgn;

    SetLastError(0xdeadbeef);
    hrgn = CreateRectRgn(left, top, right, bottom);
    ok(hrgn == NULL, "(%d,%d,%d,%d): got %p\n", left, top, right, bottom, hrgn);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "(%d,%d,%d,%d): last error %lu\n", left, top, right, bottom, GetLastError());
    if (hrgn)
        DeleteObject(hrgn);
}

void Test_CreateRectRgn()
{
    CheckRegion(0, 0, 10, 20, SIMPLEREGION, 0, 0, 10, 20);
    CheckRegion(10, 20, 0, 0, SIMPLEREGION, 0, 0, 10, 20);
    CheckRegion(-5, -6, 7, 8, SIMPLEREGION, -5, -6, 7, 8);
    CheckRegion(0, 0, 0, 10, NULLREGION, 0, 0, 0, 0);
    CheckRegion(5, 5, 5, 5, NULLREGION, 0, 0, 0, 0);
    CheckRegion(0, 0, 0x7ffffff, 0x7ffffff, SIMPLEREGION, 0, 0, 0x7ffffff, 0x7ffffff);
    CheckRegion(-0x8000000, 0, 10, 10, SIMPLEREGION, -0x8000000, 0, 10, 10);

    CheckRejected(0, 0, 0x8000000, 10);
    CheckRejected(0x8000000, 0, 0x8000010, 10);
    CheckRejected(0, 0, 0x7fffffff, 10);
    CheckRejected(-0x7fffffff, 0, 10, 10);
}

START_TEST(CreateRectRgn)
{
    Test_CreateRectRgn();
}
