/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the units GetUpdateRect reports through the mapping mode of a window's own DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static void
TestClassStyle(UINT Style, LPCWSTR Name, BOOL Logical)
{
    RECT Invalid = { 10, 20, 50, 60 };
    WNDCLASSW Class = { 0 };
    RECT Rect;
    HWND hWnd;
    BOOL Ret;
    HDC hdc;

    Class.style = Style;
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = Name;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW of %ls failed: %lu\n", Name, GetLastError());
    hWnd = CreateWindowExW(0, Name, L"Update", WS_POPUP | WS_VISIBLE, 100, 100, 200, 200, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowExW of %ls failed: %lu\n", Name, GetLastError());
    if (hWnd == NULL)
    {
        UnregisterClassW(Name, GetModuleHandleW(NULL));
        return;
    }

    hdc = GetDC(hWnd);
    ok(hdc != NULL, "GetDC of %ls failed: %lu\n", Name, GetLastError());
    SetMapMode(hdc, MM_ANISOTROPIC);
    SetWindowExtEx(hdc, 1, 1, NULL);
    SetViewportExtEx(hdc, 2, 2, NULL);
    ReleaseDC(hWnd, hdc);

    ValidateRect(hWnd, NULL);
    InvalidateRect(hWnd, &Invalid, FALSE);
    SetRectEmpty(&Rect);
    Ret = GetUpdateRect(hWnd, &Rect, FALSE);
    ok(Ret, "GetUpdateRect of %ls found no update region\n", Name);
    if (Logical)
        ok(Rect.left == 5 && Rect.top == 10 && Rect.right == 25 && Rect.bottom == 30,
           "GetUpdateRect of %ls gave %s instead of the logical rectangle\n", Name, wine_dbgstr_rect(&Rect));
    else
        ok(EqualRect(&Rect, &Invalid), "GetUpdateRect of %ls gave %s instead of the client rectangle\n", Name,
           wine_dbgstr_rect(&Rect));

    hdc = GetDC(hWnd);
    SetMapMode(hdc, MM_TEXT);
    ReleaseDC(hWnd, hdc);
    SetRectEmpty(&Rect);
    Ret = GetUpdateRect(hWnd, &Rect, FALSE);
    ok(Ret, "GetUpdateRect of %ls in MM_TEXT found no update region\n", Name);
    ok(EqualRect(&Rect, &Invalid), "GetUpdateRect of %ls in MM_TEXT gave %s\n", Name, wine_dbgstr_rect(&Rect));

    ValidateRect(hWnd, NULL);
    SetRect(&Rect, 1, 2, 3, 4);
    Ret = GetUpdateRect(hWnd, &Rect, FALSE);
    ok(!Ret, "GetUpdateRect of %ls found an update region after ValidateRect\n", Name);
    ok(IsRectEmpty(&Rect) && Rect.left == 0 && Rect.top == 0,
       "GetUpdateRect of %ls without an update region gave %s\n", Name, wine_dbgstr_rect(&Rect));

    DestroyWindow(hWnd);
    UnregisterClassW(Name, GetModuleHandleW(NULL));
}

START_TEST(UpdateRectMapping)
{
    TestClassStyle(CS_OWNDC, L"UpdateRectOwnDc", TRUE);
    TestClassStyle(CS_CLASSDC, L"UpdateRectClassDc", TRUE);
    TestClassStyle(0, L"UpdateRectCacheDc", FALSE);
}
