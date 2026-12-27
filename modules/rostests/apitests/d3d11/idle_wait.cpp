/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a thread that waits for a device to become idle stays until the device is idle, also when it is terminated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3dkmthk.h>

/* Windows ignores the low six bits of a handle, so it finds each device 64 times. */
#define MAX_DEVICES 1024

struct Gpu
{
    ID3D11Device5 *Device;
    ID3D11DeviceContext4 *Context;
};

struct Waiter
{
    D3DKMT_HANDLE Devices[MAX_DEVICES];
    UINT Count;
    HANDLE Started;
    volatile LONG Returned;
};

static BOOL CreateGpu(Gpu *Out)
{
    const UINT Flags = D3D11_CREATE_DEVICE_SINGLETHREADED | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;

    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, Flags, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context)))
        return FALSE;
    Device->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(&Out->Device));
    Context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&Out->Context));
    Context->Release();
    Device->Release();
    return Out->Device && Out->Context;
}

static BOOL OpenKernelAdapter(ID3D11Device5 *Device, D3DKMT_HANDLE *Adapter)
{
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    DXGI_ADAPTER_DESC Desc = {};
    IDXGIAdapter *Dxgi = NULL;
    IDXGIDevice *Parent = NULL;

    if (SUCCEEDED(Device->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&Parent))))
    {
        if (SUCCEEDED(Parent->GetAdapter(&Dxgi)))
        {
            Dxgi->GetDesc(&Desc);
            Dxgi->Release();
        }
        Parent->Release();
    }
    Open.AdapterLuid = Desc.AdapterLuid;
    if (D3DKMTOpenAdapterFromLuid(&Open) != STATUS_SUCCESS) return FALSE;
    *Adapter = Open.hAdapter;
    return TRUE;
}

static D3DKMT_HANDLE CreateKernelDevice(D3DKMT_HANDLE Adapter)
{
    D3DKMT_CREATEDEVICE Create = {};

    Create.hAdapter = Adapter;
    return D3DKMTCreateDevice(&Create) == STATUS_SUCCESS ? Create.hDevice : 0;
}

static void AddDevice(Waiter *Found, D3DKMT_HANDLE Handle, const D3DKMT_HANDLE *Own)
{
    D3DKMT_GETDEVICESTATE State = {};

    State.hDevice = Handle;
    State.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    if (Handle == Own[0] || Handle == Own[1] || Found->Count == MAX_DEVICES || D3DKMTGetDeviceState(&State) != STATUS_SUCCESS) return;
    for (UINT Index = 0; Index < Found->Count; ++Index)
        if (Found->Devices[Index] == Handle) return;
    Found->Devices[Found->Count++] = Handle;
}

/* The runtime does not tell its kernel devices. Handles count up, either by one or by 64 below a reuse count of two bits. */
static void FindDevices(Waiter *Found, const D3DKMT_HANDLE *Own)
{
    for (UINT Near = 0; Near < 2; ++Near)
    {
        for (UINT Index = 0; Index < 0x2000; ++Index)
        {
            AddDevice(Found, Own[Near] ^ Index, Own);
            if (Index >= 0x400) continue;
            for (UINT Reuse = 0; Reuse < 4; ++Reuse) AddDevice(Found, Own[Near] ^ (Reuse << 30) ^ (Index << 6), Own);
        }
    }
}

static DWORD WINAPI WaiterThread(void *Parameter)
{
    Waiter *State = static_cast<Waiter *>(Parameter);

    SetEvent(State->Started);
    for (UINT Index = 0; Index < State->Count; ++Index)
    {
        D3DKMT_WAITFORIDLE Wait = { State->Devices[Index] };
        D3DKMTWaitForIdle(&Wait);
    }
    InterlockedExchange(&State->Returned, 1);
    return 0;
}

/* The waiter has the higher priority on the only processor both may use: after its signal this thread runs again once it waits. */
static HANDLE RunWaiter(Waiter *State)
{
    HANDLE Thread = CreateThread(NULL, 0, WaiterThread, State, CREATE_SUSPENDED, NULL);

    State->Returned = 0;
    SetThreadAffinityMask(Thread, 1);
    SetThreadPriority(Thread, THREAD_PRIORITY_TIME_CRITICAL);
    ResumeThread(Thread);
    WaitForSingleObject(State->Started, INFINITE);
    return Thread;
}

START_TEST(idle_wait)
{
    static const D3D11_TEXTURE2D_DESC Desc = { 64, 64, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                               D3D11_BIND_RENDER_TARGET, 0, 0 };
    static const FLOAT Color[4] = { 1.0f, 0.0f, 0.0f, 1.0f }, Other[4] = { 0.0f, 0.5f, 1.0f, 1.0f };
    ID3D11Fence *Hold = NULL, *Opened = NULL;
    D3DKMT_HANDLE Adapter = 0, Own[2] = {};
    ID3D11RenderTargetView *View = NULL;
    D3DKMT_DESTROYDEVICE Destroy = {};
    D3DKMT_CLOSEADAPTER Close = {};
    ID3D11Texture2D *Texture = NULL, *Copy = NULL;
    Gpu Worker = {}, Signaller = {};
    HANDLE Thread, Shared = NULL;
    Waiter State = {};
    HRESULT Hr;

    if (!CreateGpu(&Signaller) || !OpenKernelAdapter(Signaller.Device, &Adapter) || !(Own[0] = CreateKernelDevice(Adapter)))
    {
        skip("No kernel mode graphics device\n");
        return;
    }
    if (!CreateGpu(&Worker) || !(Own[1] = CreateKernelDevice(Adapter)))
    {
        ok(FALSE, "no second device\n");
        return;
    }
    FindDevices(&State, Own);
    ok(State.Count != 0, "the kernel device of the runtime was not found\n");
    ok(State.Count < MAX_DEVICES, "more devices than the test can hold\n");
    Hr = Worker.Device->CreateTexture2D(&Desc, NULL, &Texture);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateTexture2D(&Desc, NULL, &Copy);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateRenderTargetView(Texture, NULL, &View);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_ID3D11Fence, reinterpret_cast<void **>(&Hold));
    if (SUCCEEDED(Hr)) Hr = Hold->CreateSharedHandle(NULL, GENERIC_ALL, NULL, &Shared);
    if (SUCCEEDED(Hr)) Hr = Signaller.Device->OpenSharedFence(Shared, IID_ID3D11Fence, reinterpret_cast<void **>(&Opened));
    ok(Hr == S_OK, "setup: %#lx\n", Hr);
    if (FAILED(Hr) || !State.Count) return;

    State.Started = CreateEventW(NULL, FALSE, FALSE, NULL);
    SetThreadAffinityMask(GetCurrentThread(), 1);
    Worker.Context->ClearRenderTargetView(View, Color);
    Worker.Context->Flush();
    Thread = RunWaiter(&State);
    WaitForSingleObject(Thread, INFINITE);
    ok(State.Returned == 1, "waiting for an idle device did not return\n");
    CloseHandle(Thread);

    Hr = Worker.Context->Wait(Hold, 1);
    ok(Hr == S_OK, "holding the queue: %#lx\n", Hr);
    Worker.Context->ClearRenderTargetView(View, Other);
    Worker.Context->CopyResource(Copy, Texture);
    Worker.Context->Flush();
    if (Hold->GetCompletedValue() != 0)
        skip("The driver finishes its work within the call\n");
    Thread = RunWaiter(&State);
    ok(State.Returned == 0, "%u devices: idle while work is held\n", State.Count);
    if (!State.Returned)
    {
        ok(TerminateThread(Thread, 7), "TerminateThread: %lu\n", GetLastError());
        /* It has the higher priority on this processor: it would have ended by now. */
        ok(WaitForSingleObject(Thread, 0) == WAIT_TIMEOUT, "the thread ended while the work is held\n");
    }
    ok(Hold->GetCompletedValue() == 0, "the work was released\n");

    Hr = Signaller.Context->Signal(Opened, 1);
    ok(Hr == S_OK, "releasing the queue: %#lx\n", Hr);
    Signaller.Context->Flush();
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    Thread = RunWaiter(&State);
    WaitForSingleObject(Thread, INFINITE);
    ok(State.Returned == 1, "the device did not become idle again\n");
    CloseHandle(Thread);

    for (UINT Index = 0; Index < 2; ++Index)
    {
        Destroy.hDevice = Own[Index];
        ok(D3DKMTDestroyDevice(&Destroy) == STATUS_SUCCESS, "D3DKMTDestroyDevice failed\n");
    }
    Close.hAdapter = Adapter;
    ok(D3DKMTCloseAdapter(&Close) == STATUS_SUCCESS, "D3DKMTCloseAdapter failed\n");
    Opened->Release();
    Signaller.Context->Release();
    Signaller.Device->Release();
    CloseHandle(State.Started);
    CloseHandle(Shared);
    Hold->Release();
    View->Release();
    Copy->Release();
    Texture->Release();
    Worker.Context->Release();
    Worker.Device->Release();
}
