/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a second click on the button of a pop-up or menu closes it and does not open it again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <libernt/buttonmenu.h>

#define IDC_CABINET_COMMANDS 107

/* Only a failure reaches this limit */
#define WAIT_LIMIT 10000
/* A press longer than the time in which the shell ignores any click after a pop-up closed */
#define LONG_PRESS 700
/* How long a pop-up gets to open again by mistake */
#define SETTLE 1000

static HWND Popup;
static WCHAR PopupClass[64];
static UINT Shows;
static HWND Folder;

static BOOL
IsPopup(HWND Window, PWSTR Class, UINT Length)
{
    RECT Rect;

    return (GetWindowLongW(Window, GWL_STYLE) & (WS_POPUP | WS_CHILD)) == WS_POPUP &&
           GetClassNameW(Window, Class, Length) && lstrcmpiW(Class, TOOLTIPS_CLASSW) && lstrcmpiW(Class, L"SysShadow") &&
           GetWindowRect(Window, &Rect) && Rect.right - Rect.left > 40 && Rect.bottom - Rect.top > 40;
}

static VOID CALLBACK
WindowShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[64];

    if (!Window || Object != OBJID_WINDOW || Child != CHILDID_SELF)
        return;
    if (!Folder && GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !lstrcmpW(Class, L"CabinetWClass"))
        Folder = Window;
    if (!IsPopup(Window, Class, ARRAYSIZE(Class)))
        return;
    if (!PopupClass[0])
        lstrcpyW(PopupClass, Class);
    if (lstrcmpW(PopupClass, Class))
        return;
    Popup = Window;
    Shows++;
}

/* Waits until Window is set, or for the whole time when it is NULL */
static VOID
Pump(DWORD Limit, const HWND *Window)
{
    const DWORD Start = GetTickCount();
    DWORD Elapsed;
    MSG Msg;

    while ((!Window || !*Window) && (Elapsed = GetTickCount() - Start) < Limit)
    {
        MsgWaitForMultipleObjectsEx(0, NULL, Limit - Elapsed, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

static BOOL
SendButton(DWORD Flags)
{
    INPUT Input = { INPUT_MOUSE };

    Input.mi.dwFlags = Flags;
    return SendInput(1, &Input, sizeof(Input)) == 1;
}

static VOID
Click(const RECT *Button, BOOL Right, DWORD Hold)
{
    ok(SetCursorPos((Button->left + Button->right) / 2, (Button->top + Button->bottom) / 2),
       "The pointer did not move: %lu\n", GetLastError());
    ok(SendButton(Right ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN), "The press was not sent: %lu\n", GetLastError());
    Pump(Hold, NULL);
    ok(SendButton(Right ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP), "The release was not sent: %lu\n", GetLastError());
}

static BOOL
Open(const char *Name, const RECT *Button, BOOL Right, const char *When)
{
    Popup = NULL;
    Click(Button, Right, 0);
    Pump(WAIT_LIMIT, &Popup);
    ok(Popup != NULL, "%s: the %s click opened nothing\n", Name, When);
    return Popup != NULL;
}

static VOID
TestButton(const char *Name, const RECT *Button, BOOL Right)
{
    HWND First;

    PopupClass[0] = UNICODE_NULL;
    if (!Open(Name, Button, Right, "first"))
        return;
    /* Two clicks in a short time would be a double click */
    Pump(GetDoubleClickTime() + SETTLE, NULL);
    First = Popup;
    ok(IsWindowVisible(First), "%s: %ls closed by itself\n", Name, PopupClass);

    Shows = 0;
    Click(Button, Right, LONG_PRESS);
    Pump(SETTLE, NULL);
    ok(Shows == 0, "%s: the second click opened %ls again\n", Name, PopupClass);
    ok(!IsWindowVisible(First) && !IsWindowVisible(Popup), "%s: %ls is still open after the second click\n", Name,
       PopupClass);

    if (Shows == 0 && Open(Name, Button, Right, "third"))
    {
        Pump(SETTLE, NULL);
        Click(Button, Right, 0);
        Pump(SETTLE, NULL);
    }
    if (IsWindowVisible(Popup))
    {
        keybd_event(VK_ESCAPE, 0, 0, 0);
        keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
        Pump(SETTLE, NULL);
    }
}

static BOOL CALLBACK
MatchClass(HWND Window, LPARAM Param)
{
    PCWSTR *Match = (PCWSTR *)Param;
    WCHAR Class[64];

    if (!IsWindowVisible(Window) || !GetClassNameW(Window, Class, ARRAYSIZE(Class)) || lstrcmpW(Class, Match[0]))
        return TRUE;
    Match[1] = (PCWSTR)Window;
    return FALSE;
}

static HWINEVENTHOOK
Watch(VOID)
{
    HWINEVENTHOOK Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, WindowShown, 0, 0,
                                         WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);

    ok(Hook != NULL, "SetWinEventHook failed: %lu\n", GetLastError());
    return Hook;
}

START_TEST(TaskbarSecondClick)
{
    static const struct
    {
        const char *Name;
        PCWSTR Class;
        BOOL Right;
    } Buttons[] =
    {
        { "Start", L"Button", FALSE },
        { "Start, right click", L"Button", TRUE },
        { "Quick settings", L"TrayQuickSettingsButton", FALSE },
        { "Clock", L"TrayClockWClass", FALSE },
    };
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    HWINEVENTHOOK Hook;
    POINT Original;
    RECT Rect;
    UINT i;

    if (!Tray || !GetCursorPos(&Original))
    {
        skip("There is no taskbar\n");
        return;
    }
    Hook = Watch();
    for (i = 0; Hook && i < ARRAYSIZE(Buttons); i++)
    {
        PCWSTR Match[2] = { Buttons[i].Class, NULL };

        EnumChildWindows(Tray, MatchClass, (LPARAM)Match);
        if (!Match[1] || !GetWindowRect((HWND)Match[1], &Rect))
        {
            skip("%s: the taskbar has no such button\n", Buttons[i].Name);
            continue;
        }
        TestButton(Buttons[i].Name, &Rect, Buttons[i].Right);
    }
    if (Hook)
        UnhookWinEvent(Hook);
    SetCursorPos(Original.x, Original.y);
}

static BOOL
ToolbarButton(HWND Toolbar, INT Index, RECT *Rect)
{
    DWORD Process = 0;
    HANDLE Handle;
    RECT *Remote;
    SIZE_T Done = 0;
    BOOL Found = FALSE;

    GetWindowThreadProcessId(Toolbar, &Process);
    Handle = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE, FALSE, Process);
    if (!Handle)
        return FALSE;
    Remote = VirtualAllocEx(Handle, NULL, sizeof(*Rect), MEM_COMMIT, PAGE_READWRITE);
    if (Remote)
    {
        Found = SendMessageW(Toolbar, TB_GETITEMRECT, Index, (LPARAM)Remote) &&
                ReadProcessMemory(Handle, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
        VirtualFreeEx(Handle, Remote, 0, MEM_RELEASE);
    }
    CloseHandle(Handle);
    if (Found)
        MapWindowPoints(Toolbar, NULL, (POINT *)Rect, 2);
    return Found;
}

START_TEST(FilesSecondClick)
{
    static const struct
    {
        const char *Name;
        INT Index;
    } Buttons[] = { { "New", 0 }, { "Sort", 8 }, { "View", 9 }, { "More", 11 } };
    HWINEVENTHOOK Hook;
    WCHAR Path[MAX_PATH];
    HINSTANCE Result;
    HWND Toolbar;
    POINT Original;
    RECT Rect;
    UINT i;

    if (!GetCursorPos(&Original) || !GetWindowsDirectoryW(Path, ARRAYSIZE(Path)))
    {
        skip("There is no desktop\n");
        return;
    }
    Hook = Watch();
    if (!Hook)
        return;
    Folder = NULL;
    Result = ShellExecuteW(NULL, L"open", L"explorer.exe", Path, NULL, SW_SHOWNORMAL);
    ok((INT_PTR)Result > 32, "The folder could not be opened: %Id\n", (INT_PTR)Result);
    Pump(WAIT_LIMIT, &Folder);
    Toolbar = Folder ? GetDlgItem(Folder, IDC_CABINET_COMMANDS) : NULL;
    if (!Toolbar)
    {
        skip("The folder window has no LiberNT command bar\n");
    }
    else
    {
        Pump(2 * SETTLE, NULL);
        SetForegroundWindow(Folder);
        for (i = 0; i < ARRAYSIZE(Buttons); i++)
        {
            if (!ToolbarButton(Toolbar, Buttons[i].Index, &Rect))
                ok(0, "%s: the command bar has no such button\n", Buttons[i].Name);
            else
                TestButton(Buttons[i].Name, &Rect, FALSE);
        }
    }
    if (Folder)
        PostMessageW(Folder, WM_CLOSE, 0, 0);
    UnhookWinEvent(Hook);
    SetCursorPos(Original.x, Original.y);
}

#define ICON_MESSAGE (WM_APP + 1)
#define ICON_REMOVE (WM_APP + 2)
#define ICON_ID 0x5C1C
#define ICON_SETTINGS L"Control Panel\\NotifyIconSettings"

static HWND IconWindow;
static volatile LONG MenusOpened, MenusClosed;

static LRESULT CALLBACK
IconProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HMENU Menu;
    POINT Point;

    if (Message == ICON_REMOVE)
    {
        DestroyWindow(Window);
        PostQuitMessage(0);
        return 0;
    }
    if (Message != ICON_MESSAGE || lParam != WM_RBUTTONUP)
        return DefWindowProcW(Window, Message, wParam, lParam);

    Menu = CreatePopupMenu();
    AppendMenuW(Menu, MF_STRING, 1, L"Second click");
    GetCursorPos(&Point);
    SetForegroundWindow(Window);
    InterlockedIncrement(&MenusOpened);
    TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN, Point.x, Point.y, 0, Window, NULL);
    InterlockedIncrement(&MenusClosed);
    DestroyMenu(Menu);
    return 0;
}

/* The taskbar made a key for the icon when it was added. Finds it by the program and the number of the icon. */
static BOOL
FindIconSettings(PWSTR Name, DWORD Length)
{
    WCHAR Program[MAX_PATH], Path[MAX_PATH];
    DWORD Index, Size, Id;
    BOOL Found = FALSE;
    HKEY Root;

    GetModuleFileNameW(NULL, Program, ARRAYSIZE(Program));
    if (RegOpenKeyExW(HKEY_CURRENT_USER, ICON_SETTINGS, 0, KEY_READ, &Root) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        DWORD Characters = Length;

        if (RegEnumKeyExW(Root, Index, Name, &Characters, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        Size = sizeof(Id);
        if (RegGetValueW(Root, Name, L"UID", RRF_RT_REG_DWORD, NULL, &Id, &Size) != ERROR_SUCCESS || Id != ICON_ID)
            continue;
        Size = sizeof(Path);
        Found = RegGetValueW(Root, Name, L"ExecutablePath", RRF_RT_REG_SZ, NULL, Path, &Size) == ERROR_SUCCESS &&
                !lstrcmpiW(wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') : Path, wcsrchr(Program, L'\\'));
    }
    RegCloseKey(Root);
    return Found;
}

/* An ordinary program with an icon: it opens its menu for every right click that it hears of */
static DWORD WINAPI
IconThread(PVOID Ready)
{
    NOTIFYICONDATAW Icon = { sizeof(Icon) };
    WCHAR Key[MAX_PATH] = ICON_SETTINGS L"\\";
    const UINT Prefix = lstrlenW(Key);
    const DWORD Show = 1;
    WNDCLASSW Class = { 0 };
    BOOL HasKey = FALSE;
    HWND Window;
    MSG Msg;

    Class.lpfnWndProc = IconProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SecondClickIcon";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, Class.hInstance, NULL);
    Icon.hWnd = Window;
    Icon.uID = ICON_ID;
    Icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    Icon.uCallbackMessage = ICON_MESSAGE;
    Icon.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_INFORMATION);
    lstrcpyW(Icon.szTip, L"SecondClickIcon");
    /* New icons are hidden: show this one, as the user can in Settings, and add it again */
    if (Window && Shell_NotifyIconW(NIM_ADD, &Icon))
    {
        HasKey = FindIconSettings(Key + Prefix, ARRAYSIZE(Key) - Prefix);
        if (HasKey)
        {
            RegSetKeyValueW(HKEY_CURRENT_USER, Key, L"IsPromoted", REG_DWORD, &Show, sizeof(Show));
            Shell_NotifyIconW(NIM_DELETE, &Icon);
        }
        if (!HasKey || Shell_NotifyIconW(NIM_ADD, &Icon))
            IconWindow = Window;
    }
    SetEvent(Ready);
    while (IconWindow && GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    if (IconWindow)
        Shell_NotifyIconW(NIM_DELETE, &Icon);
    if (HasKey)
        RegDeleteKeyW(HKEY_CURRENT_USER, Key);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    return 0;
}

static VOID
WaitForCount(volatile LONG *Count, LONG Wanted)
{
    const DWORD Start = GetTickCount();

    while (*Count < Wanted && GetTickCount() - Start < WAIT_LIMIT)
        Pump(50, NULL);
}

START_TEST(TrayIconSecondClick)
{
    NOTIFYICONIDENTIFIER Id = { sizeof(Id) };
    HANDLE Ready = CreateEventW(NULL, TRUE, FALSE, NULL), Thread;
    HRESULT Result;
    POINT Original;
    RECT Rect;

    if (!FindWindowW(L"Shell_TrayWnd", NULL) || !GetCursorPos(&Original))
    {
        skip("There is no taskbar\n");
        CloseHandle(Ready);
        return;
    }
    Thread = CreateThread(NULL, 0, IconThread, Ready, 0, NULL);
    WaitForSingleObject(Ready, WAIT_LIMIT);
    ok(IconWindow != NULL, "The icon was not added\n");
    if (IconWindow)
    {
        Pump(SETTLE, NULL);
        Id.hWnd = IconWindow;
        Id.uID = ICON_ID;
        Result = Shell_NotifyIconGetRect(&Id, &Rect);
        ok(Result == S_OK, "The icon is not on the taskbar: 0x%08lx\n", Result);
        if (Result == S_OK)
        {
            Click(&Rect, TRUE, 0);
            WaitForCount(&MenusOpened, 1);
            ok(MenusOpened == 1 && MenusClosed == 0, "The first click opened %ld menus, %ld closed\n", MenusOpened,
               MenusClosed);
            Pump(GetDoubleClickTime() + SETTLE, NULL);
            Click(&Rect, TRUE, LONG_PRESS);
            Pump(SETTLE, NULL);
            ok(MenusClosed == 1, "The second click closed %ld menus\n", MenusClosed);
            ok(MenusOpened == 1, "The second click opened the menu again\n");
            if (MenusOpened == 1)
            {
                Click(&Rect, TRUE, 0);
                WaitForCount(&MenusOpened, 2);
                ok(MenusOpened == 2, "The third click did not open the menu\n");
                Pump(SETTLE, NULL);
            }
            keybd_event(VK_ESCAPE, 0, 0, 0);
            keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
            WaitForCount(&MenusClosed, MenusOpened);
            ok(MenusClosed == MenusOpened, "Escape left a menu open\n");
        }
        PostMessageW(IconWindow, ICON_REMOVE, 0, 0);
    }
    if (Thread)
    {
        WaitForSingleObject(Thread, WAIT_LIMIT);
        CloseHandle(Thread);
    }
    CloseHandle(Ready);
    SetCursorPos(Original.x, Original.y);
}

/* The windows that the queued messages of a type are for, in queue order. The messages are taken out; one that a hook
   dropped is not counted. */
static UINT
DrainQueue(UINT Message, HWND *Windows, UINT Limit)
{
    UINT Count = 0;
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, Message, Message, PM_REMOVE | PM_NOYIELD))
    {
        if (Msg.message != Message)
            continue;
        if (Count < Limit)
            Windows[Count] = Msg.hwnd;
        Count++;
    }
    return Count;
}

static VOID
EmptyQueue(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE) ||
           PeekMessageW(&Msg, NULL, WM_NCLBUTTONDOWN, WM_NCRBUTTONDBLCLK, PM_REMOVE))
        ;
}

#define SKIP_UNRELATED (WM_APP + 10)

typedef struct _SKIP_QUEUE
{
    HANDLE Skipped, Read, Done;
    HWND Window;
    BOOL Skip;
    BOOL Pending;
    UINT Count;
    UINT Messages[4];
} SKIP_QUEUE;

/* Each thread queues a press, an unrelated message and a release for its own window, then skips the press. Its queue is
   read when the main thread says so. */
static DWORD WINAPI
SkipOnThread(PVOID Param)
{
    SKIP_QUEUE *Queue = Param;
    RECT Button;
    MSG Msg;

    Queue->Window = CreateWindowExW(0, L"SecondClickQueue", L"", WS_POPUP, 100, 100, 100, 40, NULL, NULL,
                                    GetModuleHandleW(NULL), NULL);
    PeekMessageW(&Msg, NULL, WM_NULL, WM_NULL, PM_NOREMOVE);
    PostMessageW(Queue->Window, WM_LBUTTONDOWN, 0, 0);
    PostMessageW(Queue->Window, SKIP_UNRELATED, 0, 0);
    PostMessageW(Queue->Window, WM_LBUTTONUP, 0, 0);
    if (PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
    {
        SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
        LntSkipButtonPress(&Button);
        Queue->Skip = TRUE;
    }
    SetEvent(Queue->Skipped);
    if (WaitForSingleObject(Queue->Read, WAIT_LIMIT) == WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            if (Msg.hwnd == Queue->Window && Queue->Count < ARRAYSIZE(Queue->Messages))
                Queue->Messages[Queue->Count++] = Msg.message;
        }
        Queue->Pending = LntSkipPending();
    }
    SetEvent(Queue->Done);
    DestroyWindow(Queue->Window);
    return 0;
}

/* The second thread skips its press while the first one's hook still waits for its release. Each release must be
   consumed by its own thread, and the unrelated message must stay ahead of it in that queue. */
static VOID
TwoThreadSkips(VOID)
{
    SKIP_QUEUE First = { 0 }, Second = { 0 };
    HANDLE Threads[2];
    UINT i;

    First.Skipped = CreateEventW(NULL, FALSE, FALSE, NULL);
    First.Read = CreateEventW(NULL, FALSE, FALSE, NULL);
    First.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Second.Skipped = CreateEventW(NULL, FALSE, FALSE, NULL);
    Second.Read = CreateEventW(NULL, FALSE, FALSE, NULL);
    Second.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(First.Skipped && First.Read && First.Done && Second.Skipped && Second.Read && Second.Done,
       "The events were not created: %lu\n", GetLastError());
    if (!First.Skipped || !First.Read || !First.Done || !Second.Skipped || !Second.Read || !Second.Done)
        return;

    Threads[0] = CreateThread(NULL, 0, SkipOnThread, &First, 0, NULL);
    ok(Threads[0] != NULL, "The first thread was not created: %lu\n", GetLastError());
    if (Threads[0])
        WaitForSingleObject(First.Skipped, WAIT_LIMIT);
    Threads[1] = CreateThread(NULL, 0, SkipOnThread, &Second, 0, NULL);
    ok(Threads[1] != NULL, "The second thread was not created: %lu\n", GetLastError());
    if (Threads[1])
        WaitForSingleObject(Second.Skipped, WAIT_LIMIT);

    SetEvent(First.Read);
    WaitForSingleObject(First.Done, WAIT_LIMIT);
    SetEvent(Second.Read);
    WaitForSingleObject(Second.Done, WAIT_LIMIT);

    for (i = 0; i < 2; i++)
    {
        const SKIP_QUEUE *Queue = i ? &Second : &First;

        ok(Queue->Skip, "Thread %u: the press was not skipped\n", i + 1);
        ok(Queue->Count == 2, "Thread %u: %u messages are left instead of 2\n", i + 1, Queue->Count);
        if (Queue->Count >= 1)
            ok(Queue->Messages[0] == SKIP_UNRELATED, "Thread %u: the first message is %u, not the unrelated one\n",
               i + 1, Queue->Messages[0]);
        if (Queue->Count >= 2)
            ok(Queue->Messages[1] == WM_NULL, "Thread %u: the release is %u instead of WM_NULL\n", i + 1,
               Queue->Messages[1]);
        ok(!Queue->Pending, "Thread %u: the hook is still waiting for the release\n", i + 1);
    }

    for (i = 0; i < 2; i++)
    {
        if (Threads[i])
        {
            WaitForSingleObject(Threads[i], WAIT_LIMIT);
            CloseHandle(Threads[i]);
        }
    }
    CloseHandle(First.Skipped);
    CloseHandle(First.Read);
    CloseHandle(First.Done);
    CloseHandle(Second.Skipped);
    CloseHandle(Second.Read);
    CloseHandle(Second.Done);
}

#define QUIT_EXIT 74

typedef struct _QUIT_QUEUE
{
    UINT Message;
    WPARAM Exit;
} QUIT_QUEUE;

/* A thread with a quit request in its queue and a button where no press is queued: the request must stay there */
static DWORD WINAPI
QuitOnThread(PVOID Param)
{
    QUIT_QUEUE *Quit = Param;
    RECT Button;
    MSG Msg;

    PostQuitMessage(QUIT_EXIT);
    SetRect(&Button, -32768, -32768, 32767, 32767);
    LntSkipButtonPress(&Button);
    if (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        Quit->Message = Msg.message;
        Quit->Exit = Msg.wParam;
    }
    return 0;
}

static VOID
TestQuitNotSkipped(VOID)
{
    QUIT_QUEUE Quit = { 0 };
    HANDLE Thread;

    Thread = CreateThread(NULL, 0, QuitOnThread, &Quit, 0, NULL);
    ok(Thread != NULL, "The thread was not created: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, WAIT_LIMIT);
        CloseHandle(Thread);
    }
    ok(Quit.Message == WM_QUIT, "The quit request is message %u, not WM_QUIT\n", Quit.Message);
    ok(Quit.Exit == QUIT_EXIT, "The quit request has exit code %Iu, not %u\n", Quit.Exit, QUIT_EXIT);
}

#define HELD_TRIGGER (WM_APP + 11)
#define HELD_THREAD (WM_APP + 12)

static BOOL HeldUp;

static LRESULT CALLBACK
HeldWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == HELD_TRIGGER)
    {
        HeldUp = SendButton(MOUSEEVENTF_LEFTUP);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* The button stays down while its menu closes: the messages queued after its press reach the normal loop, and the
   release is taken out of the queue when it is read */
static VOID
TestHeldPressKeepsQueue(VOID)
{
    WNDCLASSW Class = { 0 };
    UINT Keys = 0, Threads = 0;
    BOOL Sent = FALSE, Released = FALSE;
    HWND Window = NULL;
    RECT Button;
    MSG Msg;

    if (GetSystemMetrics(SM_SWAPBUTTON))
    {
        skip("The buttons are swapped\n");
        return;
    }
    HeldUp = FALSE;
    Class.lpfnWndProc = HeldWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SecondClickHeld";
    ok(RegisterClassW(&Class) != 0, "The window class was not registered: %lu\n", GetLastError());
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 100, 100, 100, 40, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "The window was not created: %lu\n", GetLastError());
    if (Window && SetCursorPos(150, 120))
    {
        Sent = SendButton(MOUSEEVENTF_LEFTDOWN);
        ok(Sent, "The press was not sent: %lu\n", GetLastError());
        if (Sent && MsgWaitForMultipleObjects(0, NULL, FALSE, WAIT_LIMIT, QS_MOUSEBUTTON) == WAIT_OBJECT_0 &&
            PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
        {
            SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
            ok(PostThreadMessageW(GetCurrentThreadId(), HELD_THREAD, 0, 0), "The thread message was not posted: %lu\n",
               GetLastError());
            ok(PostMessageW(Window, WM_KEYDOWN, VK_F6, 0), "The key was not posted: %lu\n", GetLastError());
            ok(PostMessageW(Window, HELD_TRIGGER, 0, 0), "The trigger was not posted: %lu\n", GetLastError());

            LntSkipButtonPress(&Button);
            ok(!PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE), "The press is still queued\n");

            while (!Released)
            {
                while (!Released && PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
                {
                    if (Msg.message == HELD_THREAD && !Msg.hwnd)
                        Threads++;
                    else if (Msg.message == WM_KEYDOWN && Msg.wParam == VK_F6)
                        Keys++;
                    else if (Msg.message == WM_NULL && Msg.hwnd == Window)
                    {
                        Released = TRUE;
                        continue;
                    }
                    DispatchMessageW(&Msg);
                }
                if (!Released && MsgWaitForMultipleObjects(0, NULL, FALSE, WAIT_LIMIT, QS_ALLINPUT) != WAIT_OBJECT_0)
                    break;
            }
            ok(Threads == 1, "The thread message is seen %u times instead of 1\n", Threads);
            ok(Keys == 1, "The key is seen %u times instead of 1\n", Keys);
            ok(Released, "The release is not taken out of the queue\n");
            ok(!LntSkipPending(), "The hook is still waiting for the release\n");
        }
    }
    if (Sent && !HeldUp)
        SendButton(MOUSEEVENTF_LEFTUP);
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

#define MODULE_ROUNDS 3

typedef VOID (WINAPI *SKIP_FROM_MODULE)(const RECT *);
typedef BOOL (WINAPI *PENDING_FROM_MODULE)(VOID);

static const WCHAR ModuleName[] = L"buttonmenu_module.dll";

static BOOL
ModulePath(PWSTR Path, DWORD Length)
{
    DWORD Size = GetModuleFileNameW(NULL, Path, Length);
    PWSTR Name;

    if (!Size || Size + ARRAYSIZE(ModuleName) > Length)
        return FALSE;
    Name = Path + Size;
    while (Name > Path && Name[-1] != L'\\')
        Name--;
    lstrcpyW(Name, ModuleName);
    return TRUE;
}

/* A module that uses the helper loads, skips a press, has the skip cancelled by a second press, and unloads. Each round must
   leave the next free TLS index where the round before left it, and no hook pending */
static VOID
TestModuleCancelUnload(HWND Window)
{
    WCHAR Path[MAX_PATH];
    DWORD Probe[MODULE_ROUNDS] = { 0 };
    BOOL Have;
    UINT Round;

    Have = ModulePath(Path, ARRAYSIZE(Path));
    ok(Have, "No path for the module\n");
    for (Round = 0; Round < MODULE_ROUNDS && Have; Round++)
    {
        SKIP_FROM_MODULE Skip = NULL;
        PENDING_FROM_MODULE Pending = NULL;
        HMODULE Module;
        RECT Button;
        MSG Msg;

        Module = LoadLibraryW(Path);
        ok(Module != NULL, "Round %u: the module was not loaded: %lu\n", Round, GetLastError());
        if (Module)
        {
            Skip = (SKIP_FROM_MODULE)GetProcAddress(Module, "LntSkipFromModule");
            Pending = (PENDING_FROM_MODULE)GetProcAddress(Module, "LntSkipPendingFromModule");
            ok(Skip != NULL && Pending != NULL, "Round %u: the exports are missing\n", Round);
            if (Skip && Pending && PostMessageW(Window, WM_LBUTTONDOWN, 0, 0) &&
                PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
            {
                SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
                Skip(&Button);
                ok(Pending(), "Round %u: the skip is not pending\n", Round);
                ok(PostThreadMessageW(GetCurrentThreadId(), WM_RBUTTONDOWN, 0, 0), "Round %u: the cancel was not posted: %lu\n",
                   Round, GetLastError());
                while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
                    ;
                ok(Pending() == FALSE, "Round %u: the skip is still pending after the cancel\n", Round);
            }
            ok(FreeLibrary(Module), "Round %u: FreeLibrary failed: %lu\n", Round, GetLastError());
            ok(GetModuleHandleW(ModuleName) == NULL, "Round %u: the module is still loaded\n", Round);
        }
        Probe[Round] = TlsAlloc();
        if (Probe[Round] != TLS_OUT_OF_INDEXES)
            TlsFree(Probe[Round]);
    }
    for (Round = 1; Round < MODULE_ROUNDS && Have; Round++)
    {
        ok(Probe[Round] == Probe[Round - 1], "Round %u: the next TLS index moved from %lu to %lu\n", Round, Probe[Round - 1],
           Probe[Round]);
    }
}

typedef struct POOL_HELPER
{
    HANDLE Thread;
    HANDLE Ready;
    HANDLE Release;
    BOOL Skipped;
} POOL_HELPER;

static DWORD WINAPI
PoolHelperThread(PVOID Param)
{
    POOL_HELPER *Helper = (POOL_HELPER *)Param;
    HWND Window;
    RECT Button;
    MSG Msg;

    Window = CreateWindowExW(0, L"STATIC", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    if (Window && PostMessageW(Window, WM_LBUTTONDOWN, 0, 0) &&
        PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
    {
        SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
        LntSkipButtonPress(&Button);
        Helper->Skipped = !PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE);
    }
    SetEvent(Helper->Ready);
    if (Helper->Skipped)
        WaitForSingleObject(Helper->Release, INFINITE);
    if (Window)
        DestroyWindow(Window);
    return 0;
}

/* Threads that skip and then exit without pumping their queue fill the pool. The pool refuses a skip when it is full, and
   the press stays in the queue. Once those threads have exited, their entries must be taken again by the next skip */
static VOID
TestPoolFullAndDeadThreads(HWND Window)
{
    POOL_HELPER Helpers[LNT_SKIP_ENTRIES + 1];
    HANDLE Threads[LNT_SKIP_ENTRIES + 1];
    HANDLE Release;
    UINT Count = 0, Skipped = 0, i;
    BOOL Refused = FALSE;
    RECT Button;
    MSG Msg;

    PostThreadMessageW(GetCurrentThreadId(), WM_RBUTTONDOWN, 0, 0);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        ;
    ok(!LntSkipPending(), "The main thread starts with a skip pending\n");

    Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Release != NULL, "The release event was not created: %lu\n", GetLastError());
    for (i = 0; Release && i < ARRAYSIZE(Helpers) && !Refused; i++)
    {
        Helpers[i].Skipped = FALSE;
        Helpers[i].Release = Release;
        Helpers[i].Ready = CreateEventW(NULL, FALSE, FALSE, NULL);
        Helpers[i].Thread = Helpers[i].Ready ? CreateThread(NULL, 0, PoolHelperThread, &Helpers[i], 0, NULL) : NULL;
        Threads[i] = Helpers[i].Thread;
        Count = i + 1;
        if (!Helpers[i].Thread)
        {
            ok(FALSE, "Helper %u was not started: %lu\n", i, GetLastError());
            break;
        }
        WaitForSingleObject(Helpers[i].Ready, INFINITE);
        if (Helpers[i].Skipped)
            Skipped++;
        else
            Refused = TRUE;
    }
    ok(Skipped > 0, "No helper skip was taken\n");
    ok(Refused, "The pool never refused a skip in %u helpers\n", Count);

    if (PostMessageW(Window, WM_LBUTTONDOWN, 0, 0) && PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
    {
        SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
        LntSkipButtonPress(&Button);
    }
    ok(PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE), "A full pool took the press out of the queue\n");
    ok(!LntSkipPending(), "A full pool left a skip pending on the main thread\n");

    SetEvent(Release);
    if (Count)
        WaitForMultipleObjects(Count, Threads, TRUE, INFINITE);

    if (PostMessageW(Window, WM_LBUTTONDOWN, 0, 0) && PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
    {
        SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
        LntSkipButtonPress(&Button);
    }
    ok(!PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE),
       "The entries of exited threads were not taken again: the press was not taken out\n");
    PostThreadMessageW(GetCurrentThreadId(), WM_RBUTTONDOWN, 0, 0);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        ;
    ok(!LntSkipPending(), "The skip of the main thread is still pending after the cancel\n");

    for (i = 0; i < Count; i++)
    {
        CloseHandle(Helpers[i].Thread);
        CloseHandle(Helpers[i].Ready);
    }
    if (Release)
        CloseHandle(Release);
}

static LONG StaleHookCalls;
static HHOOK StaleHook;

static LRESULT CALLBACK
StaleCountHook(INT Code, WPARAM Remove, LPARAM Param)
{
    InterlockedIncrement(&StaleHookCalls);
    return CallNextHookEx(StaleHook, Code, Remove, Param);
}

/* An entry that names this thread but was left by an earlier thread with the same ID is not this thread's. A skip takes it over
   and must not unhook the hook it holds, because that hook belongs to the earlier thread */
static VOID
TestStaleEntryHook(HWND Window)
{
    RECT Button;
    MSG Msg;
    UINT i, Slot = 0;

    PostThreadMessageW(GetCurrentThreadId(), WM_RBUTTONDOWN, 0, 0);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        ;
    ok(!LntSkipPending(), "The main thread starts with a skip pending\n");

    StaleHook = SetWindowsHookExW(WH_GETMESSAGE, StaleCountHook, NULL, GetCurrentThreadId());
    ok(StaleHook != NULL, "The stale hook was not installed: %lu\n", GetLastError());
    if (!StaleHook)
        return;
    AcquireSRWLockExclusive(&LntSkipLock);
    for (i = 0; i < LNT_SKIP_ENTRIES; i++)
    {
        if (!LntSkipEntries[i].Thread)
        {
            Slot = i;
            break;
        }
    }
    ZeroMemory(&LntSkipEntries[Slot], sizeof(LntSkipEntries[Slot]));
    LntSkipEntries[Slot].Thread = GetCurrentThreadId();
    LntSkipEntries[Slot].Hook = StaleHook;
    ReleaseSRWLockExclusive(&LntSkipLock);

    if (PostMessageW(Window, WM_LBUTTONDOWN, 0, 0) && PeekMessageW(&Msg, NULL, WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
    {
        SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);
        LntSkipButtonPress(&Button);
    }
    InterlockedExchange(&StaleHookCalls, 0);
    PostThreadMessageW(GetCurrentThreadId(), WM_APP, 0, 0);
    PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE);
    ok(InterlockedCompareExchange(&StaleHookCalls, 0, 0) > 0,
       "The skip unhooked the hook of an entry that was not its own\n");

    PostThreadMessageW(GetCurrentThreadId(), WM_RBUTTONDOWN, 0, 0);
    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        ;
    ok(!LntSkipPending(), "The skip is still pending after the cancel\n");
    UnhookWindowsHookEx(StaleHook);
    StaleHook = NULL;
}

/* Other windows of the thread, or child windows of the button's own, have releases queued before the button's: only the
   release of the button's own window is the one that belongs to the press, and the others stay in their order */
START_TEST(SecondClickQueue)
{
    static const struct
    {
        const char *Name;
        UINT Press, Release;
    } Cases[] =
    {
        { "left", WM_LBUTTONDOWN, WM_LBUTTONUP },
        { "right", WM_RBUTTONDOWN, WM_RBUTTONUP },
        { "non-client left", WM_NCLBUTTONDOWN, WM_NCLBUTTONUP },
        { "non-client right", WM_NCRBUTTONDOWN, WM_NCRBUTTONUP },
    };
    WNDCLASSW Class = { 0 };
    HWND Menu, Other, Child;
    UINT i, j, k;

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"SecondClickQueue";
    ok(RegisterClassW(&Class) != 0, "The window class was not registered: %lu\n", GetLastError());
    Menu = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 100, 100, 100, 40, NULL, NULL, Class.hInstance, NULL);
    Other = CreateWindowExW(0, Class.lpszClassName, L"", WS_POPUP, 400, 400, 100, 40, NULL, NULL, Class.hInstance,
                            NULL);
    Child = Menu ? CreateWindowExW(0, Class.lpszClassName, L"", WS_CHILD, 10, 10, 40, 20, Menu, NULL, Class.hInstance,
                                   NULL) : NULL;
    ok(Menu && Other && Child, "The windows were not created: %lu\n", GetLastError());
    for (i = 0; Menu && Other && Child && i < ARRAYSIZE(Cases); i++)
    {
        /* The releases of the other windows are queued before the button's, in this order */
        const struct
        {
            const char *Kind;
            HWND Unrelated[2];
            UINT Count;
        } Orders[] =
        {
            { "other window", { Other }, 1 },
            { "child window", { Child }, 1 },
            { "child window, then other window", { Child, Other }, 2 },
        };

        for (j = 0; j < ARRAYSIZE(Orders); j++)
        {
            HWND Left[4];
            RECT Button;
            UINT Count;
            MSG Msg;

            EmptyQueue();
            ok(PostMessageW(Menu, Cases[i].Press, 0, 0), "%s: the press was not posted\n", Cases[i].Name);
            for (k = 0; k < Orders[j].Count; k++)
                ok(PostMessageW(Orders[j].Unrelated[k], Cases[i].Release, 0, 0), "%s: the release was not posted\n",
                   Cases[i].Name);
            ok(PostMessageW(Menu, Cases[i].Release, 0, 0), "%s: the release was not posted\n", Cases[i].Name);

            /* A posted message carries no position of its own: the button is where the press says it is, and the
               releases are there too, so only the window tells them apart */
            if (!PeekMessageW(&Msg, NULL, Cases[i].Press, Cases[i].Press, PM_NOREMOVE))
            {
                ok(FALSE, "%s, %s: the press is not queued\n", Cases[i].Name, Orders[j].Kind);
                continue;
            }
            SetRect(&Button, Msg.pt.x - 1, Msg.pt.y - 1, Msg.pt.x + 1, Msg.pt.y + 1);

            LntSkipButtonPress(&Button);

            ok(!PeekMessageW(&Msg, NULL, Cases[i].Press, Cases[i].Press, PM_NOREMOVE),
               "%s, %s: the press of the button is still queued for %p (at %ld,%ld)\n", Cases[i].Name, Orders[j].Kind,
               Msg.hwnd, Msg.pt.x, Msg.pt.y);
            Count = DrainQueue(Cases[i].Release, Left, ARRAYSIZE(Left));
            ok(Count == Orders[j].Count, "%s, %s: %u releases are left instead of %u\n", Cases[i].Name,
               Orders[j].Kind, Count, Orders[j].Count);
            for (k = 0; k < Orders[j].Count && k < Count; k++)
                ok(Left[k] == Orders[j].Unrelated[k], "%s, %s: release %u is for %p instead of %p\n", Cases[i].Name,
                   Orders[j].Kind, k + 1, Left[k], Orders[j].Unrelated[k]);
            ok(!LntSkipPending(), "%s, %s: the hook is still waiting for the release\n",
               Cases[i].Name, Orders[j].Kind);
        }
    }
    TwoThreadSkips();
    TestQuitNotSkipped();
    TestHeldPressKeepsQueue();
    TestModuleCancelUnload(Menu);
    TestPoolFullAndDeadThreads(Menu);
    TestStaleEntryHook(Menu);
    EmptyQueue();
    if (Menu)
        DestroyWindow(Menu);
    if (Other)
        DestroyWindow(Other);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
