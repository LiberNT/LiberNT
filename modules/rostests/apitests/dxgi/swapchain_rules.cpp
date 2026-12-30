/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test swap chain descriptions, frame latency limits, stereo chains and the DXGI side of resources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11_1.h>
#include <dxgi1_6.h>

#define check_hr(Result, Wanted, Text) do { HRESULT HrGot = (Result); \
    ok(HrGot == (HRESULT)(Wanted), "%s returned %#lx, expected %#lx\n", Text, HrGot, (HRESULT)(Wanted)); } while (0)

struct Setup
{
    HWND Window;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDXGIFactory2 *Factory;
};

static const DXGI_SWAP_CHAIN_DESC1 FlipDesc =
    { 64, 48, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2, DXGI_SCALING_STRETCH,
      DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_ALPHA_MODE_UNSPECIFIED, 0 };

static void CheckRefresh(IDXGISwapChain1 *Chain, const char *Name, UINT Numerator, UINT Denominator)
{
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC Fullscreen = {};
    DXGI_SWAP_CHAIN_DESC Desc = {};

    check_hr(Chain->GetDesc(&Desc), S_OK, "GetDesc");
    ok(Desc.BufferDesc.RefreshRate.Numerator == Numerator && Desc.BufferDesc.RefreshRate.Denominator == Denominator,
       "%s: GetDesc refresh %u/%u\n", Name, Desc.BufferDesc.RefreshRate.Numerator, Desc.BufferDesc.RefreshRate.Denominator);
    check_hr(Chain->GetFullscreenDesc(&Fullscreen), S_OK, "GetFullscreenDesc");
    ok(Fullscreen.RefreshRate.Numerator == Numerator && Fullscreen.RefreshRate.Denominator == Denominator,
       "%s: GetFullscreenDesc refresh %u/%u\n", Name, Fullscreen.RefreshRate.Numerator, Fullscreen.RefreshRate.Denominator);
    ok(Fullscreen.Windowed && Desc.Windowed, "%s: not windowed\n", Name);
}

static void TestRefresh(Setup &S)
{
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC Fullscreen = { { 0, 0 }, DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED, DXGI_MODE_SCALING_UNSPECIFIED, TRUE };
    DXGI_SWAP_CHAIN_DESC1 Desc = FlipDesc;
    DXGI_SWAP_CHAIN_DESC Legacy = {};
    IDXGISwapChain *Old = NULL;
    IDXGISwapChain1 *Chain = NULL;

    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), S_OK, "flip chain");
    if (Chain)
    {
        CheckRefresh(Chain, "no fullscreen description", 0, 1);
        Chain->Release();
        Chain = NULL;
    }
    S.Context->Flush();
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, &Fullscreen, NULL, &Chain), S_OK, "flip chain, 0/0");
    if (Chain)
    {
        CheckRefresh(Chain, "0/0", 0, 0);
        Chain->Release();
        Chain = NULL;
    }
    S.Context->Flush();
    Fullscreen.RefreshRate.Numerator = 60;
    Fullscreen.RefreshRate.Denominator = 1;
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, &Fullscreen, NULL, &Chain), S_OK, "flip chain, 60/1");
    if (Chain)
    {
        CheckRefresh(Chain, "60/1", 60, 1);
        Chain->Release();
        Chain = NULL;
    }
    S.Context->Flush();
    Legacy.BufferDesc.Width = 64;
    Legacy.BufferDesc.Height = 48;
    Legacy.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Legacy.SampleDesc.Count = 1;
    Legacy.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Legacy.BufferCount = 2;
    Legacy.OutputWindow = S.Window;
    Legacy.Windowed = TRUE;
    Legacy.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    check_hr(S.Factory->CreateSwapChain(S.Device, &Legacy, &Old), S_OK, "legacy chain");
    if (Old)
    {
        check_hr(Old->QueryInterface(IID_PPV_ARGS(&Chain)), S_OK, "IDXGISwapChain1");
        CheckRefresh(Chain, "legacy", 0, 0);
        Chain->Release();
        Old->Release();
    }
    S.Context->Flush();
}

static void TestLatency(Setup &S)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = FlipDesc;
    IDXGISwapChain1 *Chain = NULL;
    IDXGISwapChain2 *Waitable = NULL;
    HANDLE Event;
    UINT Latency = 99, Count;

    Desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), S_OK, "waitable chain");
    if (!Chain)
        return;
    check_hr(Chain->QueryInterface(IID_PPV_ARGS(&Waitable)), S_OK, "IDXGISwapChain2");
    check_hr(Waitable->SetMaximumFrameLatency(0), DXGI_ERROR_INVALID_CALL, "latency 0");
    check_hr(Waitable->SetMaximumFrameLatency(41), DXGI_ERROR_INVALID_CALL, "latency 41");
    check_hr(Waitable->SetMaximumFrameLatency(17), S_OK, "latency 17");
    check_hr(Waitable->SetMaximumFrameLatency(40), S_OK, "latency 40");
    check_hr(Waitable->GetMaximumFrameLatency(&Latency), S_OK, "GetMaximumFrameLatency");
    ok(Latency == 40, "latency is %u\n", Latency);
    Event = Waitable->GetFrameLatencyWaitableObject();
    ok(Event != NULL, "no waitable object\n");
    for (Count = 0; Event && Count < 64 && WaitForSingleObject(Event, 0) == WAIT_OBJECT_0; Count++);
    ok(Count == 40, "%u frames could be queued\n", Count);
    if (Event)
        CloseHandle(Event);
    Waitable->Release();
    Chain->Release();
    S.Context->Flush();
}

static void TestBackBuffer(Setup &S)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = FlipDesc;
    IDXGISwapChain1 *Chain = NULL, *Owner = NULL;
    IDXGIResource *Resource = NULL;
    IDXGISurface *Surface = NULL;
    IUnknown *Parent = NULL;
    IDXGIDevice *Device = NULL;
    ID3D11Device *Same = NULL;
    HANDLE Shared = (HANDLE)0xdeadbeef;

    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), S_OK, "flip chain");
    if (!Chain)
        return;
    check_hr(Chain->GetBuffer(0, IID_PPV_ARGS(&Resource)), S_OK, "GetBuffer");
    if (Resource)
    {
        check_hr(Resource->GetSharedHandle(&Shared), E_INVALIDARG, "GetSharedHandle of a back buffer");
        ok(Shared == (HANDLE)0xdeadbeef, "the shared handle was written, %p\n", Shared);
        check_hr(Resource->GetParent(IID_PPV_ARGS(&Device)), E_NOINTERFACE, "the back buffer's device parent");
        check_hr(Resource->GetParent(IID_PPV_ARGS(&Owner)), S_OK, "the back buffer's chain parent");
        ok(Owner == Chain, "the parent is %p, not the chain %p\n", Owner, Chain);
        if (Owner)
            Owner->Release();
        check_hr(Resource->GetDevice(IID_PPV_ARGS(&Same)), S_OK, "the back buffer's device");
        ok(Same == S.Device, "the back buffer is on another device\n");
        if (Same)
            Same->Release();
        Resource->Release();
    }
    check_hr(Chain->GetBuffer(0, IID_PPV_ARGS(&Surface)), S_OK, "GetBuffer as a surface");
    if (Surface)
    {
        check_hr(Surface->GetParent(IID_PPV_ARGS(&Parent)), S_OK, "the surface's parent");
        if (Parent)
            Parent->Release();
        Surface->Release();
    }
    Chain->Release();
    S.Context->Flush();
}

static void TestUsage(Setup &S)
{
    static const struct { D3D11_USAGE Usage; UINT Bind, Cpu; DXGI_USAGE Expected; } Cases[] =
    {
        { D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, DXGI_USAGE_SHADER_INPUT | DXGI_USAGE_RENDER_TARGET_OUTPUT },
        { D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, DXGI_USAGE_SHADER_INPUT | DXGI_CPU_ACCESS_DYNAMIC },
        { D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, DXGI_CPU_ACCESS_SCRATCH },
        { D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_WRITE, DXGI_CPU_ACCESS_SCRATCH },
        { D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE, DXGI_CPU_ACCESS_SCRATCH },
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        D3D11_TEXTURE2D_DESC Desc = { 16, 16, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, Cases[Index].Usage, Cases[Index].Bind, Cases[Index].Cpu, 0 };
        D3D11_TEXTURE1D_DESC Line = { 16, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, Cases[Index].Usage, Cases[Index].Bind, Cases[Index].Cpu, 0 };
        D3D11_TEXTURE3D_DESC Volume = { 16, 16, 4, 1, DXGI_FORMAT_B8G8R8A8_UNORM, Cases[Index].Usage, Cases[Index].Bind, Cases[Index].Cpu, 0 };
        D3D11_BUFFER_DESC Bytes = { 256, Cases[Index].Usage, Cases[Index].Bind, Cases[Index].Cpu, 0, 0 };
        ID3D11Resource *Resources[4] = {};
        IDXGIResource *Dxgi;
        DXGI_USAGE Usage;
        UINT Kind;

        check_hr(S.Device->CreateTexture2D(&Desc, NULL, (ID3D11Texture2D **)&Resources[0]), S_OK, "CreateTexture2D");
        check_hr(S.Device->CreateTexture1D(&Line, NULL, (ID3D11Texture1D **)&Resources[1]), S_OK, "CreateTexture1D");
        check_hr(S.Device->CreateTexture3D(&Volume, NULL, (ID3D11Texture3D **)&Resources[2]), S_OK, "CreateTexture3D");
        check_hr(S.Device->CreateBuffer(&Bytes, NULL, (ID3D11Buffer **)&Resources[3]), S_OK, "CreateBuffer");
        for (Kind = 0; Kind < ARRAYSIZE(Resources); Kind++)
        {
            if (!Resources[Kind])
                continue;
            Dxgi = NULL;
            if (SUCCEEDED(Resources[Kind]->QueryInterface(IID_PPV_ARGS(&Dxgi))))
            {
                Usage = 0xdead;
                check_hr(Dxgi->GetUsage(&Usage), S_OK, "GetUsage");
                ok(Usage == Cases[Index].Expected, "case %u kind %u: usage %#x, expected %#x\n", Index, Kind, Usage, Cases[Index].Expected);
                Dxgi->Release();
            }
            Resources[Kind]->Release();
        }
    }
}

static void TestStereo(Setup &S)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = FlipDesc, Got = {};
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Texture2D *Buffer = NULL;
    D3D11_TEXTURE2D_DESC TextureDesc = {};

    Desc.Stereo = TRUE;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), DXGI_ERROR_INVALID_CALL, "stereo blt chain");
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), S_OK, "stereo flip sequential chain");
    if (Chain)
    {
        Chain->Release();
        Chain = NULL;
    }
    S.Context->Flush();
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), S_OK, "stereo flip discard chain");
    if (!Chain)
        return;
    check_hr(Chain->GetDesc1(&Got), S_OK, "GetDesc1");
    ok(Got.Stereo, "the chain is not stereo\n");
    ok(Chain->IsTemporaryMonoSupported(), "temporary mono is not supported\n");
    check_hr(Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer)), S_OK, "GetBuffer");
    if (Buffer)
    {
        Buffer->GetDesc(&TextureDesc);
        ok(TextureDesc.ArraySize == 2, "the buffer has %u slices\n", TextureDesc.ArraySize);
        ok(TextureDesc.BindFlags == D3D11_BIND_RENDER_TARGET, "bind flags %#x\n", TextureDesc.BindFlags);
        Buffer->Release();
    }
    ShowWindow(S.Window, SW_SHOWNOACTIVATE);
    check_hr(Chain->Present(0, 0), S_OK, "stereo present");
    check_hr(Chain->Present(0, DXGI_PRESENT_STEREO_TEMPORARY_MONO), S_OK, "temporary mono present");
    check_hr(Chain->Present(0, DXGI_PRESENT_STEREO_PREFER_RIGHT), S_OK, "prefer right present");
    check_hr(Chain->ResizeBuffers(0, 32, 32, DXGI_FORMAT_UNKNOWN, 0), S_OK, "ResizeBuffers");
    check_hr(Chain->GetDesc1(&Got), S_OK, "GetDesc1");
    ok(Got.Stereo && Got.Width == 32, "resized to stereo %d width %u\n", Got.Stereo, Got.Width);
    check_hr(Chain->Present(0, 0), S_OK, "present after a resize");
    Chain->Release();
    Chain = NULL;
    S.Context->Flush();

    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &FlipDesc, NULL, NULL, &Chain), S_OK, "mono chain");
    if (!Chain)
        return;
    ok(!Chain->IsTemporaryMonoSupported(), "a mono chain supports temporary mono\n");
    check_hr(Chain->Present(0, DXGI_PRESENT_STEREO_TEMPORARY_MONO), DXGI_ERROR_INVALID_CALL, "temporary mono on a mono chain");
    check_hr(Chain->Present(0, DXGI_PRESENT_STEREO_PREFER_RIGHT), DXGI_ERROR_INVALID_CALL, "prefer right on a mono chain");
    Chain->Release();
    S.Context->Flush();
}

static void TestCoreWindow(Setup &S)
{
    IDXGISwapChain1 *Chain = NULL;

    check_hr(S.Factory->CreateSwapChainForCoreWindow(S.Device, S.Device, &FlipDesc, NULL, &Chain), DXGI_ERROR_INVALID_CALL, "a device as the core window");
    check_hr(S.Factory->CreateSwapChainForCoreWindow(S.Device, NULL, &FlipDesc, NULL, &Chain), DXGI_ERROR_INVALID_CALL, "no core window");
    check_hr(S.Factory->CreateSwapChainForCoreWindow(NULL, S.Device, &FlipDesc, NULL, &Chain), DXGI_ERROR_INVALID_CALL, "no device");
    check_hr(S.Factory->CreateSwapChainForCoreWindow(S.Device, S.Device, NULL, NULL, &Chain), DXGI_ERROR_INVALID_CALL, "no description");
    check_hr(S.Factory->CreateSwapChainForCoreWindow(S.Device, S.Device, &FlipDesc, NULL, NULL), DXGI_ERROR_INVALID_CALL, "no chain pointer");
}

static void TestMetadata(Setup &S)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = FlipDesc;
    DXGI_HDR_METADATA_HDR10 Hdr10 = {};
    BYTE Hdr10Plus[80] = {};
    IDXGISwapChain1 *Chain = NULL;
    IDXGISwapChain4 *Chain4 = NULL;

    Desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    check_hr(S.Factory->CreateSwapChainForHwnd(S.Device, S.Window, &Desc, NULL, NULL, &Chain), S_OK, "tearing chain");
    if (!Chain)
        return;
    check_hr(Chain->QueryInterface(IID_PPV_ARGS(&Chain4)), S_OK, "IDXGISwapChain4");
    if (Chain4)
    {
        Hdr10.MaxMasteringLuminance = 1000;
        Hdr10.MaxContentLightLevel = 800;
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10, sizeof(Hdr10), &Hdr10), S_OK, "HDR10 metadata");
        check_hr(Chain4->Present(0, 0), S_OK, "present with metadata");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10, sizeof(Hdr10) - 1, &Hdr10), E_INVALIDARG, "short HDR10 metadata");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10, sizeof(Hdr10) + 1, &Hdr10), E_INVALIDARG, "long HDR10 metadata");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10, sizeof(Hdr10), NULL), E_INVALIDARG, "no HDR10 metadata");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10PLUS, 72, Hdr10Plus), S_OK, "HDR10+ metadata");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10PLUS, 71, Hdr10Plus), E_INVALIDARG, "short HDR10+ metadata");
        check_hr(Chain4->SetHDRMetaData((DXGI_HDR_METADATA_TYPE)3, sizeof(Hdr10), &Hdr10), E_INVALIDARG, "unknown metadata");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_NONE, sizeof(Hdr10), &Hdr10), E_INVALIDARG, "no type with data");
        check_hr(Chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_NONE, 0, NULL), S_OK, "no metadata");
        check_hr(Chain4->Present(0, DXGI_PRESENT_ALLOW_TEARING), S_OK, "tearing present");
        check_hr(Chain4->Present(1, DXGI_PRESENT_ALLOW_TEARING), DXGI_ERROR_INVALID_CALL, "tearing with an interval");
        check_hr(Chain4->Present(0, DXGI_PRESENT_DO_NOT_SEQUENCE), S_OK, "do not sequence");
        check_hr(Chain4->Present(0, DXGI_PRESENT_RESTART), S_OK, "restart");
        Chain4->Release();
    }
    Chain->Release();
    S.Context->Flush();
}

START_TEST(swapchain_rules)
{
    Setup S = {};
    IDXGIDevice *Dxgi = NULL;
    IDXGIAdapter *Adapter = NULL;
    PFN_D3D11_CREATE_DEVICE Create = (PFN_D3D11_CREATE_DEVICE)(void *)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");

    S.Window = CreateWindowW(L"static", L"swapchain_rules", WS_POPUP, 0, 0, 64, 48, NULL, NULL, NULL, NULL);
    check_hr(Create(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &S.Device, NULL, &S.Context), S_OK, "D3D11CreateDevice");
    if (S.Device && SUCCEEDED(S.Device->QueryInterface(IID_PPV_ARGS(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)) &&
        SUCCEEDED(Adapter->GetParent(IID_PPV_ARGS(&S.Factory))))
    {
        TestRefresh(S);
        TestLatency(S);
        TestBackBuffer(S);
        TestUsage(S);
        TestStereo(S);
        TestCoreWindow(S);
        TestMetadata(S);
    }
    if (S.Factory) S.Factory->Release();
    if (Adapter) Adapter->Release();
    if (Dxgi) Dxgi->Release();
    if (S.Context) S.Context->Release();
    if (S.Device) S.Device->Release();
    if (S.Window) DestroyWindow(S.Window);
}
