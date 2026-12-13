/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which notifications a dropped combo box sends when it closes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

#define MAX_CODES 16

typedef enum _CLOSE_MODE
{
    CloseClickOutside,
    CloseClickOutsideSameSelection,
    CloseClickOutsideRestoredSelection,
    CloseHide,
    CloseClickItem1,
    CloseClickItem0
} CLOSE_MODE;

typedef struct _CLOSE_CASE
{
    PCSTR Name;
    DWORD Style;
    CLOSE_MODE Mode;
    INT Codes[MAX_CODES];
    INT CodeCount;
    LRESULT Dropped;
    LRESULT Selection;
} CLOSE_CASE;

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
TestClose(HWND Parent, PCSTR Context, const CLOSE_CASE *Case)
{
    COMBOBOXINFO Info = { sizeof(Info) };
    LPARAM Point;
    HWND Combo;
    INT i;

    Combo = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | Case->Style,
                            10, 10, 120, 100, Parent, (HMENU)100, NULL, NULL);
    ok(Combo != NULL, "%s %s: CreateWindowExW failed: %lu\n", Context, Case->Name, GetLastError());
    if (!Combo)
        return;
    SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"one");
    SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"two");
    SendMessageW(Combo, CB_SETCURSEL, 0, 0);
    ok(GetComboBoxInfo(Combo, &Info), "%s %s: GetComboBoxInfo failed\n", Context, Case->Name);

    CodeCount = 0;
    SendMessageW(Combo, CB_SHOWDROPDOWN, TRUE, 0);
    switch (Case->Mode)
    {
    case CloseClickOutside:
    case CloseClickOutsideSameSelection:
    case CloseClickOutsideRestoredSelection:
        if (Case->Mode != CloseClickOutsideSameSelection)
            SendMessageW(Combo, CB_SETCURSEL, 1, 0);
        if (Case->Mode == CloseClickOutsideRestoredSelection)
            SendMessageW(Combo, CB_SETCURSEL, 0, 0);
        SendMessageW(Combo, WM_LBUTTONDOWN, 0, -1);
        SendMessageW(Combo, WM_LBUTTONUP, 0, -1);
        break;
    case CloseHide:
        SendMessageW(Combo, CB_SETCURSEL, 1, 0);
        SendMessageW(Combo, CB_SHOWDROPDOWN, FALSE, 0);
        break;
    case CloseClickItem1:
    case CloseClickItem0:
        Point = MAKELPARAM(5, (Case->Mode == CloseClickItem1 ? 1 : 0) *
                              SendMessageW(Info.hwndList, LB_GETITEMHEIGHT, 0, 0) + 2);
        SendMessageW(Info.hwndList, WM_MOUSEMOVE, 0, Point);
        SendMessageW(Info.hwndList, WM_LBUTTONDOWN, MK_LBUTTON, Point);
        SendMessageW(Info.hwndList, WM_LBUTTONUP, 0, Point);
        break;
    }
    ok(CodeCount == Case->CodeCount, "%s %s: got %d notifications, expected %d\n",
       Context, Case->Name, CodeCount, Case->CodeCount);
    for (i = 0; i < CodeCount && i < Case->CodeCount; i++)
        ok(Codes[i] == Case->Codes[i], "%s %s: notification %d is %d, expected %d\n",
           Context, Case->Name, i, Codes[i], Case->Codes[i]);
    ok(SendMessageW(Combo, CB_GETDROPPEDSTATE, 0, 0) == Case->Dropped, "%s %s: wrong dropped state\n",
       Context, Case->Name);
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == Case->Selection, "%s %s: wrong selection\n",
       Context, Case->Name);
    if (GetCapture() == Info.hwndList)
        ReleaseCapture();
    DestroyWindow(Combo);
}

static const CLOSE_CASE V6Cases[] =
{
    { "drop list", CBS_DROPDOWNLIST, CloseClickOutside,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP }, 4, FALSE, 1 },
    { "drop down", CBS_DROPDOWN, CloseClickOutside,
      { CBN_DROPDOWN, CBN_SETFOCUS }, 2, TRUE, 1 },
    { "drop list hide", CBS_DROPDOWNLIST, CloseHide,
      { CBN_DROPDOWN, CBN_SELENDCANCEL, CBN_CLOSEUP }, 3, FALSE, 1 },
    { "drop down hide", CBS_DROPDOWN, CloseHide,
      { CBN_DROPDOWN, CBN_SELENDCANCEL, CBN_CLOSEUP }, 3, FALSE, 1 },
    { "drop list item", CBS_DROPDOWNLIST, CloseClickItem1,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP, CBN_SELCHANGE }, 5, FALSE, 1 },
};

static const CLOSE_CASE V5Cases[] =
{
    { "drop list", CBS_DROPDOWNLIST, CloseClickOutside,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_SELENDOK, CBN_CLOSEUP, CBN_SELCHANGE }, 6, FALSE, 1 },
    { "drop list same", CBS_DROPDOWNLIST, CloseClickOutsideSameSelection,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP }, 4, FALSE, 0 },
    { "drop list restored", CBS_DROPDOWNLIST, CloseClickOutsideRestoredSelection,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP }, 4, FALSE, 0 },
    { "drop down", CBS_DROPDOWN, CloseClickOutside,
      { CBN_DROPDOWN, CBN_SETFOCUS }, 2, TRUE, 1 },
    { "drop list hide", CBS_DROPDOWNLIST, CloseHide,
      { CBN_DROPDOWN, CBN_SELENDCANCEL, CBN_CLOSEUP }, 3, FALSE, 0 },
    { "drop down hide", CBS_DROPDOWN, CloseHide,
      { CBN_DROPDOWN, CBN_SELENDCANCEL, CBN_CLOSEUP }, 3, FALSE, 0 },
    { "drop list item", CBS_DROPDOWNLIST, CloseClickItem1,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP, CBN_SELCHANGE }, 5, FALSE, 1 },
    { "drop list same item", CBS_DROPDOWNLIST, CloseClickItem0,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP, CBN_SELCHANGE }, 5, FALSE, 0 },
    { "drop down item", CBS_DROPDOWN, CloseClickItem1,
      { CBN_DROPDOWN, CBN_SETFOCUS, CBN_SELENDOK, CBN_CLOSEUP, CBN_SELCHANGE }, 5, FALSE, 1 },
};

START_TEST(ComboCloseSelect)
{
    ACTCTXW ActCtxInfo = { sizeof(ActCtxInfo) };
    WCHAR Path[MAX_PATH], *Separator;
    WNDCLASSW Class = { 0 };
    ULONG_PTR Cookie;
    HANDLE ActCtx;
    HWND Parent;
    UINT i;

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
    for (i = 0; i < ARRAYSIZE(V6Cases); i++)
        TestClose(Parent, "v6", &V6Cases[i]);

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    ActCtxInfo.lpSource = Path;
    ActCtx = CreateActCtxW(&ActCtxInfo);
    if (ActCtx == INVALID_HANDLE_VALUE)
    {
        skip("comctl32v5.manifest is not next to the test\n");
    }
    else
    {
        ok(ActivateActCtx(ActCtx, &Cookie), "ActivateActCtx failed: %lu\n", GetLastError());
        for (i = 0; i < ARRAYSIZE(V5Cases); i++)
            TestClose(Parent, "v5", &V5Cases[i]);
        DeactivateActCtx(0, Cookie);
        ReleaseActCtx(ActCtx);
    }
    DestroyWindow(Parent);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
