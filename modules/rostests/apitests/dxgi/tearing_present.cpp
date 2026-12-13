/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Conditions of tearing presents on Direct3D 11 window swap chains
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_5.h>

#define WIDTH 64
#define HEIGHT 32

typedef HRESULT (WINAPI *CREATE_DEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *,
        UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);

static IDXGISwapChain1 *CreateChain(ID3D11Device *Device, IDXGIFactory2 *Factory, HWND Window, UINT Flags)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGISwapChain1 *Chain = NULL;
    HRESULT Hr;

    Desc.Width = WIDTH;
    Desc.Height = HEIGHT;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Desc.Flags = Flags;
    Hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(Hr == S_OK, "CreateSwapChainForHwnd with flags %#x: %#lx\n", Flags, Hr);
    return Chain;
}

static void CheckPresents(ID3D11Device *Device, IDXGIFactory2 *Factory, HWND Window)
{
    DXGI_PRESENT_PARAMETERS Parameters = {};
    IDXGISwapChain1 *Chain;
    HRESULT Hr;

    if ((Chain = CreateChain(Device, Factory, Window, 0)))
    {
        Hr = Chain->Present(0, DXGI_PRESENT_ALLOW_TEARING);
        ok(Hr == DXGI_ERROR_INVALID_CALL, "tearing present without the creation flag: %#lx\n", Hr);
        Hr = Chain->Present1(0, DXGI_PRESENT_ALLOW_TEARING, &Parameters);
        ok(Hr == DXGI_ERROR_INVALID_CALL, "tearing Present1 without the creation flag: %#lx\n", Hr);
        Hr = Chain->Present(0, 0);
        ok(Hr == S_OK, "present without tearing: %#lx\n", Hr);
        Hr = Chain->Present(0, DXGI_PRESENT_USE_DURATION);
        ok(Hr == S_OK, "present with a duration: %#lx\n", Hr);
        Hr = Chain->Present(1, DXGI_PRESENT_USE_DURATION);
        ok(Hr == S_OK, "present with a duration and a sync interval of 1: %#lx\n", Hr);
        Chain->Release();
    }
    if ((Chain = CreateChain(Device, Factory, Window, DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)))
    {
        Hr = Chain->Present(1, DXGI_PRESENT_ALLOW_TEARING);
        ok(Hr == DXGI_ERROR_INVALID_CALL, "tearing present with a sync interval of 1: %#lx\n", Hr);
        Hr = Chain->Present1(2, DXGI_PRESENT_ALLOW_TEARING, &Parameters);
        ok(Hr == DXGI_ERROR_INVALID_CALL, "tearing Present1 with a sync interval of 2: %#lx\n", Hr);
        Hr = Chain->Present(0, DXGI_PRESENT_ALLOW_TEARING);
        ok(Hr == S_OK, "tearing present with a sync interval of 0: %#lx\n", Hr);
        Hr = Chain->Present(1, 0);
        ok(Hr == S_OK, "present with a sync interval of 1: %#lx\n", Hr);
        Chain->Release();
    }
}

START_TEST(tearing_present)
{
    HMODULE Runtime = LoadLibraryW(L"d3d11.dll");
    CREATE_DEVICE Create = Runtime ? reinterpret_cast<CREATE_DEVICE>(GetProcAddress(Runtime, "D3D11CreateDevice")) : NULL;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    IDXGIFactory5 *Factory5 = NULL;
    BOOL Supported = FALSE;
    HWND Window;
    HRESULT Hr;

    if (!Create)
    {
        skip("D3D11CreateDevice unavailable\n");
        return;
    }
    Hr = Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION,
            &Device, NULL, &Context);
    if (FAILED(Hr))
    {
        skip("Hardware D3D11 unavailable: %#lx\n", Hr);
        return;
    }
    Hr = Device->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&Dxgi));
    if (Dxgi)
        Hr = Dxgi->GetAdapter(&Adapter);
    if (Adapter)
        Hr = Adapter->GetParent(IID_IDXGIFactory2, reinterpret_cast<void **>(&Factory));
    ok(Hr == S_OK && Factory, "IDXGIFactory2: %#lx\n", Hr);
    if (Factory && SUCCEEDED(Factory->QueryInterface(IID_IDXGIFactory5, reinterpret_cast<void **>(&Factory5))))
    {
        Hr = Factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &Supported, sizeof(Supported));
        ok(Hr == S_OK, "DXGI_FEATURE_PRESENT_ALLOW_TEARING: %#lx\n", Hr);
        Factory5->Release();
    }
    Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"tearing present", WS_POPUP | WS_VISIBLE,
            0, 0, WIDTH, HEIGHT, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindow: %lu\n", GetLastError());
    if (!Supported)
        skip("Tearing presents are not supported\n");
    else if (Factory && Window)
        CheckPresents(Device, Factory, Window);
    if (Window)
        DestroyWindow(Window);
    if (Factory)
        Factory->Release();
    if (Adapter)
        Adapter->Release();
    if (Dxgi)
        Dxgi->Release();
    Context->Release();
    Device->Release();
}
