/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a replaced frame gives its buffer back before the display refreshes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <libernt/dwmframe.h>

#define SIZE 160
#define PRESENTS 8

static COLORREF
ReadCentre(void)
{
    HDC Screen = GetDC(NULL);
    COLORREF Color = GetPixel(Screen, 200 + SIZE / 2, 160 + SIZE / 2);

    ReleaseDC(NULL, Screen);
    return Color;
}

static void
TestReplacedBuffer(UINT Buffers)
{
    static const FLOAT Old[4] = { 1.0f, 0.0f, 0.0f, 1.0f }, New[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    HWND Desktop = GetDesktopWindow(), Window;
    DXGI_SWAP_CHAIN_DESC Desc = { 0 };
    ID3D11RenderTargetView *View = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Buffer = NULL;
    IDXGISwapChain *SwapChain = NULL;
    ID3D11Device *Device = NULL;
    COLORREF Seen;
    HRESULT hr;
    UINT Index;

    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP | WS_VISIBLE,
                             200, 160, SIZE, SIZE, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    Desc.BufferDesc.Width = Desc.BufferDesc.Height = SIZE;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = Buffers;
    Desc.OutputWindow = Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc,
                                       &SwapChain, &Device, NULL, &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    ok_hr(IDXGISwapChain_GetBuffer(SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer), S_OK);
    hr = Buffer ? ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View) : E_FAIL;
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;

    for (Index = 0; Index < Buffers; ++Index)
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, Old);
        ok_hr(IDXGISwapChain_Present(SwapChain, 0, 0), S_OK);
        ok_hr(DwmFlush(), S_OK);
    }
    Seen = ReadCentre();
    ok(Seen == RGB(255, 0, 0), "%u buffers: the screen shows 0x%06lx, not the first frames\n", Buffers, Seen);

    /* Under the hold the compositor takes no frame, so a present that waits for one only returns after it. */
    ok(SetPropW(Desktop, DWM_PROP_COMPOSITION_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1)),
       "The composition hold could not be taken\n");
    for (Index = 0; Index < PRESENTS; ++Index)
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, New);
        ok_hr(IDXGISwapChain_Present(SwapChain, 0, 0), S_OK);
    }
    Seen = ReadCentre();
    ok(Seen == RGB(255, 0, 0), "%u buffers: %u presents waited for the compositor, the screen shows 0x%06lx\n", Buffers,
       PRESENTS, Seen);
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    ok_hr(DwmFlush(), S_OK);
    Seen = ReadCentre();
    ok(Seen == RGB(0, 0, 255), "%u buffers: the screen shows 0x%06lx, not the last frame\n", Buffers, Seen);

Done:
    RemovePropW(Desktop, DWM_PROP_COMPOSITION_HOLD);
    if (View)
        ID3D11RenderTargetView_Release(View);
    if (Buffer)
        ID3D11Texture2D_Release(Buffer);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    if (SwapChain)
        IDXGISwapChain_Release(SwapChain);
    if (Device)
        ID3D11Device_Release(Device);
    DestroyWindow(Window);
}

START_TEST(replaced_buffer)
{
    BOOL Enabled = FALSE;

    if (FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("Desktop composition is off\n");
        return;
    }
    SetProcessDPIAware();
    TestReplacedBuffer(3);
    TestReplacedBuffer(4);
}
