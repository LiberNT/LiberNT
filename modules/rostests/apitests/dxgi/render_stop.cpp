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

/* Returns whether the renderer can be stopped at all */
static BOOL StopUnder(PFN_FACTORY CreateFactory, DEVINST Renderer, BOOL Windows)
{
    IDXGIFactory2 *Factory = NULL;
    D3DKMT_HANDLE KernelDevice;
    IDXGIAdapter1 *Adapter;
    PROGRAM Programs[2] = {};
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
        CheckKernelDevice(KernelDevice);
        KernelDevice = 0;
        ok(CM_Enable_DevNode(Renderer, 0) == CR_SUCCESS, "The basic renderer cannot be enabled\n");
    }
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
