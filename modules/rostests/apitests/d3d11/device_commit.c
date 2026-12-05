/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the commit charge of a WARP device that maps a small dynamic buffer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <psapi.h>
#include <wine/test.h>

#define DEVICE_COUNT 4
#define DEVICE_COMMIT_LIMIT (16 * 1024 * 1024)

static SIZE_T GetCommit(void)
{
    PROCESS_MEMORY_COUNTERS Counters;

    ZeroMemory(&Counters, sizeof(Counters));
    Counters.cb = sizeof(Counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters)))
        return 0;
    return Counters.PagefileUsage;
}

static ID3D11Device *CreateUsedDevice(void)
{
    D3D11_BUFFER_DESC Desc = { 4096, D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    ID3D11DeviceContext *Context = NULL;
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Buffer *Buffer = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(hr == S_OK, "D3D11CreateDevice returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return NULL;

    hr = ID3D11Device_CreateBuffer(Device, &Desc, NULL, &Buffer);
    ok(hr == S_OK, "CreateBuffer returned 0x%08lx\n", hr);
    if (Buffer)
    {
        hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &Mapped);
        ok(hr == S_OK, "Map returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            memset(Mapped.pData, 0x5a, Desc.ByteWidth);
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Buffer, 0);
        }
        ID3D11DeviceContext_Flush(Context);
        ID3D11Buffer_Release(Buffer);
    }
    ID3D11DeviceContext_Release(Context);
    return Device;
}

START_TEST(device_commit)
{
    ID3D11Device *Devices[DEVICE_COUNT + 1];
    SIZE_T Before, After;
    ULONG Index;

    ZeroMemory(Devices, sizeof(Devices));
    Devices[0] = CreateUsedDevice();
    if (!Devices[0])
    {
        skip("No WARP device\n");
        return;
    }

    Before = GetCommit();
    ok(Before != 0, "GetProcessMemoryInfo failed with %lu\n", GetLastError());
    for (Index = 1; Index <= DEVICE_COUNT; Index++)
        Devices[Index] = CreateUsedDevice();
    After = GetCommit();
    ok(After >= Before, "commit went from %Iu to %Iu bytes\n", (size_t)Before, (size_t)After);
    ok((After - Before) / DEVICE_COUNT < DEVICE_COMMIT_LIMIT, "each WARP device commits %Iu bytes\n",
       (size_t)((After - Before) / DEVICE_COUNT));
    trace("each WARP device commits %Iu bytes\n", (size_t)((After - Before) / DEVICE_COUNT));

    for (Index = 0; Index <= DEVICE_COUNT; Index++)
    {
        if (Devices[Index])
            ID3D11Device_Release(Devices[Index]);
    }
}
