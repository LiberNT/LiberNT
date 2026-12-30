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
#define DWM_DX_GPU_BUFFERS 3
#define DWM_DX_GPU_PUBLISH_QUEUE_SIZE 64
#define DWM_DX_GPU_READY_TIMEOUT_MS 500
#define DWM_DX_GPU_COMPLETE_TIMEOUT_MS 2000

typedef struct _DWM_DX_DEVICE
{
    LUID Luid;
    D3DKMT_HANDLE hAdapter;
    D3DKMT_HANDLE hDevice;
    BOOL NoOsSurface;
    ID3D11Device *GpuDevice;
    ID3D11DeviceContext *GpuContext;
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
    ULONG Generation;
    BOOL Ready;
    BOOL Pending;
    HRESULT CreateResult;
    HANDLE ReadyEvent;
    ID3D11Texture2D *StagingTexture;
    HANDLE StagingSharedSurface;
    ID3D11Texture2D *Texture[DWM_DX_GPU_BUFFERS];
    HANDLE SharedSurface[DWM_DX_GPU_BUFFERS];
    HANDLE ReleaseEvent[DWM_DX_GPU_BUFFERS];
    BOOL InFlight[DWM_DX_GPU_BUFFERS];
} DWM_DX_GPU_SURFACE;

typedef struct _DWM_DX_GPU_PUBLISH_ITEM
{
    HWND Window;
    ULONG SurfaceIndex;
    ULONG Generation;
    ULONG Slot;
    ULONG DeviceIndex;
    LUID AdapterLuid;
    ULONG ClientWidth;
    ULONG ClientHeight;
    HANDLE SharedSurface;
    HANDLE ReleaseEvent;
    ID3D11Texture2D *MailboxTexture;
    ID3D11Query *CompletionQuery;
} DWM_DX_GPU_PUBLISH_ITEM;

typedef struct _DWM_DX_GPU_RETIRED_BUFFER
{
    ID3D11Texture2D *Texture;
    HANDLE ReleaseEvent;
} DWM_DX_GPU_RETIRED_BUFFER;

typedef HRESULT (WINAPI *PFN_ROS_D3D11_CREATE_DEVICE_FOR_LUID)(const LUID *, UINT, ID3D11Device **);

static INIT_ONCE g_DxInitOnce = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_DxLock;
static CRITICAL_SECTION g_DxGpuCtxLock;
static CRITICAL_SECTION g_DxPublishLock;
static DWM_DX_DEVICE g_DxDevices[DWM_DX_MAX_DEVICES];
static DWM_DX_SURFACE g_DxSurfaces[DWM_DX_MAX_SURFACES];
static DWM_DX_GPU_SURFACE g_DxGpuSurfaces[DWM_DX_MAX_SURFACES];
static DWM_DX_GPU_RETIRED_BUFFER g_DxRetiredGpuBuffers[DWM_DX_MAX_SURFACES * (DWM_DX_GPU_BUFFERS + 1)];
static DWM_DX_GPU_PUBLISH_ITEM g_DxPublishQueue[DWM_DX_GPU_PUBLISH_QUEUE_SIZE];
static ULONG g_DxPublishHead;
static ULONG g_DxPublishTail;
static ULONG g_DxPublishCount;
static HMODULE g_D3d11Module;
static HANDLE g_DxGpuWorkEvent;
static HANDLE g_DxPublishWorkEvent;
static ULONG g_DxGpuGeneration;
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
    InitializeCriticalSection(&g_DxGpuCtxLock);
    InitializeCriticalSection(&g_DxPublishLock);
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
DwmDxGetGpuDevice(ULONG DeviceIndex,
                  ID3D11Device **Device,
                  ID3D11DeviceContext **Context)
{
    PFN_ROS_D3D11_CREATE_DEVICE_FOR_LUID CreateDevice;
    ID3D11Device *GpuDevice;
    ID3D11DeviceContext *GpuContext;
    HRESULT Result;

    GpuDevice = g_DxDevices[DeviceIndex].GpuDevice;
    GpuContext = g_DxDevices[DeviceIndex].GpuContext;
    if (GpuDevice != NULL && GpuContext != NULL)
    {
        *Device = GpuDevice;
        if (Context != NULL)
            *Context = GpuContext;
        return S_OK;
    }
    if (g_D3d11Module == NULL)
        g_D3d11Module = LoadLibraryW(L"d3d11.dll");
    if (g_D3d11Module == NULL)
        return HRESULT_FROM_WIN32(GetLastError());
    CreateDevice = (PFN_ROS_D3D11_CREATE_DEVICE_FOR_LUID)
        GetProcAddress(g_D3d11Module, "RosD3D11CreateDeviceForAdapterLuid");
    if (CreateDevice == NULL)
        return E_NOINTERFACE;
    Result = CreateDevice(&g_DxDevices[DeviceIndex].Luid, 0, &GpuDevice);
    if (FAILED(Result))
        return Result;
    GpuContext = NULL;
    ID3D11Device_GetImmediateContext(GpuDevice, &GpuContext);
    if (GpuContext == NULL)
    {
        ID3D11Device_Release(GpuDevice);
        return E_FAIL;
    }
    g_DxDevices[DeviceIndex].GpuDevice = GpuDevice;
    g_DxDevices[DeviceIndex].GpuContext = GpuContext;
    *Device = GpuDevice;
    if (Context != NULL)
        *Context = GpuContext;
    return S_OK;
}

static VOID
DwmDxDestroyGpuSurface(DWM_DX_GPU_SURFACE *Surface)
{
    ULONG Index;

    if (Surface->StagingTexture != NULL)
        ID3D11Texture2D_Release(Surface->StagingTexture);
    for (Index = 0; Index < DWM_DX_GPU_BUFFERS; ++Index)
    {
        if (Surface->Texture[Index] != NULL)
            ID3D11Texture2D_Release(Surface->Texture[Index]);
        if (Surface->ReleaseEvent[Index] != NULL)
            CloseHandle(Surface->ReleaseEvent[Index]);
    }
    if (Surface->ReadyEvent != NULL)
        CloseHandle(Surface->ReadyEvent);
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
                        (Surface->InFlight[Index] || !DwmDxGpuBufferReleased(Surface, Index));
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
DwmDxCreateSharedTexture(ID3D11Device *Device,
                         ULONG Width,
                         ULONG Height,
                         ID3D11Texture2D **Texture,
                         HANDLE *SharedHandle)
{
    D3D11_TEXTURE2D_DESC Desc;
    IDXGIResource *Resource;
    HRESULT Result;

    *Texture = NULL;
    *SharedHandle = NULL;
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

    Result = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, Texture);
    if (FAILED(Result))
        return Result;
    Result = ID3D11Texture2D_QueryInterface(*Texture, &IID_IDXGIResource, (void **)&Resource);
    if (SUCCEEDED(Result))
    {
        Result = IDXGIResource_GetSharedHandle(Resource, SharedHandle);
        IDXGIResource_Release(Resource);
    }
    if (FAILED(Result) || *SharedHandle == NULL)
    {
        ID3D11Texture2D_Release(*Texture);
        *Texture = NULL;
        *SharedHandle = NULL;
        return FAILED(Result) ? Result : E_FAIL;
    }
    return S_OK;
}

static HRESULT
DwmDxCreateGpuBuffers(ULONG DeviceIndex,
                      ULONG WindowWidth,
                      ULONG WindowHeight,
                      ULONG ClientWidth,
                      ULONG ClientHeight,
                      DWM_DX_GPU_SURFACE *Buffers)
{
    ID3D11Device *Device;
    ULONG Index;
    HRESULT Result;

    Result = DwmDxGetGpuDevice(DeviceIndex, &Device, NULL);
    if (FAILED(Result))
        return Result;

    Result = DwmDxCreateSharedTexture(Device, WindowWidth, WindowHeight,
                                      &Buffers->StagingTexture,
                                      &Buffers->StagingSharedSurface);
    for (Index = 0; Index < DWM_DX_GPU_BUFFERS && SUCCEEDED(Result); ++Index)
    {
        Result = DwmDxCreateSharedTexture(Device, ClientWidth, ClientHeight,
                                          &Buffers->Texture[Index],
                                          &Buffers->SharedSurface[Index]);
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
DwmDxGpuPublishWorker(PVOID Parameter)
{
    DWM_DX_GPU_PUBLISH_ITEM Item;
    DWM_DX_SURFACE_EXCHANGE Exchange;
    ID3D11DeviceContext *Context;
    DWORD StartTick;
    ULONG SpinCount;
    BOOL Valid;
    NTSTATUS Status;
    HRESULT Hr;

    UNREFERENCED_PARAMETER(Parameter);
    for (;;)
    {
        WaitForSingleObject(g_DxPublishWorkEvent, INFINITE);
        for (;;)
        {
            EnterCriticalSection(&g_DxPublishLock);
            if (g_DxPublishCount == 0)
            {
                LeaveCriticalSection(&g_DxPublishLock);
                break;
            }
            Item = g_DxPublishQueue[g_DxPublishHead];
            g_DxPublishHead = (g_DxPublishHead + 1) % DWM_DX_GPU_PUBLISH_QUEUE_SIZE;
            g_DxPublishCount--;
            LeaveCriticalSection(&g_DxPublishLock);

            if (Item.CompletionQuery != NULL)
            {
                Context = g_DxDevices[Item.DeviceIndex].GpuContext;
                StartTick = GetTickCount();
                SpinCount = 0;
                for (;;)
                {
                    EnterCriticalSection(&g_DxGpuCtxLock);
                    Hr = Context != NULL ?
                        ID3D11DeviceContext_GetData(Context,
                                                    (ID3D11Asynchronous *)Item.CompletionQuery,
                                                    NULL, 0, 0) :
                        E_FAIL;
                    LeaveCriticalSection(&g_DxGpuCtxLock);
                    if (Hr != S_FALSE)
                        break;
                    if (GetTickCount() - StartTick >= DWM_DX_GPU_COMPLETE_TIMEOUT_MS)
                        break;
                    if (++SpinCount <= 8)
                        SwitchToThread();
                    else
                        Sleep(1);
                }
                ID3D11Query_Release(Item.CompletionQuery);
                Item.CompletionQuery = NULL;
            }

            EnterCriticalSection(&g_DxLock);
            Valid = Item.SurfaceIndex < DWM_DX_MAX_SURFACES &&
                    g_DxGpuSurfaces[Item.SurfaceIndex].Window == Item.Window &&
                    g_DxGpuSurfaces[Item.SurfaceIndex].Generation == Item.Generation &&
                    g_DxGpuSurfaces[Item.SurfaceIndex].Ready &&
                    IsWindow(Item.Window);
            LeaveCriticalSection(&g_DxLock);

            if (Valid)
            {
                RtlZeroMemory(&Exchange, sizeof(Exchange));
                Exchange.StructSize = sizeof(Exchange);
                Exchange.Action = DWM_DX_SURFACE_PUBLISH;
                Exchange.Window = (ULONGLONG)(ULONG_PTR)Item.Window;
                Exchange.AdapterLuid = Item.AdapterLuid;
                Exchange.GlobalShare = (ULONG)(ULONG_PTR)Item.SharedSurface;
                Exchange.Info.Magic = DWM_DX_SURFACE_INFO_MAGIC;
                Exchange.Info.Version = DWM_DX_SURFACE_INFO_VERSION_GPU;
                Exchange.Info.Width = Item.ClientWidth;
                Exchange.Info.Height = Item.ClientHeight;
                Exchange.Info.Format = DWM_DX_FORMAT_B8G8R8A8_UNORM;
                Exchange.Flags = DWM_DX_PUBLISH_RETAINED;
                Exchange.ReadyEvent = (ULONGLONG)(ULONG_PTR)Item.ReleaseEvent;
                Exchange.UpdateRect.right = (LONG)Item.ClientWidth;
                Exchange.UpdateRect.bottom = (LONG)Item.ClientHeight;
                Status = (NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange,
                                                      DWM_ROUTINE_DXSURFACE);
                if (!NT_SUCCESS(Status))
                    SetEvent(Item.ReleaseEvent);
            }
            else
            {
                SetEvent(Item.ReleaseEvent);
            }

            EnterCriticalSection(&g_DxLock);
            if (Item.SurfaceIndex < DWM_DX_MAX_SURFACES &&
                g_DxGpuSurfaces[Item.SurfaceIndex].Generation == Item.Generation &&
                Item.Slot < DWM_DX_GPU_BUFFERS)
            {
                g_DxGpuSurfaces[Item.SurfaceIndex].InFlight[Item.Slot] = FALSE;
            }
            LeaveCriticalSection(&g_DxLock);

            if (Item.MailboxTexture != NULL)
                ID3D11Texture2D_Release(Item.MailboxTexture);
        }
    }

    return 0;
}

static HRESULT
DwmDxEnsurePublishWorkerLocked(VOID)
{
    HANDLE Thread;

    if (g_DxPublishWorkEvent != NULL)
        return S_OK;
    g_DxPublishWorkEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (g_DxPublishWorkEvent == NULL)
        return HRESULT_FROM_WIN32(GetLastError());
    Thread = CreateThread(NULL, 0, DwmDxGpuPublishWorker, NULL, 0, NULL);
    if (Thread == NULL)
    {
        CloseHandle(g_DxPublishWorkEvent);
        g_DxPublishWorkEvent = NULL;
        return HRESULT_FROM_WIN32(GetLastError());
    }
    CloseHandle(Thread);
    return S_OK;
}

static DWORD WINAPI
DwmDxGpuWorker(PVOID Parameter)
{
    DWM_DX_GPU_SURFACE Buffers;
    DWM_DX_GPU_SURFACE *Surface;
    HWND Window;
    ULONG DeviceIndex, Width, Height, ClientWidth, ClientHeight, Generation, Index, Buffer;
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
            ClientWidth = g_DxGpuSurfaces[Index].SourceWidth;
            ClientHeight = g_DxGpuSurfaces[Index].SourceHeight;
            Generation = g_DxGpuSurfaces[Index].Generation;
            LeaveCriticalSection(&g_DxLock);

            RtlZeroMemory(&Buffers, sizeof(Buffers));
            Result = DwmDxCreateGpuBuffers(DeviceIndex, Width, Height,
                                           ClientWidth, ClientHeight, &Buffers);

            EnterCriticalSection(&g_DxLock);
            Surface = &g_DxGpuSurfaces[Index];
            if (Surface->Pending && Surface->Window == Window &&
                Surface->DeviceIndex == DeviceIndex &&
                Surface->Width == Width && Surface->Height == Height &&
                Surface->SourceWidth == ClientWidth &&
                Surface->SourceHeight == ClientHeight &&
                Surface->Generation == Generation)
            {
                Surface->StagingTexture = Buffers.StagingTexture;
                Surface->StagingSharedSurface = Buffers.StagingSharedSurface;
                for (Buffer = 0; Buffer < DWM_DX_GPU_BUFFERS; ++Buffer)
                {
                    Surface->Texture[Buffer] = Buffers.Texture[Buffer];
                    Surface->SharedSurface[Buffer] = Buffers.SharedSurface[Buffer];
                    Surface->ReleaseEvent[Buffer] = Buffers.ReleaseEvent[Buffer];
                    Surface->InFlight[Buffer] = FALSE;
                }
                Surface->CreateResult = Result;
                Surface->Ready = SUCCEEDED(Result);
                Surface->Pending = FALSE;
                if (Surface->ReadyEvent != NULL)
                    SetEvent(Surface->ReadyEvent);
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
    HANDLE ReadyEvent;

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
    ReadyEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (ReadyEvent == NULL)
        return HRESULT_FROM_WIN32(GetLastError());

    DwmDxDestroyGpuSurface(Surface);
    Surface->Window = Window;
    Surface->DeviceIndex = DeviceIndex;
    Surface->Width = Width;
    Surface->Height = Height;
    Surface->SourceX = SourceX;
    Surface->SourceY = SourceY;
    Surface->SourceWidth = SourceWidth;
    Surface->SourceHeight = SourceHeight;
    Surface->Generation = ++g_DxGpuGeneration;
    Surface->ReadyEvent = ReadyEvent;
    Surface->Pending = TRUE;
    SetEvent(g_DxGpuWorkEvent);
    return E_PENDING;
}

static BOOL
DwmDxIsTransientCreateFailure(NTSTATUS Status)
{
    return Status == STATUS_NO_MEMORY ||
           Status == STATUS_INSUFFICIENT_RESOURCES ||
           Status == STATUS_GRAPHICS_NO_VIDEO_MEMORY ||
           Status == STATUS_DEVICE_BUSY ||
           Status == STATUS_DEVICE_NOT_READY ||
           Status == STATUS_DELETE_PENDING ||
           Status == STATUS_IO_TIMEOUT ||
           Status == STATUS_DEVICE_REMOVED;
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
            g_DxDevices[DeviceIndex].NoOsSurface = TRUE;
        if (!DwmDxIsTransientCreateFailure(Status))
            Status = STATUS_NOT_SUPPORTED;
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
                     ULONGLONG *UpdateId,
                     BOOL *BltViaGdi)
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
    if ((Exchange.Flags & DWM_DX_ISSUE_GDI_SYSTEM_MEMORY) != 0)
    {
        *BltViaGdi = TRUE;
        return STATUS_SUCCESS;
    }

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
        BOOL BltViaGdi = FALSE;

        /* TODO: a GDI redirection surface on another adapter is also answered with DWM_S_GDI_REDIRECTION_SURFACE_BLT_VIA_GDI */
        EnterCriticalSection(&g_DxLock);
        Status = DwmDxIssueGdiSurface(Window, &AdapterLuid,
                                      Format, SharedSurface, UpdateId,
                                      &BltViaGdi);
        LeaveCriticalSection(&g_DxLock);
        if (NT_SUCCESS(Status) && BltViaGdi)
            return DWM_S_GDI_REDIRECTION_SURFACE_BLT_VIA_GDI;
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
    HANDLE WaitEvent = NULL;
    ULONG Pass;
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

    for (Pass = 0; Pass < 3; ++Pass)
    {
        Surface = NULL;
        FreeSurface = NULL;
        WaitEvent = NULL;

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
            if (FreeSurface == NULL)
            {
                LeaveCriticalSection(&g_DxLock);
                return E_OUTOFMEMORY;
            }
            Result = DwmDxQueueGpuSurface(FreeSurface, Window, DeviceIndex,
                                          Width, Height, SourceX, SourceY,
                                          SourceWidth, SourceHeight);
            if (Result == E_PENDING && FreeSurface->ReadyEvent != NULL)
            {
                DuplicateHandle(GetCurrentProcess(), FreeSurface->ReadyEvent,
                                GetCurrentProcess(), &WaitEvent,
                                SYNCHRONIZE, FALSE, 0);
            }
            LeaveCriticalSection(&g_DxLock);
            if (WaitEvent != NULL && Pass < 2)
            {
                WaitForSingleObject(WaitEvent, DWM_DX_GPU_READY_TIMEOUT_MS);
                CloseHandle(WaitEvent);
                continue;
            }
            if (WaitEvent != NULL)
                CloseHandle(WaitEvent);
            return Result;
        }

        if (Surface->DeviceIndex == DeviceIndex &&
            Surface->Width == Width && Surface->Height == Height &&
            Surface->SourceWidth == SourceWidth &&
            Surface->SourceHeight == SourceHeight)
        {
            Surface->SourceX = SourceX;
            Surface->SourceY = SourceY;
            if (Surface->Pending)
            {
                if (Surface->ReadyEvent != NULL && Pass < 2)
                {
                    DuplicateHandle(GetCurrentProcess(), Surface->ReadyEvent,
                                    GetCurrentProcess(), &WaitEvent,
                                    SYNCHRONIZE, FALSE, 0);
                }
                Result = E_PENDING;
            }
            else if (!Surface->Ready)
            {
                Result = Surface->CreateResult;
            }
            else
            {
                *SharedSurface = Surface->StagingSharedSurface;
                Result = S_OK;
            }
            LeaveCriticalSection(&g_DxLock);
            if (WaitEvent != NULL)
            {
                WaitForSingleObject(WaitEvent, DWM_DX_GPU_READY_TIMEOUT_MS);
                CloseHandle(WaitEvent);
                continue;
            }
            return Result;
        }

        if (Surface->Pending)
        {
            if (Surface->ReadyEvent != NULL && Pass < 2)
            {
                DuplicateHandle(GetCurrentProcess(), Surface->ReadyEvent,
                                GetCurrentProcess(), &WaitEvent,
                                SYNCHRONIZE, FALSE, 0);
            }
            LeaveCriticalSection(&g_DxLock);
            if (WaitEvent != NULL)
            {
                WaitForSingleObject(WaitEvent, DWM_DX_GPU_READY_TIMEOUT_MS);
                CloseHandle(WaitEvent);
                continue;
            }
            return E_PENDING;
        }
        if (Surface->Ready && !DwmDxRetireGpuSurface(Surface))
        {
            LeaveCriticalSection(&g_DxLock);
            return E_OUTOFMEMORY;
        }
        Result = DwmDxQueueGpuSurface(Surface, Window, DeviceIndex,
                                      Width, Height, SourceX, SourceY,
                                      SourceWidth, SourceHeight);
        if (Result == E_PENDING && Surface->ReadyEvent != NULL && Pass < 2)
        {
            DuplicateHandle(GetCurrentProcess(), Surface->ReadyEvent,
                            GetCurrentProcess(), &WaitEvent,
                            SYNCHRONIZE, FALSE, 0);
        }
        LeaveCriticalSection(&g_DxLock);
        if (WaitEvent != NULL)
        {
            WaitForSingleObject(WaitEvent, DWM_DX_GPU_READY_TIMEOUT_MS);
            CloseHandle(WaitEvent);
            continue;
        }
        return Result;
    }

    return E_PENDING;
}

/* S_OK when the caller has to draw the next frame into the window with GDI */
HRESULT WINAPI
DwmpDxBeginDirectPresent(HWND Window)
{
    DWM_DX_SURFACE_EXCHANGE Exchange = {0};

    Exchange.StructSize = sizeof(Exchange);
    Exchange.Action = DWM_DX_SURFACE_DIRECT;
    Exchange.Window = (ULONG_PTR)Window;
    return NT_SUCCESS((NTSTATUS)NtUserCallOneParam((DWORD_PTR)&Exchange, DWM_ROUTINE_DXSURFACE)) ? S_OK : S_FALSE;
}

HRESULT WINAPI
DwmpDxPublishWindowGpuSurface(HWND Window)
{
    DWM_DX_GPU_SURFACE *Surface = NULL;
    DWM_DX_GPU_PUBLISH_ITEM Item;
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *StagingTexture = NULL;
    ID3D11Texture2D *MailboxTexture = NULL;
    ID3D11Query *Query = NULL;
    D3D11_QUERY_DESC QueryDesc;
    D3D11_BOX SrcBox;
    ULONG SurfaceIndex = DWM_DX_MAX_SURFACES;
    ULONG Slot = DWM_DX_GPU_BUFFERS;
    ULONG Index, SourceX, SourceY, WindowWidth, WindowHeight;
    HRESULT Result;

    if (Window == NULL)
        return E_INVALIDARG;
    if (!InitOnceExecuteOnce(&g_DxInitOnce, DwmDxInitialize, NULL, NULL))
        return E_FAIL;

    EnterCriticalSection(&g_DxLock);
    DwmDxReapRetiredGpuBuffers();
    for (Index = 0; Index < DWM_DX_MAX_SURFACES; ++Index)
    {
        if (g_DxGpuSurfaces[Index].Window == Window)
        {
            Surface = &g_DxGpuSurfaces[Index];
            SurfaceIndex = Index;
            break;
        }
    }
    if (Surface == NULL || !Surface->Ready || !IsWindow(Window) ||
        Surface->StagingTexture == NULL ||
        Surface->Width == 0 || Surface->Height == 0 ||
        Surface->SourceWidth == 0 || Surface->SourceHeight == 0)
    {
        LeaveCriticalSection(&g_DxLock);
        return E_INVALIDARG;
    }

    for (Index = 0; Index < DWM_DX_GPU_BUFFERS; ++Index)
    {
        if (!Surface->InFlight[Index] &&
            Surface->Texture[Index] != NULL &&
            Surface->SharedSurface[Index] != NULL &&
            (ULONG_PTR)Surface->SharedSurface[Index] <= MAXULONG &&
            Surface->ReleaseEvent[Index] != NULL &&
            DwmDxGpuBufferReleased(Surface, Index))
        {
            Slot = Index;
            break;
        }
    }
    if (Slot == DWM_DX_GPU_BUFFERS)
    {
        /* All 3 mailbox slots are busy in DWM or in-flight; coalesce this
         * redundant copy/publish while DrvPresentBuffers has already completed. */
        LeaveCriticalSection(&g_DxLock);
        return S_OK;
    }

    Result = DwmDxEnsurePublishWorkerLocked();
    if (FAILED(Result))
    {
        LeaveCriticalSection(&g_DxLock);
        return Result;
    }

    Device = g_DxDevices[Surface->DeviceIndex].GpuDevice;
    Context = g_DxDevices[Surface->DeviceIndex].GpuContext;
    if (Device == NULL || Context == NULL)
    {
        LeaveCriticalSection(&g_DxLock);
        return E_FAIL;
    }

    StagingTexture = Surface->StagingTexture;
    MailboxTexture = Surface->Texture[Slot];
    ID3D11Texture2D_AddRef(StagingTexture);
    ID3D11Texture2D_AddRef(MailboxTexture);

    RtlZeroMemory(&Item, sizeof(Item));
    Item.Window = Window;
    Item.SurfaceIndex = SurfaceIndex;
    Item.Generation = Surface->Generation;
    Item.Slot = Slot;
    Item.DeviceIndex = Surface->DeviceIndex;
    Item.AdapterLuid = g_DxDevices[Surface->DeviceIndex].Luid;
    Item.ClientWidth = Surface->SourceWidth;
    Item.ClientHeight = Surface->SourceHeight;
    Item.SharedSurface = Surface->SharedSurface[Slot];
    Item.ReleaseEvent = Surface->ReleaseEvent[Slot];
    Item.MailboxTexture = MailboxTexture;

    SourceX = Surface->SourceX;
    SourceY = Surface->SourceY;
    WindowWidth = Surface->Width;
    WindowHeight = Surface->Height;

    Surface->InFlight[Slot] = TRUE;
    ResetEvent(Item.ReleaseEvent);
    LeaveCriticalSection(&g_DxLock);

    if (SourceX >= WindowWidth)
        SourceX = 0;
    if (SourceY >= WindowHeight)
        SourceY = 0;
    SrcBox.left = SourceX;
    SrcBox.top = SourceY;
    SrcBox.front = 0;
    SrcBox.right = min(SourceX + Item.ClientWidth, WindowWidth);
    SrcBox.bottom = min(SourceY + Item.ClientHeight, WindowHeight);
    SrcBox.back = 1;

    RtlZeroMemory(&QueryDesc, sizeof(QueryDesc));
    QueryDesc.Query = D3D11_QUERY_EVENT;
    (void)ID3D11Device_CreateQuery(Device, &QueryDesc, &Query);

    EnterCriticalSection(&g_DxGpuCtxLock);
    ID3D11DeviceContext_CopySubresourceRegion(Context,
                                              (ID3D11Resource *)MailboxTexture,
                                              0, 0, 0, 0,
                                              (ID3D11Resource *)StagingTexture,
                                              0, &SrcBox);
    if (Query != NULL)
        ID3D11DeviceContext_End(Context, (ID3D11Asynchronous *)Query);
    ID3D11DeviceContext_Flush(Context);
    LeaveCriticalSection(&g_DxGpuCtxLock);

    ID3D11Texture2D_Release(StagingTexture);
    Item.CompletionQuery = Query;

    EnterCriticalSection(&g_DxPublishLock);
    if (g_DxPublishCount < DWM_DX_GPU_PUBLISH_QUEUE_SIZE)
    {
        g_DxPublishQueue[g_DxPublishTail] = Item;
        g_DxPublishTail = (g_DxPublishTail + 1) % DWM_DX_GPU_PUBLISH_QUEUE_SIZE;
        g_DxPublishCount++;
        SetEvent(g_DxPublishWorkEvent);
        LeaveCriticalSection(&g_DxPublishLock);
        return S_OK;
    }
    LeaveCriticalSection(&g_DxPublishLock);

    if (Item.CompletionQuery != NULL)
        ID3D11Query_Release(Item.CompletionQuery);
    ID3D11Texture2D_Release(MailboxTexture);
    EnterCriticalSection(&g_DxLock);
    if (g_DxGpuSurfaces[SurfaceIndex].Generation == Item.Generation)
        g_DxGpuSurfaces[SurfaceIndex].InFlight[Slot] = FALSE;
    SetEvent(Item.ReleaseEvent);
    LeaveCriticalSection(&g_DxLock);
    return S_OK;
}
