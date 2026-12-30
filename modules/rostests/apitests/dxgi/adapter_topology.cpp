/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DXGI adapter order and identity for display-only and render-only kernel adapters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <initguid.h>
#include <dxgi1_6.h>
#include <d3d11.h>
#include <d3d12.h>
#include <d3dkmthk.h>

typedef HRESULT (WINAPI *CREATE_FACTORY1)(REFIID, void **);
typedef HRESULT (WINAPI *CREATE_DEVICE12)(IUnknown *, D3D_FEATURE_LEVEL, REFIID, void **);

#define MAX_ADAPTERS 16

typedef struct _KMT_ADAPTER
{
    LUID Luid;
    D3DKMT_ADAPTERTYPE Type;
    BOOL Paired;
} KMT_ADAPTER;

static BOOL LuidEqual(const LUID *A, const LUID *B)
{
    return A->LowPart == B->LowPart && A->HighPart == B->HighPart;
}

static UINT GetKmtAdapters(KMT_ADAPTER *Kmt)
{
    D3DKMT_ADAPTERINFO Info[MAX_ADAPTERS] = {};
    D3DKMT_ENUMADAPTERS2 Enum = {};
    D3DKMT_QUERYADAPTERINFO Query = {};
    D3DKMT_CLOSEADAPTER Close = {};
    D3DKMT_ADAPTERTYPE Partner;
    UINT i, Count = 0;

    Enum.NumAdapters = MAX_ADAPTERS;
    Enum.pAdapters = Info;
    if (D3DKMTEnumAdapters2(&Enum) < 0)
        return 0;
    for (i = 0; i < Enum.NumAdapters && i < MAX_ADAPTERS; ++i)
    {
        Query.hAdapter = Info[i].hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Kmt[Count].Type;
        Query.PrivateDriverDataSize = sizeof(Kmt[Count].Type);
        if (D3DKMTQueryAdapterInfo(&Query) >= 0)
        {
            Query.Type = KMTQAITYPE_ADAPTERTYPE_RENDER;
            Query.pPrivateDriverData = &Partner;
            Partner = {};
            Kmt[Count].Paired = D3DKMTQueryAdapterInfo(&Query) >= 0 && Partner.RenderSupported;
            Kmt[Count++].Luid = Info[i].AdapterLuid;
        }
        Close.hAdapter = Info[i].hAdapter;
        D3DKMTCloseAdapter(&Close);
    }
    return Count;
}

static BOOL GetPrimaryOwner(LUID *Owner)
{
    DISPLAY_DEVICEW Device = {sizeof(Device)};
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    D3DKMT_CLOSEADAPTER Close = {};

    for (DWORD i = 0; EnumDisplayDevicesW(NULL, i, &Device, 0); ++i)
    {
        if (!(Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
            continue;
        lstrcpynW(Open.DeviceName, Device.DeviceName, ARRAYSIZE(Open.DeviceName));
        if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
            return FALSE;
        Close.hAdapter = Open.hAdapter;
        D3DKMTCloseAdapter(&Close);
        *Owner = Open.AdapterLuid;
        return TRUE;
    }
    return FALSE;
}

static UINT CountOutputs(IDXGIAdapter1 *Adapter)
{
    IDXGIOutput *Output;
    UINT Count;

    for (Count = 0; Adapter->EnumOutputs(Count, &Output) == S_OK; ++Count)
        Output->Release();
    return Count;
}

static void CheckOutputOrder(IDXGIFactory1 *Factory)
{
    IDXGIAdapter1 *Adapter;
    BOOL SeenWithout = FALSE;
    UINT Outputs;

    for (UINT i = 0; Factory->EnumAdapters1(i, &Adapter) == S_OK; ++i)
    {
        Outputs = CountOutputs(Adapter);
        Adapter->Release();
        ok(!Outputs || !SeenWithout, "adapter %u has %u outputs after an adapter without outputs\n", i, Outputs);
        SeenWithout |= !Outputs;
    }
}

static BOOL IsBasicRenderDescription(const WCHAR *Desc)
{
    return !wcscmp(Desc, L"Microsoft Basic Render Driver") ||
           !wcscmp(Desc, L"LiberNT Basic Render Driver");
}

static void CheckBasicAdapter(IDXGIAdapter1 *Adapter, UINT Index, const LUID *Luid, UINT Flags, UINT Outputs)
{
    DXGI_ADAPTER_DESC1 Desc = {};
    UINT Count = CountOutputs(Adapter);
    HRESULT hr;

    hr = Adapter->GetDesc1(&Desc);
    ok(hr == S_OK, "adapter %u: GetDesc1 returned %#lx\n", Index, hr);
    ok(LuidEqual(&Desc.AdapterLuid, Luid), "adapter %u: LUID %08lx:%08lx, expected %08lx:%08lx\n", Index,
       Desc.AdapterLuid.HighPart, Desc.AdapterLuid.LowPart, Luid->HighPart, Luid->LowPart);
    ok(IsBasicRenderDescription(Desc.Description), "adapter %u: \"%ls\"\n", Index, Desc.Description);
    ok(Desc.VendorId == 0x1414 && Desc.DeviceId == 0x8c, "adapter %u: %04x:%04x\n", Index, Desc.VendorId,
       Desc.DeviceId);
    ok(Desc.Flags == Flags, "adapter %u: flags %#x, expected %#x\n", Index, Desc.Flags, Flags);
    ok(Count == Outputs, "adapter %u: %u outputs, expected %u\n", Index, Count, Outputs);
}

static void CheckSharedQuery(const LUID &Luid, HANDLE Shared, BOOL Nt)
{
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    D3DKMT_CLOSEADAPTER Close = {};
    D3DKMT_CREATEDEVICE Create = {};
    D3DKMT_DESTROYDEVICE Destroy = {};
    NTSTATUS Status;
    UINT Count;

    Open.AdapterLuid = Luid;
    Status = D3DKMTOpenAdapterFromLuid(&Open);
    ok(Status == 0, "open %08lx:%08lx: %#lx\n", Luid.HighPart, Luid.LowPart, Status);
    if (Status < 0)
        return;
    Create.hAdapter = Open.hAdapter;
    Status = D3DKMTCreateDevice(&Create);
    ok(Status == 0, "create KMT device: %#lx\n", Status);
    if (Status >= 0)
    {
        if (Nt)
        {
            D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE Query = {};
            Query.hDevice = Create.hDevice;
            Query.hNtHandle = Shared;
            Status = D3DKMTQueryResourceInfoFromNtHandle(&Query);
            Count = Query.NumAllocations;
        }
        else
        {
            D3DKMT_QUERYRESOURCEINFO Query = {};
            Query.hDevice = Create.hDevice;
            Query.hGlobalShare = (D3DKMT_HANDLE)(ULONG_PTR)Shared;
            Status = D3DKMTQueryResourceInfo(&Query);
            Count = Query.NumAllocations;
        }
        ok(Status == 0 && Count == 1, "query on %08lx:%08lx: %#lx, %u allocations\n",
           Luid.HighPart, Luid.LowPart, Status, Count);
        Destroy.hDevice = Create.hDevice;
        ok_hex(D3DKMTDestroyDevice(&Destroy), 0);
    }
    Close.hAdapter = Open.hAdapter;
    ok_hex(D3DKMTCloseAdapter(&Close), 0);
}

static void CheckSharedOwner(IDXGIFactory2 *Factory, ID3D11Device *Device, const LUID &Owner, const LUID &Peer, BOOL Nt)
{
    D3D11_TEXTURE2D_DESC Desc = {16, 16, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                 D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    D3DKMT_GETSHAREDRESOURCEADAPTERLUID Query = {};
    ID3D11Texture2D *Texture = NULL;
    IDXGIResource1 *Resource = NULL;
    HANDLE Shared = NULL;
    LUID Luid = {};
    HRESULT hr;

    winetest_push_context("%s", Nt ? "NT" : "legacy");
    Desc.MiscFlags = Nt ? D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX
                        : D3D11_RESOURCE_MISC_SHARED;
    hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    if (SUCCEEDED(hr))
        hr = Texture->QueryInterface(IID_PPV_ARGS(&Resource));
    if (SUCCEEDED(hr))
        hr = Nt ? Resource->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL, &Shared)
                : Resource->GetSharedHandle(&Shared);
    ok(hr == S_OK && Shared, "share texture: %#lx\n", hr);
    if (SUCCEEDED(hr) && Shared)
    {
        hr = Factory->GetSharedResourceAdapterLuid(Shared, &Luid);
        ok(hr == S_OK && LuidEqual(&Luid, &Owner), "DXGI owner: %#lx, %08lx:%08lx\n", hr, Luid.HighPart, Luid.LowPart);
        if (Nt)
            Query.hNtHandle = Shared;
        else
            Query.hGlobalShare = (D3DKMT_HANDLE)(ULONG_PTR)Shared;
        ok_hex(D3DKMTGetSharedResourceAdapterLuid(&Query), 0);
        ok(LuidEqual(&Query.AdapterLuid, &Owner), "KMT owner: %08lx:%08lx, expected %08lx:%08lx\n",
           Query.AdapterLuid.HighPart, Query.AdapterLuid.LowPart, Owner.HighPart, Owner.LowPart);
        CheckSharedQuery(Owner, Shared, Nt);
        CheckSharedQuery(Peer, Shared, Nt);
        if (Nt)
            CloseHandle(Shared);
    }
    if (Resource)
        Resource->Release();
    if (Texture)
        Texture->Release();
    winetest_pop_context();
}

static void CheckLeaveFullscreen(IDXGIFactory2 *Factory, IUnknown *Device, const char *Api)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {64, 64, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, {1, 0}, DXGI_USAGE_RENDER_TARGET_OUTPUT,
                                  2, DXGI_SCALING_STRETCH, DXGI_SWAP_EFFECT_FLIP_DISCARD};
    IDXGISwapChain1 *Chain = NULL;
    IDXGIOutput *Output = NULL;
    BOOL Fullscreen = TRUE;
    HWND Window;
    HRESULT hr;

    Window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"dxgi adapter_topology", WS_POPUP | WS_VISIBLE, 0, 0, 64, 64,
                             NULL, NULL, NULL, NULL);
    ok(Window != NULL, "%s: CreateWindow: %lu\n", Api, GetLastError());
    hr = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, &Chain);
    ok(hr == S_OK, "%s: CreateSwapChainForHwnd: %#lx\n", Api, hr);
    if (SUCCEEDED(hr))
    {
        hr = Chain->SetFullscreenState(FALSE, NULL);
        ok(hr == S_OK, "%s: leaving fullscreen while windowed: %#lx\n", Api, hr);
        hr = Chain->GetFullscreenState(&Fullscreen, &Output);
        ok(hr == S_OK && !Fullscreen && !Output, "%s: fullscreen state: %#lx, %d, %p\n", Api, hr, Fullscreen, Output);
        if (Output)
            Output->Release();
        Chain->Release();
    }
    DestroyWindow(Window);
}

static void CheckDevices(IDXGIAdapter1 *Adapter, D3D_DRIVER_TYPE Type, const LUID *Luid,
                         IDXGIFactory2 *Factory = NULL, const LUID *Peer = NULL)
{
    HMODULE D3D11 = LoadLibraryW(L"d3d11.dll"), D3D12 = LoadLibraryW(L"d3d12.dll");
    PFN_D3D11_CREATE_DEVICE Create11 = D3D11 ? (PFN_D3D11_CREATE_DEVICE)GetProcAddress(D3D11, "D3D11CreateDevice") : NULL;
    CREATE_DEVICE12 Create12 = D3D12 ? (CREATE_DEVICE12)GetProcAddress(D3D12, "D3D12CreateDevice") : NULL;
    ID3D11Device *Device11 = NULL;
    ID3D12Device *Device12 = NULL;
    IDXGIDevice *DxgiDevice;
    IDXGIAdapter *DeviceAdapter;
    DXGI_ADAPTER_DESC Desc = {};
    D3D_FEATURE_LEVEL Level = (D3D_FEATURE_LEVEL)0;
    HRESULT hr;

    ok(Create11 != NULL, "no D3D11CreateDevice\n");
    if (Create11)
    {
        hr = Create11(Type == D3D_DRIVER_TYPE_UNKNOWN ? Adapter : NULL, Type, NULL, 0, NULL, 0,
                      D3D11_SDK_VERSION, &Device11, &Level, NULL);
        ok(hr == S_OK, "D3D11 device: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            ok(Level >= D3D_FEATURE_LEVEL_11_0, "feature level %#x\n", Level);
            hr = Device11->QueryInterface(__uuidof(IDXGIDevice), (void **)&DxgiDevice);
            ok(hr == S_OK, "QueryInterface(IDXGIDevice): %#lx\n", hr);
            if (SUCCEEDED(hr))
            {
                hr = DxgiDevice->GetAdapter(&DeviceAdapter);
                ok(hr == S_OK, "GetAdapter: %#lx\n", hr);
                if (SUCCEEDED(hr))
                {
                    ok(SUCCEEDED(DeviceAdapter->GetDesc(&Desc)) && LuidEqual(&Desc.AdapterLuid, Luid),
                       "D3D11 device adapter %08lx:%08lx\n", Desc.AdapterLuid.HighPart, Desc.AdapterLuid.LowPart);
                    DeviceAdapter->Release();
                }
                DxgiDevice->Release();
            }
            if (Factory && Peer)
            {
                CheckSharedOwner(Factory, Device11, *Luid, *Peer, FALSE);
                CheckSharedOwner(Factory, Device11, *Luid, *Peer, TRUE);
                CheckLeaveFullscreen(Factory, Device11, "D3D11");
            }
            Device11->Release();
        }
    }
    ok(Create12 != NULL, "no D3D12CreateDevice\n");
    if (Create12)
    {
        hr = Create12(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), (void **)&Device12);
        ok(hr == S_OK, "D3D12 device: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            LUID DeviceLuid = Device12->GetAdapterLuid();
            ok(LuidEqual(&DeviceLuid, Luid), "D3D12 device adapter %08lx:%08lx\n", DeviceLuid.HighPart,
               DeviceLuid.LowPart);
            if (Factory)
            {
                D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
                ID3D12CommandQueue *Queue;
                hr = Device12->CreateCommandQueue(&QueueDesc, __uuidof(ID3D12CommandQueue), (void **)&Queue);
                ok(hr == S_OK, "D3D12 queue: %#lx\n", hr);
                if (SUCCEEDED(hr))
                {
                    CheckLeaveFullscreen(Factory, Queue, "D3D12");
                    Queue->Release();
                }
            }
            Device12->Release();
        }
    }
    if (D3D12)
        FreeLibrary(D3D12);
    if (D3D11)
        FreeLibrary(D3D11);
}

static void CheckPreference(IDXGIFactory1 *Factory1, DXGI_GPU_PREFERENCE Preference,
                            const LUID *Display, const LUID *Render)
{
    IDXGIFactory6 *Factory;
    IDXGIAdapter1 *Adapter;
    HRESULT hr;

    if (FAILED(Factory1->QueryInterface(__uuidof(IDXGIFactory6), (void **)&Factory)))
    {
        skip("no IDXGIFactory6\n");
        return;
    }
    winetest_push_context("preference %u", Preference);
    for (UINT i = 0; i < 3; ++i)
    {
        hr = Factory->EnumAdapterByGpuPreference(i, Preference, __uuidof(IDXGIAdapter1), (void **)&Adapter);
        ok(hr == (i < 2 ? S_OK : DXGI_ERROR_NOT_FOUND), "adapter %u: %#lx\n", i, hr);
        if (SUCCEEDED(hr))
        {
            if (i < 2)
                CheckBasicAdapter(Adapter, i, i ? Render : Display, i ? DXGI_ADAPTER_FLAG_SOFTWARE : 0, i ? 0 : 1);
            Adapter->Release();
        }
    }
    winetest_pop_context();
    Factory->Release();
}

/* Windows 11 pairs every adapter that displays but cannot render (not an indirect display) with the WARP render-only
 * adapter (DxgkpGetPairingAdapters), and DXGI describes it as that renderer, whoever wrote the display-only driver
 * (VirtualBox's without 3D on vbox-gen2: Chrome took its vendor id for a GPU and lost its GPU process). */
static void CheckDisplayOnlyIdentity(IDXGIFactory1 *Factory, const KMT_ADAPTER *Kmt, UINT Count)
{
    IDXGIAdapter1 *Adapter;
    DXGI_ADAPTER_DESC1 Desc;
    UINT i, Checked = 0;

    for (i = 0; Factory->EnumAdapters1(i, &Adapter) == S_OK; ++i)
    {
        if (SUCCEEDED(Adapter->GetDesc1(&Desc)))
        {
            for (UINT k = 0; k < Count; ++k)
            {
                if (!LuidEqual(&Kmt[k].Luid, &Desc.AdapterLuid) || !Kmt[k].Type.DisplaySupported ||
                    Kmt[k].Type.RenderSupported || Kmt[k].Type.IndirectDisplayDevice)
                {
                    continue;
                }
                winetest_push_context("display-only");
                CheckBasicAdapter(Adapter, i, &Kmt[k].Luid, 0, CountOutputs(Adapter));
                winetest_pop_context();
                ++Checked;
            }
        }
        Adapter->Release();
    }
    trace("%u display-only adapter(s) checked\n", Checked);
}

static void CheckSoftwareOnlyList(IDXGIFactory1 *Factory, const KMT_ADAPTER *Kmt, UINT Count, const LUID *Render,
                                  const LUID *Owner)
{
    BOOL Seen[MAX_ADAPTERS] = {};
    IDXGIAdapter1 *Adapter;
    DXGI_ADAPTER_DESC1 Desc;
    HRESULT hr;
    UINT i, k;

    winetest_push_context("software only");
    for (i = 0; i < Count; ++i)
    {
        hr = Factory->EnumAdapters1(i, &Adapter);
        ok(hr == S_OK, "adapter %u of %u: %#lx\n", i, Count, hr);
        if (FAILED(hr))
            break;
        if (i == Count - 1)
        {
            CheckBasicAdapter(Adapter, i, Render, DXGI_ADAPTER_FLAG_SOFTWARE, 0);
        }
        else if (SUCCEEDED(Adapter->GetDesc1(&Desc)))
        {
            for (k = 0; k < Count && !LuidEqual(&Kmt[k].Luid, &Desc.AdapterLuid); ++k);
            ok(k < Count && !Seen[k] && !LuidEqual(&Desc.AdapterLuid, Render), "adapter %u: LUID %08lx:%08lx\n", i,
               Desc.AdapterLuid.HighPart, Desc.AdapterLuid.LowPart);
            if (k < Count)
            {
                Seen[k] = TRUE;
                CheckBasicAdapter(Adapter, i, &Kmt[k].Luid, 0, 1);
            }
            ok(LuidEqual(&Desc.AdapterLuid, Owner) == !i, "adapter %u: the primary display is %08lx:%08lx\n", i,
               Owner->HighPart, Owner->LowPart);
        }
        Adapter->Release();
    }
    hr = Factory->EnumAdapters1(Count, &Adapter);
    ok(hr == DXGI_ERROR_NOT_FOUND, "adapter %u: %#lx\n", Count, hr);
    if (SUCCEEDED(hr))
        Adapter->Release();
    winetest_pop_context();
}

START_TEST(adapter_topology)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll");
    CREATE_FACTORY1 Create = Dxgi ? (CREATE_FACTORY1)GetProcAddress(Dxgi, "CreateDXGIFactory1") : NULL;
    KMT_ADAPTER Kmt[MAX_ADAPTERS];
    IDXGIFactory1 *Factory = NULL;
    IDXGIFactory4 *Factory4;
    IDXGIAdapter1 *Adapter;
    LUID Owner, Display = {}, Render = {};
    UINT Count, DisplayOnly = 0, Unpaired = 0, RenderOnly = 0, HwRender = 0, i;
    HRESULT hr;

    if (!Create || FAILED(Create(__uuidof(IDXGIFactory1), (void **)&Factory)))
    {
        skip("no DXGI factory\n");
        return;
    }
    CheckOutputOrder(Factory);

    Count = GetKmtAdapters(Kmt);
    CheckDisplayOnlyIdentity(Factory, Kmt, Count);
    for (i = 0; i < Count; ++i)
    {
        if (Kmt[i].Type.RenderSupported && !Kmt[i].Type.SoftwareDevice)
        {
            ++HwRender;
        }
        else if (Kmt[i].Type.DisplaySupported && !Kmt[i].Type.RenderSupported && !Kmt[i].Type.IndirectDisplayDevice)
        {
            ++DisplayOnly;
            Unpaired += !Kmt[i].Paired;
            Display = Kmt[i].Luid;
        }
        else if (Kmt[i].Type.RenderSupported && !Kmt[i].Type.DisplaySupported && Kmt[i].Type.SoftwareDevice)
        {
            ++RenderOnly;
            Render = Kmt[i].Luid;
        }
    }
    if (Unpaired)
        skip("%u display(s) without a renderer\n", Unpaired);
    if (!HwRender && RenderOnly == 1 && DisplayOnly && !Unpaired && Count == DisplayOnly + RenderOnly &&
        (UINT)GetSystemMetrics(SM_CMONITORS) == DisplayOnly && !GetSystemMetrics(SM_REMOTESESSION) &&
        GetPrimaryOwner(&Owner))
    {
        CheckSoftwareOnlyList(Factory, Kmt, Count, &Render, &Owner);
    }
    if (Count != 2 || HwRender != 0 || DisplayOnly != 1 || RenderOnly != 1 || GetSystemMetrics(SM_CMONITORS) != 1 ||
        GetSystemMetrics(SM_REMOTESESSION) || !GetPrimaryOwner(&Owner) || !LuidEqual(&Owner, &Display))
    {
        skip("%u kernel adapters (%u hw, %u display-only, %u sw render-only)\n", Count, HwRender, DisplayOnly, RenderOnly);
        Factory->Release();
        return;
    }

    trace("display %08lx:%08lx, render %08lx:%08lx\n", Display.HighPart, Display.LowPart, Render.HighPart, Render.LowPart);
    for (i = 0; i < 3; ++i)
    {
        hr = Factory->EnumAdapters1(i, &Adapter);
        ok(hr == (i < 2 ? S_OK : DXGI_ERROR_NOT_FOUND), "EnumAdapters1(%u): %#lx\n", i, hr);
        if (FAILED(hr))
            continue;
        if (i < 2)
        {
            winetest_push_context("explicit %u", i);
            CheckBasicAdapter(Adapter, i, i ? &Render : &Display, i ? DXGI_ADAPTER_FLAG_SOFTWARE : 0, i ? 0 : 1);
            CheckDevices(Adapter, D3D_DRIVER_TYPE_UNKNOWN, i ? &Render : &Display);
            winetest_pop_context();
        }
        Adapter->Release();
    }

    hr = Factory->QueryInterface(__uuidof(IDXGIFactory4), (void **)&Factory4);
    ok(hr == S_OK, "QueryInterface(IDXGIFactory4): %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        winetest_push_context("default");
        CheckDevices(NULL, D3D_DRIVER_TYPE_HARDWARE, &Display, Factory4, &Render);
        winetest_pop_context();
        for (i = 0; i < 2; ++i)
        {
            hr = Factory4->EnumAdapterByLuid(i ? Render : Display, __uuidof(IDXGIAdapter1), (void **)&Adapter);
            ok(hr == S_OK, "EnumAdapterByLuid(%s): %#lx\n", i ? "render" : "display", hr);
            if (SUCCEEDED(hr))
            {
                CheckBasicAdapter(Adapter, i, i ? &Render : &Display, i ? DXGI_ADAPTER_FLAG_SOFTWARE : 0, i ? 0 : 1);
                Adapter->Release();
            }
        }
        hr = Factory4->EnumWarpAdapter(__uuidof(IDXGIAdapter1), (void **)&Adapter);
        ok(hr == S_OK, "EnumWarpAdapter returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            winetest_push_context("WARP");
            CheckBasicAdapter(Adapter, 1, &Render, DXGI_ADAPTER_FLAG_SOFTWARE, 0);
            CheckDevices(Adapter, D3D_DRIVER_TYPE_WARP, &Render, Factory4, &Display);
            winetest_pop_context();
            Adapter->Release();
        }
        Factory4->Release();
    }
    CheckPreference(Factory, DXGI_GPU_PREFERENCE_UNSPECIFIED, &Display, &Render);
    CheckPreference(Factory, DXGI_GPU_PREFERENCE_MINIMUM_POWER, &Display, &Render);
    CheckPreference(Factory, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, &Display, &Render);
    Factory->Release();
    FreeLibrary(Dxgi);
}
