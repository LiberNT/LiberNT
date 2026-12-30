/*
 * PROJECT:     ReactOS api tests
 * LICENSE:     LGPL-2.1-or-later
 * PURPOSE:     Tests for Shell_NotifyIconGetRect
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>

typedef HRESULT (WINAPI *SHELL_NOTIFYICONGETRECT)(const NOTIFYICONIDENTIFIER*, RECT*);

static const RECT g_SentinelRect = { 0x11111111, 0x22222222, 0x33333333, 0x44444444 };

static void
CheckRect(const RECT& Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    ok(Rect.left == Left && Rect.top == Top && Rect.right == Right && Rect.bottom == Bottom,
       "rect is (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n",
       Rect.left, Rect.top, Rect.right, Rect.bottom, Left, Top, Right, Bottom);
}

static void
CheckQueryResult(SHELL_NOTIFYICONGETRECT GetRect, const NOTIFYICONIDENTIFIER& Identifier,
                 HRESULT Expected)
{
    RECT Rect = g_SentinelRect;
    HRESULT Result = GetRect(&Identifier, &Rect);
    ok_hex(Result, Expected);
    CheckRect(Rect, 0, 0, 0, 0);
}

START_TEST(Shell_NotifyIconGetRect)
{
    HMODULE Shell32 = GetModuleHandleW(L"shell32.dll");
    SHELL_NOTIFYICONGETRECT GetRect;
    NOTIFYICONIDENTIFIER Identifier = { 0 };
    NOTIFYICONDATAW Icon = { 0 };
    RECT Rect, Shown;
    HRESULT Result, ShownResult;
    HWND Window;
    BOOL Added;

    GetRect = reinterpret_cast<SHELL_NOTIFYICONGETRECT>(GetProcAddress(Shell32, "Shell_NotifyIconGetRect"));
    if (!GetRect)
    {
        skip("Shell_NotifyIconGetRect is not exported\n");
        return;
    }

    Rect = g_SentinelRect;
    Result = GetRect(NULL, &Rect);
    ok_hex(Result, E_POINTER);
    CheckRect(Rect, g_SentinelRect.left, g_SentinelRect.top,
              g_SentinelRect.right, g_SentinelRect.bottom);

    Identifier.cbSize = sizeof(Identifier);
    Result = GetRect(&Identifier, NULL);
    ok_hex(Result, E_POINTER);

    Identifier.cbSize = 0;
    CheckQueryResult(GetRect, Identifier, E_INVALIDARG);
    Identifier.cbSize = sizeof(Identifier) - 1;
    CheckQueryResult(GetRect, Identifier, E_INVALIDARG);
    Identifier.cbSize = sizeof(Identifier) + 1;
    CheckQueryResult(GetRect, Identifier, E_INVALIDARG);

    Identifier.cbSize = sizeof(Identifier);
    CheckQueryResult(GetRect, Identifier, E_FAIL);

    Window = CreateWindowExW(0, L"STATIC", L"Shell_NotifyIconGetRect test", WS_OVERLAPPED,
                             0, 0, 100, 100, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Window)
        return;

    Icon.cbSize = sizeof(Icon);
    Icon.hWnd = Window;
    Icon.uID = 42;
    Icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    Icon.uCallbackMessage = WM_APP + 1;
    Icon.hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    lstrcpyW(Icon.szTip, L"Shell_NotifyIconGetRect test");
    Added = Shell_NotifyIconW(NIM_ADD, &Icon);
    ok(Added, "NIM_ADD failed with %lu\n", GetLastError());

    if (Added)
    {
        Sleep(250);
        Identifier.hWnd = Window;
        Identifier.uID = Icon.uID;
        Rect = g_SentinelRect;
        Result = GetRect(&Identifier, &Rect);
        ok(Result == S_OK || Result == E_FAIL, "unexpected result 0x%08lx\n", Result);
        if (Result == S_OK)
        {
            ok(Rect.right > Rect.left && Rect.bottom > Rect.top,
               "invalid successful rect (%ld,%ld)-(%ld,%ld)\n",
               Rect.left, Rect.top, Rect.right, Rect.bottom);
        }
        else
        {
            CheckRect(Rect, 0, 0, 0, 0);
        }

        Identifier.uID++;
        CheckQueryResult(GetRect, Identifier, E_FAIL);
        Identifier.uID--;

        Icon.uFlags = NIF_STATE;
        Icon.dwStateMask = NIS_HIDDEN;
        Icon.dwState = NIS_HIDDEN;
        ok(Shell_NotifyIconW(NIM_MODIFY, &Icon), "hiding icon failed with %lu\n", GetLastError());
        Sleep(100);
        /* A hidden icon keeps its last place; it has none in an overflow that was never opened */
        ShownResult = Result;
        Shown = Rect;
        Rect = g_SentinelRect;
        Result = GetRect(&Identifier, &Rect);
        ok_hex(Result, ShownResult);
        CheckRect(Rect, Shown.left, Shown.top, Shown.right, Shown.bottom);

        ok(Shell_NotifyIconW(NIM_DELETE, &Icon), "NIM_DELETE failed with %lu\n", GetLastError());
        CheckQueryResult(GetRect, Identifier, E_FAIL);
    }

    DestroyWindow(Window);
}

#define OVERFLOW_ICONS 2

static HWND g_Overflow;
static HWND g_FocusRoot;

static HRESULT
QueryIcon(SHELL_NOTIFYICONGETRECT GetRect, HWND Window, UINT Id, RECT *Rect)
{
    NOTIFYICONIDENTIFIER Identifier = { sizeof(Identifier) };

    Identifier.hWnd = Window;
    Identifier.uID = Id;
    *Rect = g_SentinelRect;
    return GetRect(&Identifier, Rect);
}

static VOID CALLBACK
OverflowEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    if (!GetClassNameW(Window, Class, _countof(Class)))
        return;
    if (Event == EVENT_OBJECT_FOCUS && !lstrcmpW(Class, L"Windows.UI.Input.InputSite.WindowClass"))
        g_FocusRoot = GetAncestor(Window, GA_ROOT);
    if (Event == EVENT_OBJECT_SHOW && Object == OBJID_WINDOW &&
        (!lstrcmpW(Class, L"TopLevelWindowForOverflowXamlIsland") || !lstrcmpW(Class, L"TrayOverflowFlyout")))
    {
        g_Overflow = Window;
    }
}

static BOOL
WaitForEvent(VOID)
{
    MSG Message;

    if (GetMessageW(&Message, NULL, 0, 0) <= 0)
        return FALSE;
    DispatchMessageW(&Message);
    return TRUE;
}

static VOID
PressKey(WORD Modifier, WORD Key)
{
    INPUT Input[4] = { };
    UINT Count = 0, i;

    if (Modifier)
        Input[Count++].ki.wVk = Modifier;
    Input[Count++].ki.wVk = Key;
    Input[Count].ki.dwFlags = KEYEVENTF_KEYUP;
    Input[Count++].ki.wVk = Key;
    if (Modifier)
    {
        Input[Count].ki.dwFlags = KEYEVENTF_KEYUP;
        Input[Count++].ki.wVk = Modifier;
    }
    for (i = 0; i < Count; i++)
        Input[i].type = INPUT_KEYBOARD;
    if (SendInput(Count, Input, sizeof(INPUT)) != Count)
        ok(FALSE, "SendInput failed with %lu\n", GetLastError());
}

static BOOL CALLBACK
FindChevron(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (!GetClassNameW(Window, Class, _countof(Class)) || lstrcmpW(Class, L"TrayChevronButton"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static VOID
OpenOverflow(HWND Window, HWND Tray, HWND Chevron)
{
    if (Chevron)
    {
        PostMessageW(Chevron, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        PostMessageW(Chevron, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    }
    else
    {
        PressKey(0, VK_F24);
        SetForegroundWindow(Window);
        PressKey(VK_LWIN, 'B');
        while (g_FocusRoot != Tray && WaitForEvent());
        PressKey(0, VK_RETURN);
    }
    while ((!g_Overflow || (!Chevron && g_FocusRoot != g_Overflow)) && WaitForEvent());
}

START_TEST(Shell_NotifyIconGetRectOverflow)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Chevron = NULL, Window;
    NOTIFYICONDATAW Icon = { sizeof(Icon) };
    RECT Rect[OVERFLOW_ICONS], Common, Bounds;
    SHELL_NOTIFYICONGETRECT GetRect;
    HWINEVENTHOOK Hook;
    POINT Center;
    BOOL Inside;
    UINT i;

    GetRect = reinterpret_cast<SHELL_NOTIFYICONGETRECT>(
        GetProcAddress(GetModuleHandleW(L"shell32.dll"), "Shell_NotifyIconGetRect"));
    if (!GetRect || !Tray)
    {
        skip("No Shell_NotifyIconGetRect or no taskbar\n");
        return;
    }

    Window = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"Overflow test", WS_POPUP | WS_VISIBLE, 0, 0, 1, 1,
                             NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_OBJECT_FOCUS, NULL, OverflowEvent, 0, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed with %lu\n", GetLastError());
    if (!Window || !Hook)
        goto Done;

    Icon.hWnd = Window;
    Icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    Icon.uCallbackMessage = WM_APP + 1;
    Icon.hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));
    lstrcpyW(Icon.szTip, L"Overflow test");
    for (i = 0; i < OVERFLOW_ICONS; i++)
    {
        Icon.uID = i + 1;
        ok(Shell_NotifyIconW(NIM_ADD, &Icon), "NIM_ADD failed with %lu\n", GetLastError());
    }

    if (QueryIcon(GetRect, Window, 1, &Rect[0]) == S_OK)
    {
        Center.x = (Rect[0].left + Rect[0].right) / 2;
        Center.y = (Rect[0].top + Rect[0].bottom) / 2;
        if (GetAncestor(WindowFromPoint(Center), GA_ROOT) == Tray)
        {
            skip("The taskbar shows new icons outside the overflow\n");
            goto Done;
        }
    }

    EnumChildWindows(Tray, FindChevron, (LPARAM)&Chevron);
    if (!Chevron && !FindWindowExW(Tray, NULL, L"Windows.UI.Composition.DesktopWindowContentBridge", NULL))
    {
        skip("The taskbar has no overflow\n");
        goto Done;
    }

    OpenOverflow(Window, Tray, Chevron);
    for (i = 0; i < OVERFLOW_ICONS; i++)
    {
        ok_hex(QueryIcon(GetRect, Window, i + 1, &Rect[i]), S_OK);
        ok(!IsRectEmpty(&Rect[i]), "icon %u has the empty rect (%ld,%ld)-(%ld,%ld)\n", i + 1,
           Rect[i].left, Rect[i].top, Rect[i].right, Rect[i].bottom);
        Center.x = (Rect[i].left + Rect[i].right) / 2;
        Center.y = (Rect[i].top + Rect[i].bottom) / 2;
        /* On Windows 11 the reported top still moves while the overflow opens */
        GetWindowRect(g_Overflow, &Bounds);
        if (Chevron)
            Inside = GetAncestor(WindowFromPoint(Center), GA_ROOT) == g_Overflow;
        else
            Inside = Center.x >= Bounds.left && Center.x < Bounds.right;
        ok(Inside, "icon %u is not in the overflow at (%ld,%ld)\n", i + 1, Center.x, Center.y);
    }
    ok(!IntersectRect(&Common, &Rect[0], &Rect[1]), "the two icons share (%ld,%ld)-(%ld,%ld)\n",
       Common.left, Common.top, Common.right, Common.bottom);

    if (Chevron)
        PostMessageW(g_Overflow, WM_KEYDOWN, VK_ESCAPE, 0);
    else
        PressKey(0, VK_ESCAPE);
    while (IsWindowVisible(g_Overflow) && WaitForEvent());

    for (i = 0; i < OVERFLOW_ICONS; i++)
    {
        ok_hex(QueryIcon(GetRect, Window, i + 1, &Rect[i]), S_OK);
        ok(!IsRectEmpty(&Rect[i]), "closed: icon %u has the empty rect (%ld,%ld)-(%ld,%ld)\n", i + 1,
           Rect[i].left, Rect[i].top, Rect[i].right, Rect[i].bottom);
        /* On Windows 11 the icons still move down for a moment */
        ok(Rect[i].left < Bounds.left && (!Chevron || Rect[i].top >= GetSystemMetrics(SM_CYSCREEN)),
           "closed: icon %u is at (%ld,%ld)\n", i + 1, Rect[i].left, Rect[i].top);
    }
    ok(!IntersectRect(&Common, &Rect[0], &Rect[1]), "closed: the two icons share (%ld,%ld)-(%ld,%ld)\n",
       Common.left, Common.top, Common.right, Common.bottom);

    Icon.uID = 1;
    Icon.uFlags = NIF_STATE;
    Icon.dwState = Icon.dwStateMask = NIS_HIDDEN;
    ok(Shell_NotifyIconW(NIM_MODIFY, &Icon), "NIM_MODIFY failed with %lu\n", GetLastError());
    ok_hex(QueryIcon(GetRect, Window, 1, &Common), S_OK);
    ok(Common.left == Rect[0].left && Common.right == Rect[0].right && (!Chevron || EqualRect(&Common, &Rect[0])),
       "hidden: icon 1 moved from (%ld,%ld) to (%ld,%ld)\n", Rect[0].left, Rect[0].top, Common.left, Common.top);

Done:
    Icon.uFlags = 0;
    for (i = 0; Window && i < OVERFLOW_ICONS; i++)
    {
        Icon.uID = i + 1;
        Shell_NotifyIconW(NIM_DELETE, &Icon);
    }
    if (Hook)
        UnhookWinEvent(Hook);
    if (Window)
        DestroyWindow(Window);
}
