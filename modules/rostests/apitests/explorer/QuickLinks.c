/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that Win+X and a right click on Start open the Quick Link menu
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <initguid.h>
#include <uiautomationclient.h>

#define MAX_LINKS 32

struct quick_links
{
    int Count;
    WCHAR Label[MAX_LINKS][128];
    BOOL Submenu[MAX_LINKS];
    WCHAR Focused[128];
    HMENU Power;
};

static HWND QuickLinkPopup;
static BOOL QuickLinkWin32;
static BOOL QuickLinkSelected;
static HWND RunDialog;

static VOID CALLBACK
QuickLinkEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];

    if (Event == EVENT_OBJECT_FOCUS)
    {
        if (QuickLinkPopup && Window == QuickLinkPopup && Object == OBJID_CLIENT && Child > CHILDID_SELF)
            QuickLinkSelected = TRUE;
        return;
    }
    if (Event != EVENT_OBJECT_SHOW || QuickLinkPopup || Object != OBJID_WINDOW ||
        !GetClassNameW(Window, Class, ARRAYSIZE(Class)))
        return;
    if (!wcscmp(Class, L"#32768") || !wcscmp(Class, L"Xaml_WindowedPopupClass"))
    {
        QuickLinkPopup = Window;
        QuickLinkWin32 = !wcscmp(Class, L"#32768");
    }
}

static BOOL
SendKeys(const WORD *Keys, UINT Count)
{
    INPUT Input[8] = {0};
    UINT i;

    if (Count > ARRAYSIZE(Input) / 2)
        return FALSE;
    for (i = 0; i < Count; ++i)
    {
        Input[i].type = INPUT_KEYBOARD;
        Input[i].ki.wVk = Keys[i];
        Input[i].ki.dwFlags = Keys[i] == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0;
        Input[2 * Count - 1 - i] = Input[i];
        Input[2 * Count - 1 - i].ki.dwFlags |= KEYEVENTF_KEYUP;
    }
    return SendInput(2 * Count, Input, sizeof(Input[0])) == 2 * Count;
}

static HWND
WaitForShellWindow(HWND *Window, BOOL Selected)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    while (!*Window || (Selected && QuickLinkWin32 && !QuickLinkSelected))
    {
        DWORD Elapsed = GetTickCount() - Start;

        if (Elapsed >= 10000)
            break;
        if (MsgWaitForMultipleObjects(0, NULL, FALSE, 10000 - Elapsed, QS_ALLINPUT) != WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
    return *Window;
}

static VOID
StripAccelerator(WCHAR *Label)
{
    WCHAR *Source = Label, *Dest = Label;

    for (; *Source; ++Source)
    {
        if (*Source != L'&')
            *Dest++ = *Source;
    }
    *Dest = L'\0';
}

static VOID
ReadWin32Menu(HWND Popup, struct quick_links *Links)
{
    MENUBARINFO Bar = {sizeof(Bar)};
    int Index, Count;

    ok(GetMenuBarInfo(Popup, OBJID_CLIENT, 0, &Bar) && Bar.hMenu, "the menu is not readable\n");
    if (!Bar.hMenu)
        return;
    Count = GetMenuItemCount(Bar.hMenu);
    for (Index = 0; Index < Count && Links->Count < MAX_LINKS; ++Index)
    {
        WCHAR *Label = Links->Label[Links->Count];
        HMENU Sub;

        if (GetMenuStringW(Bar.hMenu, Index, Label, ARRAYSIZE(Links->Label[0]), MF_BYPOSITION) <= 0)
            continue;
        StripAccelerator(Label);
        Sub = GetSubMenu(Bar.hMenu, Index);
        Links->Submenu[Links->Count] = Sub != NULL;
        if (Sub && !lstrcmpiW(Label, L"Shut down or sign out"))
            Links->Power = Sub;
        if ((GetMenuState(Bar.hMenu, Index, MF_BYPOSITION) & MF_HILITE) && !Links->Focused[0])
            lstrcpynW(Links->Focused, Label, ARRAYSIZE(Links->Focused));
        Links->Count++;
    }
}

static VOID
ReadAutomationMenu(HWND Popup, struct quick_links *Links)
{
    IUIAutomation *Automation = NULL;
    IUIAutomationElement *Root = NULL, *Focus = NULL;
    IUIAutomationCondition *IsItem = NULL;
    IUIAutomationElementArray *Items = NULL;
    VARIANT Type;
    BSTR Name;
    int Index, Length = 0;

    ok(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation,
                        (void **)&Automation) == S_OK, "UI Automation is unavailable\n");
    if (!Automation)
        return;
    VariantInit(&Type);
    V_VT(&Type) = VT_I4;
    V_I4(&Type) = UIA_MenuItemControlTypeId;
    if (IUIAutomation_CreatePropertyCondition(Automation, UIA_ControlTypePropertyId, Type, &IsItem) == S_OK &&
        IUIAutomation_ElementFromHandle(Automation, Popup, &Root) == S_OK &&
        IUIAutomationElement_FindAll(Root, TreeScope_Descendants, IsItem, &Items) == S_OK)
    {
        IUIAutomationElementArray_get_Length(Items, &Length);
    }
    for (Index = 0; Index < Length && Links->Count < MAX_LINKS; ++Index)
    {
        IUIAutomationElement *Item = NULL;
        IUnknown *Pattern = NULL;

        if (IUIAutomationElementArray_GetElement(Items, Index, &Item) != S_OK)
            continue;
        Name = NULL;
        if (IUIAutomationElement_get_CurrentName(Item, &Name) == S_OK && Name)
        {
            lstrcpynW(Links->Label[Links->Count], Name, ARRAYSIZE(Links->Label[0]));
            StripAccelerator(Links->Label[Links->Count]);
            SysFreeString(Name);
            IUIAutomationElement_GetCurrentPattern(Item, UIA_ExpandCollapsePatternId, &Pattern);
            Links->Submenu[Links->Count] = Pattern != NULL;
            if (Pattern)
                IUnknown_Release(Pattern);
            Links->Count++;
        }
        IUIAutomationElement_Release(Item);
    }
    if (IUIAutomation_GetFocusedElement(Automation, &Focus) == S_OK && Focus)
    {
        Name = NULL;
        if (IUIAutomationElement_get_CurrentName(Focus, &Name) == S_OK && Name)
        {
            lstrcpynW(Links->Focused, Name, ARRAYSIZE(Links->Focused));
            StripAccelerator(Links->Focused);
            SysFreeString(Name);
        }
        IUIAutomationElement_Release(Focus);
    }

    if (Items)
        IUIAutomationElementArray_Release(Items);
    if (Root)
        IUIAutomationElement_Release(Root);
    if (IsItem)
        IUIAutomationCondition_Release(IsItem);
    IUIAutomation_Release(Automation);
}

static int
FindLink(const struct quick_links *Links, const WCHAR *Expected)
{
    int Index;

    for (Index = 0; Index < Links->Count; ++Index)
    {
        if (!lstrcmpiW(Links->Label[Index], Expected))
            return Index;
    }
    return -1;
}

static BOOL
MenuHasLabel(HMENU Menu, const WCHAR *Expected)
{
    int Index, Count = GetMenuItemCount(Menu);
    WCHAR Label[128];

    for (Index = 0; Index < Count; ++Index)
    {
        if (GetMenuStringW(Menu, Index, Label, ARRAYSIZE(Label), MF_BYPOSITION) <= 0)
            continue;
        StripAccelerator(Label);
        if (!lstrcmpiW(Label, Expected))
            return TRUE;
    }
    return FALSE;
}

static BOOL
CheckQuickLinks(HWND Popup, const char *How, BOOL FromKeyboard)
{
    static const WCHAR *Ordered[] =
    {
        L"Installed apps", L"Power Options", L"Event Viewer", L"System", L"Device Manager",
        L"Network Connections", L"Disk Management", L"Computer Management", L"Task Manager",
        L"Settings", L"File Explorer", L"Search", L"Run", L"Shut down or sign out", L"Desktop"
    };
    static const WCHAR *Power[] = { L"Sign out", L"Shut down", L"Restart" };
    static const WCHAR *Gone[] = { L"Open", L"Explore", L"Properties", L"Open All Users", L"Explore All Users" };
    struct quick_links Links;
    WCHAR Class[32] = L"";
    int Previous = -1, Index;
    UINT i;

    ZeroMemory(&Links, sizeof(Links));
    GetClassNameW(Popup, Class, ARRAYSIZE(Class));
    if (!wcscmp(Class, L"#32768"))
        ReadWin32Menu(Popup, &Links);
    else
        ReadAutomationMenu(Popup, &Links);
    ok(Links.Count > 0, "%s: the menu has no items\n", How);

    for (i = 0; i < ARRAYSIZE(Ordered); ++i)
    {
        Index = FindLink(&Links, Ordered[i]);
        ok(Index >= 0, "%s: \"%ls\" is missing\n", How, Ordered[i]);
        if (Index < 0)
            continue;
        ok(Index > Previous, "%s: \"%ls\" is at %d, before the previous item at %d\n", How, Ordered[i], Index,
           Previous);
        Previous = Index;
    }
    for (i = 0; i < ARRAYSIZE(Gone); ++i)
        ok(FindLink(&Links, Gone[i]) < 0, "%s: \"%ls\" is still offered\n", How, Gone[i]);

    Index = FindLink(&Links, L"Shut down or sign out");
    ok(Index >= 0 && Links.Submenu[Index], "%s: \"Shut down or sign out\" has no submenu\n", How);
    if (Links.Power)
    {
        for (i = 0; i < ARRAYSIZE(Power); ++i)
            ok(MenuHasLabel(Links.Power, Power[i]), "%s: the power submenu lacks \"%ls\"\n", How, Power[i]);
    }
    if (FromKeyboard)
        ok(!lstrcmpiW(Links.Focused, L"Installed apps"), "%s: \"%ls\" has the focus\n", How, Links.Focused);
    return FindLink(&Links, L"Run") >= 0;
}

static BOOL
StartButtonRect(HWND Tray, RECT *Rect)
{
    HWND Start = FindWindowExW(Tray, NULL, L"Button", NULL);

    return Start && IsWindowVisible(Start) && GetWindowRect(Start, Rect);
}

static VOID
CheckCentered(HWND Popup, HWND Tray)
{
    MONITORINFO Info = { sizeof(Info) };
    RECT Start, Menu;
    LONG Half, Expected, Center;

    if (!StartButtonRect(Tray, &Start))
    {
        skip("the Start button has no known position\n");
        return;
    }
    ok(GetWindowRect(Popup, &Menu), "the menu has no position: %lu\n", GetLastError());
    ok(GetMonitorInfoW(MonitorFromRect(&Start, MONITOR_DEFAULTTONEAREST), &Info), "no monitor: %lu\n", GetLastError());
    Half = (Menu.right - Menu.left) / 2;
    Expected = (Start.left + Start.right) / 2;
    if (Expected - Half < Info.rcMonitor.left)
        Expected = Info.rcMonitor.left + Half;
    if (Expected + Half > Info.rcMonitor.right)
        Expected = Info.rcMonitor.right - Half;
    Center = (Menu.left + Menu.right) / 2;
    ok(Center >= Expected - 2 && Center <= Expected + 2,
       "the menu %ld-%ld is centered at %ld, not over the Start button %ld-%ld at %ld\n", Menu.left, Menu.right,
       Center, Start.left, Start.right, Expected);
}

static HWND
OpenQuickLinks(DWORD Process, BOOL (*Trigger)(PVOID), PVOID Context, BOOL Selected)
{
    HWINEVENTHOOK Hook;
    HWND Popup;

    QuickLinkPopup = NULL;
    QuickLinkWin32 = FALSE;
    QuickLinkSelected = FALSE;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_FOCUS, NULL, QuickLinkEvent, Process, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    if (!Hook)
        return NULL;
    Popup = Trigger(Context) ? WaitForShellWindow(&QuickLinkPopup, Selected) : NULL;
    UnhookWinEvent(Hook);
    return Popup;
}

static VOID
CloseQuickLinks(VOID)
{
    static const WORD Escape[] = { VK_ESCAPE };

    ok(SendKeys(Escape, ARRAYSIZE(Escape)), "Escape was not sent: %lu\n", GetLastError());
}

static VOID CALLBACK
RunDialogEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32], Title[32];

    if (!RunDialog && Object == OBJID_WINDOW && Child == CHILDID_SELF &&
        GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !lstrcmpW(Class, L"#32770") &&
        GetWindowTextW(Window, Title, ARRAYSIZE(Title)) && !lstrcmpW(Title, L"Run"))
    {
        RunDialog = Window;
    }
}

static VOID
CheckRunLink(HWND Popup, DWORD Process)
{
    static const WORD Run[] = { 'R' };
    HWINEVENTHOOK Hook;
    BOOL Sent;

    if (FindWindowW(L"#32770", L"Run"))
    {
        skip("a Run dialog is already open\n");
        CloseQuickLinks();
        return;
    }

    RunDialog = NULL;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, RunDialogEvent, Process, 0,
                           WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "cannot observe the Run dialog: %lu\n", GetLastError());
    if (Hook)
    {
        Sent = IsWindowVisible(Popup) && SendKeys(Run, ARRAYSIZE(Run));
        ok(Sent, "could not select Run from the Win+X menu\n");
        if (Sent)
            WaitForShellWindow(&RunDialog, FALSE);
        ok(UnhookWinEvent(Hook), "UnhookWinEvent failed: %lu\n", GetLastError());
        ok(RunDialog && IsWindowVisible(RunDialog), "Win+X did not open the Run dialog\n");
    }
    if (RunDialog)
    {
        ok(FindWindowExW(RunDialog, NULL, L"ComboBox", NULL) != NULL, "Run has no command field\n");
        ok(GetDlgItem(RunDialog, IDCANCEL) != NULL, "Run has no Cancel button\n");
        ok(PostMessageW(RunDialog, WM_CLOSE, 0, 0), "cannot close Run: %lu\n", GetLastError());
    }
    else if (IsWindowVisible(Popup))
        CloseQuickLinks();
}

static BOOL
PressWinX(PVOID Context)
{
    static const WORD Keys[] = { VK_LWIN, 'X' };

    return SendKeys(Keys, ARRAYSIZE(Keys));
}

static BOOL
RightClickAt(PVOID Context)
{
    const POINT *Point = (const POINT *)Context;
    INPUT Click[2] = {0};

    if (!SetCursorPos(Point->x, Point->y))
        return FALSE;
    Click[0].type = Click[1].type = INPUT_MOUSE;
    Click[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    Click[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    return SendInput(ARRAYSIZE(Click), Click, sizeof(Click[0])) == ARRAYSIZE(Click);
}

START_TEST(QuickLinks)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    HWND Start, Popup;
    DWORD Process = 0;
    POINT Original, Point;
    RECT Rect;

    if (!Tray || GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("an English (United States) taskbar is required\n");
        return;
    }
    if (!GetWindowThreadProcessId(Tray, &Process) || !Process)
    {
        ok(0, "cannot identify the taskbar process: %lu\n", GetLastError());
        return;
    }
    CoInitialize(NULL);

    Popup = OpenQuickLinks(Process, PressWinX, NULL, TRUE);
    ok(Popup != NULL, "Win+X opened no menu\n");
    if (Popup)
    {
        BOOL HasRun = CheckQuickLinks(Popup, "Win+X", TRUE);

        CheckCentered(Popup, Tray);
        if (HasRun)
            CheckRunLink(Popup, Process);
        else
            CloseQuickLinks();
    }

    Start = FindWindowExW(Tray, NULL, L"Button", NULL);
    if (!Start || !IsWindowVisible(Start) || !GetWindowRect(Start, &Rect) || !GetCursorPos(&Original))
    {
        skip("the taskbar has no Win32 Start button\n");
        CoUninitialize();
        return;
    }
    Point.x = (Rect.left + Rect.right) / 2;
    Point.y = (Rect.top + Rect.bottom) / 2;
    Popup = OpenQuickLinks(Process, RightClickAt, &Point, FALSE);
    ok(Popup != NULL, "a right click on Start opened no menu\n");
    if (Popup)
    {
        CheckQuickLinks(Popup, "right click", FALSE);
        CloseQuickLinks();
    }
    ok(SetCursorPos(Original.x, Original.y), "pointer restoration failed\n");
    CoUninitialize();
}
