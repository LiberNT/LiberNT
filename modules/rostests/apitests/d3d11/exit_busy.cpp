/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a program can end while the GPU still runs its work
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>

#define RUNS 8
#define EXIT_BUSY 21

static const char Shader[] =
    "RWStructuredBuffer<uint> Values : register(u0);\n"
    "[numthreads(64, 1, 1)] void main(uint3 Id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint Value = Id.x + Id.y * 64;\n"
    "    [loop] for (uint Step = 0; Step < 400000; ++Step) Value = Value * 1664525 + 1013904223;\n"
    "    Values[Id.x] = Value;\n"
    "}\n";

static BOOL CreateBusyDevice(ID3D11Device5 **Device, ID3D11DeviceContext4 **Context)
{
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Context0 = NULL;
    ID3D11Device *Device0 = NULL;

    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device0, NULL, &Context0)))
        return FALSE;
    return SUCCEEDED(Device0->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(Device)))
           && SUCCEEDED(Context0->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(Context)));
}

static BOOL IsSoftware(ID3D11Device5 *Device)
{
    IDXGIAdapter *Adapter = NULL;
    IDXGIDevice *Dxgi = NULL;
    DXGI_ADAPTER_DESC Desc = {};

    if (SUCCEEDED(Device->QueryInterface(IID_IDXGIDevice, reinterpret_cast<void **>(&Dxgi))) && SUCCEEDED(Dxgi->GetAdapter(&Adapter)))
        Adapter->GetDesc(&Desc);
    if (Adapter) Adapter->Release();
    if (Dxgi) Dxgi->Release();
    return Desc.VendorId == 0x1414;
}

/* Ends with the dispatches and the signals behind them still queued or running. */
static UINT RunBusy(void)
{
    D3D11_BUFFER_DESC Desc = { 64 * sizeof(UINT), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
                               D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(UINT) };
    ID3D11UnorderedAccessView *View = NULL;
    ID3D11DeviceContext4 *Context = NULL;
    ID3D11ComputeShader *Compute = NULL;
    ID3D11Device5 *Device = NULL;
    ID3D11Buffer *Buffer = NULL;
    ID3D11Fence *Fence = NULL;
    ID3DBlob *Code = NULL;

    if (!CreateBusyDevice(&Device, &Context)) return 2;
    if (FAILED(D3DCompile(Shader, sizeof(Shader) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL))) return 3;
    if (FAILED(Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Compute))) return 4;
    if (FAILED(Device->CreateBuffer(&Desc, NULL, &Buffer))) return 5;
    if (FAILED(Device->CreateUnorderedAccessView(Buffer, NULL, &View))) return 6;
    if (FAILED(Device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Fence)))) return 7;
    Context->CSSetShader(Compute, NULL, 0);
    Context->CSSetUnorderedAccessViews(0, 1, &View, NULL);
    for (UINT Index = 1; Index <= 16; ++Index)
    {
        Context->Dispatch(1, 512, 1);
        if (FAILED(Context->Signal(Fence, Index))) return 8;
        Context->Flush();
    }
    return Device->GetDeviceRemovedReason() == S_OK ? EXIT_BUSY : 9;
}

START_TEST(exit_busy)
{
    ID3D11DeviceContext4 *Context = NULL;
    ID3D11Device5 *Device = NULL;
    char **Argv, Path[MAX_PATH], Command[MAX_PATH + 40];

    if (winetest_get_mainargs(&Argv) >= 3)
        TerminateProcess(GetCurrentProcess(), RunBusy());
    if (!CreateBusyDevice(&Device, &Context))
    {
        skip("No device with fences\n");
        return;
    }
    if (IsSoftware(Device))
    {
        skip("Only an adapter with its own processor runs on after the program\n");
        Context->Release();
        Device->Release();
        return;
    }
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" exit_busy child", Path);
    for (UINT Index = 0; Index < RUNS; ++Index)
    {
        STARTUPINFOA Startup = { sizeof(Startup) };
        PROCESS_INFORMATION Info = {};
        DWORD Code = 0;

        ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info), "CreateProcess: %lu\n", GetLastError());
        if (!Info.hProcess) break;
        WaitForSingleObject(Info.hProcess, INFINITE);
        GetExitCodeProcess(Info.hProcess, &Code);
        ok(Code == EXIT_BUSY, "run %u: the program ended with %lu\n", Index, Code);
        ok(Device->GetDeviceRemovedReason() == S_OK, "run %u: this device was lost: %#lx\n", Index, Device->GetDeviceRemovedReason());
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    Context->Release();
    Device->Release();
}
