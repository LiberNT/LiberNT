/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Composition swap chains created on a Direct3D 12 command queue and shown through DirectComposition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"
#include <initguid.h>
#include <dcomp.h>

#define CHAIN_WIDTH 128u
#define CHAIN_HEIGHT 96u

typedef HRESULT (WINAPI *PFN_DCOMPOSITION_CREATE_DEVICE)(IDXGIDevice *, REFIID, void **);

static BOOL ScreenColorNear(HDC screen, POINT origin, LONG x, LONG y, COLORREF expected)
{
    COLORREF pixel = GetPixel(screen, origin.x + x, origin.y + y);

    return pixel != CLR_INVALID &&
           abs((int)GetRValue(pixel) - (int)GetRValue(expected)) <= 8 &&
           abs((int)GetGValue(pixel) - (int)GetGValue(expected)) <= 8 &&
           abs((int)GetBValue(pixel) - (int)GetBValue(expected)) <= 8;
}

static BOOL WaitForScreenColor(HDC screen, POINT origin, LONG x, LONG y, COLORREF expected)
{
    DWORD start = GetTickCount();

    do
    {
        if (ScreenColorNear(screen, origin, x, y, expected))
            return TRUE;
        Sleep(10);
    } while (GetTickCount() - start < 2000);
    return FALSE;
}

static BOOL PresentColor(struct d3d12_test_context *context, IDXGISwapChain3 *chain, const FLOAT color[4])
{
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12_test_rtv(context, 0);
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    hr = chain->GetBuffer(chain->GetCurrentBackBufferIndex(), __uuidof(ID3D12Resource),
                          reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK && buffer, "GetBuffer: %#lx\n", hr);
    if (!buffer)
        return FALSE;
    context->device->CreateRenderTargetView(buffer, NULL, rtv);
    hr = context->allocator->Reset();
    ok(hr == S_OK, "allocator Reset: %#lx\n", hr);
    hr = context->list->Reset(context->allocator, NULL);
    ok(hr == S_OK, "list Reset: %#lx\n", hr);
    d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
    context->list->ClearRenderTargetView(rtv, color, 0, NULL);
    d3d12_test_transition(context->list, buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    buffer->Release();
    if (!d3d12_test_execute(context, context->list, D3D12_TEST_WAIT))
        return FALSE;
    hr = chain->Present(0, 0);
    ok(hr == S_OK, "Present: %#lx\n", hr);
    return hr == S_OK;
}

START_TEST(composition)
{
    static const FLOAT red[4] = {1.0f, 0.0f, 0.0f, 1.0f}, blue[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    struct d3d12_test_context context;
    PFN_DCOMPOSITION_CREATE_DEVICE create_composition;
    IDCompositionDevice *composition = NULL;
    IDCompositionTarget *target = NULL;
    IDCompositionVisual *visual = NULL;
    DXGI_SWAP_CHAIN_DESC1 desc = {}, actual = {};
    IDXGISwapChain1 *chain1 = NULL;
    IDXGISwapChain3 *chain = NULL;
    IDXGIFactory2 *factory = NULL;
    POINT origin = {360, 320};
    HMODULE dcomp;
    HWND window, hwnd;
    HDC screen;
    HRESULT hr;

    dcomp = LoadLibraryW(L"dcomp.dll");
    create_composition = dcomp ? reinterpret_cast<PFN_DCOMPOSITION_CREATE_DEVICE>(
                                     GetProcAddress(dcomp, "DCompositionCreateDevice")) : NULL;
    if (!create_composition)
    {
        skip("DirectComposition unavailable\n");
        return;
    }
    if (!d3d12_test_init(&context))
    {
        skip("No D3D12 device\n");
        FreeLibrary(dcomp);
        return;
    }
    hr = context.list->Close();
    ok(hr == S_OK, "Close the initial list: %#lx\n", hr);
    hr = CreateDXGIFactory2(0, __uuidof(IDXGIFactory2), reinterpret_cast<void **>(&factory));
    ok(hr == S_OK, "CreateDXGIFactory2: %#lx\n", hr);
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"STATIC", L"d3d12 composition", WS_POPUP | WS_VISIBLE,
                             origin.x, origin.y, CHAIN_WIDTH, CHAIN_HEIGHT, NULL, NULL, NULL, NULL);
    ok(window != NULL, "CreateWindow: %lu\n", GetLastError());
    screen = GetDC(NULL);

    desc.Width = CHAIN_WIDTH;
    desc.Height = CHAIN_HEIGHT;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    if (factory)
    {
        hr = factory->CreateSwapChainForComposition(context.queue, &desc, NULL, &chain1);
        ok(hr == S_OK && chain1, "CreateSwapChainForComposition on a direct queue: %#lx\n", hr);
    }
    if (chain1)
    {
        hr = chain1->QueryInterface(__uuidof(IDXGISwapChain3), reinterpret_cast<void **>(&chain));
        ok(hr == S_OK && chain, "IDXGISwapChain3: %#lx\n", hr);
        hr = chain1->GetDesc1(&actual);
        ok(hr == S_OK && actual.Width == CHAIN_WIDTH && actual.Height == CHAIN_HEIGHT &&
           actual.AlphaMode == DXGI_ALPHA_MODE_PREMULTIPLIED && actual.BufferCount == 2,
           "GetDesc1: %#lx %u x %u alpha %u buffers %u\n", hr, actual.Width, actual.Height, actual.AlphaMode,
           actual.BufferCount);
        hwnd = reinterpret_cast<HWND>(1);
        hr = chain1->GetHwnd(&hwnd);
        ok(hr == DXGI_ERROR_INVALID_CALL, "Composition GetHwnd: %#lx\n", hr);
        hr = chain1->SetFullscreenState(TRUE, NULL);
        ok(hr == DXGI_ERROR_INVALID_CALL, "Composition SetFullscreenState: %#lx\n", hr);
    }
    if (chain && window && screen)
    {
        ok(PresentColor(&context, chain, blue), "Present before a visual holds the chain\n");
        hr = create_composition(NULL, __uuidof(IDCompositionDevice), reinterpret_cast<void **>(&composition));
        ok(hr == S_OK && composition, "DCompositionCreateDevice: %#lx\n", hr);
        if (composition)
        {
            hr = composition->CreateTargetForHwnd(window, TRUE, &target);
            ok(hr == S_OK && target, "CreateTargetForHwnd: %#lx\n", hr);
            hr = composition->CreateVisual(&visual);
            ok(hr == S_OK && visual, "CreateVisual: %#lx\n", hr);
        }
        if (target && visual)
        {
            hr = target->SetRoot(visual);
            ok(hr == S_OK, "SetRoot: %#lx\n", hr);
            hr = visual->SetContent(chain);
            ok(hr == S_OK, "SetContent: %#lx\n", hr);
            hr = composition->Commit();
            ok(hr == S_OK, "Commit: %#lx\n", hr);
            if (PresentColor(&context, chain, red))
                ok(WaitForScreenColor(screen, origin, CHAIN_WIDTH / 2, CHAIN_HEIGHT / 2, RGB(255, 0, 0)),
                   "The composition chain never reached its visual's window\n");
            if (PresentColor(&context, chain, blue))
                ok(WaitForScreenColor(screen, origin, CHAIN_WIDTH / 2, CHAIN_HEIGHT / 2, RGB(0, 0, 255)),
                   "The next frame never replaced the first\n");
            d3d12_test_wait_queue(context.device, context.queue, D3D12_TEST_WAIT);
            hr = chain->ResizeBuffers(0, 0, CHAIN_HEIGHT, DXGI_FORMAT_UNKNOWN, 0);
            ok(hr == E_INVALIDARG, "Composition ResizeBuffers with zero width: %#lx\n", hr);
            hr = chain->ResizeBuffers(0, CHAIN_WIDTH, CHAIN_HEIGHT, DXGI_FORMAT_UNKNOWN, 0);
            ok(hr == S_OK, "Composition ResizeBuffers: %#lx\n", hr);
            visual->SetContent(NULL);
            target->SetRoot(NULL);
            composition->Commit();
        }
    }
    if (visual) visual->Release();
    if (target) target->Release();
    if (composition) composition->Release();
    if (chain) chain->Release();
    if (chain1) chain1->Release();
    if (screen) ReleaseDC(NULL, screen);
    if (window) DestroyWindow(window);
    if (factory) factory->Release();
    d3d12_test_destroy(&context);
    FreeLibrary(dcomp);
}
