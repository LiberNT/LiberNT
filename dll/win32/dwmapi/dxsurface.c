/*
 * PROJECT:     LiberNT Desktop Window Manager API
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3DKMT shared redirection-surface management
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 *
 * The public ordinal contract matches Windows 7. The implementation creates
 * one shareable, linear D3DKMT resource per client window and registers its
 * global-share handle with win32k. The OpenGL callback may drop an immediate
 * present while the previous surface update is still owned by DWM; this keeps
 * rendering asynchronous without exposing a half-written surface.
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
/* This user-mode thunk needs the adapter-LUID API even when the default
 * driver headers are selected at WDDM 1.1 by the build. */
#if !defined(DXGKDDI_INTERFACE_VERSION) || DXGKDDI_INTERFACE_VERSION < 0xF003
#undef DXGKDDI_INTERFACE_VERSION
#define DXGKDDI_INTERFACE_VERSION 0xF003
#endif

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d3dkmthk.h>
#include <ndk/rtlfuncs.h>
#include <libernt/dwmframe.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(dwmapi);

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine);

#define DWM_DX_MAX_DEVICES 8
#define DWM_DX_MAX_SURFACES 128
#define DWM_DX_GPU_BUFFERS 2

typedef struct _DWM_DX_DEVICE
{
    LUID Luid;
    D3DKMT_HANDLE hAdapter;
    D3DKMT_HANDLE hDevice;
    BOOL NoOsSurface;
    ID3D11Device *GpuDevice;
} DWM_DX_DEVICE;

typedef struct _DWM_DX_SURFACE
{
    HWND Window;
    ULONG DeviceIndex;
    ULONG Width;
    ULONG Height;
    D3DKMT_HANDLE hResource;
    D3DKMT_HANDLE hAllocation;
    D3DKMT_HANDLE hGlobalShare;
    HANDLE ReadyEvent;
    ULONG Generation;
    DWM_DX_SHARED_SURFACE_INFO Info;
} DWM_DX_SURFACE;

typedef struct _DWM_DX_GPU_SURFACE
{
    HWND Window;
    ULONG DeviceIndex;
    ULONG Width;
    ULONG Height;
    ULONG SourceX;
    ULONG SourceY;
    ULONG SourceWidth;
    ULONG SourceHeight;
    ULONG Current;
    BOOL Ready;
    BOOL Pending;
    HRESULT CreateResult;
    ID3D11Texture2D *Texture[DWM_DX_GPU_BUFFERS];
    HANDLE SharedSurface[DWM_DX_GPU_BUFFERS];
    HANDLE ReleaseEvent[DWM_DX_GPU_BUFFERS];
} DWM_DX_GPU_SURFACE;

typedef struct _DWM_DX_GPU_RETIRED_BUFFER
{
    ID3D11Texture2D *Texture;
    HANDLE ReleaseEvent;
} DWM_DX_GPU_RETIRED_BUFFER;

typedef HRESULT (WINAPI *PFN_ROS_D3D11_CREATE_DEVICE_FOR_LUID)(const LUID *, UINT, ID3D11Device **);

static INIT_ONCE g_DxInitOnce = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_DxLock;
static DWM_DX_DEVICE g_DxDevices[DWM_DX_MAX_DEVICES];
static DWM_DX_SURFACE g_DxSurfaces[DWM_DX_MAX_SURFACES];
static DWM_DX_GPU_SURFACE g_DxGpuSurfaces[DWM_DX_MAX_SURFACES];
static DWM_DX_GPU_RETIRED_BUFFER g_DxRetiredGpuBuffers[DWM_DX_MAX_SURFACES * DWM_DX_GPU_BUFFERS];
static HMODULE g_D3d11Module;
static HANDLE g_DxGpuWorkEvent;
static LONG g_DxFailureLogged;

static VOID
DwmDxReportFailure(const char *Stage, NTSTATUS Status)
{
    if (InterlockedCompareExchange(&g_DxFailureLogged, 1, 0) == 0)
    {
        ERR("DWM shared-surface operation failed at %s, status=%#lx, error=%lu\n",
            Stage, (ULONG)Status, RtlNtStatusToDosError(Status));
    }
}

static BOOL CALLBACK
DwmDxInitialize(PINIT_ONCE InitOnce, PVOID Parameter, PVOID *Context)
{
    UNREFERENCED_PARAMETER(InitOnce);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);
    InitializeCriticalSection(&g_DxLock);
    return TRUE;
}

static BOOL
DwmDxLuidEqual(const LUID *Left, const LUID *Right)
{
    return Left->LowPart == Right->LowPart &&
           Left->HighPart == Right->HighPart;
}

static HRESULT
DwmDxStatusToHresult(NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return S_OK;
    return HRESULT_FROM_WIN32(RtlNtStatusToDosError(Status));
}

static VOID
DwmDxDestroySurface(DWM_DX_SURFACE *Surface)
{
    if (Surface->hResource != 0 &&
        Surface->DeviceIndex < DWM_DX_MAX_DEVICES &&
        g_DxDevices[Surface->DeviceIndex].hDevice != 0)
    {
        D3DKMT_DESTROYALLOCATION Destroy;

        RtlZeroMemory(&Destroy, sizeof(Destroy));
        Destroy.hDevice = g_DxDevices[Surface->DeviceIndex].hDevice;
        Destroy.hResource = Surface->hResource;
        (void)D3DKMTDestroyAllocation(&Destroy);
    }
    if (Surface->ReadyEvent != NULL)
        CloseHandle(Surface->ReadyEvent);
    RtlZeroMemory(Surface, sizeof(*Surface));
}

static NTSTATUS
DwmDxGetDevice(const LUID *Luid, ULONG *DeviceIndex)
{
    D3DKMT_OPENADAPTERFROMLUID OpenAdapter;
    D3DKMT_CREATEDEVICE CreateDevice;
    ULONG Index, FreeIndex = DWM_DX_MAX_DEVICES;
    NTSTATUS Status;

    for (Index = 0; Index < DWM_DX_MAX_DEVICES; ++Index)
    {
        if (g_DxDevices[Index].hDevice != 0 &&
            DwmDxLuidEqual(&g_DxDevices[Index].Luid, Luid))
        {
            *DeviceIndex = Index;
            return STATUS_SUCCESS;
        }
        if (g_DxDevices[Index].hDevice == 0 &&
            FreeIndex == DWM_DX_MAX_DEVICES)
        {
            FreeIndex = Index;
        }
    }
    if (FreeIndex == DWM_DX_MAX_DEVICES)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(&OpenAdapter, sizeof(OpenAdapter));
    /* A producer can render on a different adapter from the desktop owner.
     * Open its requested device directly; DISPLAY1 identifies the scanout,
     * not necessarily the adapter backing this shared surface. */
    OpenAdapter.AdapterLuid = *Luid;
    Status = D3DKMTOpenAdapterFromLuid(&OpenAdapter);
    if (!NT_SUCCESS(Status) || OpenAdapter.hAdapter == 0)
    {
        DwmDxReportFailure("open_adapter",
                           NT_SUCCESS(Status) ? STATUS_NOT_FOUND : Status);
        return NT_SUCCESS(Status) ? STATUS_NOT_FOUND : Status;
    }
    RtlZeroMemory(&CreateDevice, sizeof(CreateDevice));
    CreateDevice.hAdapter = OpenAdapter.hAdapter;
    Status = D3DKMTCreateDevice(&CreateDevice);
    if (!NT_SUCCESS(Status) || CreateDevice.hDevice == 0)
    {
        D3DKMT_CLOSEADAPTER CloseAdapter;

        RtlZeroMemory(&CloseAdapter, sizeof(CloseAdapter));
        CloseAdapter.hAdapter = OpenAdapter.hAdapter;
        (void)D3DKMTCloseAdapter(&CloseAdapter);
        DwmDxReportFailure("create_device",
                           NT_SUCCESS(Status) ?
                               STATUS_INVALID_DEVICE_STATE : Status);
        return NT_SUCCESS(Status) ? STATUS_INVALID_DEVICE_STATE : Status;
    }

    g_DxDevices[FreeIndex].Luid = *Luid;
    g_DxDevices[FreeIndex].hAdapter = OpenAdapter.hAdapter;
    g_DxDevices[FreeIndex].hDevice = CreateDevice.hDevice;
    {
        D3DKMT_QUERYADAPTERINFO QueryType;
        D3DKMT_ADAPTERTYPE AdapterType;

        RtlZeroMemory(&QueryType, sizeof(QueryType));
        RtlZeroMemory(&AdapterType, sizeof(AdapterType));
        QueryType.hAdapter = OpenAdapter.hAdapter;
        QueryType.Type = KMTQAITYPE_ADAPTERTYPE;
        QueryType.pPrivateDriverData = &AdapterType;
        QueryType.PrivateDriverDataSize = sizeof(AdapterType);
        if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&QueryType)) && !AdapterType.DisplaySupported)
            g_DxDevices[FreeIndex].NoOsSurface = TRUE;
    }
    *DeviceIndex = FreeIndex;
    return STATUS_SUCCESS;
}

static HRESULT
DwmDxGetGpuDevice(ULONG DeviceIndex, ID3D11Device **Device)
{
    PFN_ROS_D3D11_CREATE_DEVICE_FOR_LUID CreateDevice;
    HRESULT Result;

    *Device = g_DxDevices[DeviceIndex].GpuDevice;
    if (*Device != NULL)
        return S_OK;
    if (g_D3d11Module == NULL)
        g_D3d11Module = LoadLibraryW(L"d3d11.dll");
    if (g_D3d11Module == NULL)
        return HRESULT_FROM_WIN32(GetLastError());
    CreateDevice = (PFN_ROS_D3D11_CREATE_DEVICE_FOR_LUID)
        GetProcAddress(g_D3d11Module, "RosD3D11CreateDeviceForAdapterLuid");
    if (CreateDevice == NULL)
        return E_NOINTERFACE;
    Result = CreateDevice(&g_DxDevices[DeviceIndex].Luid, 0, &g_DxDevices[DeviceIndex].GpuDevice);
    if (FAILED(Result))
        return Result;
    *Device = g_DxDevices[DeviceIndex].GpuDevice;
    return S_OK;
}

static VOID
DwmDxDestroyGpuSurface(DWM_DX_GPU_SURFACE *Surface)
{
    ULONG Index;

    for (Index = 0; Index < DWM_DX_GPU_BUFFERS; ++Index)
    {
        if (Surface->Texture[Index] != NULL)
            ID3D11Texture2D_Release(Surface->Texture[Index]);
        if (Surface->ReleaseEvent[Index] != NULL)
            CloseHandle(Surface->ReleaseEvent[Index]);
    }
    RtlZeroMemory(Surface, sizeof(*Surface));
}

static BOOL
DwmDxGpuBufferReleased(const DWM_DX_GPU_SURFACE *Surface, ULONG Index)
{
    return WaitForSingleObject(Surface->ReleaseEvent[Index], 0) != WAIT_TIMEOUT;
}

static VOID
DwmDxReapRetiredGpuBuffers(VOID)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(g_DxRetiredGpuBuffers); ++Index)
    {
        DWM_DX_GPU_RETIRED_BUFFER *Retired = &g_DxRetiredGpuBuffers[Index];

        if (Retired->Texture == NULL)
            continue;
        if (Retired->ReleaseEvent == NULL ||
            WaitForSingleObject(Retired->ReleaseEvent, 0) != WAIT_TIMEOUT)
        {
            ID3D11Texture2D_Release(Retired->Texture);
            if (Retired->ReleaseEvent != NULL)
                CloseHandle(Retired->ReleaseEvent);
            RtlZeroMemory(Retired, sizeof(*Retired));
        }
    }
}

static BOOL
DwmDxRetireGpuSurface(DWM_DX_GPU_SURFACE *Surface)
{
    ULONG FreeSlots[DWM_DX_GPU_BUFFERS];
    BOOL Retire[DWM_DX_GPU_BUFFERS];
    ULONG Needed = 0, Placed = 0, Slot = 0, Index;

    for (Index = 0; Index < DWM_DX_GPU_BUFFERS; ++Index)
    {
        Retire[Index] = Surface->Texture[Index] != NULL &&
                        Surface->ReleaseEvent[Index] != NULL &&
                        !DwmDxGpuBufferReleased(Surface, Index);
        if (Retire[Index])
        {
            BOOL Found = FALSE;

            for (; Slot < ARRAYSIZE(g_DxRetiredGpuBuffers); ++Slot)
            {
                if (g_DxRetiredGpuBuffers[Slot].Texture == NULL)
                {
                    FreeSlots[Needed++] = Slot++;
                    Found = TRUE;
                    break;
                }
            }
            if (!Found)
                return FALSE;
        }
    }

    for (Index = 0; Index < DWM_DX_GPU_BUFFERS; ++Index)
    {
        if (Retire[Index])
        {
            DWM_DX_GPU_RETIRED_BUFFER *Retired =
                &g_DxRetiredGpuBuffers[FreeSlots[Placed++]];

            Retired->Texture = Surface->Texture[Index];
            Retired->ReleaseEvent = Surface->ReleaseEvent[Index];
            Surface->Texture[Index] = NULL;
            Surface->ReleaseEvent[Index] = NULL;
        }
    }

    DwmDxDestroyGpuSurface(Surface);
    return TRUE;
}

static HRESULT
DwmDxCreateGpuBuffers(ULONG DeviceIndex,
                      ULONG Width,
                      ULONG Height,
                      DWM_DX_GPU_SURFACE *Buffers)
{
    D3D11_TEXTURE2D_DESC Desc;
    IDXGIResource *Resource;
    ID3D11Device *Device;
    ULONG Index;
    HRESULT Result;

    Result = DwmDxGetGpuDevice(DeviceIndex, &Device);
    if (FAILED(Result))
        return Result;

    RtlZeroMemory(&Desc, sizeof(Desc));
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.MipLevels = 1;
    Desc.ArraySize = 1;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    for (Index = 0; Index < DWM_DX_GPU_BUFFERS && SUCCEEDED(Result); ++Index)
    {
        Result = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Buffers->Texture[Index]);
        if (SUCCEEDED(Result))
            Result = ID3D11Texture2D_QueryInterface(Buffers->Texture[Index], &IID_IDXGIResource, (void **)&Resource);
        if (SUCCEEDED(Result))
        {
            Result = IDXGIResource_GetSharedHandle(Resource, &Buffers->SharedSurface[Index]);
            IDXGIResource_Release(Resource);
        }
        if (SUCCEEDED(Result))
        {
            Buffers->ReleaseEvent[Index] = CreateEventW(NULL, TRUE, TRUE, NULL);
            if (Buffers->ReleaseEvent[Index] == NULL)
                Result = HRESULT_FROM_WIN32(GetLastError());
        }
    }
    if (FAILED(Result))
        DwmDxDestroyGpuSurface(Buffers);
    return Result;
}

static DWORD WINAPI
DwmDxGpuWorker(PVOID Parameter)
{
    DWM_DX_GPU_SURFACE Buffers;
    DWM_DX_GPU_SURFACE *Surface;
    HWND Window;
    ULONG DeviceIndex, Width, Height, Index, Buffer;
    HRESULT Result;

    UNREFERENCED_PARAMETER(Parameter);
    for (;;)
    {
        WaitForSingleObject(g_DxGpuWorkEvent, INFINITE);
        for (;;)
        {
            EnterCriticalSection(&g_DxLock);
            for (Index = 0; Index < DWM_DX_MAX_SURFACES && !g_DxGpuSurfaces[Index].Pending; ++Index)
                ;
            if (Index == DWM_DX_MAX_SURFACES)
            {
                LeaveCriticalSection(&g_DxLock);
                break;
            }
            Window = g_DxGpuSurfaces[Index].Window;
            DeviceIndex = g_DxGpuSurfaces[Index].DeviceIndex;
            Width = g_DxGpuSurfaces[Index].Width;
            Height = g_DxGpuSurfaces[Index].Height;
            LeaveCriticalSection(&g_DxLock);

            RtlZeroMemory(&Buffers, sizeof(Buffers));
            Result = DwmDxCreateGpuBuffers(DeviceIndex, Width, Height, &Buffers);

            EnterCriticalSection(&g_DxLock);
            Surface = &g_DxGpuSurfaces[Index];
            if (Surface->Pending && Surface->Window == Window &&
                Surface->DeviceIndex == DeviceIndex &&
                Surface->Width == Width && Surface->Height == Height)
            {
                for (Buffer = 0; Buffer < DWM_DX_GPU_BUFFERS; ++Buffer)
                {
                    Surface->Texture[Buffer] = Buffers.Texture[Buffer];
                    Surface->SharedSurface[Buffer] = Buffers.SharedSurface[Buffer];
                    Surface->ReleaseEvent[Buffer] = Buffers.ReleaseEvent[Buffer];
                }
                Surface->Current = DWM_DX_GPU_BUFFERS - 1;
                Surface->CreateResult = Result;
                Surface->Ready = SUCCEEDED(Result);
                Surface->Pending = FALSE;
            }
            else if (SUCCEEDED(Result))
            {
                DwmDxDestroyGpuSurface(&Buffers);
            }
            LeaveCriticalSection(&g_DxLock);
        }
    }

    return 0;
}

static HRESULT
DwmDxQueueGpuSurface(DWM_DX_GPU_SURFACE *Surface,
                     HWND Window,
                     ULONG DeviceIndex,
                     ULONG Width,
                     ULONG Height,
                     ULONG SourceX,
                     ULONG SourceY,
                     ULONG SourceWidth,
                     ULONG SourceHeight)
{
    HANDLE Thread;

    if (g_DxGpuWorkEvent == NULL)
    {
        g_DxGpuWorkEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (g_DxGpuWorkEvent == NULL)
            return HRESULT_FROM_WIN32(GetLastError());
        Thread = CreateThread(NULL, 0, DwmDxGpuWorker, NULL, 0, NULL);
        if (Thread == NULL)
        {
            CloseHandle(g_DxGpuWorkEvent);
            g_DxGpuWorkEvent = NULL;
            return HRESULT_FROM_WIN32(GetLastError());
        }
        CloseHandle(Thread);
    }
    DwmDxDestroyGpuSurface(Surface);
    Surface->Window = Window;
    Surface->DeviceIndex = DeviceIndex;
    Surface->Width = Width;
    Surface->Height = Height;
    Surface->SourceX = SourceX;
    Surface->SourceY = SourceY;
    Surface->SourceWidth = SourceWidth;
    Surface->SourceHeight = SourceHeight;
    Surface->Pending = TRUE;
    SetEvent(g_DxGpuWorkEvent);
    return E_PENDING;
}

static NTSTATUS
DwmDxRegisterSurface(HWND Window,
                     const LUID *Luid,
                     DWM_DX_SURFACE *Surface,
                     ULONG Width,
                     ULONG Height)
{
    DWM_DX_SHARED_SURFACE_INFO RuntimeInfo;
    DWM_DX_SURFACE_EXCHANGE Exchange;
    D3DKMT_CREATEALLOCATION Create;
    D3DDDI_ALLOCATIONINFO Allocation;
    D3DKMT_QUERYRESOURCEINFO Query;
    UINT Dimensions[3];
    ULONG DeviceIndex;
    HANDLE ReadyEvent;
    NTSTATUS Status;

    Status = DwmDxGetDevice(Luid, &DeviceIndex);
    if (!NT_SUCCESS(Status))
        return Status;
    if (g_DxDevices[DeviceIndex].NoOsSurface)
        return STATUS_NOT_SUPPORTED;

    RtlZeroMemory(&RuntimeInfo, sizeof(RuntimeInfo));
    RuntimeInfo.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    RuntimeInfo.Version = DWM_DX_SURFACE_INFO_VERSION;
    RuntimeInfo.Width = Width;
    RuntimeInfo.Height = Height;
    RuntimeInfo.Pitch = Width * sizeof(ULONG);
    RuntimeInfo.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;

    Dimensions[0] = Width;
    Dimensions[1] = Height;
    Dimensions[2] = 32;

    RtlZeroMemory(&Allocation, sizeof(Allocation));
    Allocation.pPrivateDriverData = Dimensions;
    Allocation.PrivateDriverDataSize = sizeof(Dimensions);

    RtlZeroMemory(&Create, sizeof(Create));
    Create.hDevice = g_DxDevices[DeviceIndex].hDevice;
    Create.pPrivateRuntimeData = &RuntimeInfo;
    Create.PrivateRuntimeDataSize = sizeof(RuntimeInfo);
    Create.NumAllocations = 1;
    Create.pAllocationInfo = &Allocation;
    Create.Flags.CreateResource = 1;
    Create.Flags.CreateShared = 1;
    Status = D3DKMTCreateAllocation(&Create);
    if (!NT_SUCCESS(Status))
    {
        DwmDxReportFailure("create_allocation", Status);
        if (Status == STATUS_INVALID_PARAMETER || Status == STATUS_NOT_SUPPORTED)
        {
            g_DxDevices[DeviceIndex].NoOsSurface = TRUE;
            Status = STATUS_NOT_SUPPORTED;
        }
        return Status;
    }
    if (Create.hResource == 0 || Create.hGlobalShare == 0 ||
        Allocation.hAllocation == 0)
    {
        D3DKMT_DESTROYALLOCATION Destroy;

        RtlZeroMemory(&Destroy, sizeof(Destroy));
        Destroy.hDevice = g_DxDevices[DeviceIndex].hDevice;
        Destroy.hResource = Create.hResource;
        if (Create.hResource != 0)
            (void)D3DKMTDestroyAllocation(&Destroy);
        DwmDxReportFailure("create_allocation_contract",
                           STATUS_INVALID_DEVICE_STATE);
        return STATUS_INVALID_DEVICE_STATE;
    }

    /* The standard-allocation DDI is allowed to choose its CPU-visible pitch.
     * Query the resource metadata produced by dxgkrnl instead of retaining the
     * tightly packed request as if it were an adapter result. */
    RtlZeroMemory(&RuntimeInfo, sizeof(RuntimeInfo));
    RtlZeroMemory(&Query, sizeof(Query));
    Query.hDevice = g_DxDevices[DeviceIndex].hDevice;
    Query.hGlobalShare = Create.hGlobalShare;
    Query.pPrivateRuntimeData = &RuntimeInfo;
    Query.PrivateRuntimeDataSize = sizeof(RuntimeInfo);
    Status = D3DKMTQueryResourceInfo(&Query);
    if (!NT_SUCCESS(Status) ||
        Query.NumAllocations != 1 ||
        Query.PrivateRuntimeDataSize != sizeof(RuntimeInfo) ||
        RuntimeInfo.Magic != DWM_DX_SURFACE_INFO_MAGIC ||
        RuntimeInfo.Version != DWM_DX_SURFACE_INFO_VERSION ||
        RuntimeInfo.Width != Width || RuntimeInfo.Height != Height ||
        RuntimeInfo.Pitch < Width * sizeof(ULONG) ||
        RuntimeInfo.Format != DWM_DX_FORMAT_B8G8R8A8_UNORM)
    {
        D3DKMT_DESTROYALLOCATION Destroy;

        RtlZeroMemory(&Destroy, sizeof(Destroy));
        Destroy.hDevice = g_DxDevices[DeviceIndex].hDevice;
        Destroy.hResource = Create.hResource;
        (void)D3DKMTDestroyAllocation(&Destroy);
        if (NT_SUCCESS(Status))
            Status = STATUS_INVALID_DEVICE_STATE;
        DwmDxReportFailure("query_allocation", Status);
        return Status;
    }

    ReadyEvent = CreateEventW(NULL, TRUE, TRUE, NULL);
    if (ReadyEvent == NULL)
    {
        D3DKMT_DESTROYALLOCATION Destroy;

        RtlZeroMemory(&Destroy, sizeof(Destroy));
        Destroy.hDevice = g_DxDevices[DeviceIndex].hDevice;
        Destroy.hResource = Create.hResource;
        (void)D3DKMTDestroyAllocation(&Destroy);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_REGISTER;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.AdapterLuid = *Luid;
    Exchange.GlobalShare = Create.hGlobalShare;
    Exchange.Info = RuntimeInfo;
    Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)ReadyEvent;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    if (!NT_SUCCESS(Status))
    {
        D3DKMT_DESTROYALLOCATION Destroy;

        RtlZeroMemory(&Destroy, sizeof(Destroy));
        Destroy.hDevice = g_DxDevices[DeviceIndex].hDevice;
        Destroy.hResource = Create.hResource;
        (void)D3DKMTDestroyAllocation(&Destroy);
        CloseHandle(ReadyEvent);
        DwmDxReportFailure("register", Status);
        return Status;
    }

    Surface->Window = Window;
    Surface->DeviceIndex = DeviceIndex;
    Surface->Width = Width;
    Surface->Height = Height;
    Surface->hResource = Create.hResource;
    Surface->hAllocation = Allocation.hAllocation;
    Surface->hGlobalShare = Create.hGlobalShare;
    Surface->ReadyEvent = ReadyEvent;
    Surface->Generation = Exchange.Generation;
    Surface->Info = RuntimeInfo;
    return STATUS_SUCCESS;
}

static NTSTATUS
DwmDxReregisterSurface(DWM_DX_SURFACE *Surface)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    NTSTATUS Status;

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_REGISTER;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Surface->Window;
    Exchange.AdapterLuid = g_DxDevices[Surface->DeviceIndex].Luid;
    Exchange.GlobalShare = Surface->hGlobalShare;
    Exchange.Info = Surface->Info;
    Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)Surface->ReadyEvent;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    if (NT_SUCCESS(Status))
        Surface->Generation = Exchange.Generation;
    return Status;
}

static NTSTATUS
DwmDxIssueSurface(const DWM_DX_SURFACE *Surface,
                  const LUID *Luid,
                  ULONGLONG *UpdateId)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    NTSTATUS Status;

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_ISSUE;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Surface->Window;
    Exchange.AdapterLuid = *Luid;
    Exchange.GlobalShare = Surface->hGlobalShare;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    if (NT_SUCCESS(Status))
        *UpdateId = Exchange.UpdateId;
    return Status;
}

static VOID
DwmDxCancelGdiSurface(HWND Window, ULONGLONG UpdateId)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_CANCEL_GDI;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.UpdateId = UpdateId;
    (void)NtUserCallOneParam((DWORD_PTR)&Exchange, DWM_ROUTINE_DXSURFACE);
}

static NTSTATUS
DwmDxIssueGdiSurface(HWND Window,
                     const LUID *Luid,
                     UINT *Format,
                     HANDLE *SharedSurface,
                     ULONGLONG *UpdateId)
{
    DWM_DX_SHARED_SURFACE_INFO RuntimeInfo;
    DWM_DX_SURFACE_EXCHANGE Exchange;
    D3DKMT_QUERYRESOURCEINFO Query;
    ULONG DeviceIndex;
    NTSTATUS Status;

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_ISSUE_GDI;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = DwmDxGetDevice(Luid, &DeviceIndex);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(&RuntimeInfo, sizeof(RuntimeInfo));
        RtlZeroMemory(&Query, sizeof(Query));
        Query.hDevice = g_DxDevices[DeviceIndex].hDevice;
        Query.hGlobalShare = Exchange.GlobalShare;
        Query.pPrivateRuntimeData = &RuntimeInfo;
        Query.PrivateRuntimeDataSize = sizeof(RuntimeInfo);
        Status = D3DKMTQueryResourceInfo(&Query);
        if (NT_SUCCESS(Status) &&
            (Query.NumAllocations != 1 ||
             Query.PrivateRuntimeDataSize != sizeof(RuntimeInfo) ||
             !RtlEqualMemory(&RuntimeInfo,
                             &Exchange.Info,
                             sizeof(RuntimeInfo))))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        DwmDxCancelGdiSurface(Window, Exchange.UpdateId);
        return Status;
    }

    *Format = D3DDDIFMT_A8R8G8B8;
    *SharedSurface = (HANDLE)(ULONG_PTR)Exchange.GlobalShare;
    *UpdateId = Exchange.UpdateId;
    return STATUS_SUCCESS;
}

static VOID
DwmDxCloseAdapter(D3DKMT_HANDLE Adapter)
{
    D3DKMT_CLOSEADAPTER CloseAdapter;

    if (Adapter == 0)
        return;
    RtlZeroMemory(&CloseAdapter, sizeof(CloseAdapter));
    CloseAdapter.hAdapter = Adapter;
    (void)D3DKMTCloseAdapter(&CloseAdapter);
}

static NTSTATUS
DwmDxAdapterLuidForWindow(HWND Window, LUID *AdapterLuid)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME OpenDisplayAdapter;
    D3DKMT_OPENADAPTERFROMHDC OpenAdapter;
    MONITORINFOEXW MonitorInfo;
    HMONITOR Monitor;
    NTSTATUS Status = STATUS_NOT_FOUND;
    HDC WindowDc;

    AdapterLuid->LowPart = 0;
    AdapterLuid->HighPart = 0;
    Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
    if (Monitor != NULL)
    {
        RtlZeroMemory(&MonitorInfo, sizeof(MonitorInfo));
        MonitorInfo.cbSize = sizeof(MonitorInfo);
        if (GetMonitorInfoW(Monitor, (MONITORINFO *)&MonitorInfo) &&
            MonitorInfo.szDevice[0] != UNICODE_NULL)
        {
            RtlZeroMemory(&OpenDisplayAdapter, sizeof(OpenDisplayAdapter));
            lstrcpynW(OpenDisplayAdapter.DeviceName, MonitorInfo.szDevice,
                      ARRAYSIZE(OpenDisplayAdapter.DeviceName));
            Status = D3DKMTOpenAdapterFromGdiDisplayName(&OpenDisplayAdapter);
            if (NT_SUCCESS(Status) && OpenDisplayAdapter.hAdapter != 0)
            {
                *AdapterLuid = OpenDisplayAdapter.AdapterLuid;
                DwmDxCloseAdapter(OpenDisplayAdapter.hAdapter);
                return STATUS_SUCCESS;
            }
        }
    }

    WindowDc = GetDC(Window);
    if (WindowDc == NULL)
        return NT_SUCCESS(Status) ? STATUS_INVALID_DEVICE_STATE : Status;
    RtlZeroMemory(&OpenAdapter, sizeof(OpenAdapter));
    OpenAdapter.hDc = WindowDc;
    Status = D3DKMTOpenAdapterFromHdc(&OpenAdapter);
    ReleaseDC(Window, WindowDc);
    if (!NT_SUCCESS(Status) || OpenAdapter.hAdapter == 0)
        return NT_SUCCESS(Status) ? STATUS_NOT_FOUND : Status;
    *AdapterLuid = OpenAdapter.AdapterLuid;
    DwmDxCloseAdapter(OpenAdapter.hAdapter);
    return STATUS_SUCCESS;
}

static HRESULT
DwmDxPrepareSurface(HWND Window,
                    const LUID *AdapterLuid,
                    ULONG Width,
                    ULONG Height,
                    DWM_DX_SURFACE **ResultSurface,
                    BOOL *Registered)
{
    DWM_DX_SURFACE NewSurface;
    DWM_DX_SURFACE *Surface = NULL, *FreeSurface = NULL;
    ULONG Index;
    NTSTATUS Status;

    *ResultSurface = NULL;
    *Registered = FALSE;
    for (Index = 0; Index < DWM_DX_MAX_SURFACES; ++Index)
    {
        if (g_DxSurfaces[Index].Window != NULL &&
            !IsWindow(g_DxSurfaces[Index].Window))
        {
            DwmDxDestroySurface(&g_DxSurfaces[Index]);
        }
        if (g_DxSurfaces[Index].Window == Window)
            Surface = &g_DxSurfaces[Index];
        if (g_DxSurfaces[Index].Window == NULL && FreeSurface == NULL)
            FreeSurface = &g_DxSurfaces[Index];
    }

    if (Surface != NULL)
    {
        DWM_DX_DEVICE *Device = &g_DxDevices[Surface->DeviceIndex];

        if (Surface->Width != Width || Surface->Height != Height ||
            !DwmDxLuidEqual(&Device->Luid, AdapterLuid))
        {
            if (Surface->ReadyEvent != NULL &&
                WaitForSingleObject(Surface->ReadyEvent, 0) == WAIT_TIMEOUT)
            {
                return S_FALSE;
            }
            FreeSurface = Surface;
            Surface = NULL;
        }
    }

    if (Surface == NULL)
    {
        if (FreeSurface == NULL)
            return E_OUTOFMEMORY;
        RtlZeroMemory(&NewSurface, sizeof(NewSurface));
        Status = DwmDxRegisterSurface(Window, AdapterLuid, &NewSurface,
                                      Width, Height);
        if (!NT_SUCCESS(Status))
            return DwmDxStatusToHresult(Status);
        DwmDxDestroySurface(FreeSurface);
        *FreeSurface = NewSurface;
        Surface = FreeSurface;
        *Registered = TRUE;
    }

    *ResultSurface = Surface;
    return S_OK;
}

static NTSTATUS
DwmDxIssueLinearSurface(DWM_DX_SURFACE *Surface,
                        const LUID *AdapterLuid,
                        ULONG Width,
                        ULONG Height,
                        BOOL Registered,
                        ULONGLONG *UpdateId)
{
    DWM_DX_SURFACE NewSurface;
    NTSTATUS Status;

    Status = DwmDxIssueSurface(Surface, AdapterLuid, UpdateId);
    if (Status == STATUS_INVALID_PARAMETER && !Registered &&
        NT_SUCCESS(DwmDxReregisterSurface(Surface)))
    {
        Status = DwmDxIssueSurface(Surface, AdapterLuid, UpdateId);
    }
    if (Status == STATUS_INVALID_PARAMETER && !Registered)
    {
        RtlZeroMemory(&NewSurface, sizeof(NewSurface));
        Status = DwmDxRegisterSurface(Surface->Window, AdapterLuid, &NewSurface,
                                      Width, Height);
        if (NT_SUCCESS(Status))
        {
            DwmDxDestroySurface(Surface);
            *Surface = NewSurface;
            Status = DwmDxIssueSurface(Surface, AdapterLuid, UpdateId);
        }
    }
    return Status;
}

HRESULT WINAPI
DwmpDxGetWindowSharedSurface(HWND Window,
                             LUID AdapterLuid,
                             HMONITOR Monitor,
                             DWORD Flags,
                             UINT *Format,
                             HANDLE *SharedSurface,
                             ULONGLONG *UpdateId)
{
    DWM_DX_SURFACE *Surface;
    RECT ClientRect;
    ULONG Width, Height;
    BOOL Registered;
    NTSTATUS Status;
    HRESULT Result;

    UNREFERENCED_PARAMETER(Monitor);

    if (Format == NULL || SharedSurface == NULL || UpdateId == NULL ||
        Window == NULL ||
        (Flags & ~(1u | DWM_DX_REDIRECTION_GDI_SURFACE)) != 0)
    {
        return E_INVALIDARG;
    }

    *Format = 0;
    *SharedSurface = NULL;
    *UpdateId = 0;
    if (!InitOnceExecuteOnce(&g_DxInitOnce, DwmDxInitialize, NULL, NULL))
        return E_FAIL;

    if ((Flags & DWM_DX_REDIRECTION_GDI_SURFACE) != 0)
    {
        EnterCriticalSection(&g_DxLock);
        Status = DwmDxIssueGdiSurface(Window, &AdapterLuid,
                                      Format, SharedSurface, UpdateId);
        LeaveCriticalSection(&g_DxLock);
        if (NT_SUCCESS(Status))
            return DWM_S_GDI_REDIRECTION_SURFACE;
        if (Status == STATUS_DEVICE_BUSY)
            return S_FALSE;
        return HRESULT_FROM_NT(Status);
    }

    if (!IsWindow(Window) || !GetClientRect(Window, &ClientRect) ||
        ClientRect.right <= ClientRect.left ||
        ClientRect.bottom <= ClientRect.top)
    {
        return E_INVALIDARG;
    }

    Width = (ULONG)(ClientRect.right - ClientRect.left);
    Height = (ULONG)(ClientRect.bottom - ClientRect.top);
    if (Width > ~(ULONG)0 / sizeof(ULONG) ||
        Height > ~(ULONG)0 / (Width * sizeof(ULONG)))
    {
        return E_INVALIDARG;
    }

    EnterCriticalSection(&g_DxLock);
    Result = DwmDxPrepareSurface(Window, &AdapterLuid, Width, Height,
                                 &Surface, &Registered);
    if (Result != S_OK)
    {
        LeaveCriticalSection(&g_DxLock);
        return Result;
    }

    Status = DwmDxIssueLinearSurface(Surface, &AdapterLuid, Width, Height,
                                     Registered, UpdateId);
    if (Status == STATUS_DEVICE_BUSY)
    {
        LeaveCriticalSection(&g_DxLock);
        return S_FALSE;
    }
    if (!NT_SUCCESS(Status))
    {
        DwmDxReportFailure("issue", Status);
        LeaveCriticalSection(&g_DxLock);
        return DwmDxStatusToHresult(Status);
    }

    *Format = D3DDDIFMT_A8R8G8B8;
    *SharedSurface = (HANDLE)(ULONG_PTR)Surface->hGlobalShare;
    LeaveCriticalSection(&g_DxLock);
    return S_OK;
}

static HRESULT
DwmDxUpdateWindowSharedSurfaceInternal(HWND Window,
                                       ULONGLONG UpdateId,
                                       DWORD Flags,
                                       HMONITOR Monitor,
                                       const RECT *UpdateRect,
                                       BOOL AllowPremultiplied)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Monitor);

    if (!IsWindow(Window) || UpdateId == 0 ||
        ((Flags & DWM_DX_UPDATE_CANCEL) == 0 && UpdateRect == NULL) ||
        ((Flags & DWM_DX_UPDATE_PREMULTIPLIED) != 0 && !AllowPremultiplied))
    {
        return E_INVALIDARG;
    }

    if ((Flags & DWM_DX_REDIRECTION_GDI_SURFACE) != 0 &&
        (Flags & DWM_DX_UPDATE_CANCEL) != 0)
    {
        DwmDxCancelGdiSurface(Window, UpdateId);
        return S_OK;
    }

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_UPDATE;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.UpdateId = UpdateId;
    Exchange.Flags = Flags;
    if ((Flags & DWM_DX_REDIRECTION_GDI_SURFACE) != 0)
    {
        Exchange.Action = DWM_DX_SURFACE_UPDATE_GDI;
        Exchange.Flags = 0;
    }
    if (UpdateRect != NULL)
        Exchange.UpdateRect = *(const RECTL *)UpdateRect;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    if (Status == STATUS_NOT_FOUND)
        return S_FALSE;
    if (!NT_SUCCESS(Status))
        DwmDxReportFailure("update", Status);
    return DwmDxStatusToHresult(Status);
}

HRESULT WINAPI
DwmpDxUpdateWindowSharedSurface(HWND Window,
                                ULONGLONG UpdateId,
                                DWORD Flags,
                                HMONITOR Monitor,
                                const RECT *UpdateRect)
{
    return DwmDxUpdateWindowSharedSurfaceInternal(Window, UpdateId, Flags,
                                                  Monitor, UpdateRect, FALSE);
}

HRESULT WINAPI
DwmpDxPublishWindowPixels(HWND Window,
                          const RECT *DestRect,
                          const void *Bits,
                          UINT Pitch,
                          DWORD Flags)
{
    DWM_DX_SURFACE *Surface;
    D3DKMT_LOCK Lock;
    D3DKMT_UNLOCK Unlock;
    RECT ClientRect, Dest;
    LUID AdapterLuid;
    ULONGLONG UpdateId = 0;
    const BYTE *Source;
    ULONG Width, Height, CopyWidth, CopyHeight;
    ULONG XOffset, YOffset, Row, Column;
    BOOL Registered;
    NTSTATUS Status;
    HRESULT Result;

    if (Window == NULL || DestRect == NULL || Bits == NULL ||
        (Flags & ~DWM_DX_PUBLISH_PREMULTIPLIED) != 0 ||
        DestRect->left >= DestRect->right ||
        DestRect->top >= DestRect->bottom)
    {
        return E_INVALIDARG;
    }
    if (!InitOnceExecuteOnce(&g_DxInitOnce, DwmDxInitialize, NULL, NULL))
        return E_FAIL;
    if (!IsWindow(Window) || !GetClientRect(Window, &ClientRect))
        return E_INVALIDARG;
    if (ClientRect.right <= ClientRect.left ||
        ClientRect.bottom <= ClientRect.top)
    {
        return S_FALSE;
    }

    Width = (ULONG)(ClientRect.right - ClientRect.left);
    Height = (ULONG)(ClientRect.bottom - ClientRect.top);
    if (Width > ~(ULONG)0 / sizeof(ULONG) ||
        Height > ~(ULONG)0 / (Width * sizeof(ULONG)))
    {
        return E_INVALIDARG;
    }

    Dest.left = max(DestRect->left, ClientRect.left);
    Dest.top = max(DestRect->top, ClientRect.top);
    Dest.right = min(DestRect->right, ClientRect.right);
    Dest.bottom = min(DestRect->bottom, ClientRect.bottom);
    if (Dest.left >= Dest.right || Dest.top >= Dest.bottom)
        return S_FALSE;
    XOffset = (ULONG)(Dest.left - DestRect->left);
    YOffset = (ULONG)(Dest.top - DestRect->top);
    CopyWidth = (ULONG)(Dest.right - Dest.left);
    CopyHeight = (ULONG)(Dest.bottom - Dest.top);
    if (CopyWidth > Pitch / sizeof(ULONG))
        return E_INVALIDARG;
    Source = (const BYTE *)Bits + (SIZE_T)YOffset * Pitch +
             (SIZE_T)XOffset * sizeof(ULONG);

    Status = DwmDxAdapterLuidForWindow(Window, &AdapterLuid);
    if (!NT_SUCCESS(Status))
        return DwmDxStatusToHresult(Status);

    EnterCriticalSection(&g_DxLock);
    Result = DwmDxPrepareSurface(Window, &AdapterLuid, Width, Height,
                                 &Surface, &Registered);
    if (Result == S_OK && !Registered && Surface->ReadyEvent != NULL &&
        WaitForSingleObject(Surface->ReadyEvent, 0) == WAIT_TIMEOUT)
    {
        HANDLE BusyEvent = NULL;

        (void)DuplicateHandle(GetCurrentProcess(), Surface->ReadyEvent,
                              GetCurrentProcess(), &BusyEvent,
                              0, FALSE, DUPLICATE_SAME_ACCESS);
        LeaveCriticalSection(&g_DxLock);
        if (BusyEvent != NULL)
        {
            (void)WaitForSingleObject(BusyEvent, 100);
            CloseHandle(BusyEvent);
        }
        EnterCriticalSection(&g_DxLock);
        Result = DwmDxPrepareSurface(Window, &AdapterLuid, Width, Height,
                                     &Surface, &Registered);
    }
    if (Result == S_OK)
        Status = DwmDxIssueLinearSurface(Surface, &AdapterLuid, Width, Height,
                                         Registered, &UpdateId);
    if (Result == S_OK && Status == STATUS_DEVICE_BUSY)
    {
        HANDLE BusyEvent = NULL;

        if (Surface->ReadyEvent != NULL)
        {
            (void)DuplicateHandle(GetCurrentProcess(), Surface->ReadyEvent,
                                  GetCurrentProcess(), &BusyEvent,
                                  0, FALSE, DUPLICATE_SAME_ACCESS);
        }
        LeaveCriticalSection(&g_DxLock);
        if (BusyEvent != NULL)
        {
            (void)WaitForSingleObject(BusyEvent, 100);
            CloseHandle(BusyEvent);
        }
        EnterCriticalSection(&g_DxLock);
        Result = DwmDxPrepareSurface(Window, &AdapterLuid, Width, Height,
                                     &Surface, &Registered);
        if (Result == S_OK)
            Status = DwmDxIssueLinearSurface(Surface, &AdapterLuid, Width, Height,
                                             Registered, &UpdateId);
    }
    if (Result != S_OK)
    {
        LeaveCriticalSection(&g_DxLock);
        return Result;
    }
    if (Status == STATUS_DEVICE_BUSY)
    {
        LeaveCriticalSection(&g_DxLock);
        return S_FALSE;
    }
    if (!NT_SUCCESS(Status))
    {
        DwmDxReportFailure("issue_pixels", Status);
        LeaveCriticalSection(&g_DxLock);
        return DwmDxStatusToHresult(Status);
    }

    RtlZeroMemory(&Lock, sizeof(Lock));
    Lock.hDevice = g_DxDevices[Surface->DeviceIndex].hDevice;
    Lock.hAllocation = Surface->hAllocation;
    Lock.Flags.WriteOnly = 1;
    Lock.Flags.LockEntire = 1;
    Status = D3DKMTLock(&Lock);
    if (NT_SUCCESS(Status) && Lock.pData == NULL)
        Status = STATUS_INVALID_DEVICE_STATE;
    if (NT_SUCCESS(Status))
    {
        BYTE *Target = (BYTE *)Lock.pData;

        RtlZeroMemory(Target, (SIZE_T)Surface->Info.Pitch * Surface->Height);
        Target += (SIZE_T)(Dest.top - ClientRect.top) * Surface->Info.Pitch +
                  (SIZE_T)(Dest.left - ClientRect.left) * sizeof(ULONG);
        for (Row = 0; Row < CopyHeight; ++Row)
        {
            const BYTE *SourceRow = Source + (SIZE_T)Row * Pitch;
            BYTE *TargetRow = Target + (SIZE_T)Row * Surface->Info.Pitch;

            if (Flags & DWM_DX_PUBLISH_PREMULTIPLIED)
            {
                RtlCopyMemory(TargetRow, SourceRow, CopyWidth * sizeof(ULONG));
            }
            else
            {
                for (Column = 0; Column < CopyWidth; ++Column)
                {
                    ULONG Pixel;

                    RtlCopyMemory(&Pixel, SourceRow + Column * sizeof(ULONG), sizeof(Pixel));
                    Pixel |= 0xff000000u;
                    RtlCopyMemory(TargetRow + Column * sizeof(ULONG), &Pixel, sizeof(Pixel));
                }
            }
        }

        RtlZeroMemory(&Unlock, sizeof(Unlock));
        Unlock.hDevice = g_DxDevices[Surface->DeviceIndex].hDevice;
        Unlock.NumAllocations = 1;
        Unlock.phAllocations = &Surface->hAllocation;
        Status = D3DKMTUnlock(&Unlock);
    }
    if (!NT_SUCCESS(Status))
    {
        DwmDxReportFailure("lock_pixels", Status);
        (void)DwmDxUpdateWindowSharedSurfaceInternal(Window, UpdateId,
                                                     DWM_DX_UPDATE_CANCEL,
                                                     NULL, NULL, TRUE);
        LeaveCriticalSection(&g_DxLock);
        return DwmDxStatusToHresult(Status);
    }

    {
        RECT FullRect;

        FullRect.left = 0;
        FullRect.top = 0;
        FullRect.right = (LONG)Width;
        FullRect.bottom = (LONG)Height;
        Result = DwmDxUpdateWindowSharedSurfaceInternal(Window, UpdateId,
                                                        DWM_DX_UPDATE_PREMULTIPLIED,
                                                        NULL, &FullRect, TRUE);
    }
    if (Result != S_OK)
    {
        (void)DwmDxUpdateWindowSharedSurfaceInternal(Window, UpdateId,
                                                     DWM_DX_UPDATE_CANCEL,
                                                     NULL, NULL, TRUE);
    }
    LeaveCriticalSection(&g_DxLock);
    return Result;
}

HRESULT WINAPI
DwmpDxRetireWindowPixels(HWND Window)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    DWM_DX_SURFACE *Surface = NULL;
    D3DKMT_HANDLE GlobalShare;
    ULONG Index;
    NTSTATUS Status;

    if (Window == NULL)
        return E_INVALIDARG;
    if (!InitOnceExecuteOnce(&g_DxInitOnce, DwmDxInitialize, NULL, NULL))
        return E_FAIL;

    EnterCriticalSection(&g_DxLock);
    for (Index = 0; Index < DWM_DX_MAX_SURFACES; ++Index)
    {
        if (g_DxSurfaces[Index].Window == Window)
        {
            Surface = &g_DxSurfaces[Index];
            break;
        }
    }
    if (Surface == NULL)
    {
        LeaveCriticalSection(&g_DxLock);
        return S_FALSE;
    }

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_UNREGISTER;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.AdapterLuid = g_DxDevices[Surface->DeviceIndex].Luid;
    Exchange.GlobalShare = Surface->hGlobalShare;
    Exchange.Generation = Surface->Generation;
    GlobalShare = Surface->hGlobalShare;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    if (Status == STATUS_DEVICE_BUSY)
    {
        HANDLE BusyEvent = NULL;

        if (Surface->ReadyEvent != NULL)
        {
            (void)DuplicateHandle(GetCurrentProcess(), Surface->ReadyEvent,
                                  GetCurrentProcess(), &BusyEvent,
                                  0, FALSE, DUPLICATE_SAME_ACCESS);
        }
        LeaveCriticalSection(&g_DxLock);
        if (BusyEvent != NULL)
        {
            (void)WaitForSingleObject(BusyEvent, 100);
            CloseHandle(BusyEvent);
        }
        EnterCriticalSection(&g_DxLock);
        Surface = NULL;
        for (Index = 0; Index < DWM_DX_MAX_SURFACES; ++Index)
        {
            if (g_DxSurfaces[Index].Window == Window &&
                g_DxSurfaces[Index].hGlobalShare == GlobalShare)
            {
                Surface = &g_DxSurfaces[Index];
                break;
            }
        }
        if (Surface == NULL)
        {
            LeaveCriticalSection(&g_DxLock);
            return S_OK;
        }
        Exchange.AdapterLuid = g_DxDevices[Surface->DeviceIndex].Luid;
        Exchange.GlobalShare = Surface->hGlobalShare;
        Exchange.Generation = Surface->Generation;
        Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                              DWM_ROUTINE_DXSURFACE);
    }
    if (Status == STATUS_DEVICE_BUSY)
    {
        TRACE("Retiring window %p surface while DWM still owns an update; leaving it registered\n", Window);
        LeaveCriticalSection(&g_DxLock);
        return S_FALSE;
    }

    if (NT_SUCCESS(Status) || Status == STATUS_NOT_FOUND)
    {
        DwmDxDestroySurface(Surface);
        LeaveCriticalSection(&g_DxLock);
        return S_OK;
    }

    LeaveCriticalSection(&g_DxLock);
    return DwmDxStatusToHresult(Status);
}

/*
 * ReactOS extension: publishes a producer-owned client buffer, retained.
 * DWM samples it in place and sets ReleaseEvent once no frame reads it.
 * The buffer's GPU writes must be complete. Flags may add
 * DWM_DX_PUBLISH_SCANOUT for a buffer the display can scan out.
 */
HRESULT WINAPI
DwmpDxPublishWindowSurface(HWND Window,
                           LUID AdapterLuid,
                           HANDLE SharedSurface,
                           UINT Width,
                           UINT Height,
                           HANDLE ReleaseEvent,
                           DWORD Flags)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    NTSTATUS Status;

    if (!IsWindow(Window) || SharedSurface == NULL ||
        (ULONG_PTR)SharedSurface > MAXULONG || ReleaseEvent == NULL ||
        Width == 0 || Height == 0 ||
        (Flags & ~(DWM_DX_PUBLISH_SCANOUT | DWM_DX_PUBLISH_PREMULTIPLIED)) != 0)
    {
        return E_INVALIDARG;
    }

    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_PUBLISH;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.AdapterLuid = AdapterLuid;
    Exchange.GlobalShare = (ULONG)(ULONG_PTR)SharedSurface;
    Exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Exchange.Info.Width = Width;
    Exchange.Info.Height = Height;
    Exchange.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Exchange.Flags = DWM_DX_PUBLISH_RETAINED | Flags;
    Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)ReleaseEvent;
    Exchange.UpdateRect.right = (LONG)Width;
    Exchange.UpdateRect.bottom = (LONG)Height;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    return DwmDxStatusToHresult(Status);
}

HRESULT WINAPI
DwmpDxGetWindowGpuSurface(HWND Window,
                          LUID AdapterLuid,
                          HANDLE *SharedSurface)
{
    DWM_DX_GPU_SURFACE *Surface = NULL, *FreeSurface = NULL;
    RECT ClientRect, WindowRect;
    POINT ClientOrigin = {0, 0};
    LONG OffsetX, OffsetY, WindowWidth, WindowHeight;
    ULONG DeviceIndex, Width, Height, SourceX, SourceY, SourceWidth, SourceHeight, Index;
    NTSTATUS Status;
    HRESULT Result;

    if (Window == NULL || SharedSurface == NULL)
        return E_INVALIDARG;
    *SharedSurface = NULL;
    if (!InitOnceExecuteOnce(&g_DxInitOnce, DwmDxInitialize, NULL, NULL))
        return E_FAIL;
    if (!IsWindow(Window) || !GetClientRect(Window, &ClientRect) ||
        IsRectEmpty(&ClientRect) || !ClientToScreen(Window, &ClientOrigin) ||
        !GetWindowRect(Window, &WindowRect))
    {
        return E_INVALIDARG;
    }
    OffsetX = max(ClientOrigin.x - WindowRect.left, 0L);
    OffsetY = max(ClientOrigin.y - WindowRect.top, 0L);
    if (OffsetX > MAXLONG - ClientRect.right ||
        OffsetY > MAXLONG - ClientRect.bottom)
    {
        return E_INVALIDARG;
    }
    WindowWidth = max(WindowRect.right - WindowRect.left, OffsetX + ClientRect.right);
    WindowHeight = max(WindowRect.bottom - WindowRect.top, OffsetY + ClientRect.bottom);
    Width = (ULONG)WindowWidth;
    Height = (ULONG)WindowHeight;
    SourceX = (ULONG)OffsetX;
    SourceY = (ULONG)OffsetY;
    SourceWidth = (ULONG)ClientRect.right;
    SourceHeight = (ULONG)ClientRect.bottom;

    EnterCriticalSection(&g_DxLock);
    DwmDxReapRetiredGpuBuffers();
    Status = DwmDxGetDevice(&AdapterLuid, &DeviceIndex);
    if (!NT_SUCCESS(Status))
    {
        LeaveCriticalSection(&g_DxLock);
        return DwmDxStatusToHresult(Status);
    }
    for (Index = 0; Index < DWM_DX_MAX_SURFACES; ++Index)
    {
        DWM_DX_GPU_SURFACE *Entry = &g_DxGpuSurfaces[Index];

        if (Entry->Window != NULL && !Entry->Pending && !IsWindow(Entry->Window))
            (void)DwmDxRetireGpuSurface(Entry);
        if (Entry->Window == Window)
            Surface = Entry;
        else if (Entry->Window == NULL && FreeSurface == NULL)
            FreeSurface = Entry;
    }
    if (Surface == NULL)
    {
        Result = FreeSurface != NULL ?
            DwmDxQueueGpuSurface(FreeSurface, Window, DeviceIndex,
                                 Width, Height, SourceX, SourceY,
                                 SourceWidth, SourceHeight) :
            E_OUTOFMEMORY;
        LeaveCriticalSection(&g_DxLock);
        return Result;
    }

    if (Surface->DeviceIndex == DeviceIndex &&
        Surface->Width == Width && Surface->Height == Height)
    {
        if (Surface->Pending)
        {
            Surface->SourceX = SourceX;
            Surface->SourceY = SourceY;
            Surface->SourceWidth = SourceWidth;
            Surface->SourceHeight = SourceHeight;
            Result = E_PENDING;
        }
        else if (!Surface->Ready)
        {
            Result = Surface->CreateResult;
        }
        else
        {
            Index = (Surface->Current + 1) % DWM_DX_GPU_BUFFERS;
            if (DwmDxGpuBufferReleased(Surface, Index))
            {
                Surface->Current = Index;
                Surface->SourceX = SourceX;
                Surface->SourceY = SourceY;
                Surface->SourceWidth = SourceWidth;
                Surface->SourceHeight = SourceHeight;
                *SharedSurface = Surface->SharedSurface[Index];
                Result = S_OK;
            }
            else
            {
                Result = S_FALSE;
            }
        }
        LeaveCriticalSection(&g_DxLock);
        return Result;
    }

    if (Surface->Pending)
    {
        LeaveCriticalSection(&g_DxLock);
        return E_PENDING;
    }
    if (Surface->Ready && !DwmDxRetireGpuSurface(Surface))
    {
        LeaveCriticalSection(&g_DxLock);
        return S_FALSE;
    }
    Result = DwmDxQueueGpuSurface(Surface, Window, DeviceIndex,
                                  Width, Height, SourceX, SourceY,
                                  SourceWidth, SourceHeight);
    LeaveCriticalSection(&g_DxLock);
    return Result;
}

HRESULT WINAPI
DwmpDxPublishWindowGpuSurface(HWND Window)
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    DWM_DX_GPU_SURFACE *Surface = NULL;
    HANDLE ReleaseEvent;
    ULONG Index;
    NTSTATUS Status;
    HRESULT Result;

    if (Window == NULL)
        return E_INVALIDARG;
    if (!InitOnceExecuteOnce(&g_DxInitOnce, DwmDxInitialize, NULL, NULL))
        return E_FAIL;

    EnterCriticalSection(&g_DxLock);
    for (Index = 0; Index < DWM_DX_MAX_SURFACES; ++Index)
    {
        if (g_DxGpuSurfaces[Index].Window == Window)
        {
            Surface = &g_DxGpuSurfaces[Index];
            break;
        }
    }
    if (Surface == NULL || !Surface->Ready || !IsWindow(Window) ||
        Surface->SharedSurface[Surface->Current] == NULL ||
        (ULONG_PTR)Surface->SharedSurface[Surface->Current] > MAXULONG ||
        Surface->ReleaseEvent[Surface->Current] == NULL ||
        Surface->Width == 0 || Surface->Height == 0 ||
        Surface->SourceWidth == 0 || Surface->SourceHeight == 0)
    {
        LeaveCriticalSection(&g_DxLock);
        return E_INVALIDARG;
    }
    ReleaseEvent = Surface->ReleaseEvent[Surface->Current];
    ResetEvent(ReleaseEvent);
    RtlZeroMemory(&Exchange, sizeof(Exchange));
    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_PUBLISH;
    Exchange.Window = (ULONGLONG)(ULONG_PTR)Window;
    Exchange.AdapterLuid = g_DxDevices[Surface->DeviceIndex].Luid;
    Exchange.GlobalShare = (ULONG)(ULONG_PTR)Surface->SharedSurface[Surface->Current];
    Exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
    Exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
    Exchange.Info.Width = Surface->Width;
    Exchange.Info.Height = Surface->Height;
    Exchange.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Exchange.Flags = DWM_DX_PUBLISH_RETAINED;
    if (Surface->SourceX != 0 || Surface->SourceY != 0 ||
        Surface->SourceWidth != Surface->Width ||
        Surface->SourceHeight != Surface->Height)
    {
        Exchange.Flags |= DWM_DX_PUBLISH_SOURCE_REGION;
        Exchange.SourceX = Surface->SourceX;
        Exchange.SourceY = Surface->SourceY;
        Exchange.SourceWidth = Surface->SourceWidth;
        Exchange.SourceHeight = Surface->SourceHeight;
    }
    Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)ReleaseEvent;
    Exchange.UpdateRect.right = (LONG)Surface->Width;
    Exchange.UpdateRect.bottom = (LONG)Surface->Height;
    Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                          DWM_ROUTINE_DXSURFACE);
    Result = DwmDxStatusToHresult(Status);
    if (FAILED(Result))
        SetEvent(ReleaseEvent);
    LeaveCriticalSection(&g_DxLock);
    return Result;
}
