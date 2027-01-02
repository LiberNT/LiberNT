/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The owner of a tab control gets only the extra data the control was told to keep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wine/test.h"
#include <windows.h>
#include <commctrl.h>

static ULONG_PTR ItemData;
static UINT Drawn;

static LRESULT CALLBACK
ParentProc(HWND Window, UINT Message, WPARAM First, LPARAM Second)
{
    if (Message == WM_DRAWITEM)
    {
        ItemData = ((DRAWITEMSTRUCT *)Second)->itemData;
        Drawn++;
        return TRUE;
    }
    return DefWindowProcW(Window, Message, First, Second);
}

static void
Check(HWND Parent, INT Size)
{
    BYTE Item[FIELD_OFFSET(TCITEMW, lParam) + 2 * sizeof(LPARAM)] = { 0 }, Expected[sizeof(ULONG_PTR)] = { 0 };
    BYTE *Extra = Item + FIELD_OFFSET(TCITEMW, lParam);
    TCITEMW Read = { TCIF_PARAM };
    LRESULT Result;
    HWND Tab;
    INT Index;

    ((TCITEMHEADERW *)Item)->mask = TCIF_PARAM;
    memset(Extra, 0xff, 2 * sizeof(LPARAM));
    for (Index = 0; Index < Size; Index++)
    {
        Extra[Index] = 0xa0 + Index;
        if (Index < 4)
            Expected[Index] = Extra[Index];
    }

    Tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | TCS_FIXEDWIDTH | TCS_OWNERDRAWFIXED |
                          TCS_FOCUSNEVER, 0, 0, 200, 80, Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Tab != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Tab)
        return;

    Result = SendMessageW(Tab, TCM_SETITEMEXTRA, Size, 0);
    ok(Result == TRUE, "%d bytes: TCM_SETITEMEXTRA returned %Id\n", Size, (ptrdiff_t)Result);
    Result = SendMessageW(Tab, TCM_INSERTITEMW, 0, (LPARAM)Item);
    ok(Result == 0, "%d bytes: TCM_INSERTITEMW returned %Id\n", Size, (ptrdiff_t)Result);

    Drawn = 0;
    ItemData = 0x55555555;
    RedrawWindow(Tab, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    ok(Drawn != 0, "%d bytes: the tab was not drawn\n", Size);
    ok(!memcmp(&ItemData, Expected, sizeof(ItemData)), "%d bytes: the owner got %#Ix\n", Size, (size_t)ItemData);

    Read.lParam = -1;
    Result = SendMessageW(Tab, TCM_GETITEMW, 0, (LPARAM)&Read);
    ok(Result == TRUE, "%d bytes: TCM_GETITEMW returned %Id\n", Size, (ptrdiff_t)Result);
    ok(!memcmp(&Read.lParam, Extra, sizeof(Read.lParam)), "%d bytes: TCM_GETITEMW gave %#Ix\n", Size, (size_t)Read.lParam);
    DestroyWindow(Tab);
}

START_TEST(TabItemExtra)
{
    static const INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_TAB_CLASSES };
    WNDCLASSW Class = { 0 };
    HWND Parent;
    INT Size;

    InitCommonControlsEx(&Controls);
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TabItemExtraParent";
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    Parent = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, 240, 120, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (Parent)
    {
        for (Size = 0; Size <= (INT)sizeof(LPARAM); Size++)
            Check(Parent, Size);
        DestroyWindow(Parent);
    }
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
