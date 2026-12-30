/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that presenting a composition swap chain does not wait for the GPU
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <dxgi1_3.h>

#include "software_adapter.h"

/* Only a failing run waits this long; it lets a blocked call finish. */
#define GUARD_MS 2000
#define BUFFERS 3
#define SIZE 64

struct Guard
{
    ID3D11DeviceContext4 *Signaller;
    ID3D11Fence *Fence;
    HANDLE Done;
};

static DWORD WINAPI GuardThread(void *Parameter)
{
    Guard *State = static_cast<Guard *>(Parameter);

    WaitForSingleObject(State->Done, GUARD_MS);
    State->Signaller->Signal(State->Fence, 1);
    State->Signaller->Flush();
    return 0;
}

static HRESULT CreateGpu(ID3D11Device5 **Device, ID3D11DeviceContext4 **Context)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Immediate = NULL;
    ID3D11Device *Base = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &Level, 1,
                           D3D11_SDK_VERSION, &Base, NULL, &Immediate);
    if (FAILED(Hr)) return Hr;
    Hr = Base->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(Device));
    if (SUCCEEDED(Hr)) Hr = Immediate->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(Context));
    Immediate->Release();
    Base->Release();
    return Hr;
}

static HRESULT CreateChain(ID3D11Device5 *Device, IDXGISwapChain1 **Chain)
{
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    IDXGIFactory2 *Factory = NULL;
    HRESULT Hr = CreateDXGIFactory2(0, IID_IDXGIFactory2, reinterpret_cast<void **>(&Factory));

    if (FAILED(Hr)) return Hr;
    Desc.Width = Desc.Height = SIZE;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = BUFFERS;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    Hr = Factory->CreateSwapChainForComposition(Device, &Desc, NULL, Chain);
    Factory->Release();
    return Hr;
}

static HRESULT Draw(ID3D11Device5 *Device, ID3D11DeviceContext4 *Context, IDXGISwapChain1 *Chain)
{
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    ID3D11Texture2D *Buffer = NULL;
    HRESULT Hr = Chain->GetBuffer(0, IID_ID3D11Texture2D, reinterpret_cast<void **>(&Buffer));

    if (FAILED(Hr)) return Hr;
    Hr = Device->CreateRenderTargetView(Buffer, NULL, &View);
    Buffer->Release();
    if (FAILED(Hr)) return Hr;
    Context->ClearRenderTargetView(View, Green);
    View->Release();
    return S_OK;
}

START_TEST(composition_queue)
{
    ID3D11DeviceContext4 *Context = NULL, *Signaller = NULL;
    ID3D11Device5 *Device = NULL, *Other = NULL;
    HANDLE Shared = NULL, Thread;
    IDXGISwapChain1 *Chain = NULL;
    ID3D11Fence *Hold = NULL;
    Guard State = {};
    HRESULT Hr;

    if (FAILED(Hr = CreateGpu(&Device, &Context)) || FAILED(Hr = CreateGpu(&Other, &Signaller)))
    {
        skip("no device with fences: %#lx\n", Hr);
        return;
    }
    Hr = CreateChain(Device, &Chain);
    ok(Hr == S_OK, "composition swap chain: %#lx\n", Hr);
    if (FAILED(Hr)) return;
    Hr = Device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_ID3D11Fence, reinterpret_cast<void **>(&Hold));
    if (SUCCEEDED(Hr)) Hr = Hold->CreateSharedHandle(NULL, GENERIC_ALL, NULL, &Shared);
    if (SUCCEEDED(Hr)) Hr = Other->OpenSharedFence(Shared, IID_ID3D11Fence, reinterpret_cast<void **>(&State.Fence));
    ok(Hr == S_OK, "shared fence: %#lx\n", Hr);
    if (FAILED(Hr)) return;

    State.Signaller = Signaller;
    State.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = State.Done ? CreateThread(NULL, 0, GuardThread, &State, 0, NULL) : NULL;
    ok(Thread != NULL, "guard thread: %lu\n", GetLastError());
    if (!Thread) return;
    Hr = Context->Wait(Hold, 1);
    ok(Hr == S_OK, "holding the queue: %#lx\n", Hr);
    Hr = Draw(Device, Context, Chain);
    ok(Hr == S_OK, "drawing: %#lx\n", Hr);
    Context->Flush();
    if (Hold->GetCompletedValue() == 0)
    {
        Hr = Chain->Present(0, 0);
        ok(Hr == S_OK, "Present: %#lx\n", Hr);
        /* TODO: the software adapter finishes the frame within the present */
        todo_if(is_reactos() && IsSoftwareDevice(Device))
            ok(Hold->GetCompletedValue() == 0, "Present waited for the GPU\n");
    }
    else
    {
        skip("drawing waited for the fence\n");
    }
    SetEvent(State.Done);
    WaitForSingleObject(Thread, INFINITE);

    for (UINT Index = 0; Index < 2 * BUFFERS; Index++)
    {
        Hr = Draw(Device, Context, Chain);
        ok(Hr == S_OK, "frame %u: drawing: %#lx\n", Index, Hr);
        Hr = Chain->Present(0, 0);
        ok(Hr == S_OK, "frame %u: Present: %#lx\n", Index, Hr);
    }
    Context->ClearState();
    Hr = Chain->ResizeBuffers(BUFFERS, 2 * SIZE, 2 * SIZE, DXGI_FORMAT_UNKNOWN, 0);
    ok(Hr == S_OK, "ResizeBuffers after the frames: %#lx\n", Hr);
    Hr = Draw(Device, Context, Chain);
    ok(Hr == S_OK, "drawing after ResizeBuffers: %#lx\n", Hr);
    Hr = Chain->Present(0, 0);
    ok(Hr == S_OK, "Present after ResizeBuffers: %#lx\n", Hr);
    ok(Device->GetDeviceRemovedReason() == S_OK, "the device was removed: %#lx\n", Device->GetDeviceRemovedReason());

    CloseHandle(Thread);
    CloseHandle(State.Done);
    CloseHandle(Shared);
    State.Fence->Release();
    Hold->Release();
    Chain->Release();
    Signaller->Release();
    Other->Release();
    Context->Release();
    Device->Release();
}
