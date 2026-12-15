/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the creation flags of Direct3D 11 fences
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11_4.h>

C_ASSERT(D3D11_FENCE_FLAG_NONE == 0);
C_ASSERT(D3D11_FENCE_FLAG_SHARED == 2);
C_ASSERT(D3D11_FENCE_FLAG_SHARED_CROSS_ADAPTER == 4);
C_ASSERT(D3D11_FENCE_FLAG_NON_MONITORED == 8);

START_TEST(fence_flags)
{
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device5 *Device5 = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(hr))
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
        if (Handle)
            CloseHandle(Handle);
        Fence->Release();
        hr = Device5->CreateFence(5, (D3D11_FENCE_FLAG)Flags, __uuidof(ID3D11Fence), NULL);
        ok(hr == S_FALSE, "flags %#x: check returned %#lx\n", Flags, hr);
    }
    if (Device5)
        Device5->Release();
    Context->Release();
    Device->Release();
}
