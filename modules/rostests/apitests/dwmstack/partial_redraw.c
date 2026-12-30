/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the part of the screen the compositor redraws for a change holds the whole change
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <d3d11.h>

#include "redraw_check.h"

#define LOWER_COLOR RGB(200, 40, 40)
#define TINT        RGB(238, 245, 254)

typedef enum _KIND
{
    KindNormal,
    KindLayered,
    KindGlass,
    KindAcrylic,
    KindDirect3D,
    KindCount
} KIND;

static const PCSTR KindNames[] = {"normal", "see-through", "glass", "acrylic", "Direct3D"};
static const WCHAR RedrawClass[] = L"DwmStackPartialRedraw";

typedef struct _SCENE_CHAIN
{
    IDXGISwapChain *SwapChain;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11RenderTargetView *View;
} SCENE_CHAIN;

static LRESULT CALLBACK
RedrawWndProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = BeginPaint(Window, &Paint);
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        FillRect(Dc, &Paint.rcPaint, Brush);
        DeleteObject(Brush);
        EndPaint(Window, &Paint);
        return 0;
    }
    if (Message == WM_ERASEBKGND)
        return 1;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
SceneWindow(KIND Kind, HWND Parent, DWORD Style, int X, int Y, int Width, int Height, COLORREF Color)
{
    DWORD ExStyle = Parent ? 0 : WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    BOOL Off = TRUE;
    HWND Window;

    if (Kind == KindLayered)
        ExStyle |= WS_EX_LAYERED;
    Window = CreateWindowExW(ExStyle, RedrawClass, L"partial redraw", Style, X, Y, Width, Height, Parent, NULL,
                             GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window || Parent)
    {
        if (Window)
            SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
        return Window;
    }
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    DwmSetWindowAttribute(Window, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));
    if (Kind == KindLayered)
        SetLayeredWindowAttributes(Window, 0, 128, LWA_ALPHA);
    if (Kind == KindGlass || Kind == KindAcrylic)
    {
        SetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
        SetPropW(Window, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
        SetPropW(Window, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(TINT + 1));
        SetPropW(Window, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(TINT + 1));
        SetPropW(Window, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)(100 + 1));
    }
    if (Kind == KindGlass)
        SetPropW(Window, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(40, 170));
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    return Window;
}

static VOID
ChainClose(SCENE_CHAIN *Chain)
{
    if (Chain->View)
        ID3D11RenderTargetView_Release(Chain->View);
    if (Chain->Context)
        ID3D11DeviceContext_Release(Chain->Context);
    if (Chain->SwapChain)
        IDXGISwapChain_Release(Chain->SwapChain);
    if (Chain->Device)
        ID3D11Device_Release(Chain->Device);
    ZeroMemory(Chain, sizeof(*Chain));
}

static BOOL
ChainOpen(SCENE_CHAIN *Chain, HWND Window)
{
    DXGI_SWAP_CHAIN_DESC Desc = {0};
    ID3D11Texture2D *Buffer = NULL;
    RECT Client;
    HRESULT hr;

    GetClientRect(Window, &Client);
    Desc.BufferDesc.Width = Client.right;
    Desc.BufferDesc.Height = Client.bottom;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.OutputWindow = Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc,
                                       &Chain->SwapChain, &Chain->Device, NULL, &Chain->Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    hr = IDXGISwapChain_GetBuffer(Chain->SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    hr = ID3D11Device_CreateRenderTargetView(Chain->Device, (ID3D11Resource *)Buffer, NULL, &Chain->View);
    ok_hr(hr, S_OK);
    ID3D11Texture2D_Release(Buffer);
    return SUCCEEDED(hr);
}

static VOID
ChainPresent(SCENE_CHAIN *Chain, COLORREF Color)
{
    const FLOAT Value[4] = {GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f};

    if (!Chain->View)
        return;
    ID3D11DeviceContext_ClearRenderTargetView(Chain->Context, Chain->View, Value);
    ok_hr(IDXGISwapChain_Present(Chain->SwapChain, 0, 0), S_OK);
}

static VOID
Recolor(HWND Window, const RECT *Part, COLORREF Color)
{
    SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Color);
    InvalidateRect(Window, Part, FALSE);
    UpdateWindow(Window);
}

/* Every change to a window of one kind, and to the window below it */
static VOID
TestKind(KIND Kind)
{
    const RECT Corner = {10, 10, 60, 40}, Under = {120, 110, 160, 150};
    PCSTR Name = KindNames[Kind];
    SCENE_CHAIN Chain = {0};
    HWND Lower, Window, Second;

    Lower = SceneWindow(KindNormal, NULL, WS_POPUP, 60, 60, 500, 340, LOWER_COLOR);
    Window = SceneWindow(Kind, NULL, Kind == KindNormal ? WS_OVERLAPPEDWINDOW : WS_POPUP, 140, 130, 260, 180,
                         Kind == KindGlass || Kind == KindAcrylic ? RGB(0, 0, 0) : RGB(40, 90, 200));
    if (!Lower || !Window)
        goto Done;
    if (Kind == KindDirect3D && ChainOpen(&Chain, Window))
        ChainPresent(&Chain, RGB(40, 90, 200));
    RedrawCheck(Name, "opened");

    Recolor(Lower, &Under, RGB(30, 180, 60));
    RedrawCheck(Name, "window below repainted in part");
    Recolor(Lower, NULL, RGB(240, 220, 40));
    RedrawCheck(Name, "window below repainted");
    if (Kind == KindDirect3D)
        ChainPresent(&Chain, RGB(250, 250, 250));
    else if (Kind != KindGlass && Kind != KindAcrylic)
        Recolor(Window, &Corner, RGB(250, 250, 250));
    RedrawCheck(Name, "repainted");
    SetWindowPos(Window, NULL, 190, 170, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RedrawCheck(Name, "moved");
    SetWindowPos(Window, NULL, 0, 0, 200, 120, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RedrawCheck(Name, "made smaller");
    if (Kind != KindDirect3D)
    {
        SetWindowPos(Window, NULL, 0, 0, 300, 200, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        UpdateWindow(Window);
        RedrawCheck(Name, "made larger");
    }
    Second = SceneWindow(KindNormal, NULL, WS_OVERLAPPEDWINDOW, 100, 240, 220, 140, RGB(20, 20, 20));
    RedrawCheck(Name, "covered in part");
    if (Second)
        DestroyWindow(Second);
    RedrawCheck(Name, "uncovered");
    ShowWindow(Window, SW_HIDE);
    RedrawCheck(Name, "hidden");
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    UpdateWindow(Window);
    RedrawCheck(Name, "shown again");

Done:
    ChainClose(&Chain);
    if (Window)
        DestroyWindow(Window);
    if (Lower)
        RedrawCheck(Name, "closed");
    if (Lower)
        DestroyWindow(Lower);
    RedrawCheck(Name, "last window closed");
}

/* A tall window that meets a wide glass bar, as a window near the taskbar */
static VOID
TestGlassBar(VOID)
{
    const RECT Corner = {0, 0, 30, 30};
    HWND Lower, Bar, Tall;

    Lower = SceneWindow(KindNormal, NULL, WS_POPUP, 40, 40, 700, 440, LOWER_COLOR);
    Bar = SceneWindow(KindGlass, NULL, WS_POPUP, 40, 440, 700, 40, RGB(0, 0, 0));
    Tall = SceneWindow(KindLayered, NULL, WS_POPUP, 80, 60, 60, 400, RGB(10, 10, 160));
    if (Lower && Bar && Tall)
    {
        RedrawCheck("glass bar", "opened");
        Recolor(Tall, NULL, RGB(10, 160, 10));
        RedrawCheck("glass bar", "window over it repainted");
        SetWindowPos(Tall, NULL, 300, 70, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        RedrawCheck("glass bar", "window over it moved");
        SetWindowPos(Tall, Bar, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        RedrawCheck("glass bar", "window put below it");
        SetWindowPos(Tall, NULL, 500, 50, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        RedrawCheck("glass bar", "window below it moved");
        Recolor(Lower, &Corner, RGB(0, 0, 0));
        RedrawCheck("glass bar", "far corner repainted");
    }
    if (Tall)
        DestroyWindow(Tall);
    RedrawCheck("glass bar", "window below it closed");
    if (Bar)
        DestroyWindow(Bar);
    if (Lower)
        DestroyWindow(Lower);
    RedrawCheck("glass bar", "closed");
}

/* The nested windows of a web page, which repaint only what they invalidate */
static VOID
TestNestedWindows(VOID)
{
    const DWORD Style = WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
    const RECT Bar = {40, 200, 41, 210}, Button = {300, 240, 380, 270};
    HWND Frame, View, Page, Field, Menu;
    RECT Part;
    LONG Step;

    Frame = SceneWindow(KindNormal, NULL, WS_POPUP | WS_CLIPCHILDREN, 80, 70, 520, 340, RGB(20, 20, 20));
    View = Frame ? SceneWindow(KindNormal, Frame, Style, 0, 0, 520, 340, RGB(20, 20, 20)) : NULL;
    Page = View ? SceneWindow(KindNormal, View, Style, 0, 0, 520, 340, RGB(30, 30, 30)) : NULL;
    Field = Page ? SceneWindow(KindNormal, Page, Style, 40, 40, 200, 40, RGB(90, 90, 90)) : NULL;
    if (!Field)
        goto Done;
    UpdateWindow(Field);
    RedrawCheck("nested windows", "opened");
    ok_pixel(Page, 300, 100, RGB(30, 30, 30), "the page");
    for (Step = 1; Step <= 5; ++Step)
    {
        Part = Bar;
        Part.right = Bar.left + Step * 80;
        Recolor(Page, &Part, RGB(118, 185, 0));
        RedrawCheck("nested windows", "progress bar grew");
        ok_pixel(Page, Part.right - 1, 205, RGB(118, 185, 0), "the progress bar");
    }
    Recolor(Page, &Button, RGB(60, 60, 60));
    RedrawCheck("nested windows", "button changed");
    ok_pixel(Page, 340, 255, RGB(60, 60, 60), "the button");
    Recolor(Field, NULL, RGB(250, 250, 250));
    RedrawCheck("nested windows", "field changed");
    ok_pixel(Field, 10, 10, RGB(250, 250, 250), "the field");
    Menu = SceneWindow(KindLayered, NULL, WS_POPUP, 200, 120, 160, 200, RGB(0, 0, 0));
    RedrawCheck("nested windows", "menu opened");
    Recolor(Page, &Button, RGB(200, 60, 60));
    RedrawCheck("nested windows", "page changed below the menu");
    if (Menu)
        DestroyWindow(Menu);
    RedrawCheck("nested windows", "menu closed");
    ShowWindow(Field, SW_HIDE);
    SetWindowLongPtrW(Page, GWLP_USERDATA, (LONG_PTR)RGB(30, 30, 30));
    UpdateWindow(Page);
    RedrawCheck("nested windows", "field hidden");
    ok_pixel(Page, 60, 60, RGB(30, 30, 30), "the place of the hidden field");
    ScrollWindowEx(Page, 0, -50, NULL, NULL, NULL, NULL, SW_INVALIDATE);
    UpdateWindow(Page);
    RedrawCheck("nested windows", "page scrolled");
    ok_pixel(Page, 100, 155, RGB(118, 185, 0), "the scrolled progress bar");

Done:
    if (Frame)
        DestroyWindow(Frame);
    RedrawCheck("nested windows", "closed");
}

START_TEST(partial_redraw)
{
    WNDCLASSW Class = {0};
    KIND Kind;

    Class.lpfnWndProc = RedrawWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = RedrawClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    if (!RedrawOpen())
        return;
    for (Kind = 0; Kind < KindCount; ++Kind)
        TestKind(Kind);
    TestGlassBar();
    TestNestedWindows();
    RedrawClose();
}
