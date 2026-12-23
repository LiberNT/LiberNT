/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the creation flags of Direct3D 11 fences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <apitest.h>
#include <d3d11_4.h>
#include <d3dkmthk.h>

C_ASSERT(D3D11_FENCE_FLAG_NONE == 0);
C_ASSERT(D3D11_FENCE_FLAG_SHARED == 2);
C_ASSERT(D3D11_FENCE_FLAG_SHARED_CROSS_ADAPTER == 4);
C_ASSERT(D3D11_FENCE_FLAG_NON_MONITORED == 8);

static D3DKMT_HANDLE CreateKernelDevice(ID3D11Device *Device, D3DKMT_HANDLE *Adapter)
{
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    D3DKMT_CREATEDEVICE Create = {};
    D3DKMT_CLOSEADAPTER Close = {};
    DXGI_ADAPTER_DESC Desc = {};
    IDXGIAdapter *Dxgi = NULL;
    IDXGIDevice *Parent = NULL;

    *Adapter = 0;
    if (SUCCEEDED(Device->QueryInterface(__uuidof(IDXGIDevice), (void **)&Parent)))
    {
        if (SUCCEEDED(Parent->GetAdapter(&Dxgi)))
        {
            Dxgi->GetDesc(&Desc);
            Dxgi->Release();
        }
        Parent->Release();
    }
    Open.AdapterLuid = Desc.AdapterLuid;
    if (D3DKMTOpenAdapterFromLuid(&Open) != STATUS_SUCCESS)
        return 0;
    Create.hAdapter = Open.hAdapter;
    if (D3DKMTCreateDevice(&Create) != STATUS_SUCCESS)
    {
        Close.hAdapter = Open.hAdapter;
        D3DKMTCloseAdapter(&Close);
        return 0;
    }
    *Adapter = Open.hAdapter;
    return Create.hDevice;
}

/* A shared fence keeps no GPU address: a kernel device opens it with NoGPUAccess, and only so. */
static void TestKernelOpen(ID3D11Device5 *Device5, D3DKMT_HANDLE KernelDevice, UINT Flags, HANDLE Handle)
{
    D3DKMT_OPENSYNCOBJECTFROMNTHANDLE2 Open = {};
    D3DKMT_DESTROYSYNCHRONIZATIONOBJECT Destroy = {};
    ID3D11Fence *Opened = NULL;
    NTSTATUS Status;
    HRESULT hr;

    Open.hNtHandle = Handle;
    Open.hDevice = KernelDevice;
    Open.Flags.Value = 0x3;
    Status = D3DKMTOpenSyncObjectFromNtHandle2(&Open);
    ok(Status == STATUS_INVALID_PARAMETER, "flags %#x: kernel open with GPU access 0x%lx\n", Flags, Status);
    if (Status == STATUS_SUCCESS)
    {
        Destroy.hSyncObject = Open.hSyncObject;
        D3DKMTDestroySynchronizationObject(&Destroy);
    }
    memset(&Open, 0, sizeof(Open));
    Open.hNtHandle = Handle;
    Open.hDevice = KernelDevice;
    Open.Flags.Value = 0x83;
    Status = D3DKMTOpenSyncObjectFromNtHandle2(&Open);
    ok(Status == STATUS_SUCCESS, "flags %#x: kernel open with NoGPUAccess 0x%lx\n", Flags, Status);
    if (Status == STATUS_SUCCESS)
    {
        ok(Open.MonitoredFence.FenceValueCPUVirtualAddress != NULL, "flags %#x: no CPU value address\n", Flags);
        ok(Open.MonitoredFence.FenceValueGPUVirtualAddress == 0, "flags %#x: GPU VA %I64x\n", Flags,
           Open.MonitoredFence.FenceValueGPUVirtualAddress);
        if (Open.MonitoredFence.FenceValueCPUVirtualAddress)
            ok(*(volatile UINT64 *)Open.MonitoredFence.FenceValueCPUVirtualAddress == 5, "flags %#x: kernel view reads %I64u\n",
               Flags, *(volatile UINT64 *)Open.MonitoredFence.FenceValueCPUVirtualAddress);
        Destroy.hSyncObject = Open.hSyncObject;
        D3DKMTDestroySynchronizationObject(&Destroy);
    }
    hr = Device5->OpenSharedFence(Handle, __uuidof(ID3D11Fence), (void **)&Opened);
    ok(hr == S_OK, "flags %#x: OpenSharedFence %#lx\n", Flags, hr);
    if (Opened)
    {
        ok(Opened->GetCompletedValue() == 5, "flags %#x: opened fence value %I64u\n", Flags, Opened->GetCompletedValue());
        Opened->Release();
    }
}

START_TEST(fence_flags)
{
    D3DKMT_DESTROYDEVICE DestroyDevice = {};
    D3DKMT_CLOSEADAPTER CloseAdapter = {};
    D3DKMT_HANDLE KernelAdapter = 0, KernelDevice = 0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device5 *Device5 = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (SUCCEEDED(hr))
        KernelDevice = CreateKernelDevice(Device, &KernelAdapter);
    else
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return;
    }
    hr = Device->QueryInterface(__uuidof(ID3D11Device5), (void **)&Device5);
    ok(hr == S_OK, "device interface: %#lx\n", hr);
    for (UINT Flags = 0; Device5 && Flags < 64; Flags++)
    {
        const BOOL Shared = (Flags & D3D11_FENCE_FLAG_SHARED) != 0;
        const BOOL Valid = Flags < 8 && (Shared || !(Flags & D3D11_FENCE_FLAG_SHARED_CROSS_ADAPTER));
        ID3D11Fence *Fence = (ID3D11Fence *)(ULONG_PTR)0xdeadbeef;
        HANDLE Handle = NULL;

        hr = Device5->CreateFence(5, (D3D11_FENCE_FLAG)Flags, __uuidof(ID3D11Fence), (void **)&Fence);
        /* Fences without a monitored value need an adapter that has them. */
        if ((Flags & ~7u) != D3D11_FENCE_FLAG_NON_MONITORED || hr != S_OK)
            ok(hr == (Valid ? S_OK : E_INVALIDARG), "flags %#x: %#lx\n", Flags, hr);
        if (FAILED(hr))
        {
            ok(!Fence, "flags %#x: fence %p\n", Flags, Fence);
            continue;
        }
        ok(Fence->GetCompletedValue() == 5, "flags %#x: value %I64u\n", Flags, Fence->GetCompletedValue());
        hr = Fence->CreateSharedHandle(NULL, GENERIC_ALL, NULL, &Handle);
        ok(hr == (Shared ? S_OK : E_INVALIDARG), "flags %#x: handle %#lx\n", Flags, hr);
        if (Handle && KernelDevice && !(Flags & D3D11_FENCE_FLAG_NON_MONITORED))
            TestKernelOpen(Device5, KernelDevice, Flags, Handle);
        if (Handle)
            CloseHandle(Handle);
        Fence->Release();
        hr = Device5->CreateFence(5, (D3D11_FENCE_FLAG)Flags, __uuidof(ID3D11Fence), NULL);
        ok(hr == S_FALSE, "flags %#x: check returned %#lx\n", Flags, hr);
    }
    if (Device5)
        Device5->Release();
    if (KernelDevice)
    {
        DestroyDevice.hDevice = KernelDevice;
        ok(D3DKMTDestroyDevice(&DestroyDevice) == STATUS_SUCCESS, "D3DKMTDestroyDevice failed\n");
        CloseAdapter.hAdapter = KernelAdapter;
        ok(D3DKMTCloseAdapter(&CloseAdapter) == STATUS_SUCCESS, "D3DKMTCloseAdapter failed\n");
    }
    Context->Release();
    Device->Release();
}
