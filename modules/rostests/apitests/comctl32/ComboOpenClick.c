/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that the click that opens a combo box list does not select an item
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>

typedef struct _OPEN_CASE
{
    PCSTR Name;
    DWORD Style;
    INT Items;
    BOOL Covered;
    BOOL Drag;
} OPEN_CASE;

static const OPEN_CASE Cases[] =
{
    { "click", CBS_DROPDOWNLIST, 6, FALSE, FALSE },
    { "drag", CBS_DROPDOWNLIST, 6, FALSE, TRUE },
    { "click under the list", CBS_DROPDOWNLIST, 200, TRUE, FALSE },
    { "drag under the list", CBS_DROPDOWNLIST, 200, TRUE, TRUE },
    { "drop down drag", CBS_DROPDOWN, 6, FALSE, TRUE },
};

static
VOID
SendMouse(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ POINT Point)
{
    ScreenToClient(Window, &Point);
    SendMessageW(Window, Message, Message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(Point.x, Point.y));
}

static
VOID
TestOpen(
    _In_ HWND Parent,
    _In_ PCSTR Context,
    _In_ BOOL Tracks,
    _In_ const OPEN_CASE *Case)
{
    COMBOBOXINFO Info = { sizeof(Info) };
    LRESULT Selection, Before = Case->Items / 2, Item;
    WCHAR Text[16];
    HWND Combo, Target;
    POINT Click, Point;
    RECT Rect;
    BOOL Selects = Tracks && (Case->Covered || Case->Drag);
    INT i;

    Combo = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | Case->Style,
                            10, 10, 200, Case->Covered ? 2 * GetSystemMetrics(SM_CYSCREEN) : 300,
                            Parent, NULL, NULL, NULL);
    ok(Combo != NULL, "%s %s: CreateWindowExW failed: %lu\n", Context, Case->Name, GetLastError());
    if (!Combo)
        return;
    for (i = 0; i < Case->Items; i++)
    {
        wsprintfW(Text, L"item %d", i);
        SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Text);
    }
    SendMessageW(Combo, CB_SETMINVISIBLE, Case->Items, 0);
    SendMessageW(Combo, CB_SETCURSEL, Before, 0);
    ok(GetComboBoxInfo(Combo, &Info), "%s %s: GetComboBoxInfo failed: %lu\n", Context, Case->Name, GetLastError());

    Click.x = Case->Style == CBS_DROPDOWN ? (Info.rcButton.left + Info.rcButton.right) / 2 : 30;
    Click.y = (Info.rcButton.top + Info.rcButton.bottom) / 2;
    ClientToScreen(Combo, &Click);
    SendMouse(Combo, WM_LBUTTONDOWN, Click);
    ok(SendMessageW(Combo, CB_GETDROPPEDSTATE, 0, 0) == TRUE, "%s %s: the press did not open the list\n",
       Context, Case->Name);
    GetWindowRect(Info.hwndList, &Rect);
    ok(PtInRect(&Rect, Click) == Case->Covered, "%s %s: the list at %ld-%ld and the click at %ld\n",
       Context, Case->Name, Rect.top, Rect.bottom, Click.y);

    Item = SendMessageW(Info.hwndList, LB_GETTOPINDEX, 0, 0) + 1;
    SendMessageW(Info.hwndList, LB_GETITEMRECT, Item, (LPARAM)&Rect);
    Point.x = 30;
    Point.y = (Rect.top + Rect.bottom) / 2;
    ClientToScreen(Info.hwndList, &Point);

    Target = GetCapture();
    ok(Target == Combo || Target == Info.hwndList, "%s %s: the capture is on %p\n", Context, Case->Name, Target);
    SendMouse(Target ? Target : Combo, WM_MOUSEMOVE, Click);
    if (Case->Drag)
    {
        Target = GetCapture();
        SendMouse(Target ? Target : Combo, WM_MOUSEMOVE, Point);
    }
    Target = GetCapture();
    SendMouse(Target ? Target : Combo, WM_LBUTTONUP, Case->Drag ? Point : Click);

    Selection = SendMessageW(Combo, CB_GETCURSEL, 0, 0);
    ok(SendMessageW(Combo, CB_GETDROPPEDSTATE, 0, 0) == !Selects, "%s %s: the list is %s after the release\n",
       Context, Case->Name, Selects ? "open" : "closed");
    if (!Selects)
        ok(Selection == Before, "%s %s: item %d is selected after the release, expected %d\n",
           Context, Case->Name, (INT)Selection, (INT)Before);
    else if (Case->Drag)
        ok(Selection == Item, "%s %s: item %d is selected after the release, expected %d\n",
           Context, Case->Name, (INT)Selection, (INT)Item);
    else
        ok(Selection != Before, "%s %s: the selection is still %d after the release\n",
           Context, Case->Name, (INT)Selection);

    if (!Selects)
    {
        SendMouse(Info.hwndList, WM_MOUSEMOVE, Point);
        SendMouse(Info.hwndList, WM_LBUTTONDOWN, Point);
        SendMouse(Info.hwndList, WM_LBUTTONUP, Point);
        Selection = SendMessageW(Combo, CB_GETCURSEL, 0, 0);
        ok(Selection == Item, "%s %s: item %d is selected after the second click, expected %d\n",
           Context, Case->Name, (INT)Selection, (INT)Item);
        ok(SendMessageW(Combo, CB_GETDROPPEDSTATE, 0, 0) == FALSE, "%s %s: the second click left the list open\n",
           Context, Case->Name);
    }
    ReleaseCapture();
    DestroyWindow(Combo);
}

START_TEST(ComboOpenClick)
{
    ACTCTXW ActCtxInfo = { sizeof(ActCtxInfo) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;
    HWND Parent;
    UINT i;

    InitCommonControls();
    SetCursorPos(0, 0);
    Parent = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"", WS_POPUP | WS_VISIBLE,
                             100, GetSystemMetrics(SM_CYSCREEN) / 2, 300, 60, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Parent)
        return;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
        TestOpen(Parent, "v6", FALSE, &Cases[i]);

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
        BOOL Activated = ActivateActCtx(ActCtx, &Cookie);

        ok(Activated, "ActivateActCtx failed: %lu\n", GetLastError());
        if (Activated)
        {
            for (i = 0; i < ARRAYSIZE(Cases); i++)
                TestOpen(Parent, "v5", TRUE, &Cases[i]);
            DeactivateActCtx(0, Cookie);
        }
        ReleaseActCtx(ActCtx);
    }
    DestroyWindow(Parent);
}
