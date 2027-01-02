/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what a window is told while its menus are used with the keyboard and the mouse
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>

typedef enum
{
    StepEnd,
    StepKey,
    StepClick,
    StepRight,
    StepMiddle,
    StepSide,
    StepMove,
    StepDouble,
} STEP_KIND;

typedef enum
{
    AtBar1,
    AtBar2,
    AtBar3,
    AtBar1Edge,
    AtClient,
    AtItem,
    AtIconLeft,
    AtIconRight,
} PLACE;

typedef struct
{
    STEP_KIND Kind;
    UINT Value;
} STEP;

typedef struct
{
    const char *Name;
    STEP Steps[12];
    const char *Expected;
} CASE;

#define WM_STEP (WM_APP + 1)
#define KEY(Vk) { StepKey, Vk }
#define OPEN "sys f095 enter 0 init "
#define DONE "capture select ffff0000 exit 0 "

static const CASE Cases[] =
{
    { "arrows on the bar",
      { { StepClick, AtBar1 }, KEY(VK_RIGHT), KEY(VK_LEFT), KEY(VK_RIGHT), KEY(VK_UP), KEY(VK_RIGHT), KEY(VK_LEFT), KEY(VK_LEFT),
        KEY(VK_DOWN), KEY(VK_RETURN) },
      OPEN "select 80900000 popup 0 "
      "unpopup 0 select 900000 select 900001 popup 1 select 800064 "
      "unpopup 0 select 900001 select 900000 popup 0 select 800064 "
      "unpopup 0 select 900000 select 900001 popup 1 select 800064 "
      "select 900002 "
      "popup 2 select 800064 "
      "unpopup 0 select 900002 "
      "unpopup 0 select 900001 select 900000 popup 0 select 800064 "
      "select 800065 "
      "unpopup 0 " DONE "command 65 " },
    { "the mouse along the bar",
      { { StepClick, AtBar1 }, { StepMove, AtBar2 }, { StepMove, AtBar3 }, { StepMove, AtBar2 }, { StepClick, AtBar2 } },
      OPEN "select 80900000 popup 0 "
      "unpopup 0 select 80900000 select 80900001 popup 1 "
      "unpopup 0 select 80900001 select 8080012c "
      "select 80900001 popup 1 "
      "unpopup 0 " DONE },
    { "a click outside",
      { { StepClick, AtBar1 }, { StepClick, AtClient } },
      OPEN "select 80900000 popup 0 unpopup 0 " DONE "left " },
    { "an item by mouse",
      { { StepClick, AtBar1 }, { StepClick, AtItem } },
      OPEN "select 80900000 popup 0 select 80800064 unpopup 0 " DONE "command 64 " },
    { "a command on the bar",
      { { StepClick, AtBar3 } },
      OPEN "select 8080012c " DONE "command 12c " },
    { "the other buttons",
      { { StepClick, AtBar1 }, { StepMiddle, AtClient }, { StepRight, AtItem }, { StepSide, AtItem }, KEY(VK_MENU) },
      OPEN "select 80900000 popup 0 middle middleup select 80800064 rightup side sideup unpopup 0 " DONE },
    { "a click on the bar after Escape",
      { { StepClick, AtBar1Edge }, KEY(VK_DOWN), KEY(VK_ESCAPE), { StepClick, AtBar1 }, { StepClick, AtBar1Edge } },
      OPEN "select 80900000 popup 0 select 800064 unpopup 0 select 900000 popup 0 unpopup 0 " DONE },
    { "a double click on the bar",
      { { StepDouble, AtBar1 }, KEY(VK_ESCAPE), KEY(VK_ESCAPE) },
      OPEN "select 80900000 popup 0 unpopup 0 select 900000 " DONE },
    { "a double click on an item",
      { { StepClick, AtBar1Edge }, { StepDouble, AtItem } },
      OPEN "select 80900000 popup 0 select 80800064 unpopup 0 " DONE "command 64 left " },
    { "a popup menu",
      { { StepRight, AtClient }, KEY(VK_UP), KEY(VK_RETURN), KEY(VK_LEFT), KEY(VK_RIGHT), KEY(VK_ESCAPE), KEY(VK_ESCAPE) },
      "enter 1 init popup 0 rightup select 900002 popup 2 select 800064 unpopup 0 select 900002 popup 2 select 800064 "
      "unpopup 0 select 900002 capture unpopup 0 select ffff0000 exit 1 tracked 0 " },
    { "two clicks on the icon",
      { { StepClick, AtIconLeft }, { StepClick, AtIconRight } },
      "sys f093 enter 0 init select a0900000 popup 10000 unpopup 20000000 " DONE },
    { "a double click on the icon",
      { { StepDouble, AtIconLeft } },
      "sys f093 enter 0 init select a0900000 popup 10000 unpopup 20000000 " DONE "sys f060 close " },
};

static HWND Window;
static HMENU FirstPopup;
static char Log[2048];
static const STEP *Next;
static STEP Running;
static UINT LastKey;
static UINT Releases;
static POINT Target;
static BOOL Exited;

static void
Record(const char *Format, ...)
{
    char Text[40];
    va_list Arguments;

    va_start(Arguments, Format);
    StringCchVPrintfA(Text, _countof(Text), Format, Arguments);
    va_end(Arguments);
    StringCchCatA(Log, _countof(Log), Text);
}

static HMENU
MakePopup(BOOL Nested)
{
    HMENU Menu = CreatePopupMenu();

    AppendMenuW(Menu, MF_STRING, 100, L"Item 100");
    AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
    if (Nested)
        AppendMenuW(Menu, MF_POPUP, (UINT_PTR)MakePopup(FALSE), L"Sub Menu");
    else
        AppendMenuW(Menu, MF_STRING, 101, L"Item 101");
    return Menu;
}

static POINT
Where(PLACE Place)
{
    TITLEBARINFO Title = { sizeof(Title) };
    MENUBARINFO Bar = { sizeof(Bar) };
    POINT Point = { 0 };
    RECT Rect = { 0 };

    if (Place <= AtBar1Edge)
    {
        GetMenuBarInfo(Window, OBJID_MENU, Place == AtBar1Edge ? 1 : Place - AtBar1 + 1, &Bar);
        Rect = Bar.rcBar;
        if (Place == AtBar1Edge)
            Rect.right = Rect.left + 6;
    }
    else if (Place == AtClient)
    {
        GetWindowRect(Window, &Rect);
        Rect.left += 240;
        Rect.top += 180;
    }
    else if (Place == AtItem)
    {
        GetMenuItemRect(NULL, FirstPopup, 0, &Rect);
    }
    else
    {
        GetTitleBarInfo(Window, &Title);
        Rect = Title.rcTitleBar;
        Rect.right = Rect.left - (Place == AtIconRight ? 2 : GetSystemMetrics(SM_CXSMICON) - 2);
        Rect.left = Rect.right;
    }
    Point.x = (Rect.left + Rect.right) / 2;
    Point.y = (Rect.top + Rect.bottom) / 2;
    return Point;
}

/* The button or key is up again and no input is left in the queue */
static BOOL
IsInputRead(void)
{
    return !(GetAsyncKeyState(LastKey) & 0x8000) && !(HIWORD(GetQueueStatus(QS_INPUT)) & QS_INPUT);
}

static void
DoStep(void)
{
    static const struct { UINT Vk; DWORD Down; DWORD Up; DWORD Data; } Buttons[] =
    {
        [StepClick] = { VK_LBUTTON, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, 0 },
        [StepRight] = { VK_RBUTTON, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP, 0 },
        [StepMiddle] = { VK_MBUTTON, MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP, 0 },
        [StepSide] = { VK_XBUTTON1, MOUSEEVENTF_XDOWN, MOUSEEVENTF_XUP, XBUTTON1 },
        [StepDouble] = { VK_LBUTTON, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, 0 },
    };
    INPUT Input[4] = { { 0 } };
    STEP Step = *Next;
    UINT Count = 0, i;
    POINT Point;

    if (Step.Kind == StepEnd)
        return;
    Next++;
    Running = Step;
    Releases = Step.Kind == StepDouble ? 2 : 1;
    if (Step.Kind == StepKey)
    {
        LastKey = Step.Value;
        for (i = 0; i < 2; i++)
        {
            Input[i].type = INPUT_KEYBOARD;
            Input[i].ki.wVk = (WORD)Step.Value;
            Input[i].ki.dwFlags = i ? KEYEVENTF_KEYUP : 0;
        }
        SendInput(2, Input, sizeof(INPUT));
        return;
    }

    Point = Where((PLACE)Step.Value);
    Target = Point;
    SetCursorPos(Point.x, Point.y);
    if (Step.Kind == StepMove)
        return;
    LastKey = Buttons[Step.Kind].Vk;
    for (i = 0; i < (Step.Kind == StepDouble ? 2 : 1); i++)
    {
        Input[Count].type = INPUT_MOUSE;
        Input[Count].mi.mouseData = Buttons[Step.Kind].Data;
        Input[Count++].mi.dwFlags = Buttons[Step.Kind].Down;
        Input[Count].type = INPUT_MOUSE;
        Input[Count].mi.mouseData = Buttons[Step.Kind].Data;
        Input[Count++].mi.dwFlags = Buttons[Step.Kind].Up;
    }
    SendInput(Count, Input, sizeof(INPUT));
}

/* A menu loop reads the last message of the step: the next one follows once the loop is done with it */
static LRESULT CALLBACK
FilterProc(INT Code, WPARAM wParam, LPARAM lParam)
{
    const MSG *Msg = (const MSG *)lParam;

    if (Code == MSGF_MENU && Releases != 0)
    {
        switch (Msg->message)
        {
            case WM_KEYUP:
            case WM_SYSKEYUP:
            case WM_LBUTTONUP:
            case WM_RBUTTONUP:
            case WM_MBUTTONUP:
            case WM_XBUTTONUP:
                if (Running.Kind != StepMove && --Releases == 0)
                    PostMessageW(Window, WM_STEP, 0, 0);
                break;
            case WM_MOUSEMOVE:
                if (Running.Kind == StepMove && Msg->pt.x == Target.x && Msg->pt.y == Target.y)
                {
                    Releases = 0;
                    PostMessageW(Window, WM_STEP, 0, 0);
                }
                break;
        }
    }
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static BOOL
IsAtCursor(LPARAM lParam)
{
    POINT Point;

    GetCursorPos(&Point);
    return lParam == MAKELPARAM(Point.x, Point.y);
}

static LRESULT CALLBACK
MenuProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    HMENU Menu;
    POINT Point;

    switch (Message)
    {
        case WM_ENTERIDLE:
            /* A loop that skips the release of a key by itself shows it to no hook */
            if (wParam == MSGF_MENU && Releases != 0 && Running.Kind != StepMove && IsInputRead())
            {
                Releases = 0;
                PostMessageW(hWnd, WM_STEP, 0, 0);
            }
            return 0;
        case WM_STEP:
            DoStep();
            return 0;

        case WM_ENTERMENULOOP:
            Record("enter %Ix ", wParam);
            break;
        case WM_EXITMENULOOP:
            Record("exit %Ix ", wParam);
            Exited = TRUE;
            break;
        case WM_INITMENU:
            Record("init ");
            break;
        case WM_INITMENUPOPUP:
            Record("popup %Ix ", lParam);
            break;
        case WM_UNINITMENUPOPUP:
            Record("unpopup %Ix ", lParam);
            break;
        case WM_MENUSELECT:
            Record("select %Ix ", wParam);
            break;
        case WM_CAPTURECHANGED:
            Record("capture ");
            break;
        case WM_SYSCOMMAND:
            Record("sys %Ix ", wParam);
            break;
        case WM_COMMAND:
            Record("command %Ix ", wParam);
            break;
        case WM_CLOSE:
            Record("close ");
            return 0;

        case WM_LBUTTONDOWN:
            Record("left ");
            break;
        case WM_MBUTTONDOWN:
            Record(IsAtCursor(lParam) ? "middle " : "middle elsewhere ");
            return 0;
        case WM_MBUTTONUP:
            Record(IsAtCursor(lParam) ? "middleup " : "middleup elsewhere ");
            return 0;
        case WM_XBUTTONDOWN:
            Record(IsAtCursor(lParam) ? "side " : "side elsewhere ");
            return TRUE;
        case WM_XBUTTONUP:
            Record(IsAtCursor(lParam) ? "sideup " : "sideup elsewhere ");
            return TRUE;
        case WM_RBUTTONUP:
            Record(IsAtCursor(lParam) ? "rightup " : "rightup elsewhere ");
            return 0;

        case WM_RBUTTONDOWN:
            Menu = MakePopup(TRUE);
            GetCursorPos(&Point);
            Record("tracked %d ", TrackPopupMenuEx(Menu, TPM_RETURNCMD, Point.x, Point.y, hWnd, NULL));
            DestroyMenu(Menu);
            return 0;
    }
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

START_TEST(MenuTrackingMessages)
{
    UINT DoubleClick = GetDoubleClickTime(), i;
    WNDCLASSW Class = { 0 };
    HMENU Bar = CreateMenu();
    POINT Cursor;
    HHOOK Hook;
    MSG Msg;

    Class.lpfnWndProc = MenuProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = L"MenuTrackingMessages";
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    FirstPopup = MakePopup(FALSE);
    AppendMenuW(Bar, MF_POPUP, (UINT_PTR)FirstPopup, L"&File");
    AppendMenuW(Bar, MF_POPUP, (UINT_PTR)MakePopup(TRUE), L"&Edit");
    AppendMenuW(Bar, MF_STRING, 300, L"&Run");
    Window = CreateWindowExW(WS_EX_TOPMOST, Class.lpszClassName, L"Menu", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 150, 60, 400, 300,
                             NULL, Bar, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (!Window)
        return;
    Hook = SetWindowsHookExW(WH_MSGFILTER, FilterProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    GetCursorPos(&Cursor);
    SetDoubleClickTime(5000);
    SetForegroundWindow(Window);

    for (i = 0; i < _countof(Cases); i++)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        Log[0] = 0;
        Exited = FALSE;
        Next = Cases[i].Steps;
        DoStep();
        while (!Exited || !IsInputRead())
        {
            if (GetMessageW(&Msg, NULL, 0, 0) <= 0)
                break;
            DispatchMessageW(&Msg);
        }
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        ok(Next->Kind == StepEnd, "%s: %u steps are left\n", Cases[i].Name,
           (UINT)(Cases[i].Steps + _countof(Cases[i].Steps) - Next));
        ok(!strcmp(Log, Cases[i].Expected), "%s: got\n%s\nexpected\n%s\n", Cases[i].Name, Log, Cases[i].Expected);
    }

    UnhookWindowsHookEx(Hook);
    SetDoubleClickTime(DoubleClick);
    SetCursorPos(Cursor.x, Cursor.y);
    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
