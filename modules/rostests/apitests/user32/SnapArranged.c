/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a window is arranged on a part of the work area, and how it leaves it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CLASSNAME L"SnapArranged"
#define WINDOW_X 300
#define WINDOW_Y 200
#define WINDOW_W 400
#define WINDOW_H 300
/* A sizing frame reaches this far out of the part of the work area the window is seen on */
#define MAX_BORDER 8

typedef enum { NORMAL, LEFT, RIGHT, TOP_LEFT, TOP_RIGHT, BOTTOM_LEFT, TALL, TOP_HALF, MAXIMIZED } PLACE;

static const char *s_PlaceNames[] =
{
    "normal", "left", "right", "top left", "top right", "bottom left", "tall", "top half", "maximized"
};
static BOOL (WINAPI *pIsWindowArranged)(HWND);
static RECT s_Work;
static HWND s_Window;
static BOOL s_Ended;
static BOOL s_Marked;
static UINT s_Changes;
static POINT s_Path[4];
static UINT s_Steps;
static UINT s_Step;
static BOOL s_Escape;

static void Mouse(DWORD Flags, LONG X, LONG Y)
{
    INPUT Input = { 0 };

    Input.type = INPUT_MOUSE;
    Input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK | Flags;
    Input.mi.dx = ((X - GetSystemMetrics(SM_XVIRTUALSCREEN)) * 65536 + 32768) / GetSystemMetrics(SM_CXVIRTUALSCREEN);
    Input.mi.dy = ((Y - GetSystemMetrics(SM_YVIRTUALSCREEN)) * 65536 + 32768) / GetSystemMetrics(SM_CYVIRTUALSCREEN);
    SendInput(1, &Input, sizeof(Input));
}

static void Key(WORD Vk, DWORD Flags)
{
    INPUT Input = { 0 };

    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Vk;
    Input.ki.dwFlags = Flags;
    SendInput(1, &Input, sizeof(Input));
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
        case WM_MOVING:
        case WM_SIZING:
            s_Step++;
            if (s_Step < s_Steps)
                Mouse(0, s_Path[s_Step].x, s_Path[s_Step].y);
            else if (s_Escape)
                Key(VK_ESCAPE, 0);
            else
                Mouse(MOUSEEVENTF_LEFTUP, s_Path[s_Steps - 1].x, s_Path[s_Steps - 1].y);
            break;

        case WM_EXITSIZEMOVE:
            s_Ended = TRUE;
            break;

        case WM_WINDOWPOSCHANGED:
            if ((((WINDOWPOS *)LParam)->flags & (SWP_NOSIZE | SWP_NOMOVE)) != (SWP_NOSIZE | SWP_NOMOVE))
                s_Changes++;
            break;

        case WM_KEYDOWN:
            if (WParam == 'A')
                s_Marked = TRUE;
            break;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void Pump(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void Create(DWORD Style)
{
    MSG Message;

    if (s_Window != NULL)
        DestroyWindow(s_Window);
    s_Window = CreateWindowExW(WS_EX_TOPMOST, CLASSNAME, L"Snap", Style | WS_VISIBLE, WINDOW_X, WINDOW_Y, WINDOW_W, WINDOW_H,
                               NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(s_Window != NULL, "CreateWindowEx failed: %lu\n", GetLastError());
    SetForegroundWindow(s_Window);
    Pump();
    /* The input comes in order, so the key says that the window has the foreground and saw what went before */
    s_Marked = FALSE;
    Key('A', 0);
    Key('A', KEYEVENTF_KEYUP);
    while (!s_Marked && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

/* Drags from a point given from the top left corner of the window through the points of the path */
static void Drag(LONG GrabX, LONG GrabY, UINT Steps, const POINT *Path, BOOL Escape)
{
    RECT Rect;
    MSG Message;

    GetWindowRect(s_Window, &Rect);
    CopyMemory(s_Path, Path, Steps * sizeof(*Path));
    s_Steps = Steps;
    s_Step = 0;
    s_Ended = FALSE;
    s_Escape = Escape;
    Mouse(0, Rect.left + GrabX, Rect.top + GrabY);
    Mouse(MOUSEEVENTF_LEFTDOWN, Rect.left + GrabX, Rect.top + GrabY);
    Mouse(0, Path[0].x, Path[0].y);
    while (!s_Ended && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    if (Escape)
    {
        Key(VK_ESCAPE, KEYEVENTF_KEYUP);
        Mouse(MOUSEEVENTF_LEFTUP, Path[Steps - 1].x, Path[Steps - 1].y);
    }
    Pump();
}

static void DropAt(LONG X, LONG Y)
{
    POINT Path[2] = { { WINDOW_X + 220, WINDOW_Y + 60 }, { X, Y } };

    Drag(200, 15, 2, Path, FALSE);
}

static BOOL Near(LONG Value, LONG Expected)
{
    return Value >= Expected - MAX_BORDER && Value <= Expected + MAX_BORDER;
}

#define CheckPlace(Place, What) CheckPlace_(__LINE__, Place, What)
static void CheckPlace_(int Line, PLACE Place, const char *What)
{
    LONG MiddleX = (s_Work.left + s_Work.right) / 2;
    LONG MiddleY = (s_Work.top + s_Work.bottom) / 2;
    RECT Expected = s_Work;
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    RECT Rect;
    BOOL Arranged;

    switch (Place)
    {
        case NORMAL: SetRect(&Expected, WINDOW_X, WINDOW_Y, WINDOW_X + WINDOW_W, WINDOW_Y + WINDOW_H); break;
        case LEFT: Expected.right = MiddleX; break;
        case RIGHT: Expected.left = MiddleX; break;
        case TOP_LEFT: Expected.right = MiddleX; Expected.bottom = MiddleY; break;
        case TOP_RIGHT: Expected.left = MiddleX; Expected.bottom = MiddleY; break;
        case BOTTOM_LEFT: Expected.right = MiddleX; Expected.top = MiddleY; break;
        case TALL: Expected.left = WINDOW_X; Expected.right = WINDOW_X + WINDOW_W; break;
        case TOP_HALF: Expected.bottom = MiddleY; break;
        case MAXIMIZED: break;
    }
    GetWindowRect(s_Window, &Rect);
    ok_(__FILE__, Line)(Near(Rect.left, Expected.left) && Near(Rect.top, Expected.top) && Near(Rect.right, Expected.right) &&
                        Near(Rect.bottom, Expected.bottom), "%s: the window is at %s, expected %s\n", What,
                        wine_dbgstr_rect(&Rect), s_PlaceNames[Place]);
    ok_(__FILE__, Line)(IsZoomed(s_Window) == (Place == MAXIMIZED), "%s: IsZoomed %d\n", What, IsZoomed(s_Window));
    Arranged = pIsWindowArranged(s_Window);
    ok_(__FILE__, Line)(!!Arranged == (Place != NORMAL && Place != MAXIMIZED), "%s: IsWindowArranged %d\n", What, Arranged);
    GetWindowPlacement(s_Window, &Placement);
    SetRect(&Expected, WINDOW_X, WINDOW_Y, WINDOW_X + WINDOW_W, WINDOW_Y + WINDOW_H);
    OffsetRect(&Expected, -s_Work.left, -s_Work.top);
    ok_(__FILE__, Line)(EqualRect(&Placement.rcNormalPosition, &Expected), "%s: the normal place is %s\n", What,
                        wine_dbgstr_rect(&Placement.rcNormalPosition));
}

/* The value is the first parameter and not the pointer */
static void Test_Settings(void)
{
    static const struct { UINT Get, Set; } Settings[] =
    {
        { SPI_GETWINARRANGING, SPI_SETWINARRANGING },
        { SPI_GETDOCKMOVING, SPI_SETDOCKMOVING },
        { SPI_GETSNAPSIZING, SPI_SETSNAPSIZING },
        { SPI_GETDRAGFROMMAXIMIZE, SPI_SETDRAGFROMMAXIMIZE },
    };
    BOOL Saved, Value;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Settings); Index++)
    {
        winetest_push_context("setting %x", Settings[Index].Set);
        Saved = -1;
        ok(SystemParametersInfoW(Settings[Index].Get, 0, &Saved, 0), "reading failed: %lu\n", GetLastError());
        ok(Saved == TRUE, "the setting is %d\n", Saved);
        ok(SystemParametersInfoW(Settings[Index].Set, FALSE, (PVOID)1, 0), "clearing failed: %lu\n", GetLastError());
        Value = -1;
        SystemParametersInfoW(Settings[Index].Get, 0, &Value, 0);
        ok(Value == FALSE, "cleared: %d\n", Value);
        ok(SystemParametersInfoW(Settings[Index].Set, TRUE, NULL, 0), "setting failed: %lu\n", GetLastError());
        Value = -1;
        SystemParametersInfoW(Settings[Index].Get, 0, &Value, 0);
        ok(Value == TRUE, "set: %d\n", Value);
        winetest_pop_context();
    }
}

static void Test_Zones(void)
{
    LONG MiddleY = (s_Work.top + s_Work.bottom) / 2;

    Create(WS_OVERLAPPEDWINDOW);
    DropAt(s_Work.left, MiddleY);
    CheckPlace(LEFT, "left edge");
    Create(WS_OVERLAPPEDWINDOW);
    DropAt(s_Work.right - 1, MiddleY);
    CheckPlace(RIGHT, "right edge");
    Create(WS_OVERLAPPEDWINDOW);
    DropAt(s_Work.left, s_Work.top + 100);
    CheckPlace(TOP_LEFT, "left edge near the top");
    Create(WS_OVERLAPPEDWINDOW);
    DropAt(s_Work.left, s_Work.bottom - 100);
    CheckPlace(BOTTOM_LEFT, "left edge near the bottom");
    Create(WS_OVERLAPPEDWINDOW);
    DropAt(s_Work.right - 100, s_Work.top);
    CheckPlace(TOP_RIGHT, "top edge near the right");
    Create(WS_OVERLAPPEDWINDOW);
    DropAt((s_Work.left + s_Work.right) / 2, s_Work.top);
    CheckPlace(MAXIMIZED, "top edge");
    ShowWindow(s_Window, SW_RESTORE);
    CheckPlace(NORMAL, "top edge, restored");
}

static void Test_Refused(void)
{
    static const struct { DWORD Style; UINT Setting; } Cases[] =
    {
        { WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX, 0 },
        { WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME, 0 },
        { WS_OVERLAPPEDWINDOW, SPI_SETWINARRANGING },
        { WS_OVERLAPPEDWINDOW, SPI_SETDOCKMOVING },
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        winetest_push_context("case %u", Index);
        if (Cases[Index].Setting != 0)
            SystemParametersInfoW(Cases[Index].Setting, FALSE, NULL, 0);
        Create(Cases[Index].Style);
        DropAt(s_Work.left, (s_Work.top + s_Work.bottom) / 2);
        ok(!pIsWindowArranged(s_Window), "the window is arranged\n");
        if (Cases[Index].Setting != 0)
            SystemParametersInfoW(Cases[Index].Setting, TRUE, NULL, 0);
        winetest_pop_context();
    }
}

static void CreateLeft(void)
{
    Create(WS_OVERLAPPEDWINDOW);
    DropAt(s_Work.left, (s_Work.top + s_Work.bottom) / 2);
    CheckPlace(LEFT, "arranged");
    SetForegroundWindow(s_Window);
    Pump();
}

static void Test_Show(void)
{
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    RECT Before, After;

    CreateLeft();
    ShowWindow(s_Window, SW_MINIMIZE);
    ok(!pIsWindowArranged(s_Window), "a minimized window is arranged\n");
    ShowWindow(s_Window, SW_RESTORE);
    CheckPlace(LEFT, "minimized and restored");
    ShowWindow(s_Window, SW_HIDE);
    ok(pIsWindowArranged(s_Window), "a hidden window is not arranged\n");
    ShowWindow(s_Window, SW_SHOWNA);
    CheckPlace(LEFT, "hidden and shown");
    ShowWindow(s_Window, SW_RESTORE);
    CheckPlace(NORMAL, "restored");

    CreateLeft();
    ShowWindow(s_Window, SW_MAXIMIZE);
    CheckPlace(MAXIMIZED, "arranged and maximized");
    ShowWindow(s_Window, SW_RESTORE);
    CheckPlace(NORMAL, "arranged, maximized and restored");

    CreateLeft();
    GetWindowPlacement(s_Window, &Placement);
    SetWindowPlacement(s_Window, &Placement);
    CheckPlace(NORMAL, "its own placement set");

    CreateLeft();
    GetWindowRect(s_Window, &Before);
    SetWindowPos(s_Window, NULL, 0, 0, Before.right - Before.left + 40, Before.bottom - Before.top, SWP_NOMOVE | SWP_NOZORDER);
    ok(pIsWindowArranged(s_Window), "a widened window is not arranged\n");
    GetWindowRect(s_Window, &Before);
    ShowWindow(s_Window, SW_MINIMIZE);
    ShowWindow(s_Window, SW_RESTORE);
    GetWindowRect(s_Window, &After);
    ok(EqualRect(&Before, &After), "widened to %s, back at %s\n", wine_dbgstr_rect(&Before), wine_dbgstr_rect(&After));
    ShowWindow(s_Window, SW_RESTORE);
    CheckPlace(NORMAL, "widened and restored");

    Create(WS_OVERLAPPEDWINDOW);
    SetWindowPos(s_Window, NULL, Before.left, Before.top, Before.right - Before.left, Before.bottom - Before.top, SWP_NOZORDER);
    ok(!pIsWindowArranged(s_Window), "a window put there by SetWindowPos is arranged\n");
}

static void Test_Pull(void)
{
    RECT Before, After;
    POINT Path[2];

    CreateLeft();
    GetWindowRect(s_Window, &Before);
    Path[0].x = Before.left + 220;
    Path[0].y = Before.top + 15;
    Path[1].x = Before.left + 260;
    Path[1].y = Before.top + 15;
    Drag(200, 15, 2, Path, FALSE);
    GetWindowRect(s_Window, &After);
    OffsetRect(&Before, 60, 0);
    ok(EqualRect(&Before, &After), "pulled to the side: at %s, expected %s\n", wine_dbgstr_rect(&After), wine_dbgstr_rect(&Before));
    ok(pIsWindowArranged(s_Window), "pulled to the side: not arranged\n");

    CreateLeft();
    GetWindowRect(s_Window, &Before);
    Path[0].x = Before.left + 220;
    Path[0].y = Before.top + 15;
    Path[1].x = Before.left + 220;
    Path[1].y = Before.top + 15 + 34;
    Drag(200, 15, 2, Path, FALSE);
    GetWindowRect(s_Window, &After);
    OffsetRect(&Before, 20, 0);
    ok(EqualRect(&Before, &After), "pulled down 34: at %s, expected %s\n", wine_dbgstr_rect(&After), wine_dbgstr_rect(&Before));
    ok(pIsWindowArranged(s_Window), "pulled down 34: not arranged\n");

    CreateLeft();
    GetWindowRect(s_Window, &Before);
    Path[0].x = Before.left + 220;
    Path[0].y = Before.top + 15;
    Path[1].x = Before.left + 220;
    Path[1].y = Before.top + 15 + 60;
    Drag(200, 15, 2, Path, FALSE);
    GetWindowRect(s_Window, &After);
    ok(After.right - After.left == WINDOW_W && After.bottom - After.top == WINDOW_H, "pulled down 60: at %s\n",
       wine_dbgstr_rect(&After));
    ok(!pIsWindowArranged(s_Window), "pulled down 60: arranged\n");

    CreateLeft();
    Drag(200, 15, 2, Path, TRUE);
    CheckPlace(LEFT, "pulled down and Escape");
}

static void Test_Border(void)
{
    POINT Path[2] = { { WINDOW_X + 200, WINDOW_Y - 50 }, { WINDOW_X + 200, s_Work.top + 2 } };
    RECT Rect;

    Create(WS_OVERLAPPEDWINDOW);
    Drag(200, 3, 2, Path, FALSE);
    CheckPlace(TALL, "top border at the top");

    Path[1].y = s_Work.top + 20;
    Create(WS_OVERLAPPEDWINDOW);
    Drag(200, 3, 2, Path, FALSE);
    GetWindowRect(s_Window, &Rect);
    ok(!pIsWindowArranged(s_Window), "top border below the top: arranged at %s\n", wine_dbgstr_rect(&Rect));

    Create(WS_OVERLAPPEDWINDOW);
    SendMessageW(s_Window, WM_NCLBUTTONDBLCLK, HTTOP, MAKELPARAM(WINDOW_X + 200, WINDOW_Y + 3));
    CheckPlace(TALL, "double click on the top border");
    SendMessageW(s_Window, WM_NCLBUTTONDBLCLK, HTTOP, MAKELPARAM(WINDOW_X + 200, s_Work.top + 3));
    CheckPlace(NORMAL, "second double click on the top border");
    SendMessageW(s_Window, WM_NCLBUTTONDBLCLK, HTBOTTOM, MAKELPARAM(WINDOW_X + 200, WINDOW_Y + WINDOW_H - 3));
    CheckPlace(TALL, "double click on the bottom border");
}

static void PressArrow(WORD Vk)
{
    SetForegroundWindow(s_Window);
    Pump();
    Key(VK_LWIN, 0);
    Key(Vk, KEYEVENTF_EXTENDEDKEY);
    Key(Vk, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP);
    Key(VK_LWIN, KEYEVENTF_KEYUP);
}

static void WaitForChange(void)
{
    MSG Message;

    while (s_Changes == 0 && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    Pump();
}

typedef struct { WORD Vk; PLACE Place; const char *What; } KEY_CASE;

static void Test_KeyRow(DWORD Style, UINT Count, const KEY_CASE *Cases)
{
    UINT Index;

    Create(Style);
    for (Index = 0; Index < Count; Index++)
    {
        s_Changes = 0;
        PressArrow(Cases[Index].Vk);
        WaitForChange();
        CheckPlace(Cases[Index].Place, Cases[Index].What);
    }
}

static void Test_Keys(void)
{
    static const KEY_CASE Sides[] =
    {
        { VK_LEFT, LEFT, "Left" },
        { VK_LEFT, RIGHT, "Left, Left" },
        { VK_LEFT, NORMAL, "Left three times" },
        { VK_RIGHT, RIGHT, "Right" },
        { VK_RIGHT, LEFT, "Right, Right" },
        { VK_RIGHT, NORMAL, "Right three times" },
    };
    static const KEY_CASE Up[] =
    {
        { VK_UP, MAXIMIZED, "Up" },
        { VK_UP, TOP_HALF, "Up, Up" },
    };
    static const KEY_CASE Quarters[] =
    {
        { VK_LEFT, LEFT, "Left without a maximize box" },
        { VK_UP, TOP_LEFT, "Up from the left half" },
        { VK_DOWN, LEFT, "Down from the top left" },
        { VK_DOWN, BOTTOM_LEFT, "Down from the left half" },
        { VK_UP, LEFT, "Up from the bottom left" },
    };

    Test_KeyRow(WS_OVERLAPPEDWINDOW, ARRAYSIZE(Sides), Sides);
    Test_KeyRow(WS_OVERLAPPEDWINDOW, ARRAYSIZE(Up), Up);
    Test_KeyRow(WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX, ARRAYSIZE(Quarters), Quarters);

    /* The keys come in order: the only change is the one of the second key */
    Create(WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME);
    s_Changes = 0;
    PressArrow(VK_LEFT);
    PressArrow(VK_UP);
    WaitForChange();
    CheckPlace(MAXIMIZED, "Left and Up without a sizing border");
    ok(s_Changes == 1, "Left and Up without a sizing border: %u changes\n", s_Changes);
}

START_TEST(SnapArranged)
{
    WNDCLASSW Class = { 0, WindowProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, CLASSNAME };
    POINT Saved;

    pIsWindowArranged = (void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged");
    ok(pIsWindowArranged != NULL, "no IsWindowArranged\n");
    if (pIsWindowArranged == NULL)
        return;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GetCursorPos(&Saved);
    ok(RegisterClassW(&Class) != 0, "RegisterClass failed: %lu\n", GetLastError());
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &s_Work, 0);
    trace("work area %s\n", wine_dbgstr_rect(&s_Work));
    Test_Settings();
    Test_Zones();
    Test_Refused();
    Test_Show();
    Test_Pull();
    Test_Border();
    Test_Keys();
    DestroyWindow(s_Window);
    UnregisterClassW(CLASSNAME, GetModuleHandleW(NULL));
    SetCursorPos(Saved.x, Saved.y);
}
