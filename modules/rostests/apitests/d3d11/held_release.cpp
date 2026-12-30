/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that releasing objects does not wait for a fence that the work using them waits for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>

/* Only a failing run waits this long; it lets a blocked call finish. */
#define GUARD_MS 10000
#define SIZE 64

struct Gpu
{
    ID3D11Device5 *Device;
    ID3D11DeviceContext4 *Context;
};

struct Guard
{
    Gpu Signaller;
    ID3D11Fence *Fence;
    HANDLE Done;
};

static BOOL CreateGpu(Gpu *Out)
{
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;

    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context)))
        return FALSE;
    Device->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(&Out->Device));
    Context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&Out->Context));
    Context->Release();
    Device->Release();
    return Out->Device && Out->Context;
}

static DWORD WINAPI GuardThread(void *Parameter)
{
    Guard *State = static_cast<Guard *>(Parameter);

    WaitForSingleObject(State->Done, GUARD_MS);
    State->Signaller.Context->Signal(State->Fence, 1);
    State->Signaller.Context->Flush();
    return 0;
}

START_TEST(held_release)
{
    static const D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                               D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    static const D3D11_TEXTURE2D_DESC ReadDesc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_STAGING,
                                                   0, D3D11_CPU_ACCESS_READ, 0 };
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    ID3D11ShaderResourceView *Input = NULL, *None = NULL;
    ID3D11Texture2D *Texture = NULL, *Staging = NULL;
    ID3D11RenderTargetView *View = NULL;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    HANDLE Shared = NULL, Thread;
    ID3D11Fence *Hold = NULL;
    Guard State = {};
    Gpu Worker = {};
    ULONG Count;
    HRESULT Hr;

    if (!CreateGpu(&Worker) || !CreateGpu(&State.Signaller))
    {
        skip("No Direct3D 11.4 device\n");
        return;
    }
    Hr = Worker.Device->CreateTexture2D(&Desc, NULL, &Texture);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateTexture2D(&ReadDesc, NULL, &Staging);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateRenderTargetView(Texture, NULL, &View);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateShaderResourceView(Texture, NULL, &Input);
    if (SUCCEEDED(Hr)) Hr = Worker.Device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_ID3D11Fence, reinterpret_cast<void **>(&Hold));
    if (SUCCEEDED(Hr)) Hr = Hold->CreateSharedHandle(NULL, GENERIC_ALL, NULL, &Shared);
    if (SUCCEEDED(Hr))
        Hr = State.Signaller.Device->OpenSharedFence(Shared, IID_ID3D11Fence, reinterpret_cast<void **>(&State.Fence));
    ok(Hr == S_OK, "setup: %#lx\n", Hr);
    if (FAILED(Hr)) return;

    State.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, GuardThread, &State, 0, NULL);
    Hr = Worker.Context->Wait(Hold, 1);
    ok(Hr == S_OK, "Wait: %#lx\n", Hr);
    Worker.Context->ClearRenderTargetView(View, Green);
    Worker.Context->PSSetShaderResources(0, 1, &Input);
    Worker.Context->PSSetShaderResources(0, 1, &None);
    Worker.Context->CopyResource(Staging, Texture);
    Worker.Context->Flush();
    ok(Hold->GetCompletedValue() == 0, "drawing waited for the fence\n");

    Count = View->Release();
    ok(Count == 0, "view: %lu references\n", Count);
    ok(Hold->GetCompletedValue() == 0, "releasing the view waited for the fence\n");
    Count = Input->Release();
    ok(Count == 0, "shader resource view: %lu references\n", Count);
    ok(Hold->GetCompletedValue() == 0, "releasing the shader resource view waited for the fence\n");
    Count = Texture->Release();
    ok(Count == 0, "texture: %lu references\n", Count);
    ok(Hold->GetCompletedValue() == 0, "releasing the texture waited for the fence\n");

    SetEvent(State.Done);
    WaitForSingleObject(Thread, INFINITE);
    Hr = Worker.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
    ok(Hr == S_OK, "Map: %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        ok(*static_cast<DWORD *>(Map.pData) == 0xff00ff00, "read 0x%08lx\n", *static_cast<DWORD *>(Map.pData));
        Worker.Context->Unmap(Staging, 0);
    }

    /* Objects that are still kept go with the device. */
    Hr = Worker.Device->CreateTexture2D(&Desc, NULL, &Texture);
    ok(Hr == S_OK, "second texture: %#lx\n", Hr);
    if (SUCCEEDED(Hr)) Texture->Release();
    Staging->Release();
    Hold->Release();
    Worker.Context->Release();
    Count = Worker.Device->Release();
    ok(Count == 0, "device: %lu references\n", Count);
    State.Fence->Release();
    State.Signaller.Context->Release();
    State.Signaller.Device->Release();
    CloseHandle(State.Done);
    CloseHandle(Thread);
    CloseHandle(Shared);
}
