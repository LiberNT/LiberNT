/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where Direct3D 12 keeps the driver's part of an object
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define WIN32_NO_STATUS
#include "d3d12_apitest.h"
#include <ndk/rtlfuncs.h>
#include <d3dkmthk.h>
#include <d3d12umddi.h>
#include <apitest_iathook.h>

typedef FARPROC (WINAPI *GET_PROC_ADDRESS)(HMODULE Module, LPCSTR Name);

/* A block of this size gets memory of its own from the heap */
#define OWN_REGION (4 * 1024 * 1024)

static GET_PROC_ADDRESS RealGetProcAddress;
static PFND3D12DDI_OPENADAPTER RealOpenAdapter;
static PFND3D12DDI_FILLDDITTABLE RealFillTable;
static PFND3D12DDI_CALCPRIVATEDEVICESIZE RealSizeDevice;
static PFND3D12DDI_CREATEDEVICE_0003 RealCreateDevice;
static D3D12DDI_DEVICE_FUNCS_CORE_0109 Real;
static SIZE_T Extra;
static bool HasReserved;
static void *DevicePart, *HeapPart, *ResourcePart, *ResourceRuntime, *QueuePart, *ListPart;
static UINT Created, Asked;
static D3D12DDI_TEXTURE_LAYOUT Chosen, Used;
static UINT Purposes[4];

static D3D12DDI_HEAP_AND_RESOURCE_SIZES APIENTRY
SizeHeapAndResource(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATEHEAP_0001 *Heap,
                    CONST D3D12DDIARG_CREATERESOURCE_0109 *Resource, D3D12DDI_HPROTECTEDRESOURCESESSION_0030 Session)
{
    D3D12DDI_HEAP_AND_RESOURCE_SIZES Sizes = Real.pfnCalcPrivateHeapAndResourceSizes(Device, Heap, Resource, Session);

    Sizes.Heap += Extra;
    Sizes.Resource += Extra;
    return Sizes;
}

static HRESULT APIENTRY
CreateHeapAndResource(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATEHEAP_0001 *HeapArgs, D3D12DDI_HHEAP Heap,
                      D3D12DDI_HRTRESOURCE Runtime, CONST D3D12DDIARG_CREATERESOURCE_0109 *ResourceArgs,
                      CONST D3D12DDI_CLEAR_VALUES *Clear, D3D12DDI_HPROTECTEDRESOURCESESSION_0030 Session,
                      D3D12DDI_HRESOURCE Resource)
{
    HeapPart = Heap.pDrvPrivate;
    ResourcePart = Resource.pDrvPrivate;
    ResourceRuntime = Runtime.handle;
    Created++;
    Used = ResourceArgs ? ResourceArgs->Layout : D3D12DDI_TL_UNDEFINED;
    return Real.pfnCreateHeapAndResource(Device, HeapArgs, Heap, Runtime, ResourceArgs, Clear, Session, Resource);
}

static void APIENTRY
CheckAllocation(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATERESOURCE_0109 *Args,
                D3D12DDI_RESOURCE_OPTIMIZATION_FLAGS Flags, UINT32 Alignment, UINT Mask,
                D3D12DDI_RESOURCE_ALLOCATION_INFO_0022 *Info)
{
    Real.pfnCheckResourceAllocationInfo(Device, Args, Flags, Alignment, Mask, Info);
    if (Asked < ARRAYSIZE(Purposes)) Purposes[Asked] = Flags;
    Asked++;
    Chosen = Info->Layout;
}

static SIZE_T APIENTRY SizeQueue(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATECOMMANDQUEUE_0050 *Args)
{
    return Real.pfnCalcPrivateCommandQueueSize(Device, Args) + Extra;
}

static HRESULT APIENTRY CreateQueue(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATECOMMANDQUEUE_0050 *Args,
                                    D3D12DDI_HCOMMANDQUEUE Queue, D3D12DDI_HRTCOMMANDQUEUE Runtime)
{
    QueuePart = Queue.pDrvPrivate;
    return Real.pfnCreateCommandQueue(Device, Args, Queue, Runtime);
}

static SIZE_T APIENTRY SizeList(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATE_COMMAND_LIST_0040 *Args)
{
    return Real.pfnCalcPrivateCommandListSize(Device, Args) + Extra;
}

static HRESULT APIENTRY CreateList(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_CREATE_COMMAND_LIST_0040 *Args,
                                   D3D12DDI_HCOMMANDLIST List, D3D12DDI_HRTCOMMANDLIST Runtime)
{
    ListPart = List.pDrvPrivate;
    return Real.pfnCreateCommandList(Device, Args, List, Runtime);
}

static HRESULT APIENTRY FillTable(D3D12DDI_HADAPTER Adapter, D3D12DDI_TABLE_TYPE Type, VOID *Table, SIZE_T Size,
                                  UINT Number, D3D12DDI_HRTTABLE Runtime)
{
    HRESULT hr = RealFillTable(Adapter, Type, Table, Size, Number, Runtime);
    D3D12DDI_DEVICE_FUNCS_CORE_0109 *Core = static_cast<D3D12DDI_DEVICE_FUNCS_CORE_0109 *>(Table);

    if (FAILED(hr) || Type != D3D12DDI_TABLE_TYPE_DEVICE_CORE
        || Size < RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_DEVICE_FUNCS_CORE_0109, pfnCheckResourceAllocationInfo)
        || Core->pfnCreateHeapAndResource == CreateHeapAndResource)
        return hr;
    Real.pfnCalcPrivateHeapAndResourceSizes = Core->pfnCalcPrivateHeapAndResourceSizes;
    Real.pfnCreateHeapAndResource = Core->pfnCreateHeapAndResource;
    Real.pfnCheckResourceAllocationInfo = Core->pfnCheckResourceAllocationInfo;
    Real.pfnCalcPrivateCommandQueueSize = Core->pfnCalcPrivateCommandQueueSize;
    Real.pfnCreateCommandQueue = Core->pfnCreateCommandQueue;
    Real.pfnCalcPrivateCommandListSize = Core->pfnCalcPrivateCommandListSize;
    Real.pfnCreateCommandList = Core->pfnCreateCommandList;
    Core->pfnCalcPrivateHeapAndResourceSizes = SizeHeapAndResource;
    Core->pfnCreateHeapAndResource = CreateHeapAndResource;
    Core->pfnCheckResourceAllocationInfo = CheckAllocation;
    Core->pfnCalcPrivateCommandQueueSize = SizeQueue;
    Core->pfnCreateCommandQueue = CreateQueue;
    Core->pfnCalcPrivateCommandListSize = SizeList;
    Core->pfnCreateCommandList = CreateList;
    return hr;
}

static SIZE_T APIENTRY SizeDevice(D3D12DDI_HADAPTER Adapter, CONST D3D12DDIARG_CALCPRIVATEDEVICESIZE *Args)
{
    return RealSizeDevice(Adapter, Args) + Extra;
}

static HRESULT APIENTRY CreateDevicePart(D3D12DDI_HADAPTER Adapter, CONST D3D12DDIARG_CREATEDEVICE_0003 *Args)
{
    DevicePart = Args->hDrvDevice.pDrvPrivate;
    return RealCreateDevice(Adapter, Args);
}

static HRESULT APIENTRY OpenAdapter(D3D12DDIARG_OPENADAPTER *Args)
{
    HRESULT hr = RealOpenAdapter(Args);

    if (FAILED(hr))
        return hr;
    RealFillTable = Args->pAdapterFuncs->pfnFillDDITable;
    Args->pAdapterFuncs->pfnFillDDITable = FillTable;
    RealSizeDevice = Args->pAdapterFuncs->pfnCalcPrivateDeviceSize;
    Args->pAdapterFuncs->pfnCalcPrivateDeviceSize = SizeDevice;
    RealCreateDevice = Args->pAdapterFuncs->pfnCreateDevice;
    Args->pAdapterFuncs->pfnCreateDevice = CreateDevicePart;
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

static void *Region(void *Address)
{
    MEMORY_BASIC_INFORMATION Info = {};

    return VirtualQuery(Address, &Info, sizeof(Info)) ? Info.AllocationBase : NULL;
}

/* The driver finds its part of an object from the object alone, so the distance never changes */
static void CheckPart(const char *Name, void *Object, void *Part, SSIZE_T *Distance)
{
    SSIZE_T Found = static_cast<BYTE *>(Part) - static_cast<BYTE *>(Object);
    UINT64 Added = Extra;

    ok(Part != NULL, "%s, %I64u extra bytes: the driver got no memory\n", Name, Added);
    if (!Part)
        return;
    ok(Region(Part) == Region(Object), "%s, %I64u extra bytes: the driver's part is in other memory than the object\n", Name,
       Added);
    if (!*Distance)
        *Distance = Found;
    ok(Found > 0 && Found == *Distance, "%s, %I64u extra bytes: the driver's part is at distance %I64d, not %I64d\n", Name, Added,
       static_cast<INT64>(Found), static_cast<INT64>(*Distance));
}

static ID3D12Resource *CreateTexture(ID3D12Device *Device, ID3D12Heap *Heap, UINT Kind)
{
    static const char *const Names[] = { "reserved", "committed", "placed" };
    D3D12_HEAP_PROPERTIES Properties = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;
    HRESULT hr;

    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = Desc.Height = 64;
    Desc.DepthOrArraySize = Desc.MipLevels = 1;
    Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    if (Kind == 0)
    {
        Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        Desc.Width = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        Desc.Height = 1;
        Desc.Format = DXGI_FORMAT_UNKNOWN;
        Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    }
    Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    Created = 0;
    if (Kind == 0)
        hr = Device->CreateReservedResource(&Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                                            reinterpret_cast<void **>(&Resource));
    else if (Kind == 1)
        hr = Device->CreateCommittedResource(&Properties, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL,
                                             __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
    else
        hr = Device->CreatePlacedResource(Heap, 0, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                                          reinterpret_cast<void **>(&Resource));
    ok(Created == 1, "%s: the driver was asked for %u resources\n", Names[Kind], Created);
    if (Kind == 0)
        ok(!HeapPart && !ResourceRuntime, "reserved: the driver got heap %p and runtime handle %p\n", HeapPart,
           ResourceRuntime);
    else
        ok(!ResourceRuntime == (Kind == 2), "%s: the driver got runtime handle %p\n", Names[Kind], ResourceRuntime);
    if (Kind != 0 || HasReserved)
        ok(hr == S_OK, "%s: creation returned %#lx\n", Names[Kind], hr);
    return Resource;
}

static void TestResources(ID3D12Device *Device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS Options = {};
    static const char *const Names[] = { "reserved", "committed", "placed" };
    D3D12_HEAP_DESC HeapDesc = {};
    ID3D12Heap *Heaps[2] = {};
    ID3D12Resource *Resources[2][3] = {}, *Again;
    SSIZE_T HeapDistance = 0, Distance = 0;
    HRESULT hr;

    hr = Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &Options, sizeof(Options));
    ok(hr == S_OK, "CheckFeatureSupport returned %#lx\n", hr);
    HasReserved = Options.TiledResourcesTier != D3D12_TILED_RESOURCES_TIER_NOT_SUPPORTED;
    trace("tiled resources tier %d\n", Options.TiledResourcesTier);
    HeapDesc.SizeInBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    HeapDesc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    HeapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
    for (UINT i = 0; i < 2; i++)
    {
        Extra = i ? OWN_REGION : 0;
        hr = Device->CreateHeap(&HeapDesc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&Heaps[i]));
        ok(hr == S_OK, "CreateHeap returned %#lx\n", hr);
        if (hr != S_OK)
            continue;
        CheckPart("heap", Heaps[i], HeapPart, &HeapDistance);
        for (UINT Kind = 0; Kind < 3; Kind++)
        {
            if (!(Resources[i][Kind] = CreateTexture(Device, Heaps[i], Kind)))
                continue;
            CheckPart(Names[Kind], Resources[i][Kind], ResourcePart, &Distance);
            Resources[i][Kind]->Release();
            Resources[i][Kind] = NULL;
            if (!(Again = CreateTexture(Device, Heaps[i], Kind)))
                continue;
            CheckPart(Names[Kind], Again, ResourcePart, &Distance);
            Resources[i][Kind] = Again;
        }
    }
    for (UINT i = 0; i < 2; i++)
    {
        for (UINT Kind = 0; Kind < 3; Kind++)
            if (Resources[i][Kind]) Resources[i][Kind]->Release();
        if (Heaps[i]) Heaps[i]->Release();
    }
}

/* The driver picks the layout of a texture, and the creation repeats its choice */
static void TestLayouts(ID3D12Device *Device)
{
    static const D3D12_RESOURCE_FLAGS Flags[] = { D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS };
    static const UINT Sizes[] = { 1, 256 };

    for (UINT i = 0; i < 2 * ARRAYSIZE(Sizes) * ARRAYSIZE(Flags); i++)
    {
        const bool Reserved = i % 2;
        D3D12_HEAP_PROPERTIES Properties = {};
        D3D12_RESOURCE_DESC Desc = {};
        ID3D12Resource *Resource = NULL;
        HRESULT hr;

        Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        Desc.Width = Desc.Height = Sizes[i / 2 % 2];
        Desc.DepthOrArraySize = Desc.MipLevels = 1;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.Layout = Reserved ? D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE : D3D12_TEXTURE_LAYOUT_UNKNOWN;
        Desc.Flags = Flags[i / 4];
        Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        Created = Asked = 0;
        if (Reserved)
            hr = Device->CreateReservedResource(&Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                                                reinterpret_cast<void **>(&Resource));
        else
            hr = Device->CreateCommittedResource(&Properties, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COMMON,
                                                 NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
        ok(Asked == 1, "texture %u: the driver was asked %u times for the layout\n", i, Asked);
        if (!Reserved || HasReserved)
            ok(hr == S_OK && Created == 1, "texture %u: creation returned %#lx after %u driver calls\n", i, hr, Created);
        if (Asked && Created)
            ok(Used == Chosen, "texture %u: created with layout %#x, the driver chose %#x\n", i, Used, Chosen);
        if (Resource) Resource->Release();
    }
}

/* The driver is told what the resource is for, and when the answer may not depend on it */
static void TestPurposes(ID3D12Device *Device)
{
    static const struct
    {
        D3D12_RESOURCE_FLAGS Flags;
        DXGI_FORMAT Format;
        UINT Purpose;
    } Cases[] =
    {
        { D3D12_RESOURCE_FLAG_NONE, DXGI_FORMAT_R8G8B8A8_UNORM, 1 },
        { D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, DXGI_FORMAT_R8G8B8A8_UNORM, 3 },
        { D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, DXGI_FORMAT_R8G8B8A8_UNORM, 1 },
        { D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, DXGI_FORMAT_D32_FLOAT, 1 },
        { D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL | D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE, DXGI_FORMAT_D32_FLOAT, 0 },
        { D3D12_RESOURCE_FLAG_NONE, DXGI_FORMAT_UNKNOWN, 11 },
    };
    static const char *const Kinds[] = { "committed", "placed", "reserved", "size" };

    for (UINT i = 0; i < ARRAYSIZE(Cases) * ARRAYSIZE(Kinds); i++)
    {
        const UINT Kind = i % ARRAYSIZE(Kinds), Case = i / ARRAYSIZE(Kinds), Purpose = Cases[Case].Purpose;
        const bool Buffer = Cases[Case].Format == DXGI_FORMAT_UNKNOWN;
        const UINT Expected[4][2] = { { Purpose }, { Purpose | 8, Purpose }, { Purpose | 8 }, { Purpose | 8 } };
        const UINT Count = Kind == 1 && !Buffer ? 2 : 1;
        D3D12_HEAP_PROPERTIES Properties = {};
        D3D12_RESOURCE_DESC Desc = {};
        D3D12_HEAP_DESC HeapDesc = {};
        ID3D12Resource *Resource = NULL;
        ID3D12Heap *Heap = NULL;

        Desc.Dimension = Buffer ? D3D12_RESOURCE_DIMENSION_BUFFER : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        Desc.Width = Buffer ? D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT : 256;
        Desc.Height = Buffer ? 1 : 256;
        Desc.DepthOrArraySize = Desc.MipLevels = 1;
        Desc.Format = Cases[Case].Format;
        Desc.SampleDesc.Count = 1;
        Desc.Flags = Cases[Case].Flags;
        Desc.Layout = Buffer ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR
            : Kind == 2 ? D3D12_TEXTURE_LAYOUT_64KB_UNDEFINED_SWIZZLE : D3D12_TEXTURE_LAYOUT_UNKNOWN;
        Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        if (Kind == 1)
        {
            HRESULT hr;

            HeapDesc.Properties = Properties;
            HeapDesc.SizeInBytes = OWN_REGION;
            HeapDesc.Flags = Buffer ? D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS
                : Case >= 2 ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
            hr = Device->CreateHeap(&HeapDesc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&Heap));
            ok(hr == S_OK, "case %u: CreateHeap returned %#lx\n", Case, hr);
            if (hr != S_OK)
                continue;
        }
        Asked = 0;
        memset(Purposes, 0xff, sizeof(Purposes));
        if (Kind == 0)
            Device->CreateCommittedResource(&Properties, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL,
                                            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
        else if (Kind == 1)
            Device->CreatePlacedResource(Heap, 0, &Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                                         reinterpret_cast<void **>(&Resource));
        else if (Kind == 2)
            Device->CreateReservedResource(&Desc, D3D12_RESOURCE_STATE_COMMON, NULL, __uuidof(ID3D12Resource),
                                           reinterpret_cast<void **>(&Resource));
        else
            Device->GetResourceAllocationInfo(0, 1, &Desc);
        ok(Asked == Count, "%s, case %u: the driver was asked %u times, not %u\n", Kinds[Kind], Case, Asked, Count);
        for (UINT j = 0; j < Count; j++)
            ok(Purposes[j] == Expected[Kind][j], "%s, case %u: question %u had flags %#x, not %#x\n", Kinds[Kind], Case,
               j, Purposes[j], Expected[Kind][j]);
        if (Resource) Resource->Release();
        if (Heap) Heap->Release();
    }
}

static void TestCommands(ID3D12Device *Device)
{
    static const D3D12_COMMAND_LIST_TYPE Types[] =
        { D3D12_COMMAND_LIST_TYPE_DIRECT, D3D12_COMMAND_LIST_TYPE_COMPUTE, D3D12_COMMAND_LIST_TYPE_COPY };
    SSIZE_T QueueDistance = 0, ListDistance = 0;

    for (UINT i = 0; i < 2 * ARRAYSIZE(Types); i++)
    {
        D3D12_COMMAND_QUEUE_DESC Desc = {};
        ID3D12CommandQueue *Queue = NULL;
        ID3D12CommandAllocator *Allocator = NULL;
        ID3D12GraphicsCommandList *List = NULL;
        HRESULT hr;

        Extra = i % 2 ? OWN_REGION : 0;
        Desc.Type = Types[i / 2];
        QueuePart = ListPart = NULL;
        hr = Device->CreateCommandQueue(&Desc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&Queue));
        ok(hr == S_OK, "queue type %u: CreateCommandQueue returned %#lx\n", Desc.Type, hr);
        if (hr == S_OK)
        {
            CheckPart("queue", Queue, QueuePart, &QueueDistance);
            Queue->Release();
        }
        hr = Device->CreateCommandAllocator(Desc.Type, __uuidof(ID3D12CommandAllocator),
                                            reinterpret_cast<void **>(&Allocator));
        ok(hr == S_OK, "list type %u: CreateCommandAllocator returned %#lx\n", Desc.Type, hr);
        if (hr != S_OK)
            continue;
        hr = Device->CreateCommandList(0, Desc.Type, Allocator, NULL, __uuidof(ID3D12GraphicsCommandList),
                                       reinterpret_cast<void **>(&List));
        ok(hr == S_OK, "list type %u: CreateCommandList returned %#lx\n", Desc.Type, hr);
        if (hr == S_OK)
        {
            CheckPart("list", List, ListPart, &ListDistance);
            List->Release();
        }
        Allocator->Release();
    }
}

START_TEST(driver_parts)
{
    PFN_D3D12_CREATE_DEVICE Create;
    HRESULT (WINAPI *CreateFactory)(REFIID, void **);
    IDXGIFactory4 *Factory = NULL;
    IUnknown *Adapter = NULL;
    ID3D12Device *Device = NULL;
    SSIZE_T DeviceDistance = 0;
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
        for (UINT i = 0; i < 3; i++)
        {
            Extra = i == 1 ? OWN_REGION : 0;
            hr = Create(Adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void **>(&Device));
            ok(hr == S_OK, "D3D12CreateDevice returned %#lx\n", hr);
            if (hr != S_OK)
                break;
            CheckPart("device", Device, DevicePart, &DeviceDistance);
            if (i < 2)
            {
                Device->Release();
                Device = NULL;
            }
        }
        Extra = 0;
        Adapter->Release();
    }
    Factory->Release();
    UnwatchDriver();
    if (!Device)
        return;
    ok(Real.pfnCreateHeapAndResource != NULL, "the driver was not seen\n");
    if (Real.pfnCreateHeapAndResource)
    {
        TestResources(Device);
        Extra = 0;
        TestLayouts(Device);
        TestPurposes(Device);
        TestCommands(Device);
    }
    Extra = 0;
    ok(Device->GetDeviceRemovedReason() == S_OK, "the device was removed: %#lx\n", Device->GetDeviceRemovedReason());
    Device->Release();
}
