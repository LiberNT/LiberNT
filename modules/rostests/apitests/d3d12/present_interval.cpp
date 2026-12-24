/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a windowed Direct3D 12 present keeps to its sync interval
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

#define FRAMES 60

static void TestInterval(IDXGISwapChain3 *chain, UINT refresh_rate, UINT interval, UINT least)
{
    LARGE_INTEGER frequency, start, end;
    UINT presented = 0, refreshes;

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (UINT i = 0; i < FRAMES; ++i)
        if (chain->Present(interval, 0) == S_OK)
            ++presented;
    QueryPerformanceCounter(&end);
    ok(presented == FRAMES, "interval %u: %u frames presented\n", interval, presented);
    refreshes = static_cast<UINT>((end.QuadPart - start.QuadPart) * refresh_rate / frequency.QuadPart);
    trace("interval %u: %u frames in %u refreshes\n", interval, FRAMES, refreshes);
    ok(refreshes >= least, "interval %u: %u frames in %u refreshes\n", interval, FRAMES, refreshes);
}

static void TestFullQueue(IDXGISwapChain3 *chain)
{
    HRESULT hr = S_OK;
    UINT accepted;

    for (accepted = 0; accepted < FRAMES; ++accepted)
    {
        hr = chain->Present(4, DXGI_PRESENT_DO_NOT_WAIT);
        if (hr != S_OK)
            break;
    }
    trace("%u frames that may not wait accepted\n", accepted);
    ok(hr == DXGI_ERROR_WAS_STILL_DRAWING, "%#lx after %u frames that may not wait\n", hr, accepted);
}

START_TEST(present_interval)
{
    struct d3d12_test_context context;
    DXGI_SWAP_CHAIN_DESC desc = {};
    IDXGISwapChain3 *chain3 = NULL;
    IDXGISwapChain *chain = NULL;
    IDXGIFactory *factory = NULL;
    DEVMODEW mode = {};
    HWND window;
    UINT rate;
    HRESULT hr;

    if (!d3d12_test_init(&context))
    {
        skip("No D3D12 device\n");
        return;
    }
    hr = context.list->Close();
    ok(hr == S_OK, "Close the initial list: %#lx\n", hr);
    mode.dmSize = sizeof(mode);
    EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode);
    rate = mode.dmDisplayFrequency > 1 ? mode.dmDisplayFrequency : 60;
    hr = CreateDXGIFactory1(__uuidof(IDXGIFactory), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK && factory, "CreateDXGIFactory1: %#lx\n", hr);
    window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"d3d12 present interval", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64,
                             NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    if (factory && window)
    {
        desc.BufferDesc.Width = 64;
        desc.BufferDesc.Height = 64;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = factory->CreateSwapChain(context.queue, &desc, &chain);
        ok(hr == S_OK && chain, "CreateSwapChain %#lx\n", hr);
        if (chain)
        {
            hr = chain->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void **>(&chain3));
            ok(hr == S_OK && chain3, "QueryInterface(IDXGISwapChain3) %#lx\n", hr);
        }
        if (chain3)
        {
            TestInterval(chain3, rate, 0, 0);
            TestInterval(chain3, rate, 1, 45);
            TestInterval(chain3, rate, 2, 90);
            TestFullQueue(chain3);
            d3d12_test_wait_queue(context.device, context.queue, D3D12_TEST_BUDGET);
            chain3->Release();
        }
        if (chain)
            chain->Release();
    }
    if (window)
        DestroyWindow(window);
    if (factory)
        factory->Release();
    d3d12_test_destroy(&context);
}
