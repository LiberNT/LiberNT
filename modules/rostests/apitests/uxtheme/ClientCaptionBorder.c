/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The resize border of a window that draws its own caption is invisible
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

static LRESULT CALLBACK
OwnCaptionProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    LRESULT Result = 0;

    if (DwmDefWindowProc(Window, Message, WParam, LParam, &Result))
        return Result;
    if (Message == WM_NCCALCSIZE && WParam)
    {
        NCCALCSIZE_PARAMS *Params = (NCCALCSIZE_PARAMS *)LParam;
        LONG Top = Params->rgrc[0].top;

        DefWindowProcW(Window, Message, WParam, LParam);
        Params->rgrc[0].top = Top;
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL
ShowFixture(DWORD ExStyle, PCSTR Name, HWND *Back, HWND *Window, RECT *Outer, RECT *Client)
{
    BOOL NoTransition = TRUE, Done;

    *Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LiberNTClientCaptionBack", NULL, WS_POPUP | WS_VISIBLE,
                            60, 60, 480, 360, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(*Back != NULL, "%s: no background window: %lu\n", Name, GetLastError());
    *Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"LiberNTClientCaptionBorder", L"Own caption", WS_OVERLAPPEDWINDOW, 120,
                              120, 360, 240, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(*Window != NULL, "%s: no window: %lu\n", Name, GetLastError());
    if (!*Back || !*Window)
        return FALSE;
    DwmSetWindowAttribute(*Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    Done = SetWindowPos(*Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ok(Done, "%s: the frame could not be updated: %lu\n", Name, GetLastError());
    ShowWindow(*Window, SW_SHOW);
    RedrawWindow(*Back, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    RedrawWindow(*Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    DwmFlush();
    DwmFlush();

    Done = Done && GetWindowRect(*Window, Outer) && GetClientRect(*Window, Client);
    ok(Done, "%s: the window has no rectangles: %lu\n", Name, GetLastError());
    if (!Done)
        return FALSE;
    MapWindowPoints(*Window, NULL, (POINT *)Client, 2);
    return TRUE;
}

static VOID
HideFixture(HWND Back, HWND Window)
{
    if (Window)
        DestroyWindow(Window);
    if (Back)
        DestroyWindow(Back);
}

static VOID
TestBorderInvisible(DWORD ExStyle, PCSTR Name)
{
    LONG Width, Column, Row;
    RECT Client, Outer;
    COLORREF Color;
    HWND Back, Window;
    HDC Screen;

    if (!ShowFixture(ExStyle, Name, &Back, &Window, &Outer, &Client))
        goto Done;
    Width = Outer.right - Client.right;
    Row = (Client.top + Client.bottom) / 2;
    ok(Client.top == Outer.top && Width > 3, "%s: the client area ends at %ld in a window that ends at %ld\n", Name,
       Client.right, Outer.right);
    Screen = GetDC(NULL);
    ok(Screen != NULL, "%s: no screen\n", Name);
    for (Column = 1; Screen && Column < Width; Column++)
    {
        Color = GetPixel(Screen, Client.right + Column, Row);
        ok(Color == RGB(0, 0, 0), "%s: 0x%06lx covers the black window %ld pixels right of the client area\n", Name,
           Color, Column);
        Color = GetPixel(Screen, Client.left - 1 - Column, Row);
        ok(Color == RGB(0, 0, 0), "%s: 0x%06lx covers the black window %ld pixels left of the client area\n", Name,
           Color, Column);
    }
    if (Screen)
        ReleaseDC(NULL, Screen);

Done:
    HideFixture(Back, Window);
}

START_TEST(ClientCaptionBorder)
{
    WNDCLASSW Class = { 0 };
    BOOL Composed = FALSE;

    if (FAILED(DwmIsCompositionEnabled(&Composed)) || !Composed)
    {
        skip("There is no compositor\n");
        return;
    }
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpfnWndProc = OwnCaptionProc;
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = GetStockObject(GRAY_BRUSH);
    Class.lpszClassName = L"LiberNTClientCaptionBorder";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = L"LiberNTClientCaptionBack";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    TestBorderInvisible(0, "plain");
    TestBorderInvisible(WS_EX_NOREDIRECTIONBITMAP, "no redirection");
    UnregisterClassW(L"LiberNTClientCaptionBorder", Class.hInstance);
    UnregisterClassW(L"LiberNTClientCaptionBack", Class.hInstance);
}
