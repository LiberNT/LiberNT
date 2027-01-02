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
static PFND3D12DDI_BARRIER_0094 RealBarrier;
static PFND3D12DDI_RESOURCEBARRIER_0022 RealLegacyBarrier;
static bool OldDriver, Watching;
static D3D12DDIARG_BARRIER_0094 Sent[8];
static UINT SentCount, SentCalls, LegacyCalls;
static D3D12DDI_BARRIER_LAYOUT Created;

static void APIENTRY RecordBarrier(D3D12DDI_HCOMMANDLIST List, UINT32 Count, CONST D3D12DDIARG_BARRIER_0094 *Barriers)
{
    if (Watching)
    {
        SentCalls++;
        for (UINT i = 0; i < Count && SentCount < ARRAYSIZE(Sent); i++) Sent[SentCount++] = Barriers[i];
    }
    if (RealBarrier) RealBarrier(List, Count, Barriers);
}

static void APIENTRY RecordLegacy(D3D12DDI_HCOMMANDLIST List, UINT Count, CONST D3D12DDIARG_RESOURCE_BARRIER_0022 *Barriers)
{
    if (Watching) LegacyCalls++;
    RealLegacyBarrier(List, Count, Barriers);
}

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
    if (Lists)
    {
        D3D12DDI_COMMAND_LIST_FUNCS_3D_0108 *Functions = static_cast<D3D12DDI_COMMAND_LIST_FUNCS_3D_0108 *>(Table);

        if (!OldDriver && Functions->pfnBarrier != RecordBarrier) RealBarrier = Functions->pfnBarrier;
        if (Functions->pfnResourceBarrier != RecordLegacy) RealLegacyBarrier = Functions->pfnResourceBarrier;
        Functions->pfnBarrier = RecordBarrier;
        Functions->pfnResourceBarrier = RecordLegacy;
    }
    else if (Type == D3D12DDI_TABLE_TYPE_DEVICE_CORE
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

/* Sync, access and layout for each state, as Windows 11 sends them */
static const struct { UINT State, Sync, Access, Layout; } States[] =
{
    { 0, 0x1, 0, 0 },
    { 0x4, 0x40, 0x8, 0x2 },
    { 0x8, 0x9000, 0x10, 0x3 },
    { 0x40, 0x88, 0x80, 0x80000002 },
    { 0x80, 0x10, 0x80, 0x80000003 },
    { 0xC0, 0x98, 0x80, 0x1F },
    { 0x400, 0x200, 0x400, 0x80000001 },
    { 0x800, 0x200, 0x800, 0x80000000 },
    { 0x840, 0x288, 0x880, 0x1 },
    { 0x880, 0x210, 0x880, 0x1F },
    { 0x8C0, 0x298, 0x880, 0x1F },
    { 0x1000, 0x400, 0x1000, 0xA },
    { 0x2000, 0x400, 0x2000, 0x9 },
    { 0x2040, 0x488, 0x2080, 0x1F },
    { 0x2080, 0x410, 0x2080, 0x13 },
    { 0x10, 0x20, 0x20, 0x4 },
    { 0x20, 0x20, 0x40, 0x5 },
    { 0x60, 0xA8, 0xC0, 0x1F },
    { 0xA0, 0x30, 0xC0, 0x13 },
    { 0xE0, 0xB8, 0xC0, 0x1F },
    { 0x2020, 0x420, 0x2040, 0x13 },
};
static const struct { UINT State, Sync, Access; } BufferStates[] =
{
    { 0x1, 0x1000, 0x3 }, { 0x2, 0x4, 0x4 }, { 0x8, 0x180D000, 0x10 }, { 0x40, 0x88, 0x80 }, { 0x100, 0x8, 0x100 },
    { 0x200, 0x800, 0x200 }, { 0x400, 0x200, 0x400 }, { 0x800, 0x200, 0x800 }, { 0xAC3, 0x1A9C, 0xA87 },
};

#define DEPTH_ONLY 0x30

static ID3D12Device *Device;
static ID3D12CommandAllocator *Allocator;
static ID3D12GraphicsCommandList *List;

static HRESULT CreateResource(UINT Kind, D3D12_RESOURCE_STATES State, ID3D12Resource **Resource)
{
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Desc = {};

    Desc.Dimension = Kind == 3 ? D3D12_RESOURCE_DIMENSION_BUFFER : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = Kind == 3 ? 65536 : 64;
    Desc.Height = Kind == 3 ? 1 : 64;
    Desc.DepthOrArraySize = Kind ? 1 : 2;
    Desc.MipLevels = Kind ? 1 : 3;
    Desc.Format = Kind == 3 ? DXGI_FORMAT_UNKNOWN : Kind == 2 ? DXGI_FORMAT_R24G8_TYPELESS : DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = Kind == 3 ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN;
    Desc.Flags = Kind == 2 ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if (Kind < 2) Desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (Kind == 1) Desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
    *Resource = NULL;
    return Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource),
                                           reinterpret_cast<void **>(Resource));
}

static void Send(UINT Count, const D3D12_RESOURCE_BARRIER *Barriers, const char *Name)
{
    HRESULT hr;

    ZeroMemory(Sent, sizeof(Sent));
    SentCount = SentCalls = LegacyCalls = 0;
    Watching = true;
    List->ResourceBarrier(Count, Barriers);
    Watching = false;
    ok(SentCalls == 1, "%s: %u calls with enhanced barriers\n", Name, SentCalls);
    ok(SentCount == Count, "%s: %u enhanced barriers\n", Name, SentCount);
    ok(LegacyCalls == 0, "%s: %u calls with resource states\n", Name, LegacyCalls);
    hr = List->Close();
    ok(hr == S_OK, "%s: Close returned %#lx\n", Name, hr);
    hr = List->Reset(Allocator, NULL);
    ok(hr == S_OK, "%s: Reset returned %#lx\n", Name, hr);
}

static D3D12_RESOURCE_BARRIER StateBarrier(ID3D12Resource *Resource, UINT Before, UINT After)
{
    D3D12_RESOURCE_BARRIER Barrier = {};

    Barrier.Transition.pResource = Resource;
    Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    Barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(Before);
    Barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(After);
    return Barrier;
}

static void CheckTexture(const char *Name, const D3D12DDIARG_BARRIER_0094 *Barrier, UINT SyncBefore, UINT SyncAfter,
                         UINT AccessBefore, UINT AccessAfter, UINT LayoutBefore, UINT LayoutAfter, UINT Subresource)
{
    const D3D12DDI_TEXTURE_BARRIER_0088 *Texture = &Barrier->TextureBarrier;

    ok(Barrier->Type == D3D12DDI_BARRIER_TYPE_TEXTURE, "%s: type %u\n", Name, Barrier->Type);
    ok(static_cast<UINT>(Texture->SyncBefore) == SyncBefore, "%s: sync before %#x\n", Name, Texture->SyncBefore);
    ok(static_cast<UINT>(Texture->SyncAfter) == SyncAfter, "%s: sync after %#x\n", Name, Texture->SyncAfter);
    ok(static_cast<UINT>(Texture->AccessBefore) == AccessBefore, "%s: access before %#x\n", Name, Texture->AccessBefore);
    ok(static_cast<UINT>(Texture->AccessAfter) == AccessAfter, "%s: access after %#x\n", Name, Texture->AccessAfter);
    ok(static_cast<UINT>(Texture->LayoutBefore) == LayoutBefore, "%s: layout before %#x\n", Name, Texture->LayoutBefore);
    ok(static_cast<UINT>(Texture->LayoutAfter) == LayoutAfter, "%s: layout after %#x\n", Name, Texture->LayoutAfter);
    ok(Texture->hResource.pDrvPrivate != NULL, "%s: no resource\n", Name);
    ok(Texture->Subresources.IndexOrFirstMipLevel == Subresource, "%s: subresource %#x\n", Name,
       Texture->Subresources.IndexOrFirstMipLevel);
    ok(Texture->Subresources.NumMipLevels == 0, "%s: %u mip levels\n", Name, Texture->Subresources.NumMipLevels);
    ok(Texture->Flags == 0, "%s: flags %#x\n", Name, Texture->Flags);
}

static void CheckBuffer(const char *Name, const D3D12DDIARG_BARRIER_0094 *Barrier, UINT SyncBefore, UINT SyncAfter,
                        UINT AccessBefore, UINT AccessAfter)
{
    const D3D12DDI_BUFFER_BARRIER_0088 *Buffer = &Barrier->BufferBarrier;

    ok(Barrier->Type == D3D12DDI_BARRIER_TYPE_BUFFER, "%s: type %u\n", Name, Barrier->Type);
    ok(static_cast<UINT>(Buffer->SyncBefore) == SyncBefore, "%s: sync before %#x\n", Name, Buffer->SyncBefore);
    ok(static_cast<UINT>(Buffer->SyncAfter) == SyncAfter, "%s: sync after %#x\n", Name, Buffer->SyncAfter);
    ok(static_cast<UINT>(Buffer->AccessBefore) == AccessBefore, "%s: access before %#x\n", Name, Buffer->AccessBefore);
    ok(static_cast<UINT>(Buffer->AccessAfter) == AccessAfter, "%s: access after %#x\n", Name, Buffer->AccessAfter);
    ok(Buffer->hResource.pDrvPrivate != NULL, "%s: no resource\n", Name);
}

static void CheckGlobal(const char *Name, const D3D12DDIARG_BARRIER_0094 *Barrier, UINT Sync, UINT Access)
{
    const D3D12DDI_GLOBAL_BARRIER_0088 *Global = &Barrier->GlobalBarrier;

    ok(Barrier->Type == D3D12DDI_BARRIER_TYPE_GLOBAL, "%s: type %u\n", Name, Barrier->Type);
    ok(static_cast<UINT>(Global->SyncBefore) == Sync, "%s: sync before %#x\n", Name, Global->SyncBefore);
    ok(static_cast<UINT>(Global->SyncAfter) == Sync, "%s: sync after %#x\n", Name, Global->SyncAfter);
    ok(static_cast<UINT>(Global->AccessBefore) == Access, "%s: access before %#x\n", Name, Global->AccessBefore);
    ok(static_cast<UINT>(Global->AccessAfter) == Access, "%s: access after %#x\n", Name, Global->AccessAfter);
}

static void TestTransitions(ID3D12Resource *const *Resources)
{
    static const char *const Kinds[] = { "texture", "simultaneous texture", "depth" };
    char Name[64];

    for (UINT Kind = 0; Kind < 3; Kind++)
    {
        for (UINT i = 1; i < ARRAYSIZE(States); i++)
        {
            UINT State = States[i].State, Layout = Kind == 1 ? 0 : States[i].Layout;
            D3D12_RESOURCE_BARRIER Barrier;

            if (Kind == 2 ? State & 0xC : State & DEPTH_ONLY) continue;
            sprintf(Name, "%s to %#x", Kinds[Kind], State);
            Barrier = StateBarrier(Resources[Kind], 0, State);
            Send(1, &Barrier, Name);
            CheckTexture(Name, &Sent[0], 1, States[i].Sync, 0, States[i].Access, 0, Layout, ~0u);
            sprintf(Name, "%s from %#x", Kinds[Kind], State);
            Barrier = StateBarrier(Resources[Kind], State, 0);
            Send(1, &Barrier, Name);
            CheckTexture(Name, &Sent[0], States[i].Sync, 1, States[i].Access, 0, Layout, 0, ~0u);
        }
    }
    for (UINT i = 0; i < ARRAYSIZE(BufferStates); i++)
    {
        D3D12_RESOURCE_BARRIER Barrier = StateBarrier(Resources[3], 0, BufferStates[i].State);

        sprintf(Name, "buffer to %#x", BufferStates[i].State);
        Send(1, &Barrier, Name);
        CheckBuffer(Name, &Sent[0], 1, BufferStates[i].Sync, 0, BufferStates[i].Access);
    }
}

static void TestOthers(ID3D12Resource *const *Resources)
{
    D3D12_RESOURCE_BARRIER Barrier = StateBarrier(Resources[0], 0x4, 0xC0), Uav = {}, Alias = {}, Group[4];

    Barrier.Transition.Subresource = 4;
    Send(1, &Barrier, "subresource");
    CheckTexture("subresource", &Sent[0], 0x40, 0x98, 0x8, 0x80, 0x2, 0x1F, 4);
    Barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    Barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY;
    Send(1, &Barrier, "begin");
    CheckTexture("begin", &Sent[0], 0x40, 0x80000000, 0x8, 0x80, 0x2, 0x1F, ~0u);
    Barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_END_ONLY;
    Send(1, &Barrier, "end");
    CheckTexture("end", &Sent[0], 0x80000000, 0x98, 0x8, 0x80, 0x2, 0x1F, ~0u);
    Barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;

    Uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    for (UINT Kind = 0; Kind < 2; Kind++)
    {
        Uav.UAV.pResource = Resources[Kind];
        Send(1, &Uav, "texture access");
        CheckTexture("texture access", &Sent[0], 0x9000, 0x9000, 0x10, 0x10, 0x3, 0x3, ~0u);
    }
    Uav.UAV.pResource = Resources[3];
    Send(1, &Uav, "buffer access");
    CheckBuffer("buffer access", &Sent[0], 0x180D000, 0x180D000, 0xC010, 0xC010);
    Uav.UAV.pResource = NULL;
    Send(1, &Uav, "any access");
    CheckGlobal("any access", &Sent[0], 0x180D000, 0xC010);
    Alias.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    Send(1, &Alias, "aliasing");
    CheckGlobal("aliasing", &Sent[0], 0x1, 0);

    Group[0] = StateBarrier(Resources[0], 0x400, 0x800);
    Group[1] = Alias;
    Group[2] = StateBarrier(Resources[3], 0x400, 0x800);
    Group[3] = Uav;
    Send(ARRAYSIZE(Group), Group, "group");
    CheckTexture("group", &Sent[0], 0x200, 0x200, 0x400, 0x800, 0x80000001, 0x80000000, ~0u);
    CheckGlobal("group", &Sent[1], 0x1, 0);
    CheckBuffer("group", &Sent[2], 0x200, 0x200, 0x400, 0x800);
    CheckGlobal("group", &Sent[3], 0x180D000, 0xC010);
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
            ok(static_cast<UINT>(Created) == States[i].Layout, "kind %u state %#x: created in layout %#x\n", Kind,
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
    ID3D12Resource *Resources[4] = {};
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
    hr = Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
                                        reinterpret_cast<void **>(&Allocator));
    ok(hr == S_OK, "CreateCommandAllocator returned %#lx\n", hr);
    if (hr == S_OK)
        hr = Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Allocator, NULL,
                                       __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&List));
    ok(hr == S_OK, "CreateCommandList returned %#lx\n", hr);
    for (UINT i = 0; i < ARRAYSIZE(Resources) && hr == S_OK; i++)
    {
        hr = CreateResource(i, D3D12_RESOURCE_STATE_COMMON, &Resources[i]);
        ok(hr == S_OK, "resource %u: %#lx\n", i, hr);
    }
    if (hr == S_OK)
    {
        TestTransitions(Resources);
        TestOthers(Resources);
        TestCreation();
        ok(Device->GetDeviceRemovedReason() == S_OK, "the device was removed\n");
    }
    for (UINT i = 0; i < ARRAYSIZE(Resources); i++) if (Resources[i]) Resources[i]->Release();
    if (List) List->Release();
    if (Allocator) Allocator->Release();
    Device->Release();
}
