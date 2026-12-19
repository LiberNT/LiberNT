/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the memory of released textures comes back while the GPU keeps working
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <dxgi1_4.h>

/* Only a failing run waits this long. */
#define GUARD_MS 10000
#define FRAMES 3

static UINT64 QueryBudget(ID3D11Device5 *Device)
{
    DXGI_QUERY_VIDEO_MEMORY_INFO Info = {};
    IDXGIAdapter3 *Adapter3 = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Parent = NULL;

    if (SUCCEEDED(Device->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&Parent))))
    {
        if (SUCCEEDED(Parent->GetAdapter(&Adapter)))
        {
            if (SUCCEEDED(Adapter->QueryInterface(IID_IDXGIAdapter3, reinterpret_cast<void **>(&Adapter3))))
            {
                Adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info);
                Adapter3->Release();
            }
            Adapter->Release();
        }
        Parent->Release();
    }
    return Info.Budget;
}

START_TEST(destroy_memory)
{
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    D3D11_TEXTURE2D_DESC Desc = { 4096, 2048, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0 };
    const UINT64 Size = static_cast<UINT64>(Desc.Width) * Desc.Height * 4;
    ID3D11DeviceContext4 *Context4 = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Staging = NULL;
    ID3D11Device5 *Device5 = NULL;
    ID3D11Device *Device = NULL;
    ID3D11Fence *Fence = NULL;
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    D3D11_MAPPED_SUBRESOURCE Mapped = {};
    UINT64 Budget, Count, Index;
    HRESULT Hr;

    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context)) ||
        FAILED(Device->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(&Device5))) ||
        FAILED(Context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&Context4))))
    {
        skip("No device with fences\n");
        return;
    }
    Budget = QueryBudget(Device5);
    ok(Budget != 0, "no budget\n");
    Count = Budget * 3 / 2 / Size + FRAMES;
    trace("%I64u MB of memory, %I64u textures\n", Budget >> 20, Count);
    Hr = Device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Fence));
    ok(Hr == S_OK, "fence: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateTexture2D(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging texture: %#lx\n", Hr);
    if (!Fence || !Staging) return;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    Desc.CPUAccessFlags = 0;

    for (Index = 1; Index <= Count; ++Index)
    {
        ID3D11RenderTargetView *View = NULL;
        ID3D11Texture2D *Texture = NULL;

        Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
        if (SUCCEEDED(Hr)) Hr = Device->CreateRenderTargetView(Texture, NULL, &View);
        if (FAILED(Hr)) break;
        Context->ClearRenderTargetView(View, Green);
        if (Index == Count) Context->CopyResource(Staging, Texture);
        View->Release();
        Texture->Release();
        Context4->Signal(Fence, Index);
        Context->Flush();
        if (Index <= FRAMES) continue;
        Fence->SetEventOnCompletion(Index - FRAMES, Event);
        if (WaitForSingleObject(Event, GUARD_MS) != WAIT_OBJECT_0) break;
    }
    ok(Hr == S_OK && Index > Count, "texture %I64u of %I64u: %#lx\n", Index, Count, Hr);
    Hr = Device->GetDeviceRemovedReason();
    ok(Hr == S_OK, "device removed: %#lx\n", Hr);
    Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "reading: %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        ok(*static_cast<DWORD *>(Mapped.pData) == 0xff00ff00, "the last texture held 0x%08lx\n", *static_cast<DWORD *>(Mapped.pData));
        Context->Unmap(Staging, 0);
    }
    CloseHandle(Event);
    Staging->Release();
    Fence->Release();
    Context4->Release();
    Device5->Release();
    Context->Release();
    Device->Release();
}
