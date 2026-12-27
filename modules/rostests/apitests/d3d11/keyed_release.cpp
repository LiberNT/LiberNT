/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that releasing a keyed mutex does not wait for the GPU and still orders the next owner after it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <stdlib.h>
#include <initguid.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>

/* Only a failing run waits this long; it lets a blocked call finish. */
#define GUARD_MS 10000
#define SIZE 64

struct Gpu
{
    ID3D11Device5 *Device;
    ID3D11DeviceContext4 *Context;
};

static BOOL CreateGpu(Gpu *Out)
{
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;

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

static HRESULT OpenTexture(Gpu *Object, HANDLE Shared, BOOL Nt, ID3D11Texture2D **Texture, IDXGIKeyedMutex **Mutex)
{
    HRESULT Hr = Nt ? Object->Device->OpenSharedResource1(Shared, IID_ID3D11Texture2D, reinterpret_cast<void **>(Texture))
                    : Object->Device->OpenSharedResource(Shared, IID_ID3D11Texture2D, reinterpret_cast<void **>(Texture));

    return SUCCEEDED(Hr) ? (*Texture)->QueryInterface(IID_IDXGIKeyedMutex, reinterpret_cast<void **>(Mutex)) : Hr;
}

static HRESULT Fill(Gpu *Object, ID3D11Texture2D *Texture, const FLOAT *Color)
{
    ID3D11RenderTargetView *View = NULL;
    HRESULT Hr = Object->Device->CreateRenderTargetView(Texture, NULL, &View);

    if (FAILED(Hr)) return Hr;
    Object->Context->ClearRenderTargetView(View, Color);
    View->Release();
    return S_OK;
}

/* Queues a copy of the texture, and a fence that shows when the copy is done. */
static HRESULT QueueRead(Gpu *Object, ID3D11Texture2D *Texture, ID3D11Texture2D **Staging, HANDLE Done)
{
    ID3D11Fence *Fence = NULL;
    D3D11_TEXTURE2D_DESC Desc;
    HRESULT Hr;

    Texture->GetDesc(&Desc);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(Hr = Object->Device->CreateTexture2D(&Desc, NULL, Staging))) return Hr;
    if (FAILED(Hr = Object->Device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Fence))))
        return Hr;
    Object->Context->CopyResource(*Staging, Texture);
    if (SUCCEEDED(Hr = Object->Context->Signal(Fence, 1))) Hr = Fence->SetEventOnCompletion(1, Done);
    Object->Context->Flush();
    Fence->Release();
    return Hr;
}

static DWORD ReadPixel(Gpu *Object, ID3D11Texture2D *Staging)
{
    D3D11_MAPPED_SUBRESOURCE Mapped = {};
    DWORD Pixel = 0;

    if (SUCCEEDED(Object->Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped)))
    {
        Pixel = *static_cast<DWORD *>(Mapped.pData);
        Object->Context->Unmap(Staging, 0);
    }
    return Pixel;
}

static HRESULT CreateTexture(Gpu *Object, BOOL Nt, ID3D11Texture2D **Texture, IDXGIKeyedMutex **Mutex, HANDLE *Shared)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0,
                                  D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | (Nt ? D3D11_RESOURCE_MISC_SHARED_NTHANDLE : 0u) };
    IDXGIResource1 *Resource = NULL;
    HRESULT Hr;

    if (FAILED(Hr = Object->Device->CreateTexture2D(&Desc, NULL, Texture))) return Hr;
    if (FAILED(Hr = (*Texture)->QueryInterface(IID_IDXGIKeyedMutex, reinterpret_cast<void **>(Mutex)))) return Hr;
    if (FAILED(Hr = (*Texture)->QueryInterface(IID_IDXGIResource1, reinterpret_cast<void **>(&Resource)))) return Hr;
    Hr = Nt ? Resource->CreateSharedHandle(&Inherit, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL, Shared)
            : Resource->GetSharedHandle(Shared);
    Resource->Release();
    return Hr;
}

struct Guard
{
    Gpu Signaller;
    ID3D11Fence *Fence;
    HANDLE Done;
};

static DWORD WINAPI GuardThread(void *Parameter)
{
    Guard *State = static_cast<Guard *>(Parameter);

    WaitForSingleObject(State->Done, GUARD_MS);
    State->Signaller.Context->Signal(State->Fence, 1);
    State->Signaller.Context->Flush();
    return 0;
}

/* Returns whether the driver queues work behind a fence; some finish it within the call. */
static BOOL TestReleaseReturns(Gpu *Producer, Gpu *Consumer, BOOL Nt)
{
    static const FLOAT Green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    const char *Kind = Nt ? "NT handle" : "legacy handle";
    ID3D11Texture2D *Texture = NULL, *Opened = NULL, *Staging = NULL;
    IDXGIKeyedMutex *Mutex = NULL, *OpenedMutex = NULL;
    HANDLE Shared = NULL, FenceHandle = NULL, Thread, Read = CreateEventW(NULL, TRUE, FALSE, NULL);
    ID3D11Fence *Hold = NULL;
    Guard State = {};
    BOOL Queues;
    HRESULT Hr;

    State.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hr = CreateTexture(Producer, Nt, &Texture, &Mutex, &Shared);
    ok(Hr == S_OK, "%s: shared texture: %#lx\n", Kind, Hr);
    if (FAILED(Hr) || FAILED(Hr = OpenTexture(Consumer, Shared, Nt, &Opened, &OpenedMutex)))
    {
        ok(Hr == S_OK, "%s: opening the texture: %#lx\n", Kind, Hr);
        return FALSE;
    }
    Hr = Producer->Device->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_ID3D11Fence, reinterpret_cast<void **>(&Hold));
    if (SUCCEEDED(Hr)) Hr = Hold->CreateSharedHandle(NULL, GENERIC_ALL, NULL, &FenceHandle);
    if (SUCCEEDED(Hr) && !CreateGpu(&State.Signaller)) Hr = E_FAIL;
    if (SUCCEEDED(Hr))
        Hr = State.Signaller.Device->OpenSharedFence(FenceHandle, IID_ID3D11Fence, reinterpret_cast<void **>(&State.Fence));
    ok(Hr == S_OK, "%s: shared fence: %#lx\n", Kind, Hr);
    if (FAILED(Hr)) return FALSE;

    Hr = Mutex->AcquireSync(0, 0);
    ok(Hr == S_OK, "%s: AcquireSync(0): %#lx\n", Kind, Hr);
    Thread = CreateThread(NULL, 0, GuardThread, &State, 0, NULL);
    Hr = Producer->Context->Wait(Hold, 1);
    ok(Hr == S_OK, "%s: holding the queue: %#lx\n", Kind, Hr);
    Hr = Fill(Producer, Texture, Green);
    ok(Hr == S_OK, "%s: drawing: %#lx\n", Kind, Hr);
    Queues = Hold->GetCompletedValue() == 0;
    if (!Queues) skip("%s: drawing waited for the fence\n", Kind);

    Hr = Mutex->ReleaseSync(1);
    ok(Hr == S_OK, "%s: ReleaseSync(1): %#lx\n", Kind, Hr);
    if (Queues) ok(Hold->GetCompletedValue() == 0, "%s: ReleaseSync waited for the GPU\n", Kind);
    Hr = OpenedMutex->AcquireSync(1, GUARD_MS);
    ok(Hr == S_OK, "%s: AcquireSync(1): %#lx\n", Kind, Hr);
    if (Queues) ok(Hold->GetCompletedValue() == 0, "%s: AcquireSync waited for the GPU\n", Kind);
    Hr = QueueRead(Consumer, Opened, &Staging, Read);
    ok(Hr == S_OK, "%s: reading: %#lx\n", Kind, Hr);

    SetEvent(State.Done);
    WaitForSingleObject(Thread, INFINITE);
    ok(WaitForSingleObject(Read, GUARD_MS) == WAIT_OBJECT_0, "%s: the next owner never ran\n", Kind);
    if (WaitForSingleObject(Read, 0) == WAIT_OBJECT_0)
    {
        DWORD Pixel = ReadPixel(Consumer, Staging);
        ok(Pixel == 0xff00ff00, "%s: the next owner read 0x%08lx before the picture was finished\n", Kind, Pixel);
    }
    Hr = OpenedMutex->ReleaseSync(0);
    ok(Hr == S_OK, "%s: ReleaseSync(0): %#lx\n", Kind, Hr);
    Hr = Mutex->AcquireSync(0, GUARD_MS);
    ok(Hr == S_OK, "%s: AcquireSync(0) after the other device: %#lx\n", Kind, Hr);

    CloseHandle(Thread);
    CloseHandle(State.Done);
    CloseHandle(Read);
    CloseHandle(FenceHandle);
    if (Nt) CloseHandle(Shared);
    if (Staging) Staging->Release();
    State.Fence->Release();
    ReleaseGpu(&State.Signaller);
    Hold->Release();
    OpenedMutex->Release();
    Opened->Release();
    Mutex->Release();
    Texture->Release();
    return Queues;
}

static UINT RunReleaser(HANDLE Shared, BOOL Nt, HANDLE Released)
{
    static const FLOAT Red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    ID3D11Texture2D *Texture = NULL;
    IDXGIKeyedMutex *Mutex = NULL;
    ID3D11Fence *Never = NULL;
    Gpu Object;

    if (!CreateGpu(&Object)) return 2;
    if (FAILED(OpenTexture(&Object, Shared, Nt, &Texture, &Mutex))) return 3;
    if (Mutex->AcquireSync(0, GUARD_MS) != S_OK) return 4;
    if (FAILED(Object.Device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, reinterpret_cast<void **>(&Never)))) return 5;
    if (FAILED(Object.Context->Wait(Never, 1))) return 6;
    if (FAILED(Fill(&Object, Texture, Red))) return 7;
    if (Mutex->ReleaseSync(1) != S_OK) return 8;
    SetEvent(Released);
    Sleep(INFINITE);
    return 9;
}

static void TestReleaserKilled(Gpu *Owner, BOOL Nt)
{
    const char *Kind = Nt ? "NT handle" : "legacy handle";
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    HANDLE Shared = NULL, Released = CreateEventW(&Inherit, TRUE, FALSE, NULL), Read = CreateEventW(NULL, TRUE, FALSE, NULL);
    ID3D11Texture2D *Texture = NULL, *Staging = NULL;
    IDXGIKeyedMutex *Mutex = NULL;
    PROCESS_INFORMATION Info = {};
    STARTUPINFOA Startup = { sizeof(Startup) };
    char Path[MAX_PATH], Command[MAX_PATH + 100];
    HANDLE Waits[2];
    HRESULT Hr;
    DWORD Wait;

    Hr = CreateTexture(Owner, Nt, &Texture, &Mutex, &Shared);
    ok(Hr == S_OK, "%s: shared texture: %#lx\n", Kind, Hr);
    if (FAILED(Hr)) return;
    GetModuleFileNameA(NULL, Path, ARRAYSIZE(Path));
    sprintf(Command, "\"%s\" keyed_release %d %I64x %I64x", Path, Nt, static_cast<UINT64>(reinterpret_cast<ULONG_PTR>(Shared)),
            static_cast<UINT64>(reinterpret_cast<ULONG_PTR>(Released)));
    ok(CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Info), "%s: CreateProcess: %lu\n", Kind, GetLastError());
    if (!Info.hProcess) return;
    Waits[0] = Released;
    Waits[1] = Info.hProcess;
    Wait = WaitForMultipleObjects(2, Waits, FALSE, GUARD_MS);
    ok(Wait == WAIT_OBJECT_0, "%s: the other process did not release the mutex: %lu\n", Kind, Wait);
    TerminateProcess(Info.hProcess, 1);
    ok(WaitForSingleObject(Info.hProcess, GUARD_MS) == WAIT_OBJECT_0, "%s: the other process did not end\n", Kind);
    if (Wait == WAIT_OBJECT_0)
    {
        Hr = Mutex->AcquireSync(1, GUARD_MS);
        ok(Hr == S_OK, "%s: AcquireSync(1) after its releaser died: %#lx\n", Kind, Hr);
        Hr = QueueRead(Owner, Texture, &Staging, Read);
        ok(Hr == S_OK, "%s: reading: %#lx\n", Kind, Hr);
        ok(WaitForSingleObject(Read, GUARD_MS) == WAIT_OBJECT_0, "%s: the dead releaser still holds up the next owner\n", Kind);
        ok(Owner->Device->GetDeviceRemovedReason() == S_OK, "%s: device removed: %#lx\n", Kind, Owner->Device->GetDeviceRemovedReason());
    }
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    CloseHandle(Released);
    CloseHandle(Read);
    if (Nt) CloseHandle(Shared);
    if (Staging) Staging->Release();
    Mutex->Release();
    Texture->Release();
}

START_TEST(keyed_release)
{
    Gpu Producer = {}, Consumer = {};
    char **Argv;
    int Argc = winetest_get_mainargs(&Argv);

    if (Argc >= 5)
        ExitProcess(RunReleaser(reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(_strtoui64(Argv[3], NULL, 16))), atoi(Argv[2]),
                                reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(_strtoui64(Argv[4], NULL, 16)))));
    if (!CreateGpu(&Producer) || !CreateGpu(&Consumer))
    {
        skip("No device with fences\n");
        return;
    }
    for (int Nt = 0; Nt < 2; ++Nt)
    {
        if (TestReleaseReturns(&Producer, &Consumer, Nt))
            TestReleaserKilled(&Consumer, Nt);
    }
    ReleaseGpu(&Consumer);
    ReleaseGpu(&Producer);
}
