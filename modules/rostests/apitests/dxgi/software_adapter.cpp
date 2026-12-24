/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DXGI identifies software rendering as the Microsoft Basic Render Driver
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <initguid.h>
#include <dxgi1_4.h>
#include <d3d11.h>
#include <d3dkmthk.h>

typedef HRESULT (WINAPI *PFN_CREATE_FACTORY)(REFIID, void **);

static BOOL
IsBasicRenderDescription(const WCHAR *Desc)
{
    return wcscmp(Desc, L"Microsoft Basic Render Driver") == 0 ||
           wcscmp(Desc, L"LiberNT Basic Render Driver") == 0;
}

static BOOL
HasHardwareRenderAdapter(BOOL *DisplayRenderPair)
{
    D3DKMT_ADAPTERINFO Info[16] = {};
    D3DKMT_ENUMADAPTERS2 Enum = {};
    BOOL HasHw = FALSE;
    UINT i, Displays = 0, SoftwareRenderers = 0;

    *DisplayRenderPair = FALSE;
    Enum.NumAdapters = ARRAYSIZE(Info);
    Enum.pAdapters = Info;
    if (D3DKMTEnumAdapters2(&Enum) < 0)
        return FALSE;

    for (i = 0; i < Enum.NumAdapters && i < ARRAYSIZE(Info); ++i)
    {
        D3DKMT_ADAPTERTYPE Type = {};
        D3DKMT_QUERYADAPTERINFO Query = {};
        D3DKMT_CLOSEADAPTER Close = {};

        Query.hAdapter = Info[i].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        if (D3DKMTQueryAdapterInfo(&Query) >= 0)
        {
            if (Type.RenderSupported && !Type.SoftwareDevice)
                HasHw = TRUE;
            if (Type.DisplaySupported && !Type.RenderSupported && !Type.IndirectDisplayDevice)
                ++Displays;
            if (Type.RenderSupported && Type.SoftwareDevice && !Type.DisplaySupported)
                ++SoftwareRenderers;
        }
        Close.hAdapter = Info[i].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }
    *DisplayRenderPair = Enum.NumAdapters == 2 && Displays == 1 && SoftwareRenderers == 1;
    return HasHw;
}

static void
CheckWarpDevice(void)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    HMODULE D3D11 = LoadLibraryW(L"d3d11.dll");
    PFN_D3D11_CREATE_DEVICE CreateDevice;
    ID3D11Device *Device = NULL;
    IDXGIDevice *DxgiDevice;
    IDXGIAdapter *Adapter;
    IDXGIOutput *Output;
    DXGI_ADAPTER_DESC Desc;
    D3D_FEATURE_LEVEL Level = (D3D_FEATURE_LEVEL)0;
    HRESULT hr;

    ok(D3D11 != NULL, "LoadLibrary(d3d11.dll) failed: %lu\n", GetLastError());
    if (!D3D11)
        return;
    CreateDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(GetProcAddress(D3D11, "D3D11CreateDevice"));
    ok(CreateDevice != NULL, "D3D11CreateDevice is not exported\n");
    if (!CreateDevice)
        return;
    hr = CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION,
                      &Device, &Level, NULL);
    ok(hr == S_OK, "WARP device creation returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    ok(Level >= D3D_FEATURE_LEVEL_10_0, "WARP device has feature level %#x\n", Level);

    hr = Device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&DxgiDevice));
    ok(hr == S_OK, "QueryInterface(IDXGIDevice) returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = DxgiDevice->GetAdapter(&Adapter);
        ok(hr == S_OK, "GetAdapter returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = Adapter->GetDesc(&Desc);
            ok(hr == S_OK, "GetDesc returned %#lx\n", hr);
            if (SUCCEEDED(hr))
            {
                ok(Desc.VendorId == 0x1414 && Desc.DeviceId == 0x8c, "WARP adapter is %04x:%04x\n",
                   Desc.VendorId, Desc.DeviceId);
                ok(IsBasicRenderDescription(Desc.Description), "WARP adapter is \"%ls\"\n",
                   Desc.Description);
            }
            hr = Adapter->EnumOutputs(0, &Output);
            ok(hr == DXGI_ERROR_NOT_FOUND, "WARP adapter EnumOutputs(0) returned %#lx\n", hr);
            if (SUCCEEDED(hr))
                Output->Release();
            Adapter->Release();
        }
        DxgiDevice->Release();
    }
    Device->Release();
}

START_TEST(software_adapter)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    BOOL DisplayRenderPair;
    BOOL HasHwRender = HasHardwareRenderAdapter(&DisplayRenderPair);
    PFN_CREATE_FACTORY CreateFactory;
    IDXGIFactory4 *Factory = NULL;
    IDXGIAdapter1 *Adapter;
    IDXGIAdapter1 *WarpAdapter = NULL;
    DXGI_ADAPTER_DESC1 WarpDesc = {};
    IDXGIOutput *Output;
    DXGI_ADAPTER_DESC1 Desc;
    UINT Index, Outputs;
    HRESULT hr;

    ok(Dxgi != NULL, "LoadLibrary(dxgi.dll) failed: %lu\n", GetLastError());
    if (!Dxgi)
        return;
    CreateFactory = reinterpret_cast<PFN_CREATE_FACTORY>(GetProcAddress(Dxgi, "CreateDXGIFactory1"));
    ok(CreateFactory != NULL, "CreateDXGIFactory1 is not exported\n");
    if (!CreateFactory)
        return;
    hr = CreateFactory(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&Factory));
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = Factory->EnumWarpAdapter(__uuidof(IDXGIAdapter1), reinterpret_cast<void **>(&WarpAdapter));
    if (DisplayRenderPair)
        ok(hr == S_OK, "EnumWarpAdapter returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        UINT WarpOutputs;
        hr = WarpAdapter->GetDesc1(&WarpDesc);
        ok(hr == S_OK, "WARP GetDesc1 returned %#lx\n", hr);
        for (WarpOutputs = 0; WarpAdapter->EnumOutputs(WarpOutputs, &Output) == S_OK; WarpOutputs++)
            Output->Release();
        ok((WarpDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
           "EnumWarpAdapter flags %#x missing DXGI_ADAPTER_FLAG_SOFTWARE\n", WarpDesc.Flags);
        ok(WarpOutputs == 0, "EnumWarpAdapter has %u outputs, expected 0\n", WarpOutputs);
        WarpAdapter->Release();
    }

    for (Index = 0; Factory->EnumAdapters1(Index, &Adapter) == S_OK; Index++)
    {
        hr = Adapter->GetDesc1(&Desc);
        ok(hr == S_OK, "adapter %u: GetDesc1 returned %#lx\n", Index, hr);
        for (Outputs = 0; Adapter->EnumOutputs(Outputs, &Output) == S_OK; Outputs++)
            Output->Release();
        Adapter->Release();
        if (FAILED(hr))
            continue;

        if (!HasHwRender && (Index == 0 || Outputs))
        {
            ok(Desc.VendorId == 0x1414 && Desc.DeviceId == 0x8c, "display-only: adapter %u is \"%ls\" %04x:%04x\n",
               Index, Desc.Description, Desc.VendorId, Desc.DeviceId);
            ok(IsBasicRenderDescription(Desc.Description), "display-only: adapter %u \"%ls\"\n",
               Index, Desc.Description);
            ok(Desc.Flags == 0,
               "display-only: adapter %u has flags %#x, expected 0\n", Index, Desc.Flags);
            ok(Desc.SubSysId == 0 && Desc.Revision == 0, "adapter %u: subsystem %#x revision %#x\n",
               Index, Desc.SubSysId, Desc.Revision);
            ok(Desc.DedicatedVideoMemory == 0, "adapter %u: %llu bytes of dedicated video memory\n",
               Index, (unsigned long long)Desc.DedicatedVideoMemory);
            if (DisplayRenderPair && !GetSystemMetrics(SM_REMOTESESSION) && GetSystemMetrics(SM_CMONITORS) == 1 &&
                (WarpDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
                ok(Desc.AdapterLuid.LowPart != WarpDesc.AdapterLuid.LowPart ||
                   Desc.AdapterLuid.HighPart != WarpDesc.AdapterLuid.HighPart,
                   "display-only: primary adapter and WARP share LUID %08lx:%08lx\n",
                   Desc.AdapterLuid.HighPart, Desc.AdapterLuid.LowPart);
            ok(Outputs != 0, "display-only: adapter %u has no output\n", Index);
        }
        else if ((Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || Desc.VendorId == 0x1414)
        {
            ok(Desc.VendorId == 0x1414 && Desc.DeviceId == 0x8c, "adapter %u: %04x:%04x\n",
               Index, Desc.VendorId, Desc.DeviceId);
            ok(IsBasicRenderDescription(Desc.Description), "adapter %u: \"%ls\"\n",
               Index, Desc.Description);
            ok((Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0,
               "adapter %u: software adapter flags %#x missing DXGI_ADAPTER_FLAG_SOFTWARE\n",
               Index, Desc.Flags);
            ok(Desc.SubSysId == 0 && Desc.Revision == 0, "adapter %u: subsystem %#x revision %#x\n",
               Index, Desc.SubSysId, Desc.Revision);
            ok(Desc.DedicatedVideoMemory == 0, "adapter %u: %llu bytes of dedicated video memory\n",
               Index, (unsigned long long)Desc.DedicatedVideoMemory);
            ok(Outputs == 0, "adapter %u: secondary software adapter has %u outputs\n", Index, Outputs);
        }
        if (Index == 0 && HasHwRender)
        {
            ok((Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0,
               "hardware GPU: adapter 0 unexpectedly has SOFTWARE flag %#x\n", Desc.Flags);
        }
    }
    ok(Index != 0, "no adapter\n");
    Factory->Release();

    CheckWarpDevice();
}
