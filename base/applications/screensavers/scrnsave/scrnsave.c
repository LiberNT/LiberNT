/*
 * PROJECT:     LiberNT Blank Screen Saver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Black screen that closes on input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <stdlib.h>

#include "resource.h"

#define SAVER_CLASS     L"Blank Screen Saver"
#define SAVER_EXIT_CODE 1
#define MOUSE_TOLERANCE 10

static BOOL Preview;

static BOOL
MouseMoved(LPARAM Position)
{
    static POINT First;
    static BOOL Known;
    POINT Now = { (short)LOWORD(Position), (short)HIWORD(Position) };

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
            PostQuitMessage(0);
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
            Close = MouseMoved(LParam);
            break;
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN:
        case WM_MOUSEWHEEL:
            Close = TRUE;
            break;
    }
    if (Close && !Preview)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static VOID
RunSaver(HINSTANCE Instance, HWND Parent)
{
    WNDCLASSW Class = { 0 };
    WCHAR Title[64];
    HWND Window;
    MSG Message;

    Preview = Parent != NULL;
    Class.lpfnWndProc = SaverProcedure;
    Class.hInstance = Instance;
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = SAVER_CLASS;
    if (!RegisterClassW(&Class))
        return;
    LoadStringW(Instance, IDS_TITLE, Title, ARRAYSIZE(Title));
    Window = CreateWindowExW(Preview ? 0 : WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SAVER_CLASS, Title,
                             WS_VISIBLE | (Preview ? WS_CHILD : WS_POPUP),
                             Preview ? 0 : GetSystemMetrics(SM_XVIRTUALSCREEN),
                             Preview ? 0 : GetSystemMetrics(SM_YVIRTUALSCREEN),
                             GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN),
                             Parent, NULL, Instance, NULL);
    if (!Window)
        return;
    if (!Preview)
        SetForegroundWindow(Window);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, PWSTR CommandLine, int Show)
{
    HWND Parent = NULL;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(Show);
    while (*CommandLine == L' ' || *CommandLine == L'/' || *CommandLine == L'-')
        ++CommandLine;
    switch (*CommandLine)
    {
        case L'p':
        case L'P':
            Parent = (HWND)(ULONG_PTR)_wcstoui64(CommandLine + 1, NULL, 10);
            if (!IsWindow(Parent))
                Parent = NULL;
            /* fall through */
        case L's':
        case L'S':
            RunSaver(Instance, Parent);
            break;
        default:
            TaskDialog(NULL, Instance, MAKEINTRESOURCEW(IDS_TITLE), MAKEINTRESOURCEW(IDS_NO_OPTIONS),
                       MAKEINTRESOURCEW(IDS_EXPLANATION), TDCBF_OK_BUTTON, NULL, NULL);
            break;
    }
    return SAVER_EXIT_CODE;
}
