/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DeleteObject on pens that are selected, swapped out and already deleted
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include "precomp.h"

START_TEST(PenDelete)
{
    LOGBRUSH Brush = { BS_SOLID, RGB(10, 20, 30), 0 };
    HPEN Old, PenA, PenB, Previous;
    HDC Dc;
    BOOL Ret;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    if (!Dc)
        return;

    PenA = CreatePen(PS_SOLID, 1, RGB(1, 2, 3));
    ok(PenA != NULL, "CreatePen failed\n");
    Old = SelectObject(Dc, PenA);
    ok(Old == GetStockObject(BLACK_PEN), "old pen %p\n", Old);

    PenB = ExtCreatePen(PS_GEOMETRIC | PS_ENDCAP_FLAT | PS_JOIN_ROUND | PS_SOLID, 2, &Brush, 0, NULL);
    ok(PenB != NULL, "ExtCreatePen failed\n");
    Previous = SelectObject(Dc, PenB);
    ok(Previous == PenA, "previous pen %p, expected %p\n", Previous, PenA);

    SetLastError(0xdeadbeef);
    Ret = DeleteObject(Previous);
    ok(Ret == TRUE, "first delete returned %d\n", Ret);
    ok(GetLastError() == 0xdeadbeef, "first delete error %lu\n", GetLastError());
    trace("deleted pen type %lu\n", GetObjectType(PenA));

    SetLastError(0xdeadbeef);
    Ret = DeleteObject(PenA);
    ok(Ret == FALSE, "second delete returned %d\n", Ret);
    ok(GetLastError() == 0xdeadbeef, "second delete error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = DeleteObject(PenB);
    ok(Ret == TRUE, "selected pen delete returned %d\n", Ret);
    ok(GetLastError() == 0xdeadbeef, "selected pen delete error %lu\n", GetLastError());
    Previous = SelectObject(Dc, Old);
    ok(Previous == PenB, "selected pen came back as %p, expected %p\n", Previous, PenB);
    SetLastError(0xdeadbeef);
    Ret = DeleteObject(PenB);
    ok(Ret == FALSE, "delete after deselect returned %d\n", Ret);
    ok(GetLastError() == 0xdeadbeef, "delete after deselect error %lu\n", GetLastError());

    PenA = CreatePen(PS_SOLID, 1, RGB(4, 5, 6));
    ok(PenA != NULL, "CreatePen failed\n");
    ok(DeleteObject(PenA), "delete failed\n");
    PenB = CreatePen(PS_SOLID, 1, RGB(7, 8, 9));
    ok(PenB != NULL, "CreatePen failed\n");
    trace("stale %p new %p same slot %d\n", PenA, PenB, LOWORD(PenA) == LOWORD(PenB));
    SetLastError(0xdeadbeef);
    Ret = DeleteObject(PenA);
    ok(Ret == FALSE, "stale delete returned %d\n", Ret);
    ok(GetLastError() == 0xdeadbeef, "stale delete error %lu\n", GetLastError());
    ok(GetObjectType(PenB) == OBJ_PEN, "new pen type %lu\n", GetObjectType(PenB));
    Previous = SelectObject(Dc, PenB);
    ok(Previous == Old, "select of the new pen returned %p\n", Previous);
    SelectObject(Dc, Old);
    ok(DeleteObject(PenB), "delete of the new pen failed\n");

    DeleteDC(Dc);
}
