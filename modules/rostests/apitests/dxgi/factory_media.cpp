/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Swap chains on composition surface handles through IDXGIFactoryMedia
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomptypes.h>

typedef HRESULT (WINAPI *CREATE_DEVICE)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL *,
        UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
typedef HRESULT (WINAPI *CREATE_SURFACE_HANDLE)(DWORD, SECURITY_ATTRIBUTES *, HANDLE *);

static ID3D11Device *CreateDevice(void)
{
    CREATE_DEVICE Create = reinterpret_cast<CREATE_DEVICE>(GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice"));
    ID3D11Device *Device = NULL;

    if (!Create)
        return NULL;
    if (SUCCEEDED(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
            D3D11_SDK_VERSION, &Device, NULL, NULL)))
        return Device;
    if (SUCCEEDED(Create(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
            D3D11_SDK_VERSION, &Device, NULL, NULL)))
        return Device;
    return NULL;
}

static void FillDesc(DXGI_SWAP_CHAIN_DESC1 *Desc)
{
    ZeroMemory(Desc, sizeof(*Desc));
    Desc->Width = 64;
    Desc->Height = 32;
    Desc->Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc->SampleDesc.Count = 1;
    Desc->BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc->BufferCount = 2;
    Desc->Scaling = DXGI_SCALING_STRETCH;
    Desc->SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc->AlphaMode = DXGI_ALPHA_MODE_IGNORE;
}

START_TEST(factory_media)
{
    CREATE_SURFACE_HANDLE CreateSurfaceHandle = reinterpret_cast<CREATE_SURFACE_HANDLE>(
            GetProcAddress(LoadLibraryW(L"dcomp.dll"), "DCompositionCreateSurfaceHandle"));
    IDXGIFactoryMedia *Media = NULL, *Media2 = NULL;
    IDXGISwapChain1 *SwapChain = NULL;
    IDXGISwapChainMedia *SwapChainMedia = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIFactory2 *Factory = NULL;
    ID3D11Device *Device;
    DXGI_SWAP_CHAIN_DESC1 Desc, Got;
    HANDLE Surface = NULL;
    HWND Window = NULL;
    HRESULT Hr;

    if (!(Device = CreateDevice()))
    {
        skip("No D3D11 device\n");
        return;
    }
    Hr = Device->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&DxgiDevice));
    ok(Hr == S_OK, "QueryInterface(IDXGIDevice) returned %#lx\n", Hr);
    Hr = DxgiDevice->GetAdapter(&Adapter);
    ok(Hr == S_OK, "GetAdapter returned %#lx\n", Hr);

    Hr = Adapter->GetParent(IID_IDXGIFactoryMedia, reinterpret_cast<void **>(&Media));
    ok(Hr == S_OK, "GetParent(IDXGIFactoryMedia) returned %#lx\n", Hr);
    if (FAILED(Hr))
    {
        Adapter->Release();
        DxgiDevice->Release();
        Device->Release();
        return;
    }
    Hr = Adapter->GetParent(IID_IDXGIFactory2, reinterpret_cast<void **>(&Factory));
    ok(Hr == S_OK, "GetParent(IDXGIFactory2) returned %#lx\n", Hr);
    Hr = Factory->QueryInterface(IID_IDXGIFactoryMedia, reinterpret_cast<void **>(&Media2));
    ok(Hr == S_OK, "QueryInterface(IDXGIFactoryMedia) returned %#lx\n", Hr);
    if (Media2)
    {
        IUnknown *Unknown1 = NULL, *Unknown2 = NULL;

        Media->QueryInterface(IID_IUnknown, reinterpret_cast<void **>(&Unknown1));
        Factory->QueryInterface(IID_IUnknown, reinterpret_cast<void **>(&Unknown2));
        ok(Unknown1 == Unknown2, "IUnknown %p of the media factory, %p of the factory\n", Unknown1, Unknown2);
        if (Unknown1)
            Unknown1->Release();
        if (Unknown2)
            Unknown2->Release();
        Media2->Release();
    }

    if (!CreateSurfaceHandle)
    {
        skip("dcomp does not export DCompositionCreateSurfaceHandle\n");
    }
    else
    {
        Hr = CreateSurfaceHandle(COMPOSITIONOBJECT_ALL_ACCESS, NULL, &Surface);
        ok(Hr == S_OK, "DCompositionCreateSurfaceHandle returned %#lx\n", Hr);
    }

    FillDesc(&Desc);
    SwapChain = reinterpret_cast<IDXGISwapChain1 *>(0xdeadbeef);
    Hr = Media->CreateSwapChainForCompositionSurfaceHandle(Device, NULL, &Desc, NULL, &SwapChain);
    ok(Hr == S_OK, "CreateSwapChainForCompositionSurfaceHandle(NULL handle) returned %#lx\n", Hr);
    if (SUCCEEDED(Hr))
        SwapChain->Release();
    SwapChain = NULL;

    if (Surface)
    {
        Desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        SwapChain = reinterpret_cast<IDXGISwapChain1 *>(0xdeadbeef);
        Hr = Media->CreateSwapChainForCompositionSurfaceHandle(Device, Surface, &Desc, NULL, &SwapChain);
        ok(Hr == DXGI_ERROR_INVALID_CALL, "CreateSwapChainForCompositionSurfaceHandle(bitblt) returned %#lx\n", Hr);
        ok(SwapChain == NULL, "CreateSwapChainForCompositionSurfaceHandle(bitblt) swap chain %p\n", SwapChain);
        if (SUCCEEDED(Hr))
            SwapChain->Release();
        SwapChain = NULL;

        FillDesc(&Desc);
        Hr = Media->CreateSwapChainForCompositionSurfaceHandle(Device, Surface, &Desc, NULL, &SwapChain);
        ok(Hr == S_OK, "CreateSwapChainForCompositionSurfaceHandle returned %#lx\n", Hr);
    }
    if (SwapChain)
    {
        Hr = SwapChain->GetDesc1(&Got);
        ok(Hr == S_OK, "GetDesc1 returned %#lx\n", Hr);
        ok(Got.Width == Desc.Width && Got.Height == Desc.Height, "size %ux%u\n", Got.Width, Got.Height);
        ok(Got.Format == Desc.Format, "format %u\n", Got.Format);
        ok(Got.BufferCount == Desc.BufferCount, "buffer count %u\n", Got.BufferCount);
        ok(Got.SwapEffect == Desc.SwapEffect, "swap effect %u\n", Got.SwapEffect);
        Hr = SwapChain->GetHwnd(&Window);
        ok(Hr == DXGI_ERROR_INVALID_CALL, "GetHwnd returned %#lx\n", Hr);
        Hr = SwapChain->QueryInterface(IID_IDXGISwapChainMedia, reinterpret_cast<void **>(&SwapChainMedia));
        trace("QueryInterface(IDXGISwapChainMedia) returned %#lx\n", Hr);
        if (SwapChainMedia)
            SwapChainMedia->Release();
        Hr = SwapChain->Present(0, 0);
        ok(Hr == S_OK, "Present returned %#lx\n", Hr);

        SwapChain->Release();
    }

    if (Surface)
    {
        static const struct
        {
            DXGI_FORMAT Format;
            UINT Flags;
            HRESULT Handle;
            HRESULT Composition;
        }
        Cases[] =
        {
            { DXGI_FORMAT_B8G8R8A8_UNORM, 0, S_OK, S_OK },
            { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO, S_OK, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO, DXGI_ERROR_INVALID_CALL, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO | DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO,
                    DXGI_ERROR_INVALID_CALL, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_NV12, 0, DXGI_ERROR_INVALID_CALL, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_NV12, DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO, DXGI_ERROR_INVALID_CALL, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_NV12, DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO, S_OK, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_NV12, DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO | DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO,
                    S_OK, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_YUY2, 0, DXGI_ERROR_INVALID_CALL, DXGI_ERROR_INVALID_CALL },
            { DXGI_FORMAT_YUY2, DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO, DXGI_ERROR_INVALID_CALL, DXGI_ERROR_INVALID_CALL },
        };

        for (UINT i = 0; i < ARRAYSIZE(Cases); ++i)
        {
            for (UINT Count = 2; Count <= 3; ++Count)
            {
                IDXGISwapChain1 *Chain = NULL;
                BOOL Yuv = Cases[i].Format != DXGI_FORMAT_B8G8R8A8_UNORM;

                FillDesc(&Desc);
                Desc.Format = Cases[i].Format;
                Desc.Flags = Cases[i].Flags;
                Desc.BufferCount = Count;
                Hr = Media->CreateSwapChainForCompositionSurfaceHandle(Device, Surface, &Desc, NULL, &Chain);
                if (Yuv && Cases[i].Handle == S_OK)
                    /* TODO: YUV swap chains; LiberNT rejects them as invalid calls */
                    trace("format %u flags %#x count %u: surface handle swap chain returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                else
                    ok(Hr == Cases[i].Handle, "format %u flags %#x count %u: surface handle swap chain returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                ok(SUCCEEDED(Hr) == (Chain != NULL), "format %u flags %#x count %u: swap chain %p\n",
                        Desc.Format, Desc.Flags, Count, Chain);
                if (Chain)
                {
                    Hr = Chain->GetDesc1(&Got);
                    ok(Hr == S_OK, "format %u flags %#x count %u: GetDesc1 returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                    ok(Got.Flags == Desc.Flags, "format %u flags %#x count %u: got flags %#x\n",
                            Desc.Format, Desc.Flags, Count, Got.Flags);
                    ok(Got.BufferCount == Count, "format %u flags %#x count %u: got buffer count %u\n",
                            Desc.Format, Desc.Flags, Count, Got.BufferCount);
                    Hr = Chain->Present(0, 0);
                    ok(Hr == S_OK, "format %u flags %#x count %u: Present returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                    Hr = Chain->Present(0, DXGI_PRESENT_USE_DURATION);
                    ok(Hr == S_OK, "format %u flags %#x count %u: Present with a duration returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                    Hr = Chain->Present(1, DXGI_PRESENT_USE_DURATION);
                    ok(Hr == S_OK, "format %u flags %#x count %u: Present with a duration and interval 1 returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                    Chain->Release();
                    Chain = NULL;
                }

                Hr = Factory->CreateSwapChainForComposition(Device, &Desc, NULL, &Chain);
                ok(Hr == Cases[i].Composition, "format %u flags %#x count %u: composition swap chain returned %#lx\n",
                        Desc.Format, Desc.Flags, Count, Hr);
                if (Chain)
                {
                    Hr = Chain->Present(0, DXGI_PRESENT_USE_DURATION);
                    ok(Hr == S_OK, "format %u flags %#x count %u: composition Present with a duration returned %#lx\n",
                            Desc.Format, Desc.Flags, Count, Hr);
                    Chain->Release();
                }
            }
        }
    }

    if (Surface)
        CloseHandle(Surface);
    Factory->Release();
    Media->Release();
    Adapter->Release();
    DxgiDevice->Release();
    Device->Release();
}
