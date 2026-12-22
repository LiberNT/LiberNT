/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Programs learn that their device was removed when the basic renderer stops
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dkmthk.h>

typedef HRESULT (WINAPI *PFN_FACTORY)(REFIID, void **);

static PFN_D3D11_CREATE_DEVICE CreateDevice11;
static PFN_D3D12_CREATE_DEVICE CreateDevice12;

struct PROGRAM
{
    HWND Window;
    ID3D11Device *Device11;
    ID3D12Device *Device12;
    ID3D12CommandQueue *Queue;
    IDXGISwapChain1 *Chain;
};

static BOOL FindRenderer(DEVINST *Renderer)
{
    HDEVINFO Devices = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Service[256];
    BOOL Found = FALSE;

    for (DWORD i = 0; !Found && SetupDiEnumDeviceInfo(Devices, i, &Device); ++i)
    {
        Service[0] = 0;
        SetupDiGetDeviceRegistryPropertyW(Devices, &Device, SPDRP_SERVICE, NULL, (BYTE *)Service, sizeof(Service), NULL);
        Found = !lstrcmpiW(Service, L"BasicRender");
        *Renderer = Device.DevInst;
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Found;
}

/* Returns NULL when an adapter other than the basic pair could be in use */
static IDXGIAdapter1 *OpenRenderer(IDXGIFactory2 *Factory)
{
    IDXGIAdapter1 *Adapter, *Renderer = NULL;
    DXGI_ADAPTER_DESC1 Desc;
    BOOL Hardware = FALSE;

    for (UINT i = 0; Factory->EnumAdapters1(i, &Adapter) == S_OK; ++i)
    {
        Desc = {};
        Adapter->GetDesc1(&Desc);
        Hardware |= Desc.VendorId != 0x1414;
        if (!(Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || Renderer)
            Adapter->Release();
        else
            Renderer = Adapter;
    }
    if (Hardware && Renderer)
    {
        Renderer->Release();
        Renderer = NULL;
    }
    return Renderer;
}

static void Open(PROGRAM *Program, IDXGIFactory2 *Factory, IDXGIAdapter1 *Adapter, BOOL D3D12, BOOL Window)
{
    IUnknown *Presenter;
    HRESULT hr;

    if (D3D12)
    {
        D3D12_COMMAND_QUEUE_DESC Desc = {};

        hr = CreateDevice12(Adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&Program->Device12));
        ok(hr == S_OK, "D3D12CreateDevice returned %#lx\n", hr);
        if (FAILED(hr))
            return;
        hr = Program->Device12->CreateCommandQueue(&Desc, IID_PPV_ARGS(&Program->Queue));
        ok(hr == S_OK, "CreateCommandQueue returned %#lx\n", hr);
        Presenter = Program->Queue;
    }
    else
    {
        hr = CreateDevice11(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION,
                            &Program->Device11, NULL, NULL);
        ok(hr == S_OK, "D3D11CreateDevice returned %#lx\n", hr);
        Presenter = Program->Device11;
    }
    if (Window && Presenter)
    {
        DXGI_SWAP_CHAIN_DESC1 Desc = {};

        Program->Window = CreateWindowW(L"static", L"render_stop", WS_POPUP | WS_VISIBLE, 50, 50, 200, 200, NULL, NULL, NULL, NULL);
        Desc.Width = Desc.Height = 200;
        Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        Desc.SampleDesc.Count = 1;
        Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        Desc.BufferCount = 2;
        Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        hr = Factory->CreateSwapChainForHwnd(Presenter, Program->Window, &Desc, NULL, NULL, &Program->Chain);
        ok(hr == S_OK, "CreateSwapChainForHwnd returned %#lx\n", hr);
        if (Program->Chain)
        {
            hr = Program->Chain->Present(0, 0);
            ok(hr == S_OK, "Present returned %#lx\n", hr);
        }
    }
}

static HRESULT Reason(PROGRAM *Program)
{
    if (Program->Device12)
        return Program->Device12->GetDeviceRemovedReason();
    return Program->Device11 ? Program->Device11->GetDeviceRemovedReason() : E_FAIL;
}

static void Close(PROGRAM *Program)
{
    if (Program->Chain)
        Program->Chain->Release();
    if (Program->Queue)
        Program->Queue->Release();
    if (Program->Device12)
        Program->Device12->Release();
    if (Program->Device11)
        Program->Device11->Release();
    if (Program->Window)
        DestroyWindow(Program->Window);
}

static D3DKMT_HANDLE OpenKernelDevice(IDXGIAdapter1 *Adapter)
{
    D3DKMT_OPENADAPTERFROMLUID Kernel = {};
    D3DKMT_CREATEDEVICE Create = {};
    D3DKMT_CLOSEADAPTER Close = {};
    DXGI_ADAPTER_DESC1 Desc = {};
    NTSTATUS Status;

    Adapter->GetDesc1(&Desc);
    Kernel.AdapterLuid = Desc.AdapterLuid;
    Status = D3DKMTOpenAdapterFromLuid(&Kernel);
    ok(Status == STATUS_SUCCESS, "D3DKMTOpenAdapterFromLuid returned %#lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return 0;
    Create.hAdapter = Kernel.hAdapter;
    Status = D3DKMTCreateDevice(&Create);
    ok(Status == STATUS_SUCCESS, "D3DKMTCreateDevice returned %#lx\n", Status);
    Close.hAdapter = Kernel.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return Create.hDevice;
}

static void CheckKernelDevice(D3DKMT_HANDLE Device)
{
    D3DKMT_GETDEVICESTATE State = {};
    D3DKMT_DESTROYDEVICE Destroy = {};
    NTSTATUS Status;

    State.hDevice = Device;
    State.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    Status = D3DKMTGetDeviceState(&State);
    ok(Status == STATUS_DEVICE_REMOVED, "D3DKMTGetDeviceState returned %#lx\n", Status);
    Destroy.hDevice = Device;
    Status = D3DKMTDestroyDevice(&Destroy);
    ok(Status == STATUS_SUCCESS, "D3DKMTDestroyDevice returned %#lx\n", Status);
    Status = D3DKMTDestroyDevice(&Destroy);
    ok(Status == STATUS_INVALID_PARAMETER, "a second D3DKMTDestroyDevice returned %#lx\n", Status);
}

static void *LockTexture(D3DKMT_HANDLE Device, D3DKMT_HANDLE Allocation)
{
    D3DKMT_LOCK Lock = {};
    NTSTATUS Status;

    Lock.hDevice = Device;
    Lock.hAllocation = Allocation;
    Status = D3DKMTLock(&Lock);
    ok(Status == STATUS_SUCCESS && Lock.pData, "D3DKMTLock returned %#lx, data %p\n", Status, Lock.pData);
    return Lock.pData;
}

/* Counts the pixels of one color in the locked memory, whatever their layout is, and gives them another one */
static UINT Replace(void *Data, UINT From, UINT To)
{
    MEMORY_BASIC_INFORMATION Region = {};
    UINT *Pixel = (UINT *)Data, *End, Count = 0;

    if (!Data || !VirtualQuery(Data, &Region, sizeof(Region)) || Region.State != MEM_COMMIT)
        return 0;
    for (End = (UINT *)((BYTE *)Region.BaseAddress + Region.RegionSize); Pixel < End; ++Pixel)
    {
        if (*Pixel != From)
            continue;
        *Pixel = To;
        ++Count;
    }
    return Count;
}

/* Lets the renderer read the texture, which also waits for what it drew before */
static UINT CountPixels(ID3D11Device *Device, ID3D11Texture2D *Texture, UINT Color)
{
    D3D11_MAPPED_SUBRESOURCE Map = {};
    ID3D11DeviceContext *Context;
    D3D11_TEXTURE2D_DESC Desc;
    ID3D11Texture2D *Staging = NULL;
    UINT Count = 0;
    HRESULT hr;

    Texture->GetDesc(&Desc);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Device->CreateTexture2D(&Desc, NULL, &Staging);
    ok(hr == S_OK, "creating a staging texture returned %#lx\n", hr);
    if (FAILED(hr))
        return 0;
    Device->GetImmediateContext(&Context);
    Context->CopyResource(Staging, Texture);
    hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "Map returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        for (UINT y = 0; y < Desc.Height; ++y)
            for (UINT x = 0; x < Desc.Width; ++x)
                Count += ((UINT *)((BYTE *)Map.pData + y * Map.RowPitch))[x] == Color;
        Context->Unmap(Staging, 0);
    }
    Context->Release();
    Staging->Release();
    return Count;
}

static void WriteThroughDisplay(ID3D11Device *Device, ID3D11Texture2D *Texture, D3DKMT_HANDLE Display, D3DKMT_HANDLE Allocation)
{
    static const UINT Colors[] = { 0xff112233, 0xff445566 };
    D3DKMT_UNLOCK Unlock = { Display, 1, &Allocation };
    D3DKMT_LOCK2 Lock2 = { Display, Allocation };
    ID3D11DeviceContext *Context;
    UINT Pixels[16 * 16], Count;
    NTSTATUS Status;

    for (UINT i = 0; i < ARRAYSIZE(Pixels); ++i)
        Pixels[i] = Colors[0];
    Device->GetImmediateContext(&Context);
    Context->UpdateSubresource(Texture, 0, NULL, Pixels, 16 * sizeof(UINT), 0);
    Context->Release();
    Count = CountPixels(Device, Texture, Colors[0]);
    ok(Count == ARRAYSIZE(Pixels), "The renderer drew %u pixels\n", Count);
    Count = Replace(LockTexture(Display, Allocation), Colors[0], Colors[1]);
    ok(Count == ARRAYSIZE(Pixels), "The locked memory holds %u pixels of the renderer\n", Count);
    Status = D3DKMTUnlock(&Unlock);
    ok(Status == STATUS_SUCCESS, "D3DKMTUnlock returned %#lx\n", Status);
    Status = D3DKMTLock2(&Lock2);
    ok(Status == STATUS_INVALID_PARAMETER, "D3DKMTLock2 returned %#lx\n", Status);
    Count = CountPixels(Device, Texture, Colors[1]);
    ok(Count == ARRAYSIZE(Pixels), "The renderer reads %u pixels of the display adapter\n", Count);
}

static BOOL Accessible(void *Data)
{
    SIZE_T Size;
    UINT Pixel;

    return ReadProcessMemory(GetCurrentProcess(), Data, &Pixel, sizeof(Pixel), &Size) &&
           WriteProcessMemory(GetCurrentProcess(), Data, &Pixel, sizeof(Pixel), &Size);
}

/* A program may open a texture of the renderer on the display adapter that it draws for, and it stays locked */
static D3DKMT_HANDLE OpenOnDisplay(IDXGIFactory2 *Factory, ID3D11Device *Device, void **Locked)
{
    D3D11_TEXTURE2D_DESC Desc = { 16, 16, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_SHARED };
    static BYTE Runtime[512], Driver[4096], Total[16384];
    D3DDDI_OPENALLOCATIONINFO Allocations[8] = {};
    D3DKMT_QUERYRESOURCEINFO Query = {};
    D3DKMT_OPENRESOURCE Open = {};
    ID3D11Texture2D *Texture = NULL;
    IDXGIResource *Resource = NULL;
    IDXGIAdapter1 *Display = NULL;
    HANDLE Shared = NULL;
    NTSTATUS Status;
    HRESULT hr;

    *Locked = NULL;
    hr = Factory->EnumAdapters1(0, &Display);
    ok(hr == S_OK, "EnumAdapters1 returned %#lx\n", hr);
    if (FAILED(hr) || !Device)
        return 0;
    Query.hDevice = OpenKernelDevice(Display);
    Display->Release();
    hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    if (SUCCEEDED(hr))
        hr = Texture->QueryInterface(IID_PPV_ARGS(&Resource));
    if (SUCCEEDED(hr))
        hr = Resource->GetSharedHandle(&Shared);
    ok(hr == S_OK, "sharing a texture returned %#lx\n", hr);
    Query.hGlobalShare = (D3DKMT_HANDLE)(ULONG_PTR)Shared;
    Status = D3DKMTQueryResourceInfo(&Query);
    ok(Status == STATUS_SUCCESS, "D3DKMTQueryResourceInfo returned %#lx\n", Status);
    ok(Query.NumAllocations && Query.NumAllocations <= ARRAYSIZE(Allocations) && Query.PrivateRuntimeDataSize <= sizeof(Runtime) &&
       Query.ResourcePrivateDriverDataSize <= sizeof(Driver) && Query.TotalPrivateDriverDataSize <= sizeof(Total),
       "%u allocations, sizes %u %u %u\n", Query.NumAllocations, Query.PrivateRuntimeDataSize,
       Query.ResourcePrivateDriverDataSize, Query.TotalPrivateDriverDataSize);
    Open.hDevice = Query.hDevice;
    Open.hGlobalShare = Query.hGlobalShare;
    Open.NumAllocations = Query.NumAllocations;
    Open.pOpenAllocationInfo = Allocations;
    Open.pPrivateRuntimeData = Runtime;
    Open.PrivateRuntimeDataSize = Query.PrivateRuntimeDataSize;
    Open.pResourcePrivateDriverData = Driver;
    Open.ResourcePrivateDriverDataSize = Query.ResourcePrivateDriverDataSize;
    Open.pTotalPrivateDriverDataBuffer = Total;
    Open.TotalPrivateDriverDataBufferSize = Query.TotalPrivateDriverDataSize;
    Status = D3DKMTOpenResource(&Open);
    ok(Status == STATUS_SUCCESS && Open.hResource, "D3DKMTOpenResource returned %#lx, resource %#x\n", Status, Open.hResource);
    if (Status == STATUS_SUCCESS)
    {
        WriteThroughDisplay(Device, Texture, Open.hDevice, Allocations[0].hAllocation);
        *Locked = LockTexture(Open.hDevice, Allocations[0].hAllocation);
    }
    if (Resource)
        Resource->Release();
    if (Texture)
        Texture->Release();
    return Query.hDevice;
}

/* Returns whether the renderer can be stopped at all */
static BOOL StopUnder(PFN_FACTORY CreateFactory, DEVINST Renderer, BOOL Windows)
{
    IDXGIFactory2 *Factory = NULL;
    D3DKMT_HANDLE KernelDevice;
    D3DKMT_DESTROYDEVICE DisplayDevice = {};
    IDXGIAdapter1 *Adapter;
    NTSTATUS Status;
    PROGRAM Programs[2] = {};
    void *Locked;
    CONFIGRET Result;
    HRESULT hr;

    winetest_push_context(Windows ? "windows" : "devices");
    hr = CreateFactory(IID_PPV_ARGS(&Factory));
    ok(hr == S_OK, "CreateDXGIFactory1 returned %#lx\n", hr);
    Adapter = Factory ? OpenRenderer(Factory) : NULL;
    if (!Adapter)
    {
        skip("The basic renderer is not the only one\n");
        if (Factory)
            Factory->Release();
        winetest_pop_context();
        return FALSE;
    }
    for (UINT i = 0; i < ARRAYSIZE(Programs); ++i)
    {
        Open(&Programs[i], Factory, Adapter, i, Windows);
        hr = Reason(&Programs[i]);
        ok(hr == S_OK, "D3D%u: the reason is %#lx before the stop\n", 11 + i, hr);
    }
    KernelDevice = OpenKernelDevice(Adapter);
    DisplayDevice.hDevice = OpenOnDisplay(Factory, Programs[0].Device11, &Locked);

    Result = CM_Disable_DevNode(Renderer, CM_DISABLE_UI_NOT_OK);
    if (Result != CR_SUCCESS)
        skip("The basic renderer cannot be disabled: %lu\n", Result);
    else
    {
        for (UINT i = 0; i < ARRAYSIZE(Programs); ++i)
        {
            if (Programs[i].Chain)
            {
                hr = Programs[i].Chain->Present(0, 0);
                ok(hr == DXGI_ERROR_DEVICE_REMOVED, "D3D%u: Present returned %#lx\n", 11 + i, hr);
            }
            hr = Reason(&Programs[i]);
            ok(hr == DXGI_ERROR_DEVICE_REMOVED, "D3D%u: the reason is %#lx\n", 11 + i, hr);
        }
        ok(Accessible(Locked), "The locked texture is gone before its device\n");
        CheckKernelDevice(KernelDevice);
        KernelDevice = 0;
        ok(CM_Enable_DevNode(Renderer, 0) == CR_SUCCESS, "The basic renderer cannot be enabled\n");
    }
    Status = D3DKMTDestroyDevice(&DisplayDevice);
    ok(Status == STATUS_SUCCESS, "D3DKMTDestroyDevice of the display adapter returned %#lx\n", Status);
    if (KernelDevice)
    {
        D3DKMT_DESTROYDEVICE Destroy = { KernelDevice };

        D3DKMTDestroyDevice(&Destroy);
    }
    for (UINT i = 0; i < ARRAYSIZE(Programs); ++i)
        Close(&Programs[i]);
    Adapter->Release();
    Factory->Release();
    winetest_pop_context();
    return Result == CR_SUCCESS;
}

START_TEST(render_stop)
{
    HMODULE Dxgi = LoadLibraryW(L"dxgi.dll"), D3D11 = LoadLibraryW(L"d3d11.dll"), D3D12 = LoadLibraryW(L"d3d12.dll");
    PFN_FACTORY CreateFactory = (PFN_FACTORY)GetProcAddress(Dxgi, "CreateDXGIFactory1");
    DEVINST Renderer;

    CreateDevice11 = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(D3D11, "D3D11CreateDevice");
    CreateDevice12 = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(D3D12, "D3D12CreateDevice");
    ok(CreateFactory && CreateDevice11 && CreateDevice12, "The Direct3D libraries are missing\n");
    if (!CreateFactory || !CreateDevice11 || !CreateDevice12)
        return;
    if (!FindRenderer(&Renderer))
    {
        skip("No basic renderer\n");
        return;
    }
    if (StopUnder(CreateFactory, Renderer, FALSE))
        StopUnder(CreateFactory, Renderer, TRUE);
}
