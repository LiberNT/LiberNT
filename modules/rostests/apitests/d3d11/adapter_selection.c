/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Adapter enumeration, explicit adapter validation, and SwapChain present parity
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <dxgi1_4.h>
#include <d3dkmthk.h>
#include <wine/test.h>

static BOOL LuidEqual(const LUID *A, const LUID *B)
{
    return A->LowPart == B->LowPart && A->HighPart == B->HighPart;
}

static BOOL HasHardwareRenderKmtAdapter(UINT *DisplayOnlyCount, LUID *DisplayOnlyLuid, LUID *BasicRenderLuid)
{
    D3DKMT_ADAPTERINFO Info[16] = {{0}};
    D3DKMT_ENUMADAPTERS2 Enum = {0};
    BOOL HasHwRender = FALSE;
    UINT i;

    *DisplayOnlyCount = 0;
    ZeroMemory(DisplayOnlyLuid, sizeof(*DisplayOnlyLuid));
    ZeroMemory(BasicRenderLuid, sizeof(*BasicRenderLuid));

    Enum.NumAdapters = ARRAYSIZE(Info);
    Enum.pAdapters = Info;
    if (D3DKMTEnumAdapters2(&Enum) < 0)
        return FALSE;

    for (i = 0; i < Enum.NumAdapters && i < ARRAYSIZE(Info); ++i)
    {
        D3DKMT_ADAPTERTYPE Type = {{{0}}};
        D3DKMT_QUERYADAPTERINFO Query = {0};
        D3DKMT_CLOSEADAPTER Close = {0};

        Query.hAdapter = Info[i].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        if (D3DKMTQueryAdapterInfo(&Query) >= 0)
        {
            if (Type.RenderSupported && !Type.SoftwareDevice)
            {
                HasHwRender = TRUE;
            }
            else if (Type.RenderSupported && Type.SoftwareDevice && !Type.DisplaySupported)
            {
                *BasicRenderLuid = Info[i].AdapterLuid;
            }
            else if (Type.DisplaySupported && !Type.RenderSupported)
            {
                D3DKMT_UMDFILENAMEINFO Umd = {0};
                D3DKMT_QUERYADAPTERINFO UmdQuery = {0};
                NTSTATUS UmdStatus;

                ++*DisplayOnlyCount;
                *DisplayOnlyLuid = Info[i].AdapterLuid;
                Umd.Version = KMTUMDVERSION_DX11;
                UmdQuery.hAdapter = Info[i].hAdapter;
                UmdQuery.Type = KMTQAITYPE_UMDRIVERNAME;
                UmdQuery.pPrivateDriverData = &Umd;
                UmdQuery.PrivateDriverDataSize = sizeof(Umd);
                UmdStatus = D3DKMTQueryAdapterInfo(&UmdQuery);
                if (Type.SoftwareDevice)
                {
                    /* The software display adapter names the software render driver, as Windows names WARP. */
                    ok(UmdStatus >= 0 && Umd.UmdFileName[0] != L'\0',
                       "Basic Display named no DX11 UMD: status 0x%08lx\n", (ULONG)UmdStatus);
                }
                /* TODO: the DX11 UMD a third-party display-only adapter names (INFO_NEEDED) */
            }
        }
        Close.hAdapter = Info[i].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }

    return HasHwRender;
}

static UINT CountOutputs(IDXGIAdapter1 *Adapter)
{
    IDXGIOutput *Output = NULL;
    UINT Count = 0;

    while (IDXGIAdapter1_EnumOutputs(Adapter, Count, &Output) == S_OK)
    {
        IDXGIOutput_Release(Output);
        ++Count;
    }
    return Count;
}

static void CheckSwapChainRenderAndPresent(IDXGIFactory2 *Factory2, ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    WNDCLASSW Wc = {0};
    HWND Window;
    DXGI_SWAP_CHAIN_DESC1 ScDesc = {0};
    IDXGISwapChain1 *SwapChain = NULL;
    ID3D11Texture2D *BackBuffer = NULL;
    ID3D11Texture2D *Staging = NULL;
    ID3D11RenderTargetView *Rtv = NULL;
    D3D11_TEXTURE2D_DESC TexDesc = {0};
    D3D11_MAPPED_SUBRESOURCE Mapped = {0};
    static const FLOAT ClearColor[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    HRESULT hr;

    Wc.lpfnWndProc = DefWindowProcW;
    Wc.hInstance = GetModuleHandleW(NULL);
    Wc.lpszClassName = L"LiberNtAdapterSelectionTestWnd";
    RegisterClassW(&Wc);

    Window = CreateWindowExW(0, Wc.lpszClassName, L"", WS_POPUP, 0, 0, 64, 64, NULL, NULL, Wc.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window)
        return;

    ScDesc.Width = 64;
    ScDesc.Height = 64;
    ScDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    ScDesc.SampleDesc.Count = 1;
    ScDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    ScDesc.BufferCount = 2;
    ScDesc.Scaling = DXGI_SCALING_STRETCH;
    ScDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ScDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

    hr = IDXGIFactory2_CreateSwapChainForHwnd(Factory2, (IUnknown *)Device, Window, &ScDesc, NULL, NULL, &SwapChain);
    ok(hr == S_OK, "CreateSwapChainForHwnd returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDXGISwapChain1_GetBuffer(SwapChain, 0, &IID_ID3D11Texture2D, (void **)&BackBuffer);
        ok(hr == S_OK, "GetBuffer(0) returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)BackBuffer, NULL, &Rtv);
            ok(hr == S_OK, "CreateRenderTargetView returned 0x%08lx\n", hr);
            if (SUCCEEDED(hr))
            {
                ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, ClearColor);

                TexDesc.Width = 64;
                TexDesc.Height = 64;
                TexDesc.MipLevels = 1;
                TexDesc.ArraySize = 1;
                TexDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                TexDesc.SampleDesc.Count = 1;
                TexDesc.Usage = D3D11_USAGE_STAGING;
                TexDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                hr = ID3D11Device_CreateTexture2D(Device, &TexDesc, NULL, &Staging);
                ok(hr == S_OK, "CreateTexture2D(staging) returned 0x%08lx\n", hr);
                if (SUCCEEDED(hr))
                {
                    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)BackBuffer);
                    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
                    ok(hr == S_OK, "Map(staging) returned 0x%08lx\n", hr);
                    if (SUCCEEDED(hr))
                    {
                        const BYTE *Px = (const BYTE *)Mapped.pData;
                        ok(Px[0] >= 188 && Px[0] <= 194, "blue=%u expected ~191\n", Px[0]);
                        ok(Px[1] >= 125 && Px[1] <= 130, "green=%u expected ~128\n", Px[1]);
                        ok(Px[2] >= 62 && Px[2] <= 66, "red=%u expected ~64\n", Px[2]);
                        ok(Px[3] == 255, "alpha=%u expected 255\n", Px[3]);
                        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
                    }
                    ID3D11Texture2D_Release(Staging);
                }
                ID3D11RenderTargetView_Release(Rtv);
            }
            ID3D11Texture2D_Release(BackBuffer);
        }

        hr = IDXGISwapChain1_Present(SwapChain, 0, 0);
        ok(hr == S_OK || hr == DXGI_STATUS_OCCLUDED, "Present(0, 0) returned 0x%08lx\n", hr);
        IDXGISwapChain1_Release(SwapChain);
    }

    DestroyWindow(Window);
}

START_TEST(adapter_selection)
{
    IDXGIFactory4 *Factory4 = NULL;
    IDXGIFactory2 *Factory2 = NULL;
    IDXGIAdapter1 *Adapter0 = NULL;
    IDXGIAdapter1 *WarpAdapter = NULL;
    DXGI_ADAPTER_DESC1 Desc0 = {{0}};
    DXGI_ADAPTER_DESC1 WarpDesc = {{0}};
    UINT DisplayOnlyCount = 0;
    LUID DisplayOnlyLuid = {0};
    LUID BasicRenderLuid = {0};
    BOOL HasHwRender;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *DevAdapter = NULL;
    DXGI_ADAPTER_DESC DevDesc = {{0}};
    D3D_FEATURE_LEVEL Level = 0;
    HRESULT hr;

    HasHwRender = HasHardwareRenderKmtAdapter(&DisplayOnlyCount, &DisplayOnlyLuid, &BasicRenderLuid);

    hr = CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&Factory4);
    ok(hr == S_OK, "CreateDXGIFactory1(IDXGIFactory4) returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDXGIFactory4_EnumAdapters1(Factory4, 0, &Adapter0);
    ok(hr == S_OK, "EnumAdapters1(0) returned 0x%08lx\n", hr);
    if (FAILED(hr))
    {
        IDXGIFactory4_Release(Factory4);
        return;
    }
    hr = IDXGIAdapter1_GetDesc1(Adapter0, &Desc0);
    ok(hr == S_OK, "Adapter0 GetDesc1 returned 0x%08lx\n", hr);

    hr = IDXGIFactory4_EnumWarpAdapter(Factory4, &IID_IDXGIAdapter1, (void **)&WarpAdapter);
    ok(hr == S_OK, "EnumWarpAdapter returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDXGIAdapter1_GetDesc1(WarpAdapter, &WarpDesc);
        ok(hr == S_OK, "WarpAdapter GetDesc1 returned 0x%08lx\n", hr);
        ok((WarpDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0, "WARP flags 0x%x missing SOFTWARE\n", WarpDesc.Flags);
        ok(WarpDesc.VendorId == 0x1414 && WarpDesc.DeviceId == 0x008c, "WARP %04x:%04x\n",
           WarpDesc.VendorId, WarpDesc.DeviceId);
        ok(WarpDesc.DedicatedVideoMemory == 0, "WARP DedicatedVideoMemory=%llu\n",
           (unsigned long long)WarpDesc.DedicatedVideoMemory);
        ok(CountOutputs(WarpAdapter) == 0, "WARP adapter has %u outputs, expected 0\n", CountOutputs(WarpAdapter));
    }

    if (!HasHwRender && DisplayOnlyCount != 0)
    {
        ok(Desc0.Flags == 0, "Display-only system: Adapter0 flags 0x%x, expected 0\n", Desc0.Flags);
        ok(Desc0.VendorId == 0x1414 && Desc0.DeviceId == 0x008c,
           "Display-only system: Adapter0 %04x:%04x expected 1414:008c\n", Desc0.VendorId, Desc0.DeviceId);
        ok(Desc0.DedicatedVideoMemory == 0, "Display-only system: DedicatedVideoMemory=%llu\n",
           (unsigned long long)Desc0.DedicatedVideoMemory);
        if (DisplayOnlyCount == 1)
            ok(LuidEqual(&Desc0.AdapterLuid, &DisplayOnlyLuid), "Display-only system: Adapter0 is not the display\n");
        if (BasicRenderLuid.LowPart || BasicRenderLuid.HighPart)
            ok(!LuidEqual(&Desc0.AdapterLuid, &BasicRenderLuid), "Display-only system: Adapter0 is BasicRender\n");
        if (WarpAdapter)
        {
            if (BasicRenderLuid.LowPart || BasicRenderLuid.HighPart)
                ok(LuidEqual(&WarpDesc.AdapterLuid, &BasicRenderLuid), "Display-only system: EnumWarpAdapter is not BasicRender\n");
            ok(!LuidEqual(&Desc0.AdapterLuid, &WarpDesc.AdapterLuid), "Display-only system: Adapter0 == EnumWarpAdapter\n");
        }
        ok(CountOutputs(Adapter0) >= 1, "Display-only system: Adapter0 has no desktop output\n");
    }
    else if (HasHwRender)
    {
        ok((Desc0.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0, "HW system: Adapter0 unexpectedly has SOFTWARE flag\n");
        if (WarpAdapter)
            ok(!LuidEqual(&Desc0.AdapterLuid, &WarpDesc.AdapterLuid), "HW system: Adapter0 == EnumWarpAdapter\n");
    }

    hr = D3D11CreateDevice((IDXGIAdapter *)Adapter0, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(hr == E_INVALIDARG, "D3D11CreateDevice(adapter, HARDWARE) returned 0x%08lx, expected E_INVALIDARG\n", hr);
    if (Device)
    {
        ID3D11Device_Release(Device);
        Device = NULL;
    }

    hr = D3D11CreateDevice((IDXGIAdapter *)Adapter0, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, NULL);
    ok(hr == E_INVALIDARG, "D3D11CreateDevice(adapter, WARP) returned 0x%08lx, expected E_INVALIDARG\n", hr);
    if (Device)
    {
        ID3D11Device_Release(Device);
        Device = NULL;
    }

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0,
                           D3D11_SDK_VERSION, &Device, &Level, &Context);
    ok(hr == S_OK, "D3D11CreateDevice(NULL, HARDWARE) returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(Level >= D3D_FEATURE_LEVEL_10_0, "feature level 0x%x\n", Level);
        hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&DxgiDevice);
        ok(hr == S_OK, "QI(IDXGIDevice) returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDXGIDevice_GetAdapter(DxgiDevice, &DevAdapter);
            ok(hr == S_OK, "GetAdapter returned 0x%08lx\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = IDXGIAdapter_GetDesc(DevAdapter, &DevDesc);
                ok(hr == S_OK && LuidEqual(&DevDesc.AdapterLuid, &Desc0.AdapterLuid),
                   "Default device LUID %08lx:%08lx != Adapter0 %08lx:%08lx\n",
                   DevDesc.AdapterLuid.HighPart, DevDesc.AdapterLuid.LowPart,
                   Desc0.AdapterLuid.HighPart, Desc0.AdapterLuid.LowPart);
                IDXGIAdapter_Release(DevAdapter);
            }
            IDXGIDevice_Release(DxgiDevice);
        }

        if (SUCCEEDED(IDXGIFactory4_QueryInterface(Factory4, &IID_IDXGIFactory2, (void **)&Factory2)))
        {
            CheckSwapChainRenderAndPresent(Factory2, Device, Context);
            IDXGIFactory2_Release(Factory2);
        }

        ID3D11DeviceContext_Release(Context);
        ID3D11Device_Release(Device);
    }

    if (WarpAdapter)
        IDXGIAdapter1_Release(WarpAdapter);
    IDXGIAdapter1_Release(Adapter0);
    IDXGIFactory4_Release(Factory4);
}
