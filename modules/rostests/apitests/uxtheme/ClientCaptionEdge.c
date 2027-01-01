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

static BOOL
ShowFixture(PCWSTR ClassName, DWORD ExStyle, DWORD Style, BOOL Dark, LONG Extend, PCSTR Name, HWND *Back, HWND *Window,
            RECT *Outer, RECT *Client)
{
    BOOL NoTransition = TRUE, Done;
    MARGINS Margins = { 0, 0, Extend, 0 };
    HRESULT Result;

    *Back = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"LiberNTClientCaptionBack", NULL, WS_POPUP | WS_VISIBLE,
                            60, 60, 480, 360, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(*Back != NULL, "%s: no background window: %lu\n", Name, GetLastError());
    *Window = CreateWindowExW(WS_EX_TOPMOST | ExStyle, ClassName, L"Own caption", Style, 120, 120, 360, 240, NULL, NULL,
                              GetModuleHandleW(NULL), NULL);
    ok(*Window != NULL, "%s: no window: %lu\n", Name, GetLastError());
    if (!*Back || !*Window)
        return FALSE;
    DwmSetWindowAttribute(*Window, DWMWA_TRANSITIONS_FORCEDISABLED, &NoTransition, sizeof(NoTransition));
    DwmSetWindowAttribute(*Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    if (Extend)
    {
        Result = DwmExtendFrameIntoClientArea(*Window, &Margins);
        ok(Result == S_OK, "%s: the frame could not be extended: 0x%lx\n", Name, Result);
        if (FAILED(Result))
            return FALSE;
    }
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

static BOOL
ReadButtons(HWND Window, PCSTR Name, RECT *Buttons)
{
    HRESULT Result;

    SetRectEmpty(Buttons);
    Result = DwmGetWindowAttribute(Window, DWMWA_CAPTION_BUTTON_BOUNDS, Buttons, sizeof(*Buttons));
    ok(Result == S_OK && !IsRectEmpty(Buttons), "%s: the buttons have no bounds: 0x%lx\n", Name, Result);
    return Result == S_OK && !IsRectEmpty(Buttons);
}

static VOID
TestEdge(DWORD Style, BOOL Dark, PCSTR Name)
{
    LONG Width, Row, Column, Samples = 0, Worst = 0, WorstRow = -1, WorstColumn = -1;
    RECT Client, Outer, Buttons;
    HWND Back, Window;
    HDC Screen;

    if (!ShowFixture(L"LiberNTClientCaptionEdge", 0, Style, Dark, CAPTION_HEIGHT, Name, &Back, &Window, &Outer,
                     &Client) ||
        !ReadButtons(Window, Name, &Buttons))
        goto Done;
    Width = Outer.right - Client.right;
    ok(Client.top == Outer.top && Width > 3, "%s: the client area ends at %ld in a window that ends at %ld\n", Name,
       Client.right, Outer.right);
    ok(Buttons.right <= Client.right - Outer.left, "%s: the buttons end at %ld, the client area at %ld\n", Name,
       Buttons.right, Client.right - Outer.left);
    Screen = GetDC(NULL);
    ok(Screen != NULL, "%s: no screen\n", Name);
    for (Row = Buttons.top + 4; Screen && Row < Buttons.bottom - 4; Row++)
    {
        COLORREF Plain = GetPixel(Screen, Client.right + Width / 2, Outer.top + Row);

        ok(Plain != CLR_INVALID, "%s: row %ld of the border is not on the screen\n", Name, Row);
        for (Column = 0; Column < Width / 2; Column++)
        {
            COLORREF Color = GetPixel(Screen, Client.right + Column, Outer.top + Row);
            LONG Step;

            ok(Color != CLR_INVALID, "%s: pixel %ld of row %ld is not on the screen\n", Name, Column, Row);
            if (Color == CLR_INVALID || Plain == CLR_INVALID)
                continue;
            Samples++;
            Step = Difference(Color, Plain);
            if (Step > Worst)
            {
                Worst = Step;
                WorstRow = Row;
                WorstColumn = Column;
            }
        }
    }
    if (Screen)
        ReleaseDC(NULL, Screen);
    ok(Samples > 0, "%s: no pixel was compared\n", Name);
    ok(Worst <= 12, "%s: the resize border differs by %ld in row %ld, %ld pixels beside the client area\n", Name, Worst,
       WorstRow, WorstColumn);

Done:
    HideFixture(Back, Window);
}

static VOID
TestOrdinaryCaption(VOID)
{
    RECT Client, Outer, Buttons;
    HWND Back, Window;

    if (ShowFixture(L"LiberNTClientCaptionBack", 0, WS_OVERLAPPEDWINDOW, TRUE, 0, "ordinary", &Back, &Window, &Outer,
                    &Client) &&
        ReadButtons(Window, "ordinary", &Buttons))
    {
        ok(Client.top > Outer.top, "ordinary: the window has no caption\n");
        ok(Buttons.right == Client.right - Outer.left + 1, "ordinary: the buttons end at %ld, the client area at %ld\n",
           Buttons.right, Client.right - Outer.left);
    }
    HideFixture(Back, Window);
}

static VOID
TestBorderInvisible(DWORD ExStyle, PCSTR Name)
{
    LONG Width, Column, Row;
    RECT Client, Outer;
    COLORREF Color;
    HWND Back, Window;
    HDC Screen;

    if (!ShowFixture(L"LiberNTClientCaptionEdge", ExStyle, WS_OVERLAPPEDWINDOW, FALSE, 0, Name, &Back, &Window, &Outer,
                     &Client))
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
    TestEdge(WS_OVERLAPPEDWINDOW, TRUE, "dark");
    TestEdge(WS_OVERLAPPEDWINDOW, FALSE, "light");
    TestEdge(WS_OVERLAPPEDWINDOW & ~(WS_MINIMIZEBOX | WS_MAXIMIZEBOX), TRUE, "close only");
    TestOrdinaryCaption();
    TestBorderInvisible(0, "plain");
    TestBorderInvisible(WS_EX_NOREDIRECTIONBITMAP, "no redirection");
    UnregisterClassW(L"LiberNTClientCaptionEdge", Class.hInstance);
    UnregisterClassW(L"LiberNTClientCaptionBack", Class.hInstance);
}
