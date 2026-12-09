/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which notifications a dropped combo box sends when a click outside closes it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define MAX_CODES 16

static INT Codes[MAX_CODES];
static INT CodeCount;

static LRESULT CALLBACK
ParentProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WM_COMMAND && lParam && CodeCount < MAX_CODES)
        Codes[CodeCount++] = HIWORD(wParam);
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

static void
TestClose(HWND Parent, DWORD Style, PCSTR Context, const INT *Expected, INT ExpectedCount, LRESULT ExpectedDropped)
{
    HWND Combo;
    INT i;

    Combo = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | Style,
                            10, 10, 120, 100, Parent, (HMENU)100, NULL, NULL);
    ok(Combo != NULL, "%s: CreateWindowExW failed: %lu\n", Context, GetLastError());
    if (!Combo)
        return;
    SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"one");
    SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"two");
    SendMessageW(Combo, CB_SETCURSEL, 0, 0);

    CodeCount = 0;
    SendMessageW(Combo, CB_SHOWDROPDOWN, TRUE, 0);
    SendMessageW(Combo, CB_SETCURSEL, 1, 0);
    SendMessageW(Combo, WM_LBUTTONDOWN, 0, -1);
    SendMessageW(Combo, WM_LBUTTONUP, 0, -1);
    ok(CodeCount == ExpectedCount, "%s: got %d notifications, expected %d\n", Context, CodeCount, ExpectedCount);
    for (i = 0; i < CodeCount && i < ExpectedCount; i++)
        ok(Codes[i] == Expected[i], "%s: notification %d is %d, expected %d\n", Context, i, Codes[i], Expected[i]);
    ok(SendMessageW(Combo, CB_GETDROPPEDSTATE, 0, 0) == ExpectedDropped, "%s: wrong dropped state\n", Context);
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == 1, "%s: wrong selection\n", Context);
    DestroyWindow(Combo);
}

START_TEST(ComboCloseSelect)
{
    static const INT DropListCodes[] = { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP };
    static const INT DropDownCodes[] = { CBN_DROPDOWN, CBN_SETFOCUS };
    WNDCLASSW Class = { 0 };
    HWND Parent;

    InitCommonControls();

    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = L"ComboCloseSelectParent";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             0, 0, 300, 300, NULL, NULL, Class.hInstance, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Parent)
        return;
    TestClose(Parent, CBS_DROPDOWNLIST, "drop list", DropListCodes, ARRAYSIZE(DropListCodes), FALSE);
    TestClose(Parent, CBS_DROPDOWN, "drop down", DropDownCodes, ARRAYSIZE(DropDownCodes), TRUE);
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
