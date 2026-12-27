/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a driver with enhanced barriers receives for resource states
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#include "d3d12_apitest.h"
#include <ndk/rtlfuncs.h>
#include <d3dkmthk.h>
#include <d3d12umddi.h>
#include <apitest_iathook.h>

typedef FARPROC (WINAPI *GET_PROC_ADDRESS)(HMODULE Module, LPCSTR Name);

#define DRIVER_VERSION(Supported) static_cast<UINT>(Supported)

static GET_PROC_ADDRESS RealGetProcAddress;
static PFND3D12DDI_OPENADAPTER RealOpenAdapter;
static D3D12DDI_ADAPTERFUNCS Real;
static D3D12DDI_DEVICE_FUNCS_CORE_0109 RealCore;
static bool OldDriver;
static D3D12DDI_BARRIER_LAYOUT Created;

/* A driver without enhanced barriers finds the initial state in this member */
static HRESULT APIENTRY
CreateHeapAndResource(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATEHEAP_0001 *HeapArgs, D3D12DDI_HHEAP Heap,
                      D3D12DDI_HRTRESOURCE Runtime, CONST D3D12DDIARG_CREATERESOURCE_0109 *ResourceArgs,
                      CONST D3D12DDI_CLEAR_VALUES *Clear, D3D12DDI_HPROTECTEDRESOURCESESSION_0030 Session,
                      D3D12DDI_HRESOURCE Resource)
{
    D3D12DDIARG_CREATERESOURCE_0109 Args = {};

    if (ResourceArgs)
    {
        Args = *ResourceArgs;
        Created = Args.InitialBarrierLayout;
        if (OldDriver) Args.InitialBarrierLayout = static_cast<D3D12DDI_BARRIER_LAYOUT>(D3D12_RESOURCE_STATE_COMMON);
    }
    return RealCore.pfnCreateHeapAndResource(Device, HeapArgs, Heap, Runtime, ResourceArgs ? &Args : NULL, Clear, Session,
                                             Resource);
}

static HRESULT APIENTRY FillTable(D3D12DDI_HADAPTER Adapter, D3D12DDI_TABLE_TYPE Type, VOID *Table, SIZE_T Size,
                                  UINT Number, D3D12DDI_HRTTABLE Runtime)
{
    bool Lists = Type == D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D
                 && Size >= RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_COMMAND_LIST_FUNCS_3D_0108, pfnBarrier);
    HRESULT hr;

    hr = Real.pfnFillDDITable(Adapter, Type, Table,
                              Lists && OldDriver ? FIELD_OFFSET(D3D12DDI_COMMAND_LIST_FUNCS_3D_0108, pfnBarrier) : Size,
                              Number, Runtime);
    if (FAILED(hr)) return hr;
    if (Type == D3D12DDI_TABLE_TYPE_DEVICE_CORE
        && Size >= RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_DEVICE_FUNCS_CORE_0109, pfnCreateHeapAndResource))
    {
        D3D12DDI_DEVICE_FUNCS_CORE_0109 *Core = static_cast<D3D12DDI_DEVICE_FUNCS_CORE_0109 *>(Table);

        if (Core->pfnCreateHeapAndResource != CreateHeapAndResource)
            RealCore.pfnCreateHeapAndResource = Core->pfnCreateHeapAndResource;
        Core->pfnCreateHeapAndResource = CreateHeapAndResource;
    }
    return hr;
}

static HRESULT APIENTRY GetVersions(D3D12DDI_HADAPTER Adapter, UINT32 *Count, UINT64 *Versions)
{
    UINT32 Capacity = *Count;
    HRESULT hr;

    if (!OldDriver) return Real.pfnGetSupportedVersions(Adapter, Count, Versions);
    if (Versions && !Capacity) return E_INVALIDARG;
    if (Versions) *Count = Capacity - 1;
    hr = Real.pfnGetSupportedVersions(Adapter, Count, Versions);
    if (FAILED(hr)) return hr;
    if (Versions) Versions[*Count] = D3D12DDI_SUPPORTED_0102;
    ++*Count;
    return hr;
}

static HRESULT APIENTRY GetCaps(D3D12DDI_HADAPTER Adapter, CONST D3D12DDIARG_GETCAPS *Args)
{
    HRESULT hr = Real.pfnGetCaps(Adapter, Args);

    if (OldDriver && SUCCEEDED(hr) && Args->Type == D3D12DDICAPS_TYPE_D3D12_OPTIONS
        && Args->DataSize >= sizeof(D3D12DDI_D3D12_OPTIONS_DATA_0089))
        static_cast<D3D12DDI_D3D12_OPTIONS_DATA_0089 *>(Args->pData)->EnhancedBarriersSupported = TRUE;
    return hr;
}

static SIZE_T APIENTRY SizeDevice(D3D12DDI_HADAPTER Adapter, CONST D3D12DDIARG_CALCPRIVATEDEVICESIZE *Args)
{
    D3D12DDIARG_CALCPRIVATEDEVICESIZE Copy = *Args;

    if (OldDriver) Copy.Version = DRIVER_VERSION(D3D12DDI_SUPPORTED_0082);
    return Real.pfnCalcPrivateDeviceSize(Adapter, &Copy);
}

static HRESULT APIENTRY CreateDevice(D3D12DDI_HADAPTER Adapter, CONST D3D12DDIARG_CREATEDEVICE_0003 *Args)
{
    D3D12DDIARG_CREATEDEVICE_0003 *Mutable = const_cast<D3D12DDIARG_CREATEDEVICE_0003 *>(Args);
    UINT Version = Args->Version;
    HRESULT hr;

    if (OldDriver) Mutable->Version = DRIVER_VERSION(D3D12DDI_SUPPORTED_0082);
    hr = Real.pfnCreateDevice(Adapter, Args);
    Mutable->Version = Version;
    return hr;
}

static HRESULT APIENTRY OpenAdapter(D3D12DDIARG_OPENADAPTER *Args)
{
    HRESULT hr = RealOpenAdapter(Args);
    UINT32 Count = 0;
    UINT64 *Versions;

    if (FAILED(hr)) return hr;
    Real = *Args->pAdapterFuncs;
    OldDriver = false;
    if (SUCCEEDED(Real.pfnGetSupportedVersions(Args->hAdapter, &Count, NULL)) && Count
        && (Versions = static_cast<UINT64 *>(HeapAlloc(GetProcessHeap(), 0, Count * sizeof(*Versions)))))
    {
        OldDriver = SUCCEEDED(Real.pfnGetSupportedVersions(Args->hAdapter, &Count, Versions));
        for (UINT32 i = 0; i < Count; i++) if (Versions[i] >= D3D12DDI_SUPPORTED_0094) OldDriver = false;
        HeapFree(GetProcessHeap(), 0, Versions);
    }
    Args->pAdapterFuncs->pfnGetSupportedVersions = GetVersions;
    Args->pAdapterFuncs->pfnGetCaps = GetCaps;
    Args->pAdapterFuncs->pfnFillDDITable = FillTable;
    Args->pAdapterFuncs->pfnCalcPrivateDeviceSize = SizeDevice;
    Args->pAdapterFuncs->pfnCreateDevice = CreateDevice;
    return hr;
}

static FARPROC WINAPI FindProcedure(HMODULE Module, LPCSTR Name)
{
    FARPROC Address = RealGetProcAddress(Module, Name);

    if (!Address || IS_INTRESOURCE(Name) || strcmp(Name, "OpenAdapter12")) return Address;
    RealOpenAdapter = reinterpret_cast<PFND3D12DDI_OPENADAPTER>(Address);
    return reinterpret_cast<FARPROC>(OpenAdapter);
}

static const WCHAR *const Runtimes[] = { L"d3d12.dll", L"D3D12Core.dll" };
static const char *const Sources[] = { "kernel32.dll", "api-ms-win-core-libraryloader-l1-1-0.dll",
    "api-ms-win-core-libraryloader-l1-2-0.dll", "api-ms-win-core-libraryloader-l1-2-1.dll" };
static ULONG_PTR Replaced[ARRAYSIZE(Runtimes)][ARRAYSIZE(Sources)];

static BOOL WatchDriver(void)
{
    BOOL Found = FALSE;

    for (UINT i = 0; i < ARRAYSIZE(Runtimes); i++)
    {
        HMODULE Module = LoadLibraryW(Runtimes[i]);

        for (UINT j = 0; Module && j < ARRAYSIZE(Sources); j++)
        {
            ULONG_PTR Address;

            if (!RedirectIat(Module, Sources[j], "GetProcAddress", reinterpret_cast<ULONG_PTR>(FindProcedure), &Address))
                continue;
            RealGetProcAddress = reinterpret_cast<GET_PROC_ADDRESS>(Address);
            Replaced[i][j] = Address;
            Found = TRUE;
        }
    }
    return Found;
}

static void UnwatchDriver(void)
{
    for (UINT i = 0; i < ARRAYSIZE(Runtimes); i++)
        for (UINT j = 0; j < ARRAYSIZE(Sources); j++)
            if (Replaced[i][j])
                RestoreIat(GetModuleHandleW(Runtimes[i]), Sources[j], "GetProcAddress", Replaced[i][j]);
}

/* The layout for each state, as Windows 11 sends it */
static const struct { UINT State, Layout; } States[] =
{
    { 0, 0 },
    { 0x4, 0x2 },
    { 0x8, 0x3 },
    { 0x40, 0x80000002 },
    { 0x80, 0x80000003 },
    { 0xC0, 0x1F },
    { 0x400, 0x80000001 },
    { 0x800, 0x80000000 },
    { 0x840, 0x1 },
    { 0x880, 0x1F },
    { 0x8C0, 0x1F },
    { 0x1000, 0xA },
    { 0x2000, 0x9 },
    { 0x2040, 0x1F },
    { 0x2080, 0x13 },
    { 0x10, 0x4 },
    { 0x20, 0x5 },
    { 0x60, 0x1F },
    { 0xA0, 0x13 },
    { 0xE0, 0x1F },
    { 0x2020, 0x13 },
};

#define DEPTH_ONLY 0x30

static ID3D12Device *Device;

static HRESULT CreateResource(UINT Kind, D3D12_RESOURCE_STATES State, ID3D12Resource **Resource)
{
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Desc = {};

    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = 64;
    Desc.Height = 64;
    Desc.DepthOrArraySize = Kind ? 1 : 2;
    Desc.MipLevels = Kind ? 1 : 3;
    Desc.Format = Kind == 2 ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    Desc.Flags = Kind == 2 ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (Kind < 2) Desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (Kind == 1) Desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    *Resource = NULL;
    return Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource),
                                           reinterpret_cast<void **>(Resource));
}

static void TestCreation(void)
{
    for (UINT Kind = 0; Kind < 3; Kind++)
    {
        for (UINT i = 0; i < ARRAYSIZE(States); i++)
        {
            ID3D12Resource *Resource;
            HRESULT hr;

            if (Kind == 2 ? States[i].State & 0xC : States[i].State & DEPTH_ONLY) continue;
            Created = D3D12DDI_BARRIER_LAYOUT_UNDEFINED;
            hr = CreateResource(Kind, static_cast<D3D12_RESOURCE_STATES>(States[i].State), &Resource);
            ok(hr == S_OK, "kind %u state %#x: creation returned %#lx\n", Kind, States[i].State, hr);
            ok(Created == static_cast<int>(States[i].Layout), "kind %u state %#x: created in layout %#x\n", Kind,
               States[i].State, Created);
            if (hr == S_OK) Resource->Release();
        }
    }
}

START_TEST(legacy_barriers)
{
    PFN_D3D12_CREATE_DEVICE Create;
    HRESULT (WINAPI *CreateFactory)(REFIID, void **);
    IDXGIFactory4 *Factory = NULL;
    IUnknown *Adapter = NULL;
    D3D12_FEATURE_DATA_D3D12_OPTIONS12 Options = {};
    HRESULT hr;

    ok(WatchDriver(), "the runtime imports no GetProcAddress\n");
    Create = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12CreateDevice"));
    CreateFactory = reinterpret_cast<HRESULT (WINAPI *)(REFIID, void **)>(
        GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"));
    hr = CreateFactory(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&Factory));
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    if (hr == S_OK)
    {
        hr = Factory->EnumWarpAdapter(__uuidof(IUnknown), reinterpret_cast<void **>(&Adapter));
        ok(hr == S_OK, "EnumWarpAdapter returned %#lx\n", hr);
        if (hr == S_OK)
        {
            hr = Create(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&Device));
            ok(hr == S_OK, "D3D12CreateDevice returned %#lx\n", hr);
            Adapter->Release();
        }
        Factory->Release();
    }
    UnwatchDriver();
    if (!Device) return;
    trace("driver %s\n", OldDriver ? "extended with enhanced barriers" : "with its own enhanced barriers");
    hr = Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &Options, sizeof(Options));
    ok(hr == S_OK, "CheckFeatureSupport returned %#lx\n", hr);
    ok(Options.EnhancedBarriersSupported, "enhanced barriers are not supported\n");
    TestCreation();
    ok(Device->GetDeviceRemovedReason() == S_OK, "the device was removed\n");
    Device->Release();
}
