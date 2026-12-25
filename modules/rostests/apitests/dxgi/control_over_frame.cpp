/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that windows above a Direct3D frame stay visible
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <dcomp.h>

#define LEFT 100
#define TOP 100
#define WIDTH 320
#define HEIGHT 240

typedef HRESULT (WINAPI *PFN_FLUSH)(void);
typedef HRESULT (WINAPI *PFN_CREATE_DEVICE)(IDXGIDevice *, REFIID, void **);

enum MODEL { Blt, Flip, Composed, TopmostComposition, ModelCount };
enum PLACE { InWindow, AboveChild, InChild, PlaceCount };

static const char * const Models[] = { "blt", "flip", "DirectComposition", "topmost DirectComposition" };
static const char * const Places[] = { "control in the frame window", "control above the frame window", "control in a framed child" };
static const COLORREF Red = RGB(255, 0, 0), Green = RGB(0, 255, 0), Blue = RGB(0, 0, 255), Yellow = RGB(255, 255, 0);

static PFN_FLUSH Flush;
static PFN_CREATE_DEVICE CreateDevice;
static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static IDXGIDevice *Dxgi;
static IDXGIFactory2 *Factory;

struct FRAME
{
    IDXGISwapChain1 *Chain;
    IDCompositionDevice *Composition;
    IDCompositionTarget *Target;
    IDCompositionVisual *Visual;
};

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_ERASEBKGND)
    {
        RECT Client;
        HBRUSH Brush = CreateSolidBrush((COLORREF)GetWindowLongPtrW(Window, GWLP_USERDATA));

        GetClientRect(Window, &Client);
        FillRect((HDC)WParam, &Client, Brush);
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void Settle(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    ok(Flush() == S_OK, "DwmFlush failed\n");
    ok(Flush() == S_OK, "DwmFlush failed\n");
}

static HWND CreateTestWindow(HWND Parent, DWORD Style, DWORD ExStyle, int x, int y, int cx, int cy, COLORREF Color)
{
    HWND Window = CreateWindowExW(ExStyle, L"ControlOverFrame", L"", Style, x, y, cx, cy, Parent, NULL, NULL, NULL);

    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    SetWindowLongPtrW(Window, GWLP_USERDATA, Color);
    return Window;
}

static void Show(HWND Window)
{
    ShowWindow(Window, SW_SHOWNOACTIVATE);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Settle();
}

static void Present(FRAME *Frame)
{
    static const FLOAT Color[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;

    ok(Frame->Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer)) == S_OK, "no buffer\n");
    ok(Device->CreateRenderTargetView(Buffer, NULL, &View) == S_OK, "no view\n");
    Context->ClearRenderTargetView(View, Color);
    View->Release();
    Buffer->Release();
    ok(Frame->Chain->Present(0, 0) == S_OK, "Present failed\n");
    Settle();
}

static BOOL CreateFrame(MODEL Model, HWND Window, FRAME *Frame)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    RECT Client;

    ZeroMemory(Frame, sizeof(*Frame));
    GetClientRect(Window, &Client);
    Desc.Width = Client.right;
    Desc.Height = Client.bottom;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Model == Blt ? 1 : 2;
    Desc.SwapEffect = Model == Blt ? DXGI_SWAP_EFFECT_DISCARD : DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    if (Model == Blt || Model == Flip)
    {
        ok(Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Frame->Chain) == S_OK, "no swap chain\n");
    }
    else
    {
        Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        ok(Factory->CreateSwapChainForComposition(Device, &Desc, NULL, &Frame->Chain) == S_OK, "no swap chain\n");
        ok(CreateDevice(Dxgi, IID_PPV_ARGS(&Frame->Composition)) == S_OK, "no composition device\n");
        if (!Frame->Chain || !Frame->Composition)
            return FALSE;
        ok(Frame->Composition->CreateTargetForHwnd(Window, Model == TopmostComposition, &Frame->Target) == S_OK, "no target\n");
        ok(Frame->Composition->CreateVisual(&Frame->Visual) == S_OK, "no visual\n");
        Frame->Visual->SetContent(Frame->Chain);
        Frame->Target->SetRoot(Frame->Visual);
        ok(Frame->Composition->Commit() == S_OK, "Commit failed\n");
    }
    if (!Frame->Chain)
        return FALSE;
    Present(Frame);
    return TRUE;
}

static void DestroyFrame(FRAME *Frame)
{
    if (Frame->Visual)
        Frame->Visual->Release();
    if (Frame->Target)
        Frame->Target->Release();
    if (Frame->Composition)
    {
        Frame->Composition->Commit();
        Frame->Composition->Release();
    }
    if (Frame->Chain)
        Frame->Chain->Release();
    Context->ClearState();
    Context->Flush();
}

static COLORREF ReadScreen(int x, int y)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = GetPixel(Screen, LEFT + x, TOP + y);

    ReleaseDC(NULL, Screen);
    return Color;
}

#define CheckColor(x, y, Expected, ...) CheckColorAt(__LINE__, x, y, Expected, __VA_ARGS__)
static void CheckColorAt(int Line, int x, int y, COLORREF Expected, const char *Model, const char *Case, const char *When)
{
    COLORREF Color = ReadScreen(x, y);

    ok_(__FILE__, Line)(Color == Expected, "%s, %s, %s: %d,%d is %06lx, expected %06lx\n", Model, Case, When, x, y, Color, Expected);
}

static void TestPlace(MODEL Model, PLACE Place)
{
    const char *Name = Models[Model], *Case = Places[Place];
    HWND Top = CreateTestWindow(NULL, WS_POPUP | WS_CLIPCHILDREN, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, LEFT, TOP, WIDTH, HEIGHT, Blue);
    HWND Window = Top, Control, Second;
    const int Offset = Place == InChild ? 40 : 0;
    FRAME Frame;

    if (Place != InWindow)
        Window = CreateTestWindow(Top, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 40, 40, 240, 160, Blue);
    Control = CreateTestWindow(Place == InChild ? Window : Top, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0,
                               80 - Offset, 80 - Offset, 60, 40, Red);
    Second = CreateTestWindow(Place == InChild ? Window : Top, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0,
                              200 - Offset, 100 - Offset, 40, 40, Yellow);
    SetWindowPos(Control, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(Second, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Show(Top);
    if (CreateFrame(Model, Window, &Frame))
    {
        CheckColor(60, 60, Green, Name, Case, "first frame");
        CheckColor(90, 90, Red, Name, Case, "first frame");
        CheckColor(160, 90, Green, Name, Case, "first frame");
        CheckColor(210, 110, Yellow, Name, Case, "first frame");
        CheckColor(160, 130, Green, Name, Case, "first frame");
        CheckColor(160, 170, Green, Name, Case, "first frame");
        CheckColor(260, 110, Green, Name, Case, "first frame");

        SetWindowPos(Control, NULL, 130 - Offset, 80 - Offset, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Settle();
        CheckColor(180, 90, Red, Name, Case, "control moved");
        if (Model != Blt)
            CheckColor(90, 90, Green, Name, Case, "control moved");
        Present(&Frame);
        CheckColor(180, 90, Red, Name, Case, "frame after the move");
        CheckColor(90, 90, Green, Name, Case, "frame after the move");

        ShowWindow(Control, SW_HIDE);
        Settle();
        if (Model != Blt)
            CheckColor(180, 90, Green, Name, Case, "control hidden");
        Present(&Frame);
        CheckColor(180, 90, Green, Name, Case, "frame after hiding");
        CheckColor(210, 110, Yellow, Name, Case, "frame after hiding");

        ShowWindow(Control, SW_SHOWNOACTIVATE);
        Settle();
        CheckColor(180, 90, Red, Name, Case, "control shown again");
        CheckColor(160, 170, Green, Name, Case, "control shown again");
    }
    DestroyFrame(&Frame);
    DestroyWindow(Top);
    Settle();
}

/* Windows that do not cover what lies below them, and what a missing clip style does */
static void TestUncovered(MODEL Model)
{
    static const char * const Cases[] = { "transparent control", "control with a region", "no WS_CLIPCHILDREN" };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        HWND Top = CreateTestWindow(NULL, WS_POPUP | (Index == 2 ? 0 : WS_CLIPCHILDREN), WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                                    LEFT, TOP, WIDTH, HEIGHT, Blue);
        HWND Control = CreateTestWindow(Top, WS_CHILD | WS_VISIBLE, Index == 0 ? WS_EX_TRANSPARENT : 0, 80, 80, 80, 40, Red);
        FRAME Frame;

        if (Index == 1)
            SetWindowRgn(Control, CreateRectRgn(0, 0, 40, 40), FALSE);
        Show(Top);
        if (CreateFrame(Model, Top, &Frame))
        {
            CheckColor(90, 100, Index == 1 && Model != TopmostComposition ? Red : Green, Models[Model], Cases[Index], "first frame");
            CheckColor(150, 100, Green, Models[Model], Cases[Index], "first frame");
            if (Index == 2 && Model == Flip)
            {
                SetWindowLongPtrW(Top, GWL_STYLE, GetWindowLongPtrW(Top, GWL_STYLE) | WS_CLIPCHILDREN);
                Present(&Frame);
                CheckColor(90, 100, Red, Models[Model], Cases[Index], "style added");
            }
        }
        DestroyFrame(&Frame);
        DestroyWindow(Top);
        Settle();
    }
}

static void TestTopmostTarget(void)
{
    HWND Top = CreateTestWindow(NULL, WS_POPUP | WS_CLIPCHILDREN, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, LEFT, TOP, WIDTH, HEIGHT, Blue);
    FRAME Frame;

    CreateTestWindow(Top, WS_CHILD | WS_VISIBLE, 0, 80, 80, 80, 40, Red);
    Show(Top);
    if (CreateFrame(TopmostComposition, Top, &Frame))
    {
        CheckColor(90, 100, Green, Models[TopmostComposition], Places[InWindow], "first frame");
        CheckColor(200, 100, Green, Models[TopmostComposition], Places[InWindow], "first frame");
    }
    DestroyFrame(&Frame);
    DestroyWindow(Top);
    Settle();
}

/* A half transparent window blends the control and the frame each with what lies behind the window */
static void TestFadedWindow(void)
{
    HWND Back = CreateTestWindow(NULL, WS_POPUP, WS_EX_TOPMOST | WS_EX_TOOLWINDOW, LEFT, TOP, WIDTH, HEIGHT, 0);
    HWND Top = CreateTestWindow(NULL, WS_POPUP | WS_CLIPCHILDREN, WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
                                LEFT, TOP, WIDTH, HEIGHT, Blue);
    static const POINT Hidden[] = { { 85, 85 }, { 130, 110 }, { 205, 105 }, { 235, 155 } };
    static const POINT Visible[] = { { 20, 20 }, { 170, 90 }, { 20, 130 }, { 300, 130 }, { 170, 150 }, { 20, 220 } };
    FRAME Frame;

    CreateTestWindow(Top, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 80, 80, 60, 40, Red);
    CreateTestWindow(Top, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 200, 100, 40, 60, Red);
    ok(SetLayeredWindowAttributes(Top, 0, 128, LWA_ALPHA), "SetLayeredWindowAttributes failed\n");
    Show(Back);
    Show(Top);
    if (CreateFrame(Flip, Top, &Frame))
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Hidden); ++Index)
        {
            COLORREF Color = ReadScreen(Hidden[Index].x, Hidden[Index].y);

            ok(GetRValue(Color) >= 126 && GetRValue(Color) <= 130 && GetGValue(Color) <= 1 && GetBValue(Color) <= 1,
               "%ld,%ld: the faded control is %06lx\n", Hidden[Index].x, Hidden[Index].y, Color);
        }
        for (UINT Index = 0; Index < ARRAYSIZE(Visible); ++Index)
        {
            COLORREF Color = ReadScreen(Visible[Index].x, Visible[Index].y);

            ok(GetGValue(Color) >= 126 && GetGValue(Color) <= 130 && GetRValue(Color) <= 1 && GetBValue(Color) <= 1,
               "%ld,%ld: the faded frame is %06lx\n", Visible[Index].x, Visible[Index].y, Color);
        }
    }
    DestroyFrame(&Frame);
    DestroyWindow(Top);
    DestroyWindow(Back);
    Settle();
}

START_TEST(control_over_frame)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll"), Composition = LoadLibraryW(L"dcomp.dll");
    PFN_D3D11_CREATE_DEVICE CreateD3D = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    IDXGIAdapter *Adapter = NULL;
    WNDCLASSW Class = {};
    HRESULT Result;

    Flush = (PFN_FLUSH)GetProcAddress(Dwm, "DwmFlush");
    CreateDevice = Composition ? (PFN_CREATE_DEVICE)GetProcAddress(Composition, "DCompositionCreateDevice") : NULL;
    if (!Flush || !CreateDevice || !CreateD3D || Flush() != S_OK)
    {
        skip("The desktop is not composed\n");
        return;
    }
    Result = CreateD3D(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                       &Device, NULL, &Context);
    if (FAILED(Result))
        Result = CreateD3D(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
                           &Device, NULL, &Context);
    ok(Result == S_OK, "D3D11CreateDevice gives %08lx\n", Result);
    if (FAILED(Result))
        return;
    Device->QueryInterface(IID_PPV_ARGS(&Dxgi));
    Dxgi->GetAdapter(&Adapter);
    Result = Adapter->GetParent(IID_PPV_ARGS(&Factory));
    ok(Result == S_OK, "GetParent gives %08lx\n", Result);
    Adapter->Release();
    Class.lpfnWndProc = WindowProc;
    Class.lpszClassName = L"ControlOverFrame";
    RegisterClassW(&Class);
    if (Factory)
    {
        for (int Model = Blt; Model <= Flip; ++Model)
        {
            for (int Place = InWindow; Place < PlaceCount; ++Place)
                TestPlace((MODEL)Model, (PLACE)Place);
        }
        TestPlace(Composed, InWindow);
        for (int Model = Blt; Model < ModelCount; ++Model)
            TestUncovered((MODEL)Model);
        TestTopmostTarget();
        TestFadedWindow();
        Factory->Release();
    }
    UnregisterClassW(Class.lpszClassName, NULL);
    Dxgi->Release();
    Context->Release();
    Device->Release();
}
