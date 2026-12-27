/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How long Direct3D 12 keeps the driver's data of a Present
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include "d3d12_apitest.h"
#include <ndk/rtlfuncs.h>
#include <d3dkmthk.h>
#include <d3d12umddi.h>
#include <apitest_iathook.h>

#define FRAMES 6u
#define BUFFERS 2u

/* A block of this size gets memory of its own from the heap, which is gone once the block is freed */
#define DATA_SIZE (1024 * 1024)

typedef FARPROC (WINAPI *GET_PROC_ADDRESS)(HMODULE Module, LPCSTR Name);

static GET_PROC_ADDRESS RealGetProcAddress;
static PFND3D12DDI_OPENADAPTER RealOpenAdapter;
static PFND3D12DDI_FILLDDITTABLE RealFillTable;
static PFND3D12DDI_GET_PRESENT_PRIVATE_DRIVER_DATA_SIZE RealDataSize;
static PFND3D12DDI_PRESENT_0051 RealPresent;
static PFND3D12DDI_CLOSECOMMANDLIST RealClose;
static PFND3D12DDI_EXECUTECOMMANDLISTS RealExecute;

static HANDLE PresentList;
static BYTE *Data;
static UINT Asked, Presents, Closes, Executes;
static BYTE *Blocks[FRAMES];

static BOOL IsKept(BYTE *Block)
{
    MEMORY_BASIC_INFORMATION Info = {};

    return Block && VirtualQuery(Block, &Info, sizeof(Info)) && Info.State == MEM_COMMIT
        && Block[0] == 0xa5 && Block[DATA_SIZE - 1] == 0xa5;
}

static UINT APIENTRY DataSize(D3D12DDI_HDEVICE Device, CONST D3D12DDIARG_PRESENT_0001 *Args)
{
    Asked++;
    if (RealDataSize) RealDataSize(Device, Args);
    return DATA_SIZE;
}

static VOID APIENTRY PresentHook(D3D12DDI_HCOMMANDLIST List, D3D12DDI_HCOMMANDQUEUE Queue, CONST D3D12DDIARG_PRESENT_0001 *Args,
                                 D3D12DDI_PRESENT_0051 *Output, D3D12DDI_PRESENT_CONTEXTS_0051 *Contexts,
                                 D3D12DDI_PRESENT_HWQUEUES_0051 *HwQueues)
{
    PresentList = List.pDrvPrivate;
    Data = static_cast<BYTE *>(Args->pPrivateDriverData);
    if (Presents < FRAMES) Blocks[Presents] = Data;
    Presents++;
    ok(Data && Args->PrivateDriverDataSize == DATA_SIZE, "Present %u: %u bytes at %p\n", Presents,
       Args->PrivateDriverDataSize, Data);
    if (Data)
        memset(Data, 0xa5, DATA_SIZE);
    if (RealPresent)
        RealPresent(List, Queue, Args, Output, Contexts, HwQueues);
    else
        Output->AddedGpuWork = TRUE;
}

static VOID APIENTRY CloseHook(D3D12DDI_HCOMMANDLIST List)
{
    if (PresentList && List.pDrvPrivate == PresentList)
    {
        Closes++;
        ok(IsKept(Data), "Present %u: the data was freed before the list was closed\n", Presents);
    }
    RealClose(List);
}

static VOID APIENTRY ExecuteHook(D3D12DDI_HCOMMANDQUEUE Queue, UINT Count, CONST D3D12DDI_HCOMMANDLIST *Lists)
{
    for (UINT i = 0; i < Count; i++)
    {
        if (!PresentList || Lists[i].pDrvPrivate != PresentList)
            continue;
        Executes++;
        ok(IsKept(Data), "Present %u: the data was freed before the list was executed\n", Presents);
    }
    RealExecute(Queue, Count, Lists);
}

static HRESULT APIENTRY FillTable(D3D12DDI_HADAPTER Adapter, D3D12DDI_TABLE_TYPE Type, VOID *Table, SIZE_T Size,
                                  UINT Number, D3D12DDI_HRTTABLE Runtime)
{
    HRESULT hr = RealFillTable(Adapter, Type, Table, Size, Number, Runtime);

    if (FAILED(hr))
        return hr;
    if (Type == D3D12DDI_TABLE_TYPE_DEVICE_CORE
        && Size >= RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_DEVICE_FUNCS_CORE_0109, pfnGetPresentPrivateDriverDataSize))
    {
        D3D12DDI_DEVICE_FUNCS_CORE_0109 *Core = static_cast<D3D12DDI_DEVICE_FUNCS_CORE_0109 *>(Table);

        if (Core->pfnGetPresentPrivateDriverDataSize != DataSize)
        {
            RealDataSize = Core->pfnGetPresentPrivateDriverDataSize;
            Core->pfnGetPresentPrivateDriverDataSize = DataSize;
        }
    }
    else if (Type == D3D12DDI_TABLE_TYPE_COMMAND_LIST_3D
             && Size >= RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_COMMAND_LIST_FUNCS_3D_0108, pfnPresent))
    {
        D3D12DDI_COMMAND_LIST_FUNCS_3D_0108 *List = static_cast<D3D12DDI_COMMAND_LIST_FUNCS_3D_0108 *>(Table);

        if (List->pfnPresent != PresentHook)
        {
            RealPresent = List->pfnPresent;
            List->pfnPresent = PresentHook;
        }
        if (List->pfnCloseCommandList != CloseHook)
        {
            RealClose = List->pfnCloseCommandList;
            List->pfnCloseCommandList = CloseHook;
        }
    }
    else if (Type == D3D12DDI_TABLE_TYPE_COMMAND_QUEUE_3D
             && Size >= RTL_SIZEOF_THROUGH_FIELD(D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001, pfnExecuteCommandLists))
    {
        D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001 *Queue = static_cast<D3D12DDI_COMMAND_QUEUE_FUNCS_CORE_0001 *>(Table);

        if (Queue->pfnExecuteCommandLists != ExecuteHook)
        {
            RealExecute = Queue->pfnExecuteCommandLists;
            Queue->pfnExecuteCommandLists = ExecuteHook;
        }
    }
    return hr;
}

static HRESULT APIENTRY OpenAdapter(D3D12DDIARG_OPENADAPTER *Args)
{
    HRESULT hr = RealOpenAdapter(Args);

    if (FAILED(hr))
        return hr;
    RealFillTable = Args->pAdapterFuncs->pfnFillDDITable;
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

static void TestFrames(ID3D12Device *Device, IDXGIFactory4 *Factory, HWND Window)
{
    D3D12_COMMAND_QUEUE_DESC QueueDesc = {};
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    ID3D12CommandQueue *Queue = NULL;
    IDXGISwapChain1 *Chain = NULL;
    HRESULT hr;

    hr = Device->CreateCommandQueue(&QueueDesc, __uuidof(ID3D12CommandQueue), reinterpret_cast<void **>(&Queue));
    ok(hr == S_OK, "CreateCommandQueue returned %#lx\n", hr);
    if (hr != S_OK)
        return;
    Desc.Width = Desc.Height = 64;
    Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = BUFFERS;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = Factory->CreateSwapChainForHwnd(Queue, Window, &Desc, NULL, NULL, &Chain);
    ok(hr == S_OK, "CreateSwapChainForHwnd returned %#lx\n", hr);
    for (UINT i = 0; hr == S_OK && i < FRAMES; i++)
    {
        hr = Chain->Present(0, 0);
        ok(hr == S_OK, "Present %u returned %#lx\n", i, hr);
        ok(Asked == i + 1, "frame %u: the driver was asked for the size %u times\n", i, Asked);
        ok(Presents == i + 1, "frame %u: the driver saw %u Presents\n", i, Presents);
        ok(Closes == i + 1, "frame %u: %u lists with a Present were closed\n", i, Closes);
        ok(Executes == i + 1, "frame %u: %u lists with a Present were executed\n", i, Executes);
        ok(IsKept(Data), "frame %u: the data was freed before Present returned\n", i);
    }
    d3d12_test_wait_queue(Device, Queue, D3D12_TEST_BUDGET);
    if (Chain) Chain->Release();
    for (UINT i = 0; i < FRAMES; i++)
        ok(!IsKept(Blocks[i]), "frame %u: the data outlives the swap chain\n", i);
    Queue->Release();
}

START_TEST(present_data)
{
    PFN_D3D12_CREATE_DEVICE Create;
    HRESULT (WINAPI *CreateFactory)(REFIID, void **);
    IDXGIFactory4 *Factory = NULL;
    IUnknown *Adapter = NULL;
    ID3D12Device *Device = NULL;
    HWND Window;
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
    UnwatchDriver();
    ok(RealClose && RealExecute, "the driver was not seen\n");
    Window = CreateWindowExW(0, L"static", L"present_data", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 20, 20, 200, 200, NULL, NULL,
                             NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (Device && Window && RealClose && RealExecute)
    {
        TestFrames(Device, Factory, Window);
        ok(Device->GetDeviceRemovedReason() == S_OK, "the device was removed: %#lx\n", Device->GetDeviceRemovedReason());
    }
    if (Window) DestroyWindow(Window);
    if (Device) Device->Release();
    Factory->Release();
}
