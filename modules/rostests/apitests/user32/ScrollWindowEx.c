/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for ScrollWindowEx
 * PROGRAMMERS:     Timo Kreuzer
 *                  Katayama Hirofumi MZ
 */

#include "precomp.h"

static void
CheckRestrictedScroll(HWND hWnd, const HWND *Windows, UINT Flags)
{
    static const RECT rcScroll = { 0, 0, 40, 40 };
    RECT rcBefore[4], rcAfter;
    INT i, dx, dy;

    for (i = 0; i < 4; i++)
    {
        if (!GetWindowRect(Windows[i], &rcBefore[i]))
        {
            ok(FALSE, "Flags 0x%x, window %d: GetWindowRect failed.\n", Flags, i);
            return;
        }
    }

    ok(ScrollWindowEx(hWnd, 3, 4, &rcScroll, NULL, NULL, NULL, Flags) != ERROR, "Flags 0x%x: ScrollWindowEx failed.\n", Flags);

    for (i = 0; i < 4; i++)
    {
        dx = (Flags & SW_SCROLLCHILDREN) && i < 2 ? 3 : 0;
        dy = (Flags & SW_SCROLLCHILDREN) && i < 2 ? 4 : 0;
        if (!GetWindowRect(Windows[i], &rcAfter))
        {
            ok(FALSE, "Flags 0x%x, window %d: GetWindowRect failed.\n", Flags, i);
            continue;
        }
        ok(rcAfter.left == rcBefore[i].left + dx, "Flags 0x%x, window %d: left moved by %ld, expected %d.\n",
           Flags, i, rcAfter.left - rcBefore[i].left, dx);
        ok(rcAfter.top == rcBefore[i].top + dy, "Flags 0x%x, window %d: top moved by %ld, expected %d.\n",
           Flags, i, rcAfter.top - rcBefore[i].top, dy);
    }
}

void
Test_ScrollWindowEx()
{
    HWND hWnd, hChild1, hChild2, hGrandChild, hSibling, hSiblingChild;
    HWND Windows[4];
    HDC hdc = NULL;
    HRGN hrgn;
    int Result;
    RECT rc, rcChild1, rcChild2, rcBefore, rcAfter, rcUpdate;
    POINT ptOrigin;
    INT x1, y1, x2, y2, dx, dy;
    DWORD style;

    /* Create a window */
    style = WS_POPUP | SS_WHITERECT | WS_VISIBLE;
    hWnd = CreateWindowW(L"STATIC", L"TestWindow", style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, 0, 0);
    ok(hWnd != NULL, "hWnd was NULL.\n");
    UpdateWindow(hWnd);

    /* Assert that no update region is there */
    hrgn = CreateRectRgn(0, 0, 0, 0);
    Result = GetUpdateRgn(hWnd, hrgn, FALSE);
    ok(Result == NULLREGION, "Result = %d\n", Result);

    Result = ScrollWindowEx(hWnd, 20, 0, NULL, NULL, NULL, NULL, 0);
    ok(Result == SIMPLEREGION, "Result = %d\n", Result);
    Result = GetUpdateRgn(hWnd, hrgn, FALSE);
    ok(Result == NULLREGION, "Result = %d\n", Result);

    Result = ScrollWindowEx(hWnd, 20, 0, NULL, NULL, NULL, NULL, SW_INVALIDATE);
    ok(Result == SIMPLEREGION, "Result = %d\n", Result);
    Result = GetUpdateRgn(hWnd, hrgn, FALSE);
    ok(Result == SIMPLEREGION, "Result = %d\n", Result);
    UpdateWindow(hWnd);

    // test invalid update region
    DeleteObject(hrgn);
    Result = ScrollWindowEx(hWnd, 20, 0, NULL, NULL, hrgn, NULL, SW_INVALIDATE);
    ok(Result == ERROR, "Result = %d\n", Result);
    hrgn = CreateRectRgn(0, 0, 0, 0);
    UpdateWindow(hWnd);

    // Test invalid updaterect pointer
    Result = ScrollWindowEx(hWnd, 20, 0, NULL, NULL, NULL, (LPRECT)1, SW_INVALIDATE);
    ok(Result == ERROR, "Result = %d\n", Result);
    Result = GetUpdateRgn(hWnd, hrgn, FALSE);
    ok(Result == SIMPLEREGION, "Result = %d\n", Result);

    /* create child window 1 */
    x1 = 1;
    y1 = 3;
    style = WS_CHILD | WS_VISIBLE | SS_BLACKRECT;
    hChild1 = CreateWindowW(L"STATIC", L"Child1", style, x1, y1, 10, 10, hWnd, NULL, 0, 0);
    ok(hChild1 != NULL, "hChild1 was NULL.\n");
    UpdateWindow(hChild1);

    /* create child window 2 */
    x2 = 5;
    y2 = 7;
    style = WS_CHILD | WS_VISIBLE | SS_WHITERECT;
    hChild2 = CreateWindowW(L"STATIC", L"Child2", style, x2, y2, 10, 10, hWnd, NULL, 0, 0);
    ok(hChild2 != NULL, "hChild2 was NULL.\n");
    UpdateWindow(hChild2);

    /* scroll with child windows */
    dx = 3;
    dy = 8;
    ScrollWindowEx(hWnd, dx, dy, NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN);
    UpdateWindow(hWnd);

    /* check the positions */
    GetWindowRect(hWnd, &rc);
    GetWindowRect(hChild1, &rcChild1);
    GetWindowRect(hChild2, &rcChild2);
    ok_long(rcChild1.left - rc.left, x1 + dx);
    ok_long(rcChild2.left - rc.left, x2 + dx);
    ok_long(rcChild1.top - rc.top, y1 + dy);
    ok_long(rcChild2.top - rc.top, y2 + dy);

    /* update */
    x1 += dx;
    y1 += dy;
    x2 += dx;
    y2 += dy;

    /* scroll with child windows */
    dx = 9;
    dy = -2;
    ScrollWindowEx(hWnd, dx, dy, NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN);
    UpdateWindow(hWnd);

    /* check the positions */
    GetWindowRect(hWnd, &rc);
    GetWindowRect(hChild1, &rcChild1);
    GetWindowRect(hChild2, &rcChild2);
    ok_long(rcChild1.left - rc.left, x1 + dx);
    ok_long(rcChild2.left - rc.left, x2 + dx);
    ok_long(rcChild1.top - rc.top, y1 + dy);
    ok_long(rcChild2.top - rc.top, y2 + dy);

    /* create a window inside child window 1 */
    style = WS_CHILD | WS_VISIBLE | SS_WHITERECT;
    hGrandChild = CreateWindowW(L"STATIC", L"GrandChild", style, 0, 0, 10, 10, hChild1, NULL, 0, 0);
    ok(hGrandChild != NULL, "hGrandChild was NULL.\n");
    if (!hGrandChild)
        goto Cleanup;
    UpdateWindow(hGrandChild);
    hdc = GetDC(hGrandChild);
    ok(hdc != NULL, "hdc was NULL.\n");
    if (!hdc)
        goto Cleanup;

    /* scroll while both have something to paint */
    InvalidateRect(hChild1, NULL, FALSE);
    InvalidateRect(hGrandChild, NULL, FALSE);
    Result = GetWindowRect(hGrandChild, &rcBefore);
    ok(Result, "GetWindowRect failed.\n");
    if (!Result)
        goto Cleanup;
    dy = 8;
    ScrollWindowEx(hWnd, 0, dy, NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN);

    /* check the position, the DC and the update regions */
    Result = GetWindowRect(hGrandChild, &rcAfter);
    ok(Result, "GetWindowRect failed.\n");
    if (!Result)
        goto Cleanup;
    ok_long(rcAfter.left, rcBefore.left);
    ok_long(rcAfter.top, rcBefore.top + dy);
    Result = GetDCOrgEx(hdc, &ptOrigin);
    ok(Result, "GetDCOrgEx failed.\n");
    if (!Result)
        goto Cleanup;
    ok_long(ptOrigin.y, rcBefore.top + dy);
    Result = GetUpdateRect(hChild1, &rcUpdate, FALSE);
    ok(Result, "hChild1 has nothing to paint.\n");
    if (!Result)
        goto Cleanup;
    ok_long(rcUpdate.top, 0);
    ok_long(rcUpdate.bottom, 10);
    Result = GetUpdateRect(hGrandChild, &rcUpdate, FALSE);
    ok(Result, "hGrandChild has nothing to paint.\n");
    if (!Result)
        goto Cleanup;
    ok_long(rcUpdate.top, 0);
    ok_long(rcUpdate.bottom, 10);

    hSibling = CreateWindowW(L"STATIC", L"Sibling", style, 60, 60, 10, 10, hWnd, NULL, 0, 0);
    ok(hSibling != NULL, "hSibling was NULL.\n");
    if (!hSibling)
        goto Cleanup;
    hSiblingChild = CreateWindowW(L"STATIC", L"SiblingChild", style, 0, 0, 10, 10, hSibling, NULL, 0, 0);
    ok(hSiblingChild != NULL, "hSiblingChild was NULL.\n");
    if (!hSiblingChild)
        goto Cleanup;

    Windows[0] = hChild1;
    Windows[1] = hGrandChild;
    Windows[2] = hSibling;
    Windows[3] = hSiblingChild;
    CheckRestrictedScroll(hWnd, Windows, SW_SCROLLCHILDREN);
    CheckRestrictedScroll(hWnd, Windows, 0);

Cleanup:
    if (hdc)
        ReleaseDC(hGrandChild, hdc);
    DestroyWindow(hChild1);
    DestroyWindow(hChild2);
    DeleteObject(hrgn);
    DestroyWindow(hWnd);
}

START_TEST(ScrollWindowEx)
{
    Test_ScrollWindowEx();
}
