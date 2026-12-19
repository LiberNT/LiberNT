/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that windows that close or stop answering while the taskbar asks for an icon are handled
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <propsys.h>

static const GUID AppIdFormat = { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } };
static const GUID PropertyStoreId = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
static HWND TaskWindow, Toolbar, Closing, Asked, Fence;
static UINT ShellHook, Reentered;
static LRESULT Buttons;
static BOOL FenceAsked;
static HANDLE SlowReady, SlowRelease, SlowDone;
static volatile LONG SlowAsks;

static LRESULT CALLBACK IconProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_GETICON)
    {
        if (Window == Asked && Closing)
        {
            HWND Gone = Closing;

            Closing = NULL;
            ++Reentered;
            SendMessageW(TaskWindow, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Gone);
        }
        /* The taskbar waits for this answer, so its list cannot change while the buttons are counted */
        if (Window == Fence && !FenceAsked)
        {
            Buttons = SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
            FenceAsked = TRUE;
        }
        return (LRESULT)LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL CALLBACK FindTaskWindow(HWND Window, LPARAM Param)
{
    WCHAR Name[32];

    if (!GetClassNameW(Window, Name, ARRAYSIZE(Name)) || lstrcmpW(Name, L"MSTaskSwWClass"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static HWND CreateTask(PCWSTR AppId)
{
    PROPERTYKEY Key = { AppIdFormat, 5 };
    IPropertyStore *Store;
    PROPVARIANT Value;
    HWND Window = CreateWindowExW(WS_EX_APPWINDOW, L"TaskIconWait", AppId, WS_OVERLAPPEDWINDOW, 40, 40, 240, 120,
                                  NULL, NULL, GetModuleHandleW(NULL), NULL);
    HRESULT Result;

    ok(Window != NULL, "The window %ls could not be created: %lu\n", AppId, GetLastError());
    if (!Window)
        return NULL;
    Result = SHGetPropertyStoreForWindow(Window, &PropertyStoreId, (void **)&Store);
    ok(Result == S_OK, "The window %ls has no property store: 0x%08lx\n", AppId, Result);
    if (SUCCEEDED(Result))
    {
        Value.vt = VT_LPWSTR;
        Value.pwszVal = (PWSTR)AppId;
        Result = IPropertyStore_SetValue(Store, &Key, &Value);
        ok(SUCCEEDED(Result), "The window %ls could not get its application id: 0x%08lx\n", AppId, Result);
        IPropertyStore_Release(Store);
    }
    return Window;
}

static void Tell(UINT Event, HWND Window)
{
    PostMessageW(TaskWindow, ShellHook, Event, (LPARAM)Window);
}

static BOOL CountButtons(HANDLE Explorer)
{
    MSG Message;

    FenceAsked = FALSE;
    Fence = CreateTask(L"LiberNT.Test.IconWait.Fence");
    if (!Fence)
        return FALSE;
    Tell(HSHELL_WINDOWCREATED, Fence);
    while (!FenceAsked)
    {
        if (MsgWaitForMultipleObjects(1, &Explorer, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            return FALSE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    Tell(HSHELL_WINDOWDESTROYED, Fence);
    return TRUE;
}

static void CheckButtons(HANDLE Explorer, LRESULT Expected, PCSTR When)
{
    /* The first count lets the taskbar reach the work it put off, which is queued before the second one */
    BOOL Counted = CountButtons(Explorer) && CountButtons(Explorer);

    ok(Counted, "Explorer went away %s\n", When);
    if (Counted && Expected >= 0)
        ok(Buttons == Expected, "The taskbar has %d buttons instead of %d %s\n", (int)Buttons, (int)Expected, When);
}

static LRESULT CALLBACK SlowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_GETICON)
    {
        InterlockedIncrement(&SlowAsks);
        return (LRESULT)LoadIconW(NULL, (LPCWSTR)IDI_WARNING);
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI SlowThread(PVOID Param)
{
    HWND *Slow = Param;
    MSG Message;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    *Slow = CreateTask(L"LiberNT.Test.IconWait.Slow");
    if (*Slow)
        SetWindowLongPtrW(*Slow, GWLP_WNDPROC, (LONG_PTR)SlowProc);
    SetEvent(SlowReady);
    WaitForSingleObject(SlowRelease, INFINITE);
    while (MsgWaitForMultipleObjects(1, &SlowDone, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    if (*Slow)
        DestroyWindow(*Slow);
    CoUninitialize();
    return 0;
}

/* The fence window is asked only after the taskbar gave up on the window whose thread does not answer */
static void TestSlowWindow(HANDLE Explorer)
{
    HWND Slow = NULL;
    HANDLE Thread;

    SlowReady = CreateEventW(NULL, TRUE, FALSE, NULL);
    SlowRelease = CreateEventW(NULL, TRUE, FALSE, NULL);
    SlowDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    SlowAsks = 0;
    Thread = CreateThread(NULL, 0, SlowThread, &Slow, 0, NULL);
    ok(Thread != NULL, "The thread of the slow window could not be created: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(SlowReady, INFINITE);
        Tell(HSHELL_WINDOWCREATED, Slow);
        ok(CountButtons(Explorer), "Explorer went away while a window did not answer\n");
        ok(SlowAsks == 0, "The slow window answered %ld times before it was released\n", SlowAsks);
        SetEvent(SlowRelease);
        SendMessageW(Slow, WM_NULL, 0, 0);
        ok(CountButtons(Explorer) && CountButtons(Explorer), "Explorer went away after a window answered late\n");
        ok(SlowAsks >= 2, "The taskbar asked a window that answered late for its icon %ld times\n", SlowAsks);
        Tell(HSHELL_WINDOWDESTROYED, Slow);
        SetEvent(SlowDone);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CloseHandle(SlowReady);
    CloseHandle(SlowRelease);
    CloseHandle(SlowDone);
}

START_TEST(TaskIconWait)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), First, Second, Marker;
    WNDCLASSW Class = { 0 };
    DWORD ProcessId = 0;
    HANDLE Explorer;
    LRESULT Start;

    if (Tray)
        EnumChildWindows(Tray, FindTaskWindow, (LPARAM)&TaskWindow);
    Toolbar = TaskWindow ? FindWindowExW(TaskWindow, NULL, TOOLBARCLASSNAMEW, NULL) : NULL;
    if (!Toolbar)
    {
        win_skip("The taskbar has no task toolbar\n");
        return;
    }
    ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Class.lpfnWndProc = IconProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TaskIconWait";
    ok(RegisterClassW(&Class) != 0, "The window class could not be registered: %lu\n", GetLastError());

    Marker = CreateTask(L"LiberNT.Test.IconWait.Marker");
    First = CreateTask(L"LiberNT.Test.IconWait.First");
    Second = CreateTask(L"LiberNT.Test.IconWait.Second");
    GetWindowThreadProcessId(TaskWindow, &ProcessId);
    Explorer = OpenProcess(SYNCHRONIZE, FALSE, ProcessId);
    ok(Explorer != NULL, "The explorer process could not be opened: %lu\n", GetLastError());
    if (Marker && First && Second && Explorer)
    {
        CheckButtons(Explorer, -1, "before any window opened");
        Start = Buttons;
        Tell(HSHELL_WINDOWCREATED, First);
        Tell(HSHELL_WINDOWCREATED, Marker);
        CheckButtons(Explorer, Start + 2, "after two windows opened");

        Asked = Second;
        Closing = First;
        Tell(HSHELL_WINDOWCREATED, Second);
        CheckButtons(Explorer, Start + 2, "after one window closed while another opened");
        ok(Reentered == 1, "The first window closed %u times while the taskbar asked for an icon\n", Reentered);

        Tell(HSHELL_WINDOWDESTROYED, Second);
        CheckButtons(Explorer, Start + 1, "after the new window closed");
        Tell(HSHELL_WINDOWDESTROYED, Marker);
        CheckButtons(Explorer, Start, "after every window closed");
        TestSlowWindow(Explorer);
    }
    if (Explorer)
        CloseHandle(Explorer);
    if (Second)
        DestroyWindow(Second);
    if (First)
        DestroyWindow(First);
    if (Marker)
        DestroyWindow(Marker);
    CoUninitialize();
}
