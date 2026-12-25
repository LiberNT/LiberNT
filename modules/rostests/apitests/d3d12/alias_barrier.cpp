/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the driver gets for an aliasing barrier
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#include "d3d12_apitest.h"
#include <ndk/rtlfuncs.h>
#include <d3dkmthk.h>
#include <d3d12umddi.h>
#include <apitest_iathook.h>

typedef FARPROC (WINAPI *GET_PROC_ADDRESS)(HMODULE Module, LPCSTR Name);
typedef D3D12DDIARG_RESOURCE_BARRIER_0022 DRIVER_BARRIER;

static GET_PROC_ADDRESS RealGetProcAddress;
static PFND3D12DDI_OPENADAPTER RealOpenAdapter;
static PFND3D12DDI_GETCAPS RealGetCaps;
static PFND3D12DDI_FILLDDITTABLE RealFillTable;
static PFND3D12DDI_RESOURCEBARRIER_0022 RealBarrier[4];
static DRIVER_BARRIER Seen[64];
static UINT SeenCount, Calls;

template<UINT Index>
static VOID APIENTRY RecordBarrier(D3D12DDI_HCOMMANDLIST List, UINT Count, const DRIVER_BARRIER *Barriers)
{
    Calls++;
    for (UINT i = 0; i < Count && SeenCount < ARRAYSIZE(Seen); i++)
        Seen[SeenCount++] = Barriers[i];
    RealBarrier[Index](List, Count, Barriers);
}

static const PFND3D12DDI_RESOURCEBARRIER_0022 Record[] =
    { RecordBarrier<0>, RecordBarrier<1>, RecordBarrier<2>, RecordBarrier<3> };
C_ASSERT(ARRAYSIZE(Record) == ARRAYSIZE(RealBarrier));

/* Without enhanced barriers Windows 11 hands the driver the barriers of this table entry */
static HRESULT APIENTRY GetCapsWithoutEnhancedBarriers(D3D12DDI_HADAPTER Adapter, const D3D12DDIARG_GETCAPS *Args)
{
    HRESULT hr = RealGetCaps(Adapter, Args);

    if (SUCCEEDED(hr) && Args->Type == D3D12DDICAPS_TYPE_D3D12_OPTIONS
        && Args->DataSize >= sizeof(D3D12DDI_D3D12_OPTIONS_DATA_0089))
        static_cast<D3D12DDI_D3D12_OPTIONS_DATA_0089 *>(Args->pData)->EnhancedBarriersSupported = FALSE;
    return hr;
}

static HRESULT APIENTRY FillTable(D3D12DDI_HADAPTER Adapter, D3D12DDI_TABLE_TYPE Type, VOID *Table, SIZE_T Size,
                                  UINT Number, D3D12DDI_HRTTABLE Runtime)
{
    HRESULT hr = RealFillTable(Adapter, Type, Table, Size, Number, Runtime);
    PFND3D12DDI_RESOURCEBARRIER_0022 *Entry;
    UINT i;

    if (FAILED(hr) || Type != D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D
        || Size < RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_COMMAND_LIST_FUNCS_3D_0108, pfnResourceBarrier))
        return hr;
    Entry = &static_cast<D3D12DDI_COMMAND_LIST_FUNCS_3D_0108 *>(Table)->pfnResourceBarrier;
    for (i = 0; i < ARRAYSIZE(RealBarrier) && RealBarrier[i] && RealBarrier[i] != *Entry; i++) ;
    ok(i < ARRAYSIZE(RealBarrier), "the driver has more barrier functions than expected\n");
    if (i == ARRAYSIZE(RealBarrier))
        return hr;
    RealBarrier[i] = *Entry;
    *Entry = Record[i];
    return hr;
}

static HRESULT APIENTRY OpenAdapter(D3D12DDIARG_OPENADAPTER *Args)
{
    HRESULT hr = RealOpenAdapter(Args);

    if (FAILED(hr))
        return hr;
    RealGetCaps = Args->pAdapterFuncs->pfnGetCaps;
    RealFillTable = Args->pAdapterFuncs->pfnFillDDITable;
    Args->pAdapterFuncs->pfnGetCaps = GetCapsWithoutEnhancedBarriers;
    Args->pAdapterFuncs->pfnFillDDITable = FillTable;
    return hr;
}

static FARPROC WINAPI FindProcedure(HMODULE Module, LPCSTR Name)
{
    FARPROC Address = RealGetProcAddress(Module, Name);

    if (!Address || IS_INTRESOURCE(Name) || strcmp(Name, "OpenAdapter12"))
        return Address;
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
            ULONG_PTR Real;

            if (!RedirectIat(Module, Sources[j], "GetProcAddress", reinterpret_cast<ULONG_PTR>(FindProcedure), &Real))
                continue;
            RealGetProcAddress = reinterpret_cast<GET_PROC_ADDRESS>(Real);
            Replaced[i][j] = Real;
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

static ID3D12Resource *CreatePlaced(ID3D12Device *Device, ID3D12Heap *Heap)
{
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;
    HRESULT hr;

    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    Desc.Height = Desc.DepthOrArraySize = Desc.MipLevels = 1;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    hr = Device->CreatePlacedResource(Heap, 0, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                                      reinterpret_cast<void **>(&Resource));
    ok(hr == S_OK, "CreatePlacedResource returned %#lx\n", hr);
    return Resource;
}

static void Submit(ID3D12GraphicsCommandList *List, UINT Count, const D3D12_RESOURCE_BARRIER *Barriers)
{
    SeenCount = Calls = 0;
    List->ResourceBarrier(Count, Barriers);
}

static D3D12_RESOURCE_BARRIER Aliasing(ID3D12Resource *Before, ID3D12Resource *After)
{
    D3D12_RESOURCE_BARRIER Barrier = {};

    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    Barrier.Aliasing.pResourceBefore = Before;
    Barrier.Aliasing.pResourceAfter = After;
    return Barrier;
}

static D3D12_RESOURCE_BARRIER Unordered(ID3D12Resource *Resource)
{
    D3D12_RESOURCE_BARRIER Barrier = {};

    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    Barrier.UAV.pResource = Resource;
    return Barrier;
}

static void CheckRanged(const char *Name, UINT Index, void *Resource, UINT Flags)
{
    const DRIVER_BARRIER *Barrier = &Seen[Index];

    ok(Index < SeenCount, "%s: the driver got no barrier %u\n", Name, Index);
    if (Index >= SeenCount)
        return;
    ok(Barrier->Type == D3D12DDI_RESOURCE_BARRIER_TYPE_0022_RANGED, "%s: barrier %u has type %u\n", Name, Index, Barrier->Type);
    ok(Barrier->Flags == (D3D12DDI_RESOURCE_BARRIER_FLAG_0022_ALIASING | Flags), "%s: barrier %u has flags %#x\n", Name,
       Index, Barrier->Flags);
    ok(Barrier->Ranged.hResource.pDrvPrivate == Resource, "%s: barrier %u is for %p, not %p\n", Name, Index,
       Barrier->Ranged.hResource.pDrvPrivate, Resource);
    ok(Barrier->Ranged.Subresource == ~0u, "%s: barrier %u is for subresource %u\n", Name, Index, Barrier->Ranged.Subresource);
    ok(Barrier->Ranged.Range.Begin == 0 && Barrier->Ranged.Range.End == ~0ull, "%s: barrier %u covers %#I64x to %#I64x\n",
       Name, Index, Barrier->Ranged.Range.Begin, Barrier->Ranged.Range.End);
}

static void CheckPair(const char *Name, UINT Index, void *Before, void *After)
{
    CheckRanged(Name, Index, Before, D3D12DDI_RESOURCE_BARRIER_FLAG_BEGIN_ONLY);
    CheckRanged(Name, Index + 1, After, D3D12DDI_RESOURCE_BARRIER_FLAG_END_ONLY);
}

static void TestBarriers(ID3D12Device *Device, ID3D12GraphicsCommandList *List, ID3D12Resource *A, ID3D12Resource *B)
{
    static const UINT Counts[] = { 8, 9, 17 };
    D3D12_RESOURCE_BARRIER Barriers[17];
    void *DriverA, *DriverB;

    Barriers[0] = Unordered(A);
    Barriers[1] = Unordered(B);
    Submit(List, 2, Barriers);
    ok(SeenCount == 2, "the driver got %u UAV barriers\n", SeenCount);
    if (SeenCount != 2)
        return;
    DriverA = Seen[0].UAV.hResource.pDrvPrivate;
    DriverB = Seen[1].UAV.hResource.pDrvPrivate;
    ok(DriverA && DriverB && DriverA != DriverB, "the driver resources are %p and %p\n", DriverA, DriverB);

    Barriers[0] = Aliasing(A, B);
    Submit(List, 1, Barriers);
    ok(SeenCount == 2, "A to B: the driver got %u barriers\n", SeenCount);
    CheckPair("A to B", 0, DriverA, DriverB);

    Barriers[0] = Aliasing(NULL, B);
    Submit(List, 1, Barriers);
    ok(SeenCount == 2, "any to B: the driver got %u barriers\n", SeenCount);
    CheckPair("any to B", 0, NULL, DriverB);

    Barriers[0] = Aliasing(A, NULL);
    Submit(List, 1, Barriers);
    ok(SeenCount == 2, "A to any: the driver got %u barriers\n", SeenCount);
    CheckPair("A to any", 0, DriverA, NULL);

    Barriers[0] = Aliasing(NULL, NULL);
    Submit(List, 1, Barriers);
    ok(SeenCount == 1, "any to any: the driver got %u barriers\n", SeenCount);
    CheckRanged("any to any", 0, NULL, D3D12DDI_RESOURCE_BARRIER_FLAG_NONE);

    Barriers[0] = Unordered(A);
    Barriers[1] = Aliasing(A, B);
    Barriers[2] = Unordered(B);
    Submit(List, 3, Barriers);
    ok(Calls == 1 && SeenCount == 4, "mixed: the driver got %u barriers in %u calls\n", SeenCount, Calls);
    CheckPair("mixed", 1, DriverA, DriverB);
    ok(SeenCount == 4 && Seen[0].Type == D3D12DDI_RESOURCE_BARRIER_TYPE_UAV && Seen[0].UAV.hResource.pDrvPrivate == DriverA
       && Seen[3].Type == D3D12DDI_RESOURCE_BARRIER_TYPE_UAV && Seen[3].UAV.hResource.pDrvPrivate == DriverB,
       "mixed: the barriers around the aliasing barrier changed\n");

    for (UINT i = 0; i < ARRAYSIZE(Counts); i++)
    {
        for (UINT j = 0; j < Counts[i]; j++)
            Barriers[j] = (j & 1) ? Aliasing(B, A) : Aliasing(A, B);
        Submit(List, Counts[i], Barriers);
        ok(Calls == 1 && SeenCount == 2 * Counts[i], "%u barriers: the driver got %u in %u calls\n", Counts[i], SeenCount,
           Calls);
        for (UINT j = 0; j < Counts[i]; j++)
            CheckPair("many", 2 * j, (j & 1) ? DriverB : DriverA, (j & 1) ? DriverA : DriverB);
    }
    ok(List->Close() == S_OK, "the list was refused\n");
    ok(Device->GetDeviceRemovedReason() == S_OK, "the device was removed: %#lx\n", Device->GetDeviceRemovedReason());
}

START_TEST(alias_barrier)
{
    PFN_D3D12_CREATE_DEVICE Create;
    HRESULT (WINAPI *CreateFactory)(REFIID, void **);
    D3D12_HEAP_DESC HeapDesc = {};
    IDXGIFactory4 *Factory = NULL;
    IUnknown *Adapter = NULL;
    ID3D12Device *Device = NULL;
    ID3D12CommandAllocator *Allocator = NULL;
    ID3D12GraphicsCommandList *List = NULL;
    ID3D12Heap *Heap = NULL;
    ID3D12Resource *A, *B;
    HRESULT hr;

    ok(WatchDriver(), "the runtime imports no GetProcAddress\n");
    Create = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(GetModuleHandleW(L"d3d12.dll"), "D3D12CreateDevice"));
    CreateFactory = reinterpret_cast<HRESULT (WINAPI *)(REFIID, void **)>(
        GetProcAddress(LoadLibraryW(L"dxgi.dll"), "CreateDXGIFactory1"));
    hr = CreateFactory(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&Factory));
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    if (hr != S_OK)
        return;
    hr = Factory->EnumWarpAdapter(__uuidof(IUnknown), reinterpret_cast<void **>(&Adapter));
    ok(hr == S_OK, "EnumWarpAdapter returned %#lx\n", hr);
    if (hr == S_OK)
    {
        hr = Create(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&Device));
        ok(hr == S_OK, "D3D12CreateDevice returned %#lx\n", hr);
        Adapter->Release();
    }
    Factory->Release();
    UnwatchDriver();
    if (!Device)
        return;
    ok(RealBarrier[0] != NULL, "the driver was not seen\n");

    HeapDesc.SizeInBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    HeapDesc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    HeapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    hr = Device->CreateHeap(&HeapDesc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&Heap));
    ok(hr == S_OK, "CreateHeap returned %#lx\n", hr);
    hr = Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
                                        reinterpret_cast<void **>(&Allocator));
    ok(hr == S_OK, "CreateCommandAllocator returned %#lx\n", hr);
    if (Heap && Allocator && RealBarrier[0])
    {
        hr = Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Allocator, NULL,
                                       __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&List));
        ok(hr == S_OK, "CreateCommandList returned %#lx\n", hr);
        A = CreatePlaced(Device, Heap);
        B = CreatePlaced(Device, Heap);
        if (List && A && B)
            TestBarriers(Device, List, A, B);
        if (B) B->Release();
        if (A) A->Release();
        if (List) List->Release();
    }
    if (Allocator) Allocator->Release();
    if (Heap) Heap->Release();
    Device->Release();
}
