/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Swap chain sizes taken from small and empty windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);

static void Check(const char *Api, const char *What, IDXGISwapChain *SwapChain, HRESULT Hr, const SIZE &Window, SIZE Expected)
{
    DXGI_SWAP_CHAIN_DESC Desc = {};
    D3D11_TEXTURE2D_DESC TextureDesc = {};
    ID3D11Texture2D *Texture;

    if (!Expected.cx || !Expected.cy)
    {
        Expected.cx = Window.cx ? Window.cx : 8;
        Expected.cy = Window.cy ? Window.cy : 8;
    }
    SwapChain->GetDesc(&Desc);
    ok(Hr == S_OK && Desc.BufferDesc.Width == (UINT)Expected.cx && Desc.BufferDesc.Height == (UINT)Expected.cy,
       "%s %s: returned %#lx, size %ux%u, expected %ldx%ld\n", Api, What, Hr, Desc.BufferDesc.Width, Desc.BufferDesc.Height,
       Expected.cx, Expected.cy);
    if (SUCCEEDED(SwapChain->GetBuffer(0, IID_ID3D11Texture2D, reinterpret_cast<void **>(&Texture))))
    {
        Texture->GetDesc(&TextureDesc);
        ok(TextureDesc.Width == (UINT)Expected.cx && TextureDesc.Height == (UINT)Expected.cy, "%s %s: buffer %ux%u, expected %ldx%ld\n",
           Api, What, TextureDesc.Width, TextureDesc.Height, Expected.cx, Expected.cy);
        Texture->Release();
    }
}

static void TestSizes(const char *Api, IDXGIFactory2 *Factory, IUnknown *Owner, BOOL D3D12)
{
    static const SIZE Windows[] = {{0, 0}, {0, 40}, {40, 0}, {1, 1}, {1, 40}, {40, 1}, {7, 7}, {8, 8}, {9, 40}, {40, 9}, {33, 35}};
    static const SIZE Buffers[] = {{0, 0}, {0, 16}, {16, 0}, {1, 1}, {3, 5}};
    static const DXGI_SWAP_EFFECT Effects[] = {DXGI_SWAP_EFFECT_DISCARD, DXGI_SWAP_EFFECT_SEQUENTIAL,
        DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, DXGI_SWAP_EFFECT_FLIP_DISCARD};
    char What[80];

    for (UINT e = D3D12 ? 2 : 0; e < ARRAYSIZE(Effects); ++e)
    for (UINT w = 0; w < ARRAYSIZE(Windows); ++w)
    for (UINT b = 0; b < ARRAYSIZE(Buffers); ++b)
    {
        DXGI_SWAP_CHAIN_DESC Desc = {};
        IDXGISwapChain *SwapChain = NULL;
        HRESULT Hr;

        if (b && w != 0 && w != 10)
            continue;
        Desc.BufferDesc.Width = Buffers[b].cx;
        Desc.BufferDesc.Height = Buffers[b].cy;
        Desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.SwapEffect = Effects[e];
        Desc.Windowed = TRUE;
        Desc.OutputWindow = CreateWindowW(L"static", L"", WS_POPUP | WS_VISIBLE, 0, 0, Windows[w].cx, Windows[w].cy, NULL, NULL, NULL, NULL);
        Hr = Factory->CreateSwapChain(Owner, &Desc, &SwapChain);
        sprintf(What, "effect %u window %ldx%ld buffer %ldx%ld", Effects[e], Windows[w].cx, Windows[w].cy, Buffers[b].cx, Buffers[b].cy);
        ok(Hr == S_OK || broken(D3D12 && Hr == E_INVALIDARG), "%s %s: CreateSwapChain returned %#lx\n", Api, What, Hr);
        if (SwapChain)
        {
            static const SIZE Other = {64, 48};

            Check(Api, What, SwapChain, Hr, Windows[w], Buffers[b]);
            Check(Api, What, SwapChain, SwapChain->ResizeBuffers(0, Other.cx, Other.cy, DXGI_FORMAT_UNKNOWN, 0), Windows[w], Other);
            Check(Api, What, SwapChain, SwapChain->ResizeBuffers(0, Buffers[b].cx, Buffers[b].cy, DXGI_FORMAT_UNKNOWN, 0), Windows[w], Buffers[b]);
            SwapChain->Release();
        }
        DestroyWindow(Desc.OutputWindow);
    }
}

START_TEST(swapchain_size)
{
    CREATE_FACTORY1 CreateFactory = reinterpret_cast<CREATE_FACTORY1>(GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"));
    PFN_D3D11_CREATE_DEVICE CreateDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice"));
    PFN_D3D12_CREATE_DEVICE CreateDevice12 = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d12.dll"), "D3D12CreateDevice"));
    D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
    ID3D12CommandQueue *Queue = NULL;
    ID3D12Device *Device12 = NULL;
    IDXGIFactory2 *Factory = NULL;
    ID3D11Device *Device = NULL;
    IDXGIAdapter1 *Adapter = NULL;

    ok(CreateFactory && CreateDevice, "missing entry points\n");
    if (!CreateFactory || !CreateDevice || FAILED(CreateFactory(IID_IDXGIFactory2, reinterpret_cast<void **>(&Factory))))
        return;
    ok(Factory->EnumAdapters1(0, &Adapter) == S_OK, "no adapter\n");
    CreateDevice(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(Device != NULL, "no device\n");
    if (Device)
    {
        TestSizes("D3D11", Factory, Device, FALSE);
        Device->Release();
    }
    if (CreateDevice12 && SUCCEEDED(CreateDevice12(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&Device12))))
    {
        Device12->CreateCommandQueue(&QueueDesc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&Queue));
        TestSizes("D3D12", Factory, Queue, TRUE);
        Queue->Release();
        Device12->Release();
    }
    Adapter->Release();
    Factory->Release();
}
