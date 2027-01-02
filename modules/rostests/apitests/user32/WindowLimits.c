/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Limits of windows, menus and queues, and windows that go away while they are in use
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

#define CLASS_NAME L"WindowLimitsTest"
#define MAX_LEVELS 200
#define POST_LIMIT 10000
#define CHILD_LIMIT 49

static HWND s_Destroy;
static UINT s_DestroyOn;
static HWND s_Moved;
static BOOL s_MoveResult;
static BOOL s_Ring;
static HWND s_CallbackWindow;
static UINT s_Callbacks;
static HHOOK s_Hook;
static HWND s_HookDestroy;
static HWND s_NewParent;
static NCCALCSIZE_PARAMS s_Calc;
static WINDOWPOS s_CalcPos;
static UINT s_CalcCount;

static LRESULT CALLBACK
LimitsProc(HWND hwnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    NCCALCSIZE_PARAMS *Calc;

    if (hwnd == s_Destroy && Message == s_DestroyOn)
    {
        s_Destroy = NULL;
        DestroyWindow(hwnd);
        return 0;
    }
    if (Message == WM_GETMINMAXINFO && s_Ring)
    {
        s_Ring = FALSE;
        s_MoveResult = SetWindowPos(s_Moved, hwnd, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    if (Message == WM_NCCALCSIZE && wParam)
    {
        Calc = (NCCALCSIZE_PARAMS *)lParam;
        s_Calc = *Calc;
        s_CalcPos = *Calc->lppos;
        s_CalcCount++;
    }
    return DefWindowProcW(hwnd, Message, wParam, lParam);
}

static HWND
Make(DWORD Style, HWND Parent)
{
    return CreateWindowExW(0, CLASS_NAME, NULL, Style, 10, 10, 100, 100, Parent, NULL, GetModuleHandleW(NULL), NULL);
}

static void
Drain(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static void
TestNesting(void)
{
    HWND Top, Child, Window, Other, OtherChild, Levels[MAX_LEVELS];
    DWORD Error = 0;
    int Count = 0;

    Top = Child = Make(WS_POPUP, NULL);
    while (Count < MAX_LEVELS)
    {
        SetLastError(0xdeadbeef);
        Window = Make(WS_CHILD, Child);
        if (!Window)
        {
            Error = GetLastError();
            break;
        }
        Levels[Count++] = Child = Window;
    }
    ok(Count == CHILD_LIMIT, "%d children below each other\n", Count);
    ok(Error == ERROR_INVALID_PARAMETER, "error %lu\n", Error);

    Other = Make(WS_POPUP, NULL);
    OtherChild = Make(WS_CHILD, Other);
    SetLastError(0xdeadbeef);
    Window = SetParent(Other, Child);
    ok(!Window && GetLastError() == ERROR_INVALID_PARAMETER, "below the last: %p, error %lu\n", Window, GetLastError());
    SetParent(Other, NULL);
    SetLastError(0xdeadbeef);
    Window = SetParent(Other, Levels[Count - 2]);
    ok(!Window && GetLastError() == ERROR_INVALID_PARAMETER, "one level too many: %p, error %lu\n", Window, GetLastError());
    ok(GetAncestor(Other, GA_PARENT) == GetDesktopWindow(), "one level too many: the parent changed\n");
    SetParent(Other, NULL);
    SetLastError(0xdeadbeef);
    Window = SetParent(Other, Levels[Count - 3]);
    ok(Window == GetDesktopWindow(), "both levels fit: %p, error %lu\n", Window, GetLastError());
    ok(GetAncestor(Other, GA_PARENT) == Levels[Count - 3], "both levels fit: the parent is another one\n");
    ok(IsWindow(OtherChild), "the child is gone\n");
    SetParent(Other, NULL);
    DestroyWindow(Other);
    DestroyWindow(Top);
}

static void
TestPostLimit(void)
{
    HWND Window = Make(WS_POPUP, NULL);
    DWORD Error;
    UINT Count;
    MSG Msg;
    BOOL Ret;
    int Round;

    Drain();
    for (Round = 0; Round < 2; Round++)
    {
        for (Count = 0; Count < 4 * POST_LIMIT; Count++)
        {
            SetLastError(0xdeadbeef);
            if (Round ? !PostThreadMessageW(GetCurrentThreadId(), WM_APP, Count, 0) : !PostMessageW(Window, WM_APP, Count, 0))
                break;
        }
        Error = GetLastError();
        ok(Count == POST_LIMIT, "round %d: %u messages\n", Round, Count);
        ok(Error == ERROR_NOT_ENOUGH_QUOTA, "round %d: error %lu\n", Round, Error);
        Ret = PeekMessageW(&Msg, NULL, WM_APP, WM_APP, PM_REMOVE);
        ok(Ret && Msg.wParam == 0, "round %d: got %d, number %Iu\n", Round, Ret, Msg.wParam);
        Ret = PostMessageW(Window, WM_APP, Count, 0);
        ok(Ret, "round %d: no room after a message was taken\n", Round);
        Count = 0;
        while (PeekMessageW(&Msg, NULL, WM_APP, WM_APP, PM_REMOVE))
            Count++;
        ok(Count == POST_LIMIT, "round %d: %u messages left\n", Round, Count);
    }
    DestroyWindow(Window);
}

static void
CheckStates(HMENU Menu, UINT First, UINT Second, UINT Third, UINT Fourth)
{
    const UINT Expected[] = { First, Second, Third, Fourth };
    UINT Index, State;

    for (Index = 0; Index < _countof(Expected); Index++)
    {
        State = GetMenuState(Menu, Index, MF_BYPOSITION);
        ok(State == Expected[Index], "item %u: state %x, expected %x\n", Index, State, Expected[Index]);
    }
}

static void
TestMenus(void)
{
    HMENU Menu = CreatePopupMenu(), Last, Next;
    UINT State, Level;
    BOOL Ret;

    Ret = CheckMenuRadioItem(Menu, 0, 0xFFFFFFFF, 5, MF_BYCOMMAND);
    ok(!Ret, "an empty menu: got %d\n", Ret);
    AppendMenuW(Menu, MF_STRING, 1, L"1");
    AppendMenuW(Menu, MF_STRING, 5, L"5");
    AppendMenuW(Menu, MF_STRING, 70000, L"70000");
    AppendMenuW(Menu, MF_STRING, 0xFFFFFFFF, L"last");
    CheckMenuItem(Menu, 1, MF_CHECKED);
    CheckMenuItem(Menu, 0xFFFFFFFF, MF_CHECKED);
    Ret = CheckMenuRadioItem(Menu, 0, 0xFFFFFFFF, 5, MF_BYCOMMAND);
    ok(Ret, "the whole range: got %d\n", Ret);
    CheckStates(Menu, 0, MF_CHECKED | MFT_RADIOCHECK, 0, 0);
    Ret = CheckMenuRadioItem(Menu, 1, 0xFFFFFFFF, 2, MF_BYPOSITION);
    ok(Ret, "by position: got %d\n", Ret);
    CheckStates(Menu, 0, MFT_RADIOCHECK, MF_CHECKED | MFT_RADIOCHECK, 0);
    DestroyMenu(Menu);

    Last = CreatePopupMenu();
    AppendMenuW(Last, MF_STRING, 77, L"77");
    for (Level = 1; Level < 40; Level++)
    {
        Next = CreatePopupMenu();
        Ret = AppendMenuW(Next, MF_POPUP, (UINT_PTR)Last, L"a") && AppendMenuW(Next, MF_POPUP, (UINT_PTR)Last, L"b");
        if (!Ret)
        {
            DestroyMenu(Next);
            break;
        }
        Last = Next;
        if (Level == 24)
            break;
    }
    ok(Level == 24, "menu levels %u\n", Level);
    State = GetMenuState(Last, 77, MF_BYCOMMAND);
    ok(State == 0, "the item at the bottom: %x\n", State);
    State = GetMenuState(Last, 12345, MF_BYCOMMAND);
    ok(State == ~0u, "an item that is not there: got %x\n", State);
    DestroyMenu(Last);
}

static VOID CALLBACK
SendCallback(HWND hwnd, UINT Message, ULONG_PTR Data, LRESULT Result)
{
    ok(Message == WM_APP && Data == 7, "message %x, data %Iu\n", Message, (size_t)Data);
    s_CallbackWindow = hwnd;
    s_Callbacks++;
}

static void
TestDestroyInUse(void)
{
    HWND Top, Child, Second;
    BOOL Ret;

    Top = Make(WS_POPUP, NULL);
    s_Destroy = Top;
    s_DestroyOn = WM_APP;
    s_Callbacks = 0;
    s_CallbackWindow = NULL;
    Ret = SendMessageCallbackW(Top, WM_APP, 0, 0, SendCallback, 7);
    ok(Ret, "SendMessageCallback failed\n");
    ok(s_Callbacks == 1 && s_CallbackWindow == Top, "%u callbacks, window %p, expected %p\n", s_Callbacks,
       s_CallbackWindow, Top);
    ok(!IsWindow(Top), "the window is there\n");

    Top = Make(WS_POPUP | WS_VISIBLE, NULL);
    Child = Make(WS_CHILD | WS_VISIBLE, Top);
    Second = Make(WS_CHILD | WS_VISIBLE, Top);
    Drain();
    s_Destroy = Second;
    s_DestroyOn = WM_PAINT;
    Ret = RedrawWindow(Top, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    ok(Ret && !IsWindow(Second) && IsWindow(Child), "update now: got %d, %d, %d\n", Ret, IsWindow(Second), IsWindow(Child));
    Second = Make(WS_CHILD | WS_VISIBLE, Top);
    Drain();
    s_Destroy = Second;
    s_DestroyOn = WM_ERASEBKGND;
    Ret = RedrawWindow(Top, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_ERASENOW);
    ok(Ret && !IsWindow(Second) && IsWindow(Child), "erase now: got %d, %d, %d\n", Ret, IsWindow(Second), IsWindow(Child));
    s_Destroy = NULL;
    DestroyWindow(Top);
}

static LRESULT CALLBACK
CreateHook(int Code, WPARAM wParam, LPARAM lParam)
{
    HWND Window = s_HookDestroy;

    if (Code == HCBT_CREATEWND && Window && !s_NewParent)
    {
        s_HookDestroy = NULL;
        DestroyWindow(Window);
    }
    if (Code == HCBT_SETFOCUS && Window && s_NewParent)
    {
        s_HookDestroy = NULL;
        SetParent((HWND)wParam, s_NewParent);
        DestroyWindow(Window);
    }
    return CallNextHookEx(s_Hook, Code, wParam, lParam);
}

static void
TestHookDestroys(void)
{
    HWND Parent, Child, Previous;
    DWORD Error;

    s_Hook = SetWindowsHookExW(WH_CBT, CreateHook, NULL, GetCurrentThreadId());
    s_NewParent = NULL;
    Parent = Make(WS_POPUP, NULL);
    s_HookDestroy = Parent;
    SetLastError(0xdeadbeef);
    Child = Make(WS_CHILD, Parent);
    Error = GetLastError();
    ok(!Child && Error == ERROR_INVALID_PARAMETER, "child of a destroyed parent: %p, error %lu\n", Child, Error);
    ok(!IsWindow(Parent), "the parent is there\n");
    if (Child)
        DestroyWindow(Child);

    Parent = Make(WS_POPUP, NULL);
    s_HookDestroy = Parent;
    SetLastError(0xdeadbeef);
    Child = Make(WS_POPUP, Parent);
    Error = GetLastError();
    ok(Child != NULL, "popup of a destroyed owner: error %lu\n", Error);
    if (Child)
        DestroyWindow(Child);

    Parent = Make(WS_POPUP | WS_VISIBLE, NULL);
    Child = Make(WS_CHILD | WS_VISIBLE, Parent);
    s_NewParent = Make(WS_POPUP | WS_VISIBLE, NULL);
    Drain();
    s_HookDestroy = Parent;
    SetLastError(0xdeadbeef);
    Previous = SetFocus(Child);
    ok(!Previous && GetLastError() == ERROR_INVALID_PARAMETER, "focus: %p, error %lu\n", Previous, GetLastError());
    ok(GetFocus() != Child, "the child has the focus\n");
    ok(GetActiveWindow() == s_NewParent, "active window %p, expected %p\n", GetActiveWindow(), s_NewParent);
    ok(!IsWindow(Parent), "the old parent is there\n");
    DestroyWindow(s_NewParent);
    s_NewParent = NULL;
    UnhookWindowsHookEx(s_Hook);
}

static void
TestUnlinkedSibling(void)
{
    HWND Walk, New;
    UINT Count;

    s_Moved = Make(WS_POPUP, NULL);
    s_Ring = TRUE;
    New = CreateWindowExW(0, CLASS_NAME, NULL, WS_OVERLAPPEDWINDOW, 10, 10, 200, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(New != NULL && !s_Ring, "no window or no WM_GETMINMAXINFO\n");
    ok(s_MoveResult, "SetWindowPos after a window that is being created failed\n");
    for (Walk = s_Moved, Count = 0; Walk && Count < 10000; Count++)
        Walk = GetWindow(Walk, GW_HWNDNEXT);
    ok(Count < 10000, "the windows after the moved one form a ring\n");
    DestroyWindow(s_Moved);
    for (Walk = New, Count = 0; Walk && Count < 10000; Count++)
        Walk = GetWindow(Walk, GW_HWNDNEXT);
    ok(Count < 10000, "the windows after the new one form a ring\n");
    for (Walk = GetTopWindow(NULL), Count = 0; Walk && Walk != New && Count < 10000; Count++)
        Walk = GetWindow(Walk, GW_HWNDNEXT);
    ok(Walk == New, "the new window is not among the top-level windows\n");
    DestroyWindow(New);
}

static DWORD WINAPI
WindowThread(PVOID Parameter)
{
    HANDLE *Events = Parameter;
    MSG Msg;

    Events[2] = Make(WS_OVERLAPPEDWINDOW | WS_VISIBLE, NULL);
    SetEvent(Events[0]);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
        DispatchMessageW(&Msg);
    return 0;
}

static void
TestOtherThread(void)
{
    HANDLE Events[3], Thread;
    DWORD Id;
    BOOL Ret;

    Events[0] = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, WindowThread, Events, 0, &Id);
    WaitForSingleObject(Events[0], INFINITE);
    s_CalcCount = 0;
    Ret = SetWindowPos(Events[2], NULL, 31, 42, 253, 264, SWP_NOZORDER | SWP_NOACTIVATE);
    ok(Ret, "SetWindowPos failed\n");
    ok(s_CalcCount == 1, "%u WM_NCCALCSIZE\n", s_CalcCount);
    ok(s_CalcPos.hwnd == Events[2] && s_CalcPos.x == 31 && s_CalcPos.y == 42 && s_CalcPos.cx == 253 && s_CalcPos.cy == 264,
       "window %p, %d,%d %dx%d\n", s_CalcPos.hwnd, s_CalcPos.x, s_CalcPos.y, s_CalcPos.cx, s_CalcPos.cy);
    ok(s_Calc.rgrc[0].right - s_Calc.rgrc[0].left == 253, "width %ld\n", s_Calc.rgrc[0].right - s_Calc.rgrc[0].left);
    PostThreadMessageW(Id, WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Events[0]);
}

static void
TestDesktopWindow(void)
{
    HWND Desktop = GetDesktopWindow();
    RAWINPUTDEVICE Device = { 1, 6, RIDEV_INPUTSINK | RIDEV_DEVNOTIFY, Desktop };
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = AddClipboardFormatListener(Desktop);
    ok(Ret, "AddClipboardFormatListener: error %lu\n", GetLastError());
    if (OpenClipboard(NULL))
    {
        EmptyClipboard();
        SetClipboardData(CF_UNICODETEXT, GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 4));
        CloseClipboard();
    }
    SetLastError(0xdeadbeef);
    Ret = RemoveClipboardFormatListener(Desktop);
    ok(Ret, "RemoveClipboardFormatListener: error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = RegisterRawInputDevices(&Device, 1, sizeof(Device));
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "raw input: %d, error %lu\n", Ret, GetLastError());
    Device.dwFlags = RIDEV_REMOVE;
    Device.hwndTarget = NULL;
    RegisterRawInputDevices(&Device, 1, sizeof(Device));

    SetLastError(0xdeadbeef);
    Ret = SetForegroundWindow(Desktop);
    ok(Ret, "SetForegroundWindow: error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    ok(SetCapture(Desktop) == NULL, "SetCapture found a window\n");
    ok(GetCapture() == NULL, "capture %p\n", GetCapture());
    ReleaseCapture();
}

static LRESULT CALLBACK
TurnedProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    RECT *Rect = (RECT *)LParam;
    LONG Swap;

    if (Message == WM_NCCALCSIZE)
    {
        Swap = Rect->left;
        Rect->left = Rect->right;
        Rect->right = Swap;
        Swap = Rect->top;
        Rect->top = Rect->bottom;
        Rect->bottom = Swap;
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void
TestNoRoom(void)
{
    HWND Window = Make(WS_POPUP | WS_VISIBLE, NULL);
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateBitmap(10, 10, 1, 32, NULL);
    HMENU Menu = CreateMenu();
    MENUBARINFO Info = { sizeof(Info) };
    HGDIOBJ Old = SelectObject(Dc, Bitmap);
    RECT Rect;
    BOOL Ret;

    SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)TurnedProc);
    SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetClientRect(Window, &Rect);
    ok(Rect.right == -100 && Rect.bottom == -100, "client area %ld,%ld,%ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
    Ret = PrintWindow(Window, Dc, PW_CLIENTONLY);
    ok(Ret, "PrintWindow failed, error %lu\n", GetLastError());
    DestroyWindow(Window);

    AppendMenuW(Menu, MF_STRING, 1, L"first");
    AppendMenuW(Menu, MF_STRING, 2, L"second");
    Window = CreateWindowExW(0, CLASS_NAME, NULL, WS_POPUP | WS_THICKFRAME | WS_VISIBLE, 10, 10, 1, 100, NULL, Menu,
                             GetModuleHandleW(NULL), NULL);
    Ret = GetMenuBarInfo(Window, OBJID_MENU, 0, &Info);
    GetWindowRect(Window, &Rect);
    ok(Ret, "GetMenuBarInfo failed, error %lu\n", GetLastError());
    ok(Info.rcBar.right - Info.rcBar.left == 0 && Info.rcBar.bottom - Info.rcBar.top == 0, "bar %ld,%ld,%ld,%ld in %ld,%ld,%ld,%ld\n",
       Info.rcBar.left, Info.rcBar.top, Info.rcBar.right, Info.rcBar.bottom, Rect.left, Rect.top, Rect.right, Rect.bottom);
    DestroyWindow(Window);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static void
TestDesktopDrag(void)
{
    HWND Window = Make(WS_POPUP | WS_VISIBLE, NULL);
    BYTE Keys[256] = { 0 };
    POINT Point = { 10, 10 };
    BOOL Ret;

    SetForegroundWindow(Window);
    Drain();
    Keys[VK_LBUTTON] = 0x80;
    SetKeyboardState(Keys);
    PostMessageW(Window, WM_LBUTTONUP, 0, 0);
    SetLastError(0xdeadbeef);
    Ret = DragDetect(GetDesktopWindow(), Point);
    ok(!Ret, "drag on the desktop window: %d\n", Ret);
    ok(GetCapture() == NULL, "capture %p\n", GetCapture());
    Keys[VK_LBUTTON] = 0;
    SetKeyboardState(Keys);
    Drain();
    DestroyWindow(Window);
}

/* A name on the command line runs one of them alone */
static const struct
{
    const char *Name;
    void (*Run)(void);
} Tests[] =
{
    { "nesting", TestNesting },
    { "noroom", TestNoRoom },
    { "postlimit", TestPostLimit },
    { "menus", TestMenus },
    { "destroyinuse", TestDestroyInUse },
    { "hookdestroys", TestHookDestroys },
    { "unlinkedsibling", TestUnlinkedSibling },
    { "otherthread", TestOtherThread },
    { "desktopwindow", TestDesktopWindow },
    { "desktopdrag", TestDesktopDrag },
};

START_TEST(WindowLimits)
{
    WNDCLASSW Class = { 0 };
    char **Arguments;
    ULONG Index;
    int Count;

    Class.lpfnWndProc = LimitsProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CLASS_NAME;
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&Class);

    Count = winetest_get_mainargs(&Arguments);
    for (Index = 0; Index < _countof(Tests); Index++)
    {
        if (Count < 3 || !strcmp(Arguments[2], Tests[Index].Name))
            Tests[Index].Run();
    }
    UnregisterClassW(CLASS_NAME, GetModuleHandleW(NULL));
}
