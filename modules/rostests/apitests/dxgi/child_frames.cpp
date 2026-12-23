/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a window and its child windows show their own Direct3D frames at the same time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#define LEFT 200
#define TOP 200
#define WIDTH 320
#define HEIGHT 240
#define CHILD_SIZE 80
#define COMPOSED_FRAMES 60

typedef HRESULT (WINAPI *DWM_FLUSH)(void);

static const COLORREF Blue = RGB(0, 0, 255);
static const COLORREF Green = RGB(0, 255, 0);
static const COLORREF Red = RGB(255, 0, 0);
static const COLORREF Magenta = RGB(255, 0, 255);

struct Device
{
    ID3D11Device *Direct3D;
    ID3D11DeviceContext *Context;
    IDXGIFactory2 *Factory;
};

struct Target
{
    HWND Window;
    IDXGISwapChain1 *Chain;
};

static BOOL CreateDevice(Device *Out)
{
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE Create = Runtime ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;

    ZeroMemory(Out, sizeof(*Out));
    if (!Create)
        return FALSE;
    if (FAILED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Out->Direct3D, NULL, &Out->Context)))
        Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Out->Direct3D, NULL, &Out->Context);
    if (Out->Direct3D && SUCCEEDED(Out->Direct3D->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetParent(IID_PPV_ARGS(&Out->Factory));
    if (Adapter)
        Adapter->Release();
    if (Dxgi)
        Dxgi->Release();
    return Out->Factory != NULL;
}

static void DestroyDevice(Device *Source)
{
    if (Source->Factory)
        Source->Factory->Release();
    if (Source->Context)
        Source->Context->Release();
    if (Source->Direct3D)
        Source->Direct3D->Release();
}

static BOOL CreateTarget(Device *Source, Target *Out, HWND Parent, int X, int Y, UINT Width, UINT Height, DXGI_SWAP_EFFECT Effect)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = { Width, Height, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                   Effect == DXGI_SWAP_EFFECT_DISCARD ? 1u : 2u, DXGI_SCALING_STRETCH, Effect,
                                   DXGI_ALPHA_MODE_UNSPECIFIED, 0 };
    HRESULT Hr;

    Out->Chain = NULL;
    Out->Window = CreateWindowExW(Parent ? 0 : WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"static", L"child_frames",
                                  (Parent ? WS_CHILD | WS_CLIPSIBLINGS : WS_POPUP | WS_CLIPCHILDREN) | WS_VISIBLE,
                                  X, Y, Width, Height, Parent, NULL, NULL, NULL);
    ok(Out->Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Out->Window)
        return FALSE;
    Hr = Source->Factory->CreateSwapChainForHwnd(Source->Direct3D, Out->Window, &Desc, NULL, NULL, &Out->Chain);
    ok(Hr == S_OK, "CreateSwapChainForHwnd returned %#lx\n", Hr);
    return Hr == S_OK;
}

static void DestroyTarget(Device *Source, Target *Old)
{
    if (Old->Chain)
        Old->Chain->Release();
    Source->Context->Flush();
    if (Old->Window)
        DestroyWindow(Old->Window);
    ZeroMemory(Old, sizeof(*Old));
}

static void DispatchPending(void)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

/* A blit frame shares its surface with GDI, so a paint that is still pending would erase it */
static void Present(Device *Source, Target *Shown, COLORREF Color)
{
    const float Values[4] = { GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;
    HRESULT Hr;

    DispatchPending();
    Hr = Shown->Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer));
    ok(Hr == S_OK, "GetBuffer returned %#lx\n", Hr);
    if (!Buffer)
        return;
    Hr = Source->Direct3D->CreateRenderTargetView(Buffer, NULL, &View);
    ok(Hr == S_OK, "CreateRenderTargetView returned %#lx\n", Hr);
    if (View)
    {
        Source->Context->ClearRenderTargetView(View, Values);
        View->Release();
        Hr = Shown->Chain->Present(0, 0);
        ok(Hr == S_OK, "Present returned %#lx\n", Hr);
    }
    Buffer->Release();
}

static COLORREF Wait(DWM_FLUSH Flush, int X, int Y, COLORREF Expected)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = CLR_INVALID;

    for (UINT Frame = 0; Frame < COMPOSED_FRAMES && Color != Expected; ++Frame)
    {
        DispatchPending();
        if (FAILED(Flush()))
            break;
        Color = GetPixel(Screen, LEFT + X, TOP + Y);
    }
    ReleaseDC(NULL, Screen);
    return Color;
}

#define ok_pixel(Step, X, Y, Expected) \
    do \
    { \
        COLORREF Seen = Wait(Flush, X, Y, Expected); \
        ok(Seen == (Expected), "effects %d and %d, %s: (%d,%d) is %06lx, expected %06lx\n", \
           ParentEffect, ChildEffect, Step, X, Y, Seen, (COLORREF)(Expected)); \
    } while (0)

static void TestFrames(Device *Source, DWM_FLUSH Flush, DXGI_SWAP_EFFECT ParentEffect, DXGI_SWAP_EFFECT ChildEffect)
{
    Target Parent = {}, First = {}, Second = {};
    HRESULT Hr;

    if (!CreateTarget(Source, &Parent, NULL, LEFT, TOP, WIDTH, HEIGHT, ParentEffect) ||
        !CreateTarget(Source, &First, Parent.Window, 20, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect) ||
        !CreateTarget(Source, &Second, Parent.Window, 200, 20, CHILD_SIZE, CHILD_SIZE, ChildEffect))
        goto Done;

    Present(Source, &Parent, Blue);
    ok_pixel("parent presented", 150, 200, Blue);
    Present(Source, &First, Green);
    ok_pixel("child presented", 60, 60, Green);
    ok_pixel("child presented", 150, 200, Blue);
    Present(Source, &Second, Red);
    ok_pixel("second child presented", 240, 60, Red);
    ok_pixel("second child presented", 60, 60, Green);
    ok_pixel("second child presented", 150, 200, Blue);

    Present(Source, &Parent, Magenta);
    ok_pixel("parent presented again", 150, 200, Magenta);
    ok_pixel("parent presented again", 60, 60, Green);
    ok_pixel("parent presented again", 240, 60, Red);

    SetWindowPos(First.Window, NULL, 20, 140, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Present(Source, &Parent, Blue);
    Present(Source, &First, Green);
    ok_pixel("child moved", 60, 180, Green);
    ok_pixel("child moved", 60, 60, Blue);

    ShowWindow(First.Window, SW_HIDE);
    Present(Source, &Parent, Magenta);
    ok_pixel("child hidden", 60, 180, Magenta);
    ok_pixel("child hidden", 240, 60, Red);
    Present(Source, &First, Green);
    Hr = Flush();
    ok(Hr == S_OK, "DwmFlush returned %#lx\n", Hr);
    ok_pixel("hidden child presented", 60, 180, Magenta);

    DestroyTarget(Source, &Second);
    Present(Source, &Parent, Blue);
    ok_pixel("second child destroyed", 240, 60, Blue);

Done:
    DestroyTarget(Source, &Second);
    DestroyTarget(Source, &First);
    DestroyTarget(Source, &Parent);
}

START_TEST(child_frames)
{
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    DWM_FLUSH Flush = Dwm ? reinterpret_cast<DWM_FLUSH>(GetProcAddress(Dwm, "DwmFlush")) : NULL;
    Device Source;

    if (!Flush || FAILED(Flush()))
    {
        skip("Desktop composition is off\n");
        return;
    }
    if (CreateDevice(&Source))
    {
        TestFrames(&Source, Flush, DXGI_SWAP_EFFECT_DISCARD, DXGI_SWAP_EFFECT_DISCARD);
        TestFrames(&Source, Flush, DXGI_SWAP_EFFECT_DISCARD, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
        TestFrames(&Source, Flush, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL);
    }
    else
    {
        skip("No Direct3D 11 device\n");
    }
    DestroyDevice(&Source);
}
