/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The caption buttons of a window that draws its own caption leave its resize border alone
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>

#define CAPTION_HEIGHT 41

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

static LONG
Difference(COLORREF First, COLORREF Second)
{
    return abs(GetRValue(First) - GetRValue(Second)) + abs(GetGValue(First) - GetGValue(Second)) +
           abs(GetBValue(First) - GetBValue(Second));
}

static VOID
TestEdge(DWORD ExStyle, DWORD Style, BOOL Dark, PCSTR Name)
{
    BOOL NoTransition = TRUE;
    MARGINS Margins = { 0, 0, CAPTION_HEIGHT, 0 };
    LONG Width, Row, Column, Worst = 0, WorstRow = -1, WorstColumn = -1;
    RECT Client, Outer, Buttons = { 0 };
    COLORREF Plain;
    HWND Back, Window;
    HDC Screen;

    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LiberNTClientCaptionBack", NULL,
                           WS_POPUP | WS_VISIBLE, 60, 60, 480, 360, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"LiberNTClientCaptionEdge", L"Own caption", Style, 120, 120, 360,
                             240, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Back != NULL && Window != NULL, "%s: no windows: %lu\n", Name, GetLastError());
    DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    DwmSetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    ok(DwmExtendFrameIntoClientArea(Window, &Margins) == S_OK, "%s: the frame could not be extended\n", Name);
    SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(Window, SW_SHOW);
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    ok(DwmGetWindowAttribute(Window, DWMWA_CAPTION_BUTTON_BOUNDS, &Buttons, sizeof(Buttons)) == S_OK,
       "%s: the buttons have no bounds\n", Name);
    ok(!IsRectEmpty(&Buttons), "%s: the window has no buttons\n", Name);
    DwmFlush();
    DwmFlush();

    GetWindowRect(Window, &Outer);
    GetClientRect(Window, &Client);
    MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
    Width = Outer.right - Client.right;
    ok(Client.top == Outer.top && Width > 3, "%s: the client area ends at %ld in a window that ends at %ld\n", Name,
       Client.right, Outer.right);
    Screen = GetDC(NULL);
    for (Row = Buttons.top + 4; Row < Buttons.bottom - 4; Row++)
    {
        Plain = GetPixel(Screen, Client.right + Width / 2, Outer.top + Row);
        ok(Plain != CLR_INVALID, "%s: the border is not on the screen\n", Name);
        for (Column = 0; Column < Width / 2; Column++)
        {
            LONG Step = Difference(GetPixel(Screen, Client.right + Column, Outer.top + Row), Plain);

            if (Step > Worst)
            {
                Worst = Step;
                WorstRow = Row;
                WorstColumn = Column;
            }
        }
    }
    ReleaseDC(NULL, Screen);
    ok(Worst <= 12, "%s: the resize border differs by %ld in row %ld, %ld pixels beside the client area\n", Name, Worst,
       WorstRow, WorstColumn);
    DestroyWindow(Window);
    DestroyWindow(Back);
}

static VOID
TestBorderInvisible(DWORD ExStyle, PCSTR Name)
{
    BOOL NoTransition = TRUE;
    LONG Width, Column, Row;
    RECT Client, Outer;
    COLORREF Color;
    HWND Back, Window;
    HDC Screen;

    Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LiberNTClientCaptionBack", NULL,
                           WS_POPUP | WS_VISIBLE, 60, 60, 480, 360, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, L"LiberNTClientCaptionEdge", L"Own caption", WS_OVERLAPPEDWINDOW,
                             120, 120, 360, 240, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Back != NULL && Window != NULL, "%s: no windows: %lu\n", Name, GetLastError());
    DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    SetWindowPos(Window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(Window, SW_SHOW);
    RedrawWindow(Back, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
    DwmFlush();
    DwmFlush();

    GetWindowRect(Window, &Outer);
    GetClientRect(Window, &Client);
    MapWindowPoints(Window, NULL, (POINT *)&Client, 2);
    Width = Outer.right - Client.right;
    Row = (Client.top + Client.bottom) / 2;
    ok(Client.top == Outer.top && Width > 3, "%s: the client area ends at %ld in a window that ends at %ld\n", Name,
       Client.right, Outer.right);
    Screen = GetDC(NULL);
    for (Column = 1; Column < Width; Column++)
    {
        Color = GetPixel(Screen, Client.right + Column, Row);
        ok(Color == RGB(0, 0, 0), "%s: 0x%06lx covers the black window %ld pixels right of the client area\n", Name,
           Color, Column);
        Color = GetPixel(Screen, Client.left - 1 - Column, Row);
        ok(Color == RGB(0, 0, 0), "%s: 0x%06lx covers the black window %ld pixels left of the client area\n", Name,
           Color, Column);
    }
    ReleaseDC(NULL, Screen);
    DestroyWindow(Window);
    DestroyWindow(Back);
}

START_TEST(ClientCaptionEdge)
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
    Class.lpszClassName = L"LiberNTClientCaptionEdge";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = L"LiberNTClientCaptionBack";
    ok(RegisterClassW(&Class) != 0, "The class could not be registered: %lu\n", GetLastError());
    TestEdge(0, WS_OVERLAPPEDWINDOW, TRUE, "dark");
    TestEdge(0, WS_OVERLAPPEDWINDOW, FALSE, "light");
    TestEdge(0, WS_OVERLAPPEDWINDOW & ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX), TRUE, "close only");
    TestBorderInvisible(0, "plain");
    TestBorderInvisible(WS_EX_NOREDIRECTIONBITMAP, "no redirection");
    UnregisterClassW(L"LiberNTClientCaptionEdge", Class.hInstance);
    UnregisterClassW(L"LiberNTClientCaptionBack", Class.hInstance);
}
