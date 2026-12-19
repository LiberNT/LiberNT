/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that destroying a resource does not wait for queued work, and that the work still finds its memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <apitest.h>
#include <stdio.h>
#include <stdlib.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <d3dkmthk.h>

/* Only a failing run waits this long; it lets a blocked call finish. */
#define GUARD_MS 2000
#define CHILD_MS 30000
#define SIZE 256
#define TEXTURES 16

struct Gpu
{
    ID3D11Device5 *Device;
    ID3D11DeviceContext4 *Context;
};

struct Gate
{
    Gpu Signaller;
    ID3D11Fence *Hold;
    ID3D11Fence *Opened;
    UINT64 Value;
    HANDLE Done;
};

struct Alias
{
    D3DKMT_HANDLE Device;
    D3DKMT_HANDLE Resource;
};

enum Method
{
    DestroyAlias,
    DestroyAlias2,
    DestroyAliasDevice,
    ReleaseTextures
};

static BOOL CreateGpu(Gpu *Out)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;

    Out->Device = NULL;
    Out->Context = NULL;
    if (FAILED(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context)))
        return FALSE;
    Device->QueryInterface(IID_ID3D11Device5, reinterpret_cast<void **>(&Out->Device));
    Context->QueryInterface(IID_ID3D11DeviceContext4, reinterpret_cast<void **>(&Out->Context));
    Context->Release();
    Device->Release();
    return Out->Device && Out->Context;
}

static void ReleaseGpu(Gpu *Object)
{
    if (Object->Context) Object->Context->Release();
    if (Object->Device) Object->Device->Release();
}

static D3DKMT_HANDLE OpenKernelAdapter(ID3D11Device5 *Device)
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
    return D3DKMTOpenAdapterFromLuid(&Open) == STATUS_SUCCESS ? Open.hAdapter : 0;
}

static HRESULT CreateTexture(Gpu *Object, DWORD Pixel, D3D11_USAGE Usage, UINT Misc, ID3D11Texture2D **Texture)
{
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, Usage,
                                  Usage == D3D11_USAGE_STAGING ? 0u : D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
                                  Usage == D3D11_USAGE_STAGING ? static_cast<UINT>(D3D11_CPU_ACCESS_READ) : 0u, Misc };
    D3D11_SUBRESOURCE_DATA Data = { malloc(SIZE * SIZE * 4), SIZE * 4, 0 };
    HRESULT Hr;

    if (!Data.pSysMem) return E_OUTOFMEMORY;
    for (UINT Index = 0; Index < SIZE * SIZE; ++Index)
        static_cast<DWORD *>(const_cast<void *>(Data.pSysMem))[Index] = Pixel;
    Hr = Object->Device->CreateTexture2D(&Desc, Usage == D3D11_USAGE_STAGING ? NULL : &Data, Texture);
    free(const_cast<void *>(Data.pSysMem));
    return Hr;
}

/* A second name for the texture on a device of its own, which never has any work. */
static NTSTATUS OpenAlias(D3DKMT_HANDLE Adapter, ID3D11Texture2D *Texture, Alias *Out)
{
    D3DKMT_QUERYRESOURCEINFO Info = {};
    D3DDDI_OPENALLOCATIONINFO *Allocations;
    D3DKMT_OPENRESOURCE Open = {};
    D3DKMT_CREATEDEVICE Create = {};
    IDXGIResource *Resource = NULL;
    HANDLE Shared = NULL;
    NTSTATUS Status;

    if (FAILED(Texture->QueryInterface(IID_IDXGIResource, reinterpret_cast<void **>(&Resource)))) return STATUS_UNSUCCESSFUL;
    Resource->GetSharedHandle(&Shared);
    Resource->Release();
    Create.hAdapter = Adapter;
    Status = D3DKMTCreateDevice(&Create);
    if (Status != STATUS_SUCCESS) return Status;
    Info.hDevice = Create.hDevice;
    Info.hGlobalShare = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(Shared));
    Status = D3DKMTQueryResourceInfo(&Info);
    if (Status != STATUS_SUCCESS) return Status;
    Allocations = static_cast<D3DDDI_OPENALLOCATIONINFO *>(calloc(Info.NumAllocations, sizeof(*Allocations)));
    Open.hDevice = Create.hDevice;
    Open.hGlobalShare = Info.hGlobalShare;
    Open.NumAllocations = Info.NumAllocations;
    Open.pOpenAllocationInfo = Allocations;
    Open.PrivateRuntimeDataSize = Info.PrivateRuntimeDataSize;
    Open.pPrivateRuntimeData = malloc(Info.PrivateRuntimeDataSize + 1);
    Open.ResourcePrivateDriverDataSize = Info.ResourcePrivateDriverDataSize;
    Open.pResourcePrivateDriverData = malloc(Info.ResourcePrivateDriverDataSize + 1);
    Open.TotalPrivateDriverDataBufferSize = Info.TotalPrivateDriverDataSize;
    Open.pTotalPrivateDriverDataBuffer = malloc(Info.TotalPrivateDriverDataSize + 1);
    Status = D3DKMTOpenResource(&Open);
    Out->Device = Create.hDevice;
    Out->Resource = Open.hResource;
    free(Open.pTotalPrivateDriverDataBuffer);
    free(Open.pResourcePrivateDriverData);
    free(Open.pPrivateRuntimeData);
    free(Allocations);
    return Status;
}

static void OpenGate(Gate *State)
{
    State->Signaller.Context->Signal(State->Opened, State->Value);
    State->Signaller.Context->Flush();
}

static DWORD WINAPI GuardThread(void *Parameter)
{
    Gate *State = static_cast<Gate *>(Parameter);

    if (WaitForSingleObject(State->Done, GUARD_MS) == WAIT_TIMEOUT) OpenGate(State);
    return 0;
}

static void DestroyDevice(D3DKMT_HANDLE Device, const char *Name)
{
    D3DKMT_DESTROYDEVICE Destroy = {};
    NTSTATUS Status;

    Destroy.hDevice = Device;
    Status = D3DKMTDestroyDevice(&Destroy);
    ok(Status == STATUS_SUCCESS, "%s: destroying the device: 0x%08lx\n", Name, Status);
}

static void TestDestroy(Gpu *Object, Gate *State, D3DKMT_HANDLE Adapter, Method How, const char *Name)
{
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    ID3D11Texture2D *Textures[TEXTURES] = {}, *Staging[TEXTURES] = {}, *Others[TEXTURES] = {};
    Alias Aliases[TEXTURES] = {};
    ID3D11Fence *Finished = NULL;
    HANDLE Read = CreateEventW(NULL, TRUE, FALSE, NULL), Thread;
    UINT Wrong = 0, Refused = 0;
    HRESULT Hr = S_OK;

    ++State->Value;
    ResetEvent(State->Done);
    for (UINT Index = 0; Index < TEXTURES; ++Index)
    {
        Hr = CreateTexture(Object, 0xff0000ff, D3D11_USAGE_DEFAULT, D3D11_RESOURCE_MISC_SHARED, &Textures[Index]);
        if (SUCCEEDED(Hr)) Hr = CreateTexture(Object, 0, D3D11_USAGE_STAGING, 0, &Staging[Index]);
        ok(Hr == S_OK, "%s: texture %u: %#lx\n", Name, Index, Hr);
        if (FAILED(Hr)) return;
        if (How != ReleaseTextures)
        {
            NTSTATUS Status = OpenAlias(Adapter, Textures[Index], &Aliases[Index]);
            ok(Status == STATUS_SUCCESS, "%s: opening texture %u: 0x%08lx\n", Name, Index, Status);
            if (Status != STATUS_SUCCESS) return;
        }
    }
    Hr = Object->Device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Finished));
    ok(Hr == S_OK, "%s: fence: %#lx\n", Name, Hr);
    if (FAILED(Hr)) return;
    Thread = CreateThread(NULL, 0, GuardThread, State, 0, NULL);
    ok(Thread != NULL, "%s: guard thread: %lu\n", Name, GetLastError());
    if (!Thread) return;

    Object->Context->Flush();
    Hr = Object->Context->Wait(State->Hold, State->Value);
    ok(Hr == S_OK, "%s: holding the queue: %#lx\n", Name, Hr);
    for (UINT Index = 0; Index < TEXTURES; ++Index)
    {
        ID3D11RenderTargetView *View = NULL;

        Hr = Object->Device->CreateRenderTargetView(Textures[Index], NULL, &View);
        ok(Hr == S_OK, "%s: view %u: %#lx\n", Name, Index, Hr);
        if (FAILED(Hr)) continue;
        Object->Context->ClearRenderTargetView(View, Green);
        Object->Context->CopyResource(Staging[Index], Textures[Index]);
        View->Release();
    }
    Object->Context->Signal(Finished, 1);
    Finished->SetEventOnCompletion(1, Read);
    Object->Context->Flush();

    if (State->Hold->GetCompletedValue() < State->Value)
    {
        for (UINT Index = 0; Index < TEXTURES; ++Index)
        {
            D3DKMT_DESTROYALLOCATION Destroy = {};
            D3DKMT_DESTROYALLOCATION2 Destroy2 = {};

            Destroy.hDevice = Destroy2.hDevice = Aliases[Index].Device;
            Destroy.hResource = Destroy2.hResource = Aliases[Index].Resource;
            if (How == DestroyAlias || How == DestroyAliasDevice) Refused += D3DKMTDestroyAllocation(&Destroy) != STATUS_SUCCESS;
            if (How == DestroyAlias2) Refused += D3DKMTDestroyAllocation2(&Destroy2) != STATUS_SUCCESS;
            if (How == DestroyAliasDevice) DestroyDevice(Aliases[Index].Device, Name);
            if (How == ReleaseTextures)
            {
                Textures[Index]->Release();
                Textures[Index] = NULL;
            }
        }
        if (How == ReleaseTextures) Object->Context->Flush();
        ok(!Refused, "%s: %u calls failed\n", Name, Refused);
        ok(State->Hold->GetCompletedValue() < State->Value, "%s: the call waited for the queued work\n", Name);
    }
    else skip("%s: drawing waited for the fence\n", Name);

    /* Memory that was given back too early would now hold these pictures. */
    for (UINT Index = 0; Index < TEXTURES; ++Index)
    {
        Hr = CreateTexture(&State->Signaller, 0xffff0000, D3D11_USAGE_DEFAULT, 0, &Others[Index]);
        ok(Hr == S_OK, "%s: other texture %u: %#lx\n", Name, Index, Hr);
    }
    State->Signaller.Context->Flush();
    SetEvent(State->Done);
    WaitForSingleObject(Thread, INFINITE);
    OpenGate(State);
    ok(WaitForSingleObject(Read, GUARD_MS) == WAIT_OBJECT_0, "%s: the queued work never ended\n", Name);
    for (UINT Index = 0; Index < TEXTURES; ++Index)
    {
        D3D11_MAPPED_SUBRESOURCE Mapped = {};

        Hr = Object->Context->Map(Staging[Index], 0, D3D11_MAP_READ, 0, &Mapped);
        ok(Hr == S_OK, "%s: reading picture %u: %#lx\n", Name, Index, Hr);
        if (FAILED(Hr)) continue;
        for (UINT Y = 0; Y < SIZE; ++Y)
            for (UINT X = 0; X < SIZE; ++X)
                Wrong += reinterpret_cast<DWORD *>(static_cast<BYTE *>(Mapped.pData) + Y * Mapped.RowPitch)[X] != 0xff00ff00;
        Object->Context->Unmap(Staging[Index], 0);
    }
    ok(!Wrong, "%s: %u pixels are not from the queued work\n", Name, Wrong);
    Hr = Object->Device->GetDeviceRemovedReason();
    ok(Hr == S_OK, "%s: device removed: %#lx\n", Name, Hr);

    for (UINT Index = 0; Index < TEXTURES; ++Index)
    {
        if (How == DestroyAlias || How == DestroyAlias2) DestroyDevice(Aliases[Index].Device, Name);
        if (Textures[Index]) Textures[Index]->Release();
        if (Staging[Index]) Staging[Index]->Release();
        if (Others[Index]) Others[Index]->Release();
    }
    Finished->Release();
    CloseHandle(Thread);
    CloseHandle(Read);
}

/* Leaves destroyed memory behind work that never runs. */
static UINT RunLeaver(BOOL Kill)
{
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    ID3D11RenderTargetView *View = NULL;
    D3DKMT_DESTROYALLOCATION Destroy = {};
    D3DKMT_DESTROYDEVICE DestroyDevice = {};
    ID3D11Texture2D *Texture = NULL;
    ID3D11Fence *Never = NULL;
    D3DKMT_HANDLE Adapter;
    Alias Opened[2] = {};
    Gpu Object;

    if (!CreateGpu(&Object)) return 1;
    Adapter = OpenKernelAdapter(Object.Device);
    if (!Adapter || FAILED(CreateTexture(&Object, 0, D3D11_USAGE_DEFAULT, D3D11_RESOURCE_MISC_SHARED, &Texture))) return 2;
    if (OpenAlias(Adapter, Texture, &Opened[0]) != STATUS_SUCCESS || OpenAlias(Adapter, Texture, &Opened[1]) != STATUS_SUCCESS) return 3;
    if (FAILED(Object.Device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Never)))) return 4;
    if (FAILED(Object.Device->CreateRenderTargetView(Texture, NULL, &View))) return 5;
    if (FAILED(Object.Context->Wait(Never, 1))) return 6;
    Object.Context->ClearRenderTargetView(View, Green);
    Object.Context->Flush();
    for (UINT Index = 0; Index < ARRAYSIZE(Opened); ++Index)
    {
        Destroy.hDevice = Opened[Index].Device;
        Destroy.hResource = Opened[Index].Resource;
        if (D3DKMTDestroyAllocation(&Destroy) != STATUS_SUCCESS) return 7;
    }
    DestroyDevice.hDevice = Opened[0].Device;
    if (D3DKMTDestroyDevice(&DestroyDevice) != STATUS_SUCCESS) return 8;
    if (Kill) TerminateProcess(GetCurrentProcess(), 42);
    return 42;
}

static void TestLeaver(BOOL Kill)
{
    const char *Name = Kill ? "terminated" : "exiting";
    PROCESS_INFORMATION Info = {};
    STARTUPINFOA Startup = { sizeof(Startup) };
    char Path[MAX_PATH], Command[MAX_PATH + 40];
    DWORD Code = 0;

    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" destroy_queued %d", Path, Kill);
    ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info), "%s: CreateProcess: %lu\n", Name, GetLastError());
    if (!Info.hProcess) return;
    ok(WaitForSingleObject(Info.hProcess, CHILD_MS) == WAIT_OBJECT_0, "%s: the process did not end\n", Name);
    GetExitCodeProcess(Info.hProcess, &Code);
    ok(Code == 42, "%s: the process ended with %lu\n", Name, Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(destroy_queued)
{
    D3DKMT_CLOSEADAPTER Close = {};
    HANDLE Shared = NULL;
    Gate State = {};
    Gpu Object;
    char **Argv;
    HRESULT Hr;

    if (winetest_get_mainargs(&Argv) >= 3) ExitProcess(RunLeaver(atoi(Argv[2])));
    if (!CreateGpu(&Object) || !CreateGpu(&State.Signaller))
    {
        skip("No device with fences\n");
        return;
    }
    State.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Close.hAdapter = OpenKernelAdapter(Object.Device);
    ok(Close.hAdapter != 0, "no kernel adapter\n");
    Hr = Object.Device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_ID3D11Fence, reinterpret_cast<void **>(&State.Hold));
    if (SUCCEEDED(Hr)) Hr = State.Hold->CreateSharedHandle(NULL, GENERIC_ALL, NULL, &Shared);
    if (SUCCEEDED(Hr)) Hr = State.Signaller.Device->OpenSharedFence(Shared, IID_ID3D11Fence, reinterpret_cast<void **>(&State.Opened));
    ok(Hr == S_OK, "shared fence: %#lx\n", Hr);
    if (SUCCEEDED(Hr) && Close.hAdapter)
    {
        TestDestroy(&Object, &State, Close.hAdapter, DestroyAlias, "DestroyAllocation");
        TestDestroy(&Object, &State, Close.hAdapter, DestroyAlias2, "DestroyAllocation2");
        TestDestroy(&Object, &State, Close.hAdapter, DestroyAliasDevice, "DestroyDevice");
        TestDestroy(&Object, &State, Close.hAdapter, ReleaseTextures, "Release");
        TestLeaver(FALSE);
        TestLeaver(TRUE);
        TestDestroy(&Object, &State, Close.hAdapter, DestroyAlias2, "after the other processes");
    }
    if (Close.hAdapter) D3DKMTCloseAdapter(&Close);
    if (State.Opened) State.Opened->Release();
    if (State.Hold) State.Hold->Release();
    if (Shared) CloseHandle(Shared);
    CloseHandle(State.Done);
    ReleaseGpu(&State.Signaller);
    ReleaseGpu(&Object);
}
