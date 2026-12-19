/*
 * PROJECT:     LiberNT 3D Text Screen Saver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command line and windows of the screen saver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "text3d.h"

#include <stdlib.h>

#define SAVER_CLASS     L"3D Text Screen Saver"
#define FRAME_TIMER     1
#define FRAME_TIME      15
#define MOUSE_TOLERANCE 10

typedef struct _SAVER
{
    HINSTANCE Instance;
    ULONG Count;
    HWND Windows[MAXIMUM_SCREENS];
    WCHAR Title[64];
} SAVER;

static BOOL Preview;

static BOOL
MouseMoved(VOID)
{
    static POINT First;
    static BOOL Known;
    POINT Now;

    GetCursorPos(&Now);
    if (!Known)
    {
        First = Now;
        Known = TRUE;
    }
    return abs(Now.x - First.x) > MOUSE_TOLERANCE || abs(Now.y - First.y) > MOUSE_TOLERANCE;
}

static LRESULT CALLBACK
SaverProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    BOOL Close = FALSE;

    switch (Message)
    {
        case WM_DESTROY:
            StopScene();
            PostQuitMessage(0);
            return 0;
        case WM_TIMER:
            DrawScene();
            return 0;
        case WM_SETCURSOR:
            if (Preview)
                break;
            SetCursor(NULL);
            return TRUE;
        case WM_ACTIVATEAPP:
            Close = !WParam;
            break;
        case WM_MOUSEMOVE:
            Close = MouseMoved();
            break;
        case WM_KEYDOWN:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN:
            Close = TRUE;
            break;
    }
    if (Close && !Preview)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND
AddWindow(_Inout_ SAVER *Saver, _In_ const RECT *Rect, _In_opt_ HWND Parent)
{
    HWND Window = CreateWindowExW(Parent ? 0 : WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SAVER_CLASS, Saver->Title,
                                  WS_VISIBLE | (Parent ? WS_CHILD : WS_POPUP), Rect->left, Rect->top,
                                  Rect->right - Rect->left, Rect->bottom - Rect->top, Parent, NULL, Saver->Instance, NULL);

    if (Window)
        Saver->Windows[Saver->Count++] = Window;
    return Window;
}

static BOOL CALLBACK
AddScreen(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Parameter)
{
    SAVER *Saver = (SAVER *)Parameter;

    UNREFERENCED_PARAMETER(Monitor);
    UNREFERENCED_PARAMETER(Dc);
    AddWindow(Saver, Rect, NULL);
    return Saver->Count < MAXIMUM_SCREENS;
}

static VOID
RunSaver(_In_ HINSTANCE Instance, _In_opt_ HWND Parent)
{
    WNDCLASSW Class = { 0 };
    SAVER Saver = { Instance };
    OPTIONS Options;
    MSG Message;
    RECT Rect;

    Class.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    Class.lpfnWndProc = SaverProcedure;
    Class.hInstance = Instance;
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = SAVER_CLASS;
    if (!RegisterClassW(&Class))
        return;
    LoadStringW(Instance, IDS_NAME, Saver.Title, ARRAYSIZE(Saver.Title));
    Preview = Parent != NULL;
    if (Preview)
    {
        GetClientRect(Parent, &Rect);
        AddWindow(&Saver, &Rect, Parent);
    }
    else
    {
        EnumDisplayMonitors(NULL, NULL, AddScreen, (LPARAM)&Saver);
    }
    if (!Saver.Count)
        return;
    if (!Preview)
        SetForegroundWindow(Saver.Windows[0]);
    LoadOptions(Instance, &Options);
    if (StartScene(&Options, Saver.Windows, Saver.Count))
        SetTimer(Saver.Windows[0], FRAME_TIMER, FRAME_TIME, NULL);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    HWND Window = NULL;
    WCHAR Command;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(Show);
    while (*CommandLine == L' ' || *CommandLine == L'/' || *CommandLine == L'-')
        ++CommandLine;
    Command = *CommandLine;
    if (Command)
    {
        ++CommandLine;
        while (*CommandLine == L' ' || *CommandLine == L':')
            ++CommandLine;
        Window = (HWND)(ULONG_PTR)_wcstoui64(CommandLine, NULL, 10);
        if (!IsWindow(Window))
            Window = NULL;
    }
    switch (Command)
    {
        case UNICODE_NULL:
        case L'c':
        case L'C':
            EditOptions(Instance, Window);
            break;
        case L'p':
        case L'P':
            if (Window)
                RunSaver(Instance, Window);
            break;
        default:
            RunSaver(Instance, NULL);
            break;
    }
    return 0;
}
