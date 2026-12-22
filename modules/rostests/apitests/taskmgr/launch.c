/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the Task Manager opened by the keyboard and taskbar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <initguid.h>
#include <uiautomationclient.h>
#include <shlobj.h>
#include <strsafe.h>

static HWND Tray, Popup, Manager;
static DWORD ShellProcess;

static VOID CALLBACK
OnShow(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64], Title[64];
    DWORD Process;

    if (Object != OBJID_WINDOW || Child != CHILDID_SELF || !GetWindowThreadProcessId(Window, &Process) ||
        !GetClassNameW(Window, Class, ARRAYSIZE(Class)))
        return;

    if (Process == ShellProcess && (!lstrcmpW(Class, L"#32768") || !lstrcmpW(Class, L"Xaml_WindowedPopupClass")))
        Popup = Window;
    else if (!Manager && GetAncestor(Window, GA_ROOT) == Window &&
             GetWindowTextW(Window, Title, ARRAYSIZE(Title)) && !lstrcmpW(Title, L"Task Manager"))
        Manager = Window;
}

static BOOL
WaitForShow(HWND *Window)
{
    DWORD Start = GetTickCount();
    MSG Message;

    while (!*Window)
    {
        DWORD Elapsed = GetTickCount() - Start;

        if (Elapsed >= 10000 ||
            MsgWaitForMultipleObjects(0, NULL, FALSE, 10000 - Elapsed, QS_ALLINPUT) != WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return *Window && IsWindowVisible(*Window);
}

static BOOL
PressKeys(const WORD *Keys, UINT Count)
{
    INPUT Input[6] = {0};
    UINT i;

    if (Count > ARRAYSIZE(Input) / 2)
        return FALSE;
    for (i = 0; i < Count; ++i)
    {
        Input[i].type = INPUT_KEYBOARD;
        Input[i].ki.wVk = Keys[i];
        Input[2 * Count - 1 - i] = Input[i];
        Input[2 * Count - 1 - i].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    return SendInput(2 * Count, Input, sizeof(Input[0])) == 2 * Count;
}

static BOOL
InvokeTaskManager(HWND Menu)
{
    IUIAutomation *Automation = NULL;
    IUIAutomationElement *Root = NULL, *Item = NULL;
    IUIAutomationCondition *Condition = NULL;
    IUIAutomationInvokePattern *Pattern = NULL;
    VARIANT Name;
    BOOL Invoked = FALSE;

    VariantInit(&Name);
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = SysAllocString(L"Task Manager");
    if (V_BSTR(&Name) &&
        SUCCEEDED(CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation,
                                   (void **)&Automation)) &&
        SUCCEEDED(IUIAutomation_ElementFromHandle(Automation, Menu, &Root)) && Root &&
        SUCCEEDED(IUIAutomation_CreatePropertyCondition(Automation, UIA_NamePropertyId, Name, &Condition)) &&
        Condition && SUCCEEDED(IUIAutomationElement_FindFirst(Root, TreeScope_Descendants, Condition, &Item)) && Item &&
        SUCCEEDED(IUIAutomationElement_GetCurrentPatternAs(Item, UIA_InvokePatternId,
                                                         &IID_IUIAutomationInvokePattern, (void **)&Pattern)) && Pattern)
    {
        Invoked = SUCCEEDED(IUIAutomationInvokePattern_Invoke(Pattern));
    }
    if (Pattern)
        IUIAutomationInvokePattern_Release(Pattern);
    if (Item)
        IUIAutomationElement_Release(Item);
    if (Condition)
        IUIAutomationCondition_Release(Condition);
    if (Root)
        IUIAutomationElement_Release(Root);
    if (Automation)
        IUIAutomation_Release(Automation);
    VariantClear(&Name);
    return Invoked;
}

static BOOL
SelectTaskManager(VOID)
{
    static const WORD Key[] = { 'K' };
    MENUBARINFO Bar = {sizeof(Bar)};
    WCHAR Class[32], Text[128];
    int i, Count;

    if (!GetClassNameW(Popup, Class, ARRAYSIZE(Class)))
        return FALSE;
    if (!lstrcmpW(Class, L"Xaml_WindowedPopupClass"))
        return InvokeTaskManager(Popup);
    if (!GetMenuBarInfo(Popup, OBJID_CLIENT, 0, &Bar) || !Bar.hMenu)
        return FALSE;

    Count = GetMenuItemCount(Bar.hMenu);
    for (i = 0; i < Count; ++i)
    {
        if (GetMenuStringW(Bar.hMenu, i, Text, ARRAYSIZE(Text), MF_BYPOSITION) &&
            !lstrcmpiW(Text, L"Tas&k Manager"))
            return PressKeys(Key, ARRAYSIZE(Key));
    }
    return FALSE;
}

static BOOL
OpenTaskbarMenu(VOID)
{
    INPUT Click[2] = {0};
    POINT Original, Point;
    RECT Rect;
    BOOL Opened;

    if (FindWindowExW(Tray, NULL, L"Button", NULL))
        return PostMessageW(Tray, WM_CONTEXTMENU, (WPARAM)Tray, -1) && WaitForShow(&Popup);

    if (!GetWindowRect(Tray, &Rect) || !GetCursorPos(&Original))
        return FALSE;
    Point.x = Rect.left + (Rect.right - Rect.left) / 5;
    Point.y = (Rect.top + Rect.bottom) / 2;
    if (WindowFromPoint(Point) != Tray || !SetCursorPos(Point.x, Point.y))
        return FALSE;
    Click[0].type = Click[1].type = INPUT_MOUSE;
    Click[0].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    Click[1].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    Opened = SendInput(ARRAYSIZE(Click), Click, sizeof(Click[0])) == ARRAYSIZE(Click) && WaitForShow(&Popup);
    ok(SetCursorPos(Original.x, Original.y), "could not restore the pointer\n");
    return Opened;
}

static VOID
CheckLaunch(BOOL Keyboard, PCWSTR Expected, PCWSTR Previous)
{
    static const WORD Hotkey[] = { VK_CONTROL, VK_SHIFT, VK_ESCAPE };
    static const WORD Escape[] = { VK_ESCAPE };
    const char *How = Keyboard ? "Ctrl+Shift+Esc" : "taskbar";
    WCHAR Class[64], Image[MAX_PATH];
    DWORD Process, CurrentProcess, Length = ARRAYSIZE(Image);
    HWINEVENTHOOK Hook;
    HANDLE Handle;
    BOOL Started, Closed;

    if (FindWindowW(NULL, L"Task Manager"))
    {
        skip("%s: Task Manager is already open\n", How);
        return;
    }
    Manager = Popup = NULL;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, OnShow, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "%s: no window hook, error %lu\n", How, GetLastError());
    if (!Hook)
        return;
    Started = Keyboard ? PressKeys(Hotkey, ARRAYSIZE(Hotkey)) : OpenTaskbarMenu() && SelectTaskManager();
    ok(Started, "%s: could not invoke Task Manager\n", How);
    if (Started)
        ok(WaitForShow(&Manager), "%s: Task Manager did not appear\n", How);
    ok(UnhookWinEvent(Hook), "%s: cannot remove window hook\n", How);

    if (!Manager)
    {
        if (!Keyboard && IsWindowVisible(Popup))
            PressKeys(Escape, ARRAYSIZE(Escape));
        return;
    }
    if (!GetWindowThreadProcessId(Manager, &Process) || !GetClassNameW(Manager, Class, ARRAYSIZE(Class)))
    {
        ok(0, "%s: cannot identify Task Manager\n", How);
        return;
    }
    Handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, Process);
    ok(Handle != NULL, "%s: OpenProcess failed, error %lu\n", How, GetLastError());
    if (!Handle)
        return;
    if (QueryFullProcessImageNameW(Handle, 0, Image, &Length))
    {
        ok(!lstrcmpiW(Image, Expected), "%s: started %ls instead of %ls\n", How, Image, Expected);
        ok(!lstrcmpW(Class, L"TaskManagerWindow") || !lstrcmpW(Class, L"TaskManager11Frame"),
           "%s: unexpected frame class %ls\n", How, Class);
        if ((!lstrcmpiW(Image, Expected) ||
             (!lstrcmpW(Class, L"TaskManager11Frame") && !lstrcmpiW(Image, Previous))) &&
            GetWindowThreadProcessId(Manager, &CurrentProcess) && CurrentProcess == Process)
        {
            Closed = PostMessageW(Manager, WM_CLOSE, 0, 0);
            ok(Closed, "%s: WM_CLOSE failed, error %lu\n", How, GetLastError());
            if (Closed)
                ok(WaitForSingleObject(Handle, 10000) == WAIT_OBJECT_0, "%s: Task Manager did not exit\n", How);
        }
    }
    else
        ok(0, "%s: cannot query the image, error %lu\n", How, GetLastError());
    CloseHandle(Handle);
}

START_TEST(launch)
{
    WCHAR Expected[MAX_PATH], Previous[MAX_PATH];
    UINT Length;
    HRESULT hr;

    Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    if (!Tray || !GetWindowThreadProcessId(Tray, &ShellProcess) ||
        GetUserDefaultUILanguage() != MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
    {
        skip("an English (United States) taskbar is required\n");
        return;
    }
    if (!IsUserAnAdmin())
    {
        skip("an elevated session is needed to close Task Manager\n");
        return;
    }
    Length = GetSystemDirectoryW(Expected, ARRAYSIZE(Expected));
    if (!Length || Length >= ARRAYSIZE(Expected) ||
        FAILED(StringCchPrintfW(Previous, ARRAYSIZE(Previous), L"%s\\taskmgr11.exe", Expected)) ||
        FAILED(StringCchCatW(Expected, ARRAYSIZE(Expected), L"\\taskmgr.exe")))
    {
        ok(0, "cannot build the Task Manager path\n");
        return;
    }

    CheckLaunch(TRUE, Expected, Previous);
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx failed, hr %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckLaunch(FALSE, Expected, Previous);
        CoUninitialize();
    }
}
