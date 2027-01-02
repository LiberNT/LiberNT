/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The full-screen question about an application that keeps the session from ending
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usersrv.h"
#include "resource.h"

#define BLOCK_TIMEOUT 60000
#define BLOCK_MAX_APPS 5
#define BLOCK_ID_FORCE 100

typedef struct _USER_BLOCK_SCREEN
{
    HWND BlockingWindow;
    HWND Window;
    UINT Strings;
    BOOL Closed;
    USER_BLOCK_RESULT Result;
    INT Dpi;
    INT Left;
    INT Top;
    HFONT TitleFont;
    HFONT TextFont;
    ULONG AppCount;
    HWND Apps[BLOCK_MAX_APPS];
    HICON Icons[BLOCK_MAX_APPS];
} USER_BLOCK_SCREEN, *PUSER_BLOCK_SCREEN;

static
INT
BlockScale(
    _In_ const USER_BLOCK_SCREEN *Screen,
    _In_ INT Value)
{
    return MulDiv(Value, Screen->Dpi, USER_DEFAULT_SCREEN_DPI);
}

static
VOID
BlockAddApp(
    _Inout_ PUSER_BLOCK_SCREEN Screen,
    _In_ HWND Window)
{
    DWORD_PTR Icon = 0;

    if (Screen->AppCount < BLOCK_MAX_APPS)
    {
        /* The application that does not answer is not asked again */
        if (Window == Screen->BlockingWindow || IsHungAppWindow(Window) ||
            !SendMessageTimeoutW(Window, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 200, &Icon))
        {
            Icon = 0;
        }
        if (Icon == 0)
            Icon = GetClassLongPtrW(Window, GCLP_HICON);
        Screen->Apps[Screen->AppCount] = Window;
        Screen->Icons[Screen->AppCount] = (Icon != 0) ? (HICON)Icon : LoadIconW(NULL, IDI_APPLICATION);
    }
    Screen->AppCount++;
}

static
BOOL
CALLBACK
BlockFindApp(
    _In_ HWND Window,
    _In_ LPARAM Parameter)
{
    PUSER_BLOCK_SCREEN Screen = (PUSER_BLOCK_SCREEN)Parameter;
    HWND Shell = GetShellWindow();
    DWORD ProcessId = 0;
    DWORD ShellProcessId = 0;
    WCHAR Text[2];

    if (Window == Screen->BlockingWindow || !IsWindowVisible(Window) || GetWindow(Window, GW_OWNER) != NULL ||
        (GetWindowLongPtrW(Window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) || InternalGetWindowText(Window, Text, ARRAYSIZE(Text)) == 0)
    {
        return TRUE;
    }
    GetWindowThreadProcessId(Window, &ProcessId);
    if (Shell != NULL)
        GetWindowThreadProcessId(Shell, &ShellProcessId);
    if (ProcessId != GetCurrentProcessId() && ProcessId != ShellProcessId)
        BlockAddApp(Screen, Window);
    return TRUE;
}

static
VOID
BlockDrawLine(
    _In_ const USER_BLOCK_SCREEN *Screen,
    _In_ HDC Dc,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Right,
    _In_ COLORREF Color,
    _In_ PCWSTR Text)
{
    RECT Rect;

    SetRect(&Rect, Screen->Left + BlockScale(Screen, X), Screen->Top + BlockScale(Screen, Y), Right,
            Screen->Top + BlockScale(Screen, Y + 30));
    SetTextColor(Dc, Color);
    DrawTextW(Dc, Text, -1, &Rect, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

static
VOID
BlockPaint(
    _In_ const USER_BLOCK_SCREEN *Screen,
    _In_ HWND Window)
{
    PAINTSTRUCT Paint;
    WCHAR Format[128];
    WCHAR Text[256];
    HGDIOBJ OldFont;
    RECT Client;
    DWORD Length;
    ULONG Index;
    INT Y;
    HDC Dc;

    Dc = BeginPaint(Window, &Paint);
    if (Dc == NULL)
        return;
    GetClientRect(Window, &Client);
    FillRect(Dc, &Client, GetStockObject(BLACK_BRUSH));
    SetBkMode(Dc, TRANSPARENT);

    Format[0] = UNICODE_NULL;
    LoadStringW(UserServerInstance, Screen->Strings + (Screen->AppCount == 1 ? IDS_BLOCK_TITLE_ONE : IDS_BLOCK_TITLE),
                Format, ARRAYSIZE(Format));
    wsprintfW(Text, Format, Screen->AppCount);
    OldFont = SelectObject(Dc, Screen->TitleFont);
    BlockDrawLine(Screen, Dc, 0, 0, Client.right, RGB(255, 255, 255), Text);

    SelectObject(Dc, Screen->TextFont);
    if (LoadStringW(UserServerInstance, IDS_BLOCK_HINT, Text, ARRAYSIZE(Text)) != 0)
        BlockDrawLine(Screen, Dc, 0, 29, Client.right, RGB(255, 255, 255), Text);

    for (Index = 0; Index < min(Screen->AppCount, BLOCK_MAX_APPS); Index++)
    {
        Y = 98 + 64 * (INT)Index;
        DrawIconEx(Dc, Screen->Left + BlockScale(Screen, 18), Screen->Top + BlockScale(Screen, Y + 6), Screen->Icons[Index],
                   BlockScale(Screen, 32), BlockScale(Screen, 32), 0, NULL, DI_NORMAL);
        if (InternalGetWindowText(Screen->Apps[Index], Text, ARRAYSIZE(Text)) > 0)
            BlockDrawLine(Screen, Dc, 62, Y, Client.right, RGB(255, 255, 255), Text);
        if (Screen->Apps[Index] != Screen->BlockingWindow)
            continue;
        Length = ARRAYSIZE(Text);
        if ((ShutdownBlockReasonQuery(Screen->Apps[Index], Text, &Length) && Text[0] != UNICODE_NULL) ||
            LoadStringW(UserServerInstance, Screen->Strings + IDS_BLOCK_REASON, Text, ARRAYSIZE(Text)) != 0)
        {
            Text[ARRAYSIZE(Text) - 1] = UNICODE_NULL;
            BlockDrawLine(Screen, Dc, 62, Y + 20, Client.right, RGB(160, 160, 160), Text);
        }
    }

    SelectObject(Dc, OldFont);
    EndPaint(Window, &Paint);
}

static
INT
BlockCreateButton(
    _In_ const USER_BLOCK_SCREEN *Screen,
    _In_ HWND Window,
    _In_ UINT Id,
    _In_ UINT String,
    _In_ DWORD Style,
    _In_ INT X)
{
    WCHAR Text[64] = { 0 };
    HGDIOBJ OldFont;
    SIZE Size = { 0 };
    HWND Button;
    INT Width;
    HDC Dc;

    LoadStringW(UserServerInstance, String, Text, ARRAYSIZE(Text));
    Dc = GetDC(Window);
    if (Dc != NULL)
    {
        OldFont = SelectObject(Dc, Screen->TextFont);
        GetTextExtentPoint32W(Dc, Text, lstrlenW(Text), &Size);
        SelectObject(Dc, OldFont);
        ReleaseDC(Window, Dc);
    }
    Width = max(Size.cx + BlockScale(Screen, 24), BlockScale(Screen, 120));
    Button = CreateWindowExW(0, L"BUTTON", Text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | Style, X,
                             Screen->Top + BlockScale(Screen, 418), Width, BlockScale(Screen, 34), Window,
                             (HMENU)(ULONG_PTR)Id, UserServerInstance, NULL);
    if (Button == NULL)
        return 0;
    SendMessageW(Button, WM_SETFONT, (WPARAM)Screen->TextFont, FALSE);
    if (Style & BS_DEFPUSHBUTTON)
        SetFocus(Button);
    return Width;
}

static
BOOL
BlockCreateContent(
    _Inout_ PUSER_BLOCK_SCREEN Screen,
    _In_ HWND Window)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    RECT Client;
    INT Width;

    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
        return FALSE;
    Metrics.lfMessageFont.lfWeight = FW_NORMAL;
    Metrics.lfMessageFont.lfHeight = -BlockScale(Screen, 20);
    Screen->TitleFont = CreateFontIndirectW(&Metrics.lfMessageFont);
    Metrics.lfMessageFont.lfHeight = -BlockScale(Screen, 12);
    Screen->TextFont = CreateFontIndirectW(&Metrics.lfMessageFont);

    GetClientRect(Window, &Client);
    Screen->Left = max((Client.right - BlockScale(Screen, 548)) / 2, 0);
    Screen->Top = max((Client.bottom - BlockScale(Screen, 452)) / 2, 0);
    Width = BlockCreateButton(Screen, Window, BLOCK_ID_FORCE, Screen->Strings + IDS_BLOCK_FORCE, BS_PUSHBUTTON, Screen->Left);
    return Width != 0 &&
           BlockCreateButton(Screen, Window, IDCANCEL, IDS_BLOCK_CANCEL, BS_DEFPUSHBUTTON,
                             Screen->Left + Width + BlockScale(Screen, 7)) != 0;
}

static
LRESULT
CALLBACK
BlockWindowProc(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PUSER_BLOCK_SCREEN Screen = (PUSER_BLOCK_SCREEN)GetWindowLongPtrW(Window, GWLP_USERDATA);

    switch (Message)
    {
        case WM_CREATE:
            Screen = ((LPCREATESTRUCTW)LParam)->lpCreateParams;
            SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Screen);
            return BlockCreateContent(Screen, Window) ? 0 : -1;
        case WM_PAINT:
            BlockPaint(Screen, Window);
            return 0;
        case WM_ERASEBKGND:
            return TRUE;
        case WM_CTLCOLORBTN:
            return (LRESULT)GetStockObject(BLACK_BRUSH);
        case WM_COMMAND:
            if (HIWORD(WParam) != BN_CLICKED || (LOWORD(WParam) != BLOCK_ID_FORCE && LOWORD(WParam) != IDCANCEL))
                break;
            Screen->Result = (LOWORD(WParam) == BLOCK_ID_FORCE) ? UserBlockForce : UserBlockCancel;
            Screen->Closed = TRUE;
            return 0;
        case WM_CLOSE:
            Screen->Result = UserBlockCancel;
            Screen->Closed = TRUE;
            return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static
BOOL
BlockCreateScreen(
    _Inout_ PUSER_BLOCK_SCREEN Screen)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = BlockWindowProc;
    Class.hInstance = UserServerInstance;
    Class.hCursor = LoadCursorW(NULL, IDC_ARROW);
    Class.lpszClassName = L"ShutdownBlockScreen";
    if (!RegisterClassW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return FALSE;
    Screen->Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_CONTROLPARENT, Class.lpszClassName, NULL, WS_POPUP, 0, 0,
                                     GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL,
                                     UserServerInstance, Screen);
    if (Screen->Window == NULL)
        return FALSE;
    ShowWindow(Screen->Window, SW_SHOWNORMAL);
    SetForegroundWindow(Screen->Window);
    return TRUE;
}

/* Pending: the application has not answered yet, and an answer that lets the session end closes the screen */
USER_BLOCK_RESULT
UserAskAboutBlockingApp(
    _Inout_ PUSER_SHUTDOWN_WALK Walk,
    _In_ HANDLE Process,
    _In_ HWND BlockingWindow,
    _In_ BOOL Pending)
{
    USER_BLOCK_SCREEN Screen = { BlockingWindow };
    ULONGLONG Start = GetTickCount64();
    ULONGLONG Passed;
    DWORD Wait;

    if (Walk->Action & EWX_REBOOT)
        Screen.Strings = IDS_BLOCK_RESTART;
    else if (Walk->Action & EWX_SHUTDOWN)
        Screen.Strings = IDS_BLOCK_SHUTDOWN;
    else
        Screen.Strings = IDS_BLOCK_SIGNOUT;
    Screen.Dpi = GetDpiForSystem();
    Screen.Result = UserBlockCancel;
    BlockAddApp(&Screen, BlockingWindow);
    EnumWindows(BlockFindApp, (LPARAM)&Screen);

    if (!BlockCreateScreen(&Screen))
        DbgPrint("winsrv: no screen for the blocking application: %lu\n", GetLastError());
    /* TODO: lock the workstation when nobody answered */
    while (!Screen.Closed)
    {
        Passed = GetTickCount64() - Start;
        if (Passed >= BLOCK_TIMEOUT)
            break;
        Wait = UserPumpMessages(Screen.Window, Process, (DWORD)(BLOCK_TIMEOUT - Passed));
        if (Wait == WAIT_OBJECT_0)
        {
            Screen.Result = UserBlockExited;
            break;
        }
        if (Wait == WAIT_FAILED)
            break;
        if (Pending && Walk->Answered)
        {
            Pending = FALSE;
            if (Walk->Answer && !Screen.Closed)
            {
                Screen.Result = UserBlockAnswered;
                break;
            }
        }
    }

    if (Screen.Window != NULL)
        DestroyWindow(Screen.Window);
    if (Screen.TitleFont != NULL)
        DeleteObject(Screen.TitleFont);
    if (Screen.TextFont != NULL)
        DeleteObject(Screen.TextFont);
    return Screen.Result;
}
