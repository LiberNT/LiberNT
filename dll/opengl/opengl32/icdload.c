/*
 * PROJECT:     LiberNT OpenGL32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Load the OpenGL installable client driver of a device context and present its frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "opengl32.h"

#include <d3dkmthk.h>
#include <libernt/dwmframe.h>
#include <winreg.h>
#include <wchar.h>

WINE_DEFAULT_DEBUG_CHANNEL(opengl32);

#ifndef OPENGL_GETINFO_DRVNAME
#define OPENGL_GETINFO_DRVNAME 0
#endif

/* The output of the OPENGL_GETINFO_DRVNAME escape, GLDRVNAMERET in the WDK's gldrv.h */
typedef struct _ICD_DRIVER_NAME
{
    ULONG Version;
    ULONG DriverVersion;
    WCHAR DriverName[MAX_PATH + 1];
} ICD_DRIVER_NAME;

static CRITICAL_SECTION IcdListLock = { NULL, -1, 0, 0, 0, 0 };
static struct ICD_Data *IcdList;
static DWORD IcdLoadingThreadId;
static const WCHAR OpenGLDriversKey[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\OpenGLDrivers";
static const ICD_DRIVER_NAME SoftwareIcdName = { 2, 1, L"MSOGL" };

/* DXGI adapter enumeration can be called by an ICD from DrvValidateVersion.
 * It must not probe WGL on that thread until the ICD dispatch is published.
 * This private query deliberately does not acquire the loader lock. */
BOOL WINAPI
RosOpenGLIsDriverInitializing(VOID)
{
    return IcdLoadingThreadId == GetCurrentThreadId() ||
           IntIsPixelFormatInitializing();
}

/* A WARP adapter renders with the registered software ICD whatever display driver owns its windows */
static const WCHAR SoftwareWindowProp[] = L"LiberNT.OpenGL.SoftwareIcd";

BOOL WINAPI
RosOpenGLUseSoftwareIcd(HWND hwnd)
{
    if (hwnd == NULL)
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    return SetPropW(hwnd, SoftwareWindowProp, (HANDLE)1);
}

BOOL
IntIsSoftwareIcdDc(HDC hdc)
{
    HWND hwnd = WindowFromDC(hdc);

    return hwnd != NULL && GetPropW(hwnd, SoftwareWindowProp) != NULL;
}

/* The software ICD picks its rasterizer when it first describes a DC's formats; ask it for the CPU one */
static CRITICAL_SECTION SoftwareIcdEnvCs = {NULL, -1, 0, 0, 0, 0};
static WCHAR SoftwareIcdEnvSaved[16];
static BOOL SoftwareIcdEnvWasSet;

/* FIXME: the software ICD keeps one rasterizer per process; one it already created for a display DC is reused */
VOID
IntBeginSoftwareIcdDc(VOID)
{
    DWORD Size;

    EnterCriticalSection(&SoftwareIcdEnvCs);
    Size = GetEnvironmentVariableW(L"LIBGL_ALWAYS_SOFTWARE", SoftwareIcdEnvSaved, ARRAYSIZE(SoftwareIcdEnvSaved));
    SoftwareIcdEnvWasSet = Size > 0 && Size < ARRAYSIZE(SoftwareIcdEnvSaved);
    SetEnvironmentVariableW(L"LIBGL_ALWAYS_SOFTWARE", L"1");
}

VOID
IntEndSoftwareIcdDc(VOID)
{
    SetEnvironmentVariableW(L"LIBGL_ALWAYS_SOFTWARE", SoftwareIcdEnvWasSet ? SoftwareIcdEnvSaved : NULL);
    LeaveCriticalSection(&SoftwareIcdEnvCs);
}

/* WineD3D must identify the ICD bound to its probe DC, which can differ from
 * the adapter owning the monitor. Query only captured state; probing here
 * would recurse into ICD initialization. */
BOOL WINAPI
RosOpenGLGetAdapterLuid(HDC hdc, LUID *luid)
{
    struct wgl_dc_data *data;

    if (hdc == NULL || luid == NULL)
        return FALSE;
    data = IntGetDcData(hdc);
    if (data == NULL || data->icd_data == NULL || !data->AdapterLuidValid)
        return FALSE;
    *luid = data->AdapterLuid;
    return TRUE;
}

static BOOL
IntGetWddmIcdInfo(
    HDC hdc,
    ICD_DRIVER_NAME *DrvInfo,
    WCHAR DllName[MAX_PATH],
    DWORD *Flags,
    LUID *AdapterLuid);

static VOID APIENTRY
wglSetCurrentValue(PVOID Value)
{
    IntSetCurrentICDPrivate(Value);
}

static PVOID APIENTRY
wglGetCurrentValue(VOID)
{
    return IntGetCurrentICDPrivate();
}

static DHGLRC APIENTRY
wglGetDHGLRC(HGLRC hglrc)
{
    struct wgl_context *Context = get_context(hglrc);

    if (Context == NULL)
    {
        SetLastError(ERROR_INVALID_HANDLE);
        return 0;
    }
    return Context->dhglrc;
}

typedef HRESULT (WINAPI *PFN_DWM_DX_GET_WINDOW_SHARED_SURFACE)(
    HWND, LUID, HMONITOR, DWORD, UINT *, HANDLE *, ULONGLONG *);
typedef HRESULT (WINAPI *PFN_DWM_DX_UPDATE_WINDOW_SHARED_SURFACE)(
    HWND, ULONGLONG, DWORD, HMONITOR, const RECT *);
typedef HRESULT (WINAPI *PFN_DWM_DX_PUBLISH_WINDOW_SURFACE)(
    HWND, LUID, HANDLE, UINT, UINT, HANDLE, DWORD);
typedef HRESULT (WINAPI *PFN_DWM_DX_GET_WINDOW_GPU_SURFACE)(HWND, LUID, HANDLE *);
typedef HRESULT (WINAPI *PFN_DWM_DX_PUBLISH_WINDOW_GPU_SURFACE)(HWND);
typedef HRESULT (WINAPI *PFN_DWM_DX_BEGIN_DIRECT_PRESENT)(HWND);

static INIT_ONCE DwmDxInitOnce = INIT_ONCE_STATIC_INIT;
static PFN_DWM_DX_GET_WINDOW_SHARED_SURFACE DwmDxGetWindowSharedSurface;
static PFN_DWM_DX_UPDATE_WINDOW_SHARED_SURFACE DwmDxUpdateWindowSharedSurface;
static PFN_DWM_DX_PUBLISH_WINDOW_SURFACE DwmDxPublishWindowSurface;
static PFN_DWM_DX_GET_WINDOW_GPU_SURFACE DwmDxGetWindowGpuSurface;
static PFN_DWM_DX_PUBLISH_WINDOW_GPU_SURFACE DwmDxPublishWindowGpuSurface;
static PFN_DWM_DX_BEGIN_DIRECT_PRESENT DwmDxBeginDirectPresent;
static LONG DwmDxPresentFailureLogged;

typedef struct _WGL_ASYNC_PRESENT
{
    LIST_ENTRY Entry;
    HWND Window;
    HANDLE CompletionEvent;
    /* Set when the ICD was given CompletionEvent and the worker did not
     * consume its signal, so the next user must reset it first. */
    BOOL CompletionEventStale;
    ULONGLONG UpdateId;
    DWORD Flags;
    RECT UpdateRect;
    /* A retained present publishes the ICD's own buffer instead. */
    PWGL_PRESENTBUFFERS_CB_RETAINED Retained;
    WGL_PRESENTBUFFERS_CB_RETAINED RetainedData;
} WGL_ASYNC_PRESENT, *PWGL_ASYNC_PRESENT;

/*
 * Publishing a presented frame means waiting for the ICD's completion event
 * and then handing the surface to the compositor.  A thread-pool item per
 * frame both cost a kernel event plus a dispatch on every SwapBuffers and
 * left the publish order to the pool, which may run two frames' callbacks
 * concurrently and hand the compositor an older update last.  One owning
 * thread drains a FIFO instead, and its records keep their events, so a
 * steady stream of frames allocates nothing and publishes strictly in order.
 */
#define WGL_PUBLISH_QUEUE_LIMIT 8
#define WGL_PUBLISH_QUEUE_STALL_MS 5000

typedef struct _WGL_PUBLISH_QUEUE
{
    CRITICAL_SECTION Lock;
    LIST_ENTRY Pending;
    LIST_ENTRY Spare;
    HANDLE Wake;
    HANDLE Thread;
    HMODULE Module;
    BOOL Usable;
    /* Records handed out, bounded by WGL_PUBLISH_QUEUE_LIMIT. Producers only
     * sleep on SlotFreed while every slot is taken. */
    volatile LONG InFlight;
    volatile LONG SlotWaiters;
    HANDLE SlotFreed;
    /* Nonzero while the worker is about to sleep on Wake. */
    volatile LONG WorkerIdle;
} WGL_PUBLISH_QUEUE;

static WGL_PUBLISH_QUEUE DwmDxPublishQueue;
static INIT_ONCE DwmDxPublishOnce = INIT_ONCE_STATIC_INIT;

static VOID
IntReportDwmDxPresentFailure(const char *Stage, HRESULT Result)
{
    if (InterlockedCompareExchange(&DwmDxPresentFailureLogged, 1, 0) == 0)
    {
        ERR("DWM shared-surface present failed at %s, hr=%#lx, error=%lu\n",
            Stage, (ULONG)Result, GetLastError());
    }
}

static BOOL
IntAcquireDwmDxPublishSlot(void)
{
    ULONG Start = GetTickCount();

    for (;;)
    {
        LONG InFlight = DwmDxPublishQueue.InFlight;
        ULONG Elapsed;

        if (InFlight < WGL_PUBLISH_QUEUE_LIMIT)
        {
            if (InterlockedCompareExchange(&DwmDxPublishQueue.InFlight,
                                           InFlight + 1, InFlight) == InFlight)
                return TRUE;
            continue;
        }
        /* Register before the recheck so a release cannot miss this waiter;
         * the interlocked read keeps the recheck after the registration. */
        InterlockedIncrement(&DwmDxPublishQueue.SlotWaiters);
        if (InterlockedCompareExchange(&DwmDxPublishQueue.InFlight, 0, 0) >= WGL_PUBLISH_QUEUE_LIMIT)
        {
            Elapsed = GetTickCount() - Start;
            if (Elapsed >= WGL_PUBLISH_QUEUE_STALL_MS ||
                WaitForSingleObject(DwmDxPublishQueue.SlotFreed,
                                    WGL_PUBLISH_QUEUE_STALL_MS - Elapsed) != WAIT_OBJECT_0)
            {
                InterlockedDecrement(&DwmDxPublishQueue.SlotWaiters);
                return FALSE;
            }
        }
        InterlockedDecrement(&DwmDxPublishQueue.SlotWaiters);
    }
}

static VOID
IntReleaseDwmDxPublishSlot(void)
{
    InterlockedDecrement(&DwmDxPublishQueue.InFlight);
    if (InterlockedCompareExchange(&DwmDxPublishQueue.SlotWaiters, 0, 0) != 0)
        SetEvent(DwmDxPublishQueue.SlotFreed);
}

/* Completes one record and keeps its event for the next frame. */
static BOOL
IntPublishDwmDxPresentRecycle(PWGL_ASYNC_PRESENT Present)
{
    HRESULT Result;
    BOOL Succeeded;

    if (Present->Retained != NULL)
    {
        const WGL_PRESENTBUFFERS_CB_RETAINED *Retained = Present->Retained;

        Result = E_FAIL;
        if (WaitForSingleObject(Retained->CompletionEvent, INFINITE) == WAIT_OBJECT_0)
        {
            Result = DwmDxPublishWindowSurface(Present->Window,
                                               Retained->Base.AdapterLuid,
                                               Retained->SharedSurface,
                                               Retained->Width,
                                               Retained->Height,
                                               Retained->ReleaseEvent,
                                               (Retained->Flags & WGL_PRESENTBUFFERS_SCANOUT) ?
                                                   DWM_DX_PUBLISH_SCANOUT : 0);
        }
        /* A buffer DWM never received is the ICD's again. */
        if (FAILED(Result))
            SetEvent(Retained->ReleaseEvent);
        goto Recycle;
    }

    if (WaitForSingleObject(Present->CompletionEvent, INFINITE) != WAIT_OBJECT_0)
    {
        IntReportDwmDxPresentFailure("completion_wait",
                                     HRESULT_FROM_WIN32(GetLastError()));
        Result = E_FAIL;
    }
    else
    {
        Present->CompletionEventStale = FALSE;
        Result = DwmDxUpdateWindowSharedSurface(Present->Window,
                                                 Present->UpdateId,
                                                 Present->Flags,
                                                 NULL,
                                                 &Present->UpdateRect);
        if (FAILED(Result))
            IntReportDwmDxPresentFailure("publish", Result);
    }
    if (FAILED(Result))
    {
        (void)DwmDxUpdateWindowSharedSurface(Present->Window,
                                             Present->UpdateId,
                                             DWM_DX_UPDATE_CANCEL |
                                             (Present->Flags & DWM_DX_REDIRECTION_GDI_SURFACE),
                                             NULL,
                                             NULL);
    }
Recycle:
    Succeeded = SUCCEEDED(Result);
    Present->Retained = NULL;

    EnterCriticalSection(&DwmDxPublishQueue.Lock);
    InsertHeadList(&DwmDxPublishQueue.Spare, &Present->Entry);
    LeaveCriticalSection(&DwmDxPublishQueue.Lock);
    IntReleaseDwmDxPublishSlot();
    return Succeeded;
}

static DWORD WINAPI
IntPublishDwmDxQueueThread(PVOID Parameter)
{
    (void)Parameter;
    for (;;)
    {
        PWGL_ASYNC_PRESENT Present = NULL;
        PLIST_ENTRY Entry;

        EnterCriticalSection(&DwmDxPublishQueue.Lock);
        if (!IsListEmpty(&DwmDxPublishQueue.Pending))
        {
            Entry = RemoveHeadList(&DwmDxPublishQueue.Pending);
            Present = CONTAINING_RECORD(Entry, WGL_ASYNC_PRESENT, Entry);
        }
        LeaveCriticalSection(&DwmDxPublishQueue.Lock);

        if (Present == NULL)
        {
            /* Announce the sleep, then look once more: a producer that
             * queued before seeing the flag has already skipped its wake. */
            InterlockedExchange(&DwmDxPublishQueue.WorkerIdle, 1);
            EnterCriticalSection(&DwmDxPublishQueue.Lock);
            Entry = IsListEmpty(&DwmDxPublishQueue.Pending) ? NULL : DwmDxPublishQueue.Pending.Flink;
            LeaveCriticalSection(&DwmDxPublishQueue.Lock);
            if (Entry == NULL)
                (void)WaitForSingleObject(DwmDxPublishQueue.Wake, INFINITE);
            InterlockedExchange(&DwmDxPublishQueue.WorkerIdle, 0);
            continue;
        }
        (void)IntPublishDwmDxPresentRecycle(Present);
    }
    return 0;
}

static BOOL CALLBACK
IntInitDwmDxPublishQueue(PINIT_ONCE Once, PVOID Parameter, PVOID *Context)
{
    DWORD ThreadId;

    (void)Once; (void)Parameter; (void)Context;
    InitializeListHead(&DwmDxPublishQueue.Pending);
    InitializeListHead(&DwmDxPublishQueue.Spare);
    if (!InitializeCriticalSectionAndSpinCount(&DwmDxPublishQueue.Lock, 4000))
        return TRUE;
    DwmDxPublishQueue.Wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    DwmDxPublishQueue.SlotFreed = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (DwmDxPublishQueue.Wake == NULL || DwmDxPublishQueue.SlotFreed == NULL)
        goto Failed;
    /* The process-wide worker can outlive the application's last OpenGL
     * context and FreeLibrary call. Keep its code and queue storage loaded
     * for its lifetime, including when it is asleep with no pending frames. */
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            (LPCWSTR)IntPublishDwmDxQueueThread,
                            &DwmDxPublishQueue.Module))
        goto Failed;
    DwmDxPublishQueue.Thread = CreateThread(NULL, 0, IntPublishDwmDxQueueThread,
                                            NULL, 0, &ThreadId);
    if (DwmDxPublishQueue.Thread == NULL)
        goto Failed;
    DwmDxPublishQueue.Usable = TRUE;
    return TRUE;

Failed:
    if (DwmDxPublishQueue.Module != NULL)
        FreeLibrary(DwmDxPublishQueue.Module);
    DwmDxPublishQueue.Module = NULL;
    if (DwmDxPublishQueue.Wake != NULL)
        CloseHandle(DwmDxPublishQueue.Wake);
    if (DwmDxPublishQueue.SlotFreed != NULL)
        CloseHandle(DwmDxPublishQueue.SlotFreed);
    DwmDxPublishQueue.Wake = NULL;
    DwmDxPublishQueue.SlotFreed = NULL;
    DeleteCriticalSection(&DwmDxPublishQueue.Lock);
    return TRUE;
}

/*
 * Hands back a record whose completion event is already created and reset.
 * Returns NULL when the queue is unusable or already holds the frames the
 * compositor has yet to consume, so the caller publishes inline and the
 * producer feels the backpressure instead of growing this list.
 */
static VOID IntReleaseDwmDxPublishRecord(PWGL_ASYNC_PRESENT Present);

static PWGL_ASYNC_PRESENT
IntAcquireDwmDxPublishRecord(void)
{
    PWGL_ASYNC_PRESENT Present = NULL;
    PLIST_ENTRY Entry;

    (void)InitOnceExecuteOnce(&DwmDxPublishOnce, IntInitDwmDxPublishQueue,
                              NULL, NULL);
    if (!DwmDxPublishQueue.Usable)
        return NULL;

    /* Waiting here throttles the producer to the frames the compositor can
     * still take. Publishing inline instead would overtake everything this
     * queue already holds. */
    if (!IntAcquireDwmDxPublishSlot())
        return NULL;

    EnterCriticalSection(&DwmDxPublishQueue.Lock);
    if (!IsListEmpty(&DwmDxPublishQueue.Spare))
    {
        Entry = RemoveHeadList(&DwmDxPublishQueue.Spare);
        Present = CONTAINING_RECORD(Entry, WGL_ASYNC_PRESENT, Entry);
    }
    LeaveCriticalSection(&DwmDxPublishQueue.Lock);

    if (Present != NULL)
    {
        if (!Present->CompletionEventStale || ResetEvent(Present->CompletionEvent))
        {
            Present->CompletionEventStale = FALSE;
            return Present;
        }
        IntReleaseDwmDxPublishRecord(Present);
        return NULL;
    }

    Present = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Present));
    if (Present != NULL)
    {
        Present->CompletionEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (Present->CompletionEvent != NULL)
            return Present;
        HeapFree(GetProcessHeap(), 0, Present);
    }
    IntReleaseDwmDxPublishSlot();
    return NULL;
}

static VOID
IntReleaseDwmDxPublishRecord(PWGL_ASYNC_PRESENT Present)
{
    EnterCriticalSection(&DwmDxPublishQueue.Lock);
    InsertHeadList(&DwmDxPublishQueue.Spare, &Present->Entry);
    LeaveCriticalSection(&DwmDxPublishQueue.Lock);
    IntReleaseDwmDxPublishSlot();
}

/* Publishes in submission order behind whatever this queue already holds. */
static VOID
IntQueueDwmDxPublishRecord(PWGL_ASYNC_PRESENT Present)
{
    EnterCriticalSection(&DwmDxPublishQueue.Lock);
    InsertTailList(&DwmDxPublishQueue.Pending, &Present->Entry);
    LeaveCriticalSection(&DwmDxPublishQueue.Lock);
    if (InterlockedExchange(&DwmDxPublishQueue.WorkerIdle, 0) != 0)
        SetEvent(DwmDxPublishQueue.Wake);
}

static NTSTATUS
IntOpenAdapterFromWindowMonitor(
    HDC hdc,
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *OpenAdapter)
{
    MONITORINFOEXW MonitorInfo;
    HMONITOR Monitor;
    HWND Window;

    Window = WindowFromDC(hdc);
    if (Window == NULL)
        return STATUS_INVALID_HANDLE;

    Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
    if (Monitor == NULL)
        return STATUS_NOT_FOUND;

    RtlZeroMemory(&MonitorInfo, sizeof(MonitorInfo));
    MonitorInfo.cbSize = sizeof(MonitorInfo);
    if (!GetMonitorInfoW(Monitor, (MONITORINFO *)&MonitorInfo) ||
        MonitorInfo.szDevice[0] == UNICODE_NULL)
    {
        return STATUS_NOT_FOUND;
    }

    RtlZeroMemory(OpenAdapter, sizeof(*OpenAdapter));
    lstrcpynW(OpenAdapter->DeviceName, MonitorInfo.szDevice,
              ARRAYSIZE(OpenAdapter->DeviceName));
    return D3DKMTOpenAdapterFromGdiDisplayName(OpenAdapter);
}

static VOID
IntCloseAdapter(D3DKMT_HANDLE Adapter)
{
    D3DKMT_CLOSEADAPTER CloseAdapter;

    if (Adapter == 0)
        return;

    RtlZeroMemory(&CloseAdapter, sizeof(CloseAdapter));
    CloseAdapter.hAdapter = Adapter;
    (void)D3DKMTCloseAdapter(&CloseAdapter);
}

static BOOL CALLBACK
IntLoadDwmDxCallbacks(PINIT_ONCE InitOnce, PVOID Parameter, PVOID *Context)
{
    HMODULE Module;

    UNREFERENCED_PARAMETER(InitOnce);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);

    Module = LoadLibraryW(L"dwmapi.dll");
    if (Module == NULL)
        return TRUE;

    DwmDxGetWindowSharedSurface =
        (PFN_DWM_DX_GET_WINDOW_SHARED_SURFACE)
            GetProcAddress(Module, (LPCSTR)(ULONG_PTR)100);
    DwmDxUpdateWindowSharedSurface =
        (PFN_DWM_DX_UPDATE_WINDOW_SHARED_SURFACE)
            GetProcAddress(Module, (LPCSTR)(ULONG_PTR)101);
    DwmDxPublishWindowSurface =
        (PFN_DWM_DX_PUBLISH_WINDOW_SURFACE)
            GetProcAddress(Module, "DwmpDxPublishWindowSurface");
    DwmDxGetWindowGpuSurface =
        (PFN_DWM_DX_GET_WINDOW_GPU_SURFACE)
            GetProcAddress(Module, "DwmpDxGetWindowGpuSurface");
    DwmDxBeginDirectPresent =
        (PFN_DWM_DX_BEGIN_DIRECT_PRESENT)
            GetProcAddress(Module, "DwmpDxBeginDirectPresent");
    DwmDxPublishWindowGpuSurface =
        (PFN_DWM_DX_PUBLISH_WINDOW_GPU_SURFACE)
            GetProcAddress(Module, "DwmpDxPublishWindowGpuSurface");
    return TRUE;
}

static VOID APIENTRY
wglGetAdapterLuid(HDC hdc, LUID *AdapterLuid)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME OpenDisplayAdapter;
    D3DKMT_OPENADAPTERFROMHDC OpenAdapter;
    ICD_DRIVER_NAME DrvInfo;
    WCHAR DllName[MAX_PATH];
    DWORD Flags;
    NTSTATUS Status;

    if (AdapterLuid == NULL)
        return;
    AdapterLuid->LowPart = 0;
    AdapterLuid->HighPart = 0;
    if (hdc == NULL)
        return;

    /* The ICD calls this on every present; answer from the identity captured
     * when the ICD was bound to this DC instead of re-opening the adapter. */
    {
        struct wgl_dc_data *DcData = IntGetDcData(hdc);

        if (DcData != NULL && DcData->icd_data != NULL &&
            DcData->AdapterLuidValid)
        {
            *AdapterLuid = DcData->AdapterLuid;
            return;
        }
    }

    RtlZeroMemory(&DrvInfo, sizeof(DrvInfo));
    RtlZeroMemory(DllName, sizeof(DllName));
    if (IntGetWddmIcdInfo(hdc, &DrvInfo, DllName, &Flags, AdapterLuid))
        return;

    Status = IntOpenAdapterFromWindowMonitor(hdc, &OpenDisplayAdapter);
    if (NT_SUCCESS(Status) && OpenDisplayAdapter.hAdapter != 0)
    {
        *AdapterLuid = OpenDisplayAdapter.AdapterLuid;
        IntCloseAdapter(OpenDisplayAdapter.hAdapter);
        return;
    }

    RtlZeroMemory(&OpenAdapter, sizeof(OpenAdapter));
    OpenAdapter.hDc = hdc;
    if (NT_SUCCESS(D3DKMTOpenAdapterFromHdc(&OpenAdapter)) &&
        OpenAdapter.hAdapter != 0)
    {
        *AdapterLuid = OpenAdapter.AdapterLuid;
        IntCloseAdapter(OpenAdapter.hAdapter);
        return;
    }

}

static BOOL
IntQueryWddmOpenGlInfo(
    D3DKMT_HANDLE Adapter,
    D3DKMT_OPENGLINFO *OpenGlInfo)
{
    D3DKMT_QUERYADAPTERINFO QueryInfo;
    NTSTATUS Status;

    if (Adapter == 0 || OpenGlInfo == NULL)
        return FALSE;

    RtlZeroMemory(OpenGlInfo, sizeof(*OpenGlInfo));
    RtlZeroMemory(&QueryInfo, sizeof(QueryInfo));
    QueryInfo.hAdapter = Adapter;
    QueryInfo.Type = KMTQAITYPE_UMOPENGLINFO;
    QueryInfo.pPrivateDriverData = OpenGlInfo;
    QueryInfo.PrivateDriverDataSize = sizeof(*OpenGlInfo);
    Status = D3DKMTQueryAdapterInfo(&QueryInfo);
    OpenGlInfo->UmdOpenGlIcdFileName[
        ARRAYSIZE(OpenGlInfo->UmdOpenGlIcdFileName) - 1] = UNICODE_NULL;
    return NT_SUCCESS(Status) && OpenGlInfo->UmdOpenGlIcdFileName[0] != UNICODE_NULL;
}

static BOOL APIENTRY
wglPresentBuffersDirect(HDC hdc,
                        struct ICD_Data *IcdData,
                        const WGL_PRESENTBUFFERS_CB *CallbackData)
{
    WGL_PRESENTBUFFERS PresentData;

    RtlZeroMemory(&PresentData, sizeof(PresentData));
    PresentData.AdapterLuid = CallbackData->AdapterLuid;
    PresentData.PrivateData = CallbackData->PrivateData;

    return IcdData->DrvPresentBuffers(hdc, &PresentData);
}

/* GDI draws into a window whose frames are presented: the next frame belongs into the same picture. The frames
 * that are still queued come first. */
static BOOL
IntBeginDirectPresent(HWND Window)
{
    ULONG Start, Elapsed;

    if (GetPropW(Window, DWM_PROP_DIRECT_PRESENT) == NULL || DwmDxBeginDirectPresent == NULL)
        return FALSE;
    if (DwmDxPublishQueue.Usable)
    {
        Start = GetTickCount();
        InterlockedIncrement(&DwmDxPublishQueue.SlotWaiters);
        while (InterlockedCompareExchange(&DwmDxPublishQueue.InFlight, 0, 0) != 0)
        {
            Elapsed = GetTickCount() - Start;
            if (Elapsed >= WGL_PUBLISH_QUEUE_STALL_MS ||
                WaitForSingleObject(DwmDxPublishQueue.SlotFreed, WGL_PUBLISH_QUEUE_STALL_MS - Elapsed) != WAIT_OBJECT_0)
            {
                break;
            }
        }
        InterlockedDecrement(&DwmDxPublishQueue.SlotWaiters);
    }
    return DwmDxBeginDirectPresent(Window) == S_OK;
}

/* A retained buffer that is presented directly is the ICD's again. */
static BOOL
IntPresentRetainedDirect(HDC hdc,
                         struct ICD_Data *IcdData,
                         const WGL_PRESENTBUFFERS_CB_RETAINED *Retained)
{
    BOOL Result = wglPresentBuffersDirect(hdc, IcdData, &Retained->Base);

    SetEvent(Retained->ReleaseEvent);
    return Result;
}

/* The ICD rotates its own buffers, so each frame is published as it is,
 * in order, once its rendering is complete. */
static BOOL
IntPresentRetained(HDC hdc,
                   HWND Window,
                   struct ICD_Data *IcdData,
                   const WGL_PRESENTBUFFERS_CB_RETAINED *Retained)
{
    PWGL_ASYNC_PRESENT AsyncPresent;
    HRESULT Result;

    if (DwmDxPublishWindowSurface == NULL || Retained->SharedSurface == NULL)
        return IntPresentRetainedDirect(hdc, IcdData, Retained);

    AsyncPresent = IntAcquireDwmDxPublishRecord();
    if (AsyncPresent != NULL)
    {
        AsyncPresent->Window = Window;
        AsyncPresent->RetainedData = *Retained;
        AsyncPresent->Retained = &AsyncPresent->RetainedData;
        IntQueueDwmDxPublishRecord(AsyncPresent);
        return TRUE;
    }
    if (DwmDxPublishQueue.Usable)
    {
        /* The queue has not drained; publishing here would overtake it. */
        IntReportDwmDxPresentFailure("publish_congested", E_PENDING);
        SetEvent(Retained->ReleaseEvent);
        return FALSE;
    }

    Result = E_FAIL;
    if (WaitForSingleObject(Retained->CompletionEvent, INFINITE) == WAIT_OBJECT_0)
    {
        Result = DwmDxPublishWindowSurface(Window,
                                           Retained->Base.AdapterLuid,
                                           Retained->SharedSurface,
                                           Retained->Width,
                                           Retained->Height,
                                           Retained->ReleaseEvent,
                                           (Retained->Flags & WGL_PRESENTBUFFERS_SCANOUT) ?
                                               DWM_DX_PUBLISH_SCANOUT : 0);
    }
    if (FAILED(Result))
    {
        IntReportDwmDxPresentFailure("publish_retained", Result);
        SetEvent(Retained->ReleaseEvent);
        return FALSE;
    }
    return TRUE;
}

static BOOL
IntPresentRetainedBuffers(HDC hdc, const WGL_PRESENTBUFFERS_CB_RETAINED *Retained)
{
    struct wgl_dc_data *DcData;
    struct ICD_Data *IcdData;
    RECT ClientRect;
    HWND Window;

    Window = WindowFromDC(hdc);
    DcData = IntGetDcData(hdc);
    IcdData = (DcData != NULL && DcData->icd_data != NULL) ?
        DcData->icd_data : IntGetIcdData(hdc, NULL, NULL);
    if (Window == NULL || IcdData == NULL || IcdData->DrvPresentBuffers == NULL ||
        !GetClientRect(Window, &ClientRect))
    {
        SetEvent(Retained->ReleaseEvent);
        return FALSE;
    }

    /* Invisible windows and DWM's own output are not composed. */
    if (IsIconic(Window) || IsRectEmpty(&ClientRect) || !IsWindowVisible(Window) ||
        GetPropW(Window, DWM_PROP_GPU_OUTPUT) != NULL)
    {
        return IntPresentRetainedDirect(hdc, IcdData, Retained);
    }

    (void)InitOnceExecuteOnce(&DwmDxInitOnce, IntLoadDwmDxCallbacks,
                              NULL, NULL);
    if (IntBeginDirectPresent(Window))
        return IntPresentRetainedDirect(hdc, IcdData, Retained);
    return IntPresentRetained(hdc, Window, IcdData, Retained);
}

static BOOL
IntPresentGpuSurface(HDC hdc,
                     HWND Window,
                     struct ICD_Data *IcdData,
                     const WGL_PRESENTBUFFERS_CB *CallbackData,
                     BOOL *Unavailable)
{
    WGL_PRESENTBUFFERS PresentData;
    HANDLE SharedSurface = NULL;
    HRESULT Result;

    if (Unavailable != NULL)
        *Unavailable = FALSE;
    if (DwmDxGetWindowGpuSurface == NULL || DwmDxPublishWindowGpuSurface == NULL)
    {
        if (Unavailable != NULL)
        {
            *Unavailable = TRUE;
            return FALSE;
        }
        IntReportDwmDxPresentFailure("gpu_callbacks", E_NOINTERFACE);
        return FALSE;
    }

    Result = DwmDxGetWindowGpuSurface(Window, CallbackData->AdapterLuid, &SharedSurface);
    if (FAILED(Result) || SharedSurface == NULL)
    {
        if (Unavailable != NULL)
        {
            *Unavailable = TRUE;
            return FALSE;
        }
        IntReportDwmDxPresentFailure("gpu_surface", Result);
        return FALSE;
    }

    RtlZeroMemory(&PresentData, sizeof(PresentData));
    PresentData.hSurface = SharedSurface;
    PresentData.AdapterLuid = CallbackData->AdapterLuid;
    PresentData.PrivateData = CallbackData->PrivateData;
    if (!IcdData->DrvPresentBuffers(hdc, &PresentData))
    {
        IntReportDwmDxPresentFailure("icd_present_gpu", E_FAIL);
        return FALSE;
    }
    Result = DwmDxPublishWindowGpuSurface(Window);
    if (FAILED(Result))
    {
        IntReportDwmDxPresentFailure("publish_gpu", Result);
        return FALSE;
    }
    return TRUE;
}

static BOOL APIENTRY
wglPresentBuffers(HDC hdc, WGL_PRESENTBUFFERS_CB *CallbackData)
{
    const WGL_PRESENTBUFFERS_CB_RETAINED *Retained;
    struct ICD_Data *IcdData;
    struct wgl_dc_data *DcData;
    PWGL_ASYNC_PRESENT AsyncPresent = NULL;
    WGL_PRESENTBUFFERS PresentData;
    WGL_PRESENTBUFFERS2 PresentData2;
    HWND Window;
    POINT ClientOrigin = {0, 0};
    RECT ClientRect;
    RECT WindowRect;
    RECT UpdateRect;
    HANDLE SharedSurface = NULL;
    ULONGLONG UpdateId = 0;
    UINT Format = 0;
    DWORD SurfaceFlags;
    BOOL Redirected = FALSE;
    HRESULT Result;

    if (hdc == NULL || CallbackData == NULL ||
        (CallbackData->Version != 2 && CallbackData->Version != 3 &&
         CallbackData->Version != WGL_PRESENTBUFFERS_CB_RETAINED_VERSION) ||
        CallbackData->SyncType > 1)
    {
        return FALSE;
    }
    Retained = CallbackData->Version == WGL_PRESENTBUFFERS_CB_RETAINED_VERSION ?
        CONTAINING_RECORD(CallbackData, WGL_PRESENTBUFFERS_CB_RETAINED, Base) : NULL;
    if (Retained != NULL)
        return IntPresentRetainedBuffers(hdc, Retained);

    Window = WindowFromDC(hdc);
    if (Window == NULL)
        return FALSE;

    /* The ICD update is relative to the window surface, including its
     * non-client area. The shared surface contains only client pixels. */
    if (!ClientToScreen(Window, &ClientOrigin) || !GetWindowRect(Window, &WindowRect))
        return FALSE;
    UpdateRect = CallbackData->UpdateRect;
    OffsetRect(&UpdateRect, WindowRect.left - ClientOrigin.x, WindowRect.top - ClientOrigin.y);

    /* The ICD presents on every frame; use the ICD already bound to this DC
     * instead of re-running ICD discovery (adapter open/query/close). */
    DcData = IntGetDcData(hdc);
    IcdData = (DcData != NULL && DcData->icd_data != NULL) ?
        DcData->icd_data : IntGetIcdData(hdc, NULL, NULL);
    if (IcdData == NULL || IcdData->DrvPresentBuffers == NULL)
    {
        IntReportDwmDxPresentFailure("icd_callback", E_NOINTERFACE);
        return FALSE;
    }

    /* An empty client has no shared allocation, and the compositor never
     * redirects an invisible window (including message-only windows). Still
     * call the ICD so it can finish the present and update its framebuffer. */
    if (!GetClientRect(Window, &ClientRect))
        return FALSE;
    if (IsIconic(Window) || IsRectEmpty(&ClientRect) || !IsWindowVisible(Window))
        return wglPresentBuffersDirect(hdc, IcdData, CallbackData);

    /* DWM's registered output swapchain is already the completed desktop.
     * Keep it in its render allocation so win32k can promote the ensuing KMT
     * present to a direct scanout flip. */
    if (GetPropW(Window, DWM_PROP_GPU_OUTPUT) != NULL)
        return wglPresentBuffersDirect(hdc, IcdData, CallbackData);

    (void)InitOnceExecuteOnce(&DwmDxInitOnce, IntLoadDwmDxCallbacks,
                              NULL, NULL);
    if (DwmDxGetWindowSharedSurface == NULL ||
        DwmDxUpdateWindowSharedSurface == NULL)
    {
        IntReportDwmDxPresentFailure("load_callbacks", E_NOINTERFACE);
        return wglPresentBuffersDirect(hdc, IcdData, CallbackData);
    }

    if (IntBeginDirectPresent(Window))
        return wglPresentBuffersDirect(hdc, IcdData, CallbackData);

    /* The compositor takes a redirected window's frames from a texture the adapter's D3D driver shares with it;
     * an OS-created surface only serves an adapter without one. */
    if (InterlockedCompareExchange(&IcdData->PreferGpuSurface, 0, 0) != 0)
    {
        BOOL GpuSurfaceUnavailable;
        BOOL Presented = IntPresentGpuSurface(hdc, Window, IcdData, CallbackData, &GpuSurfaceUnavailable);

        if (!GpuSurfaceUnavailable)
            return Presented;
    }

    SurfaceFlags = CallbackData->SyncType;
    if (ClientOrigin.x != WindowRect.left || ClientOrigin.y != WindowRect.top ||
        ClientRect.right != WindowRect.right - WindowRect.left ||
        ClientRect.bottom != WindowRect.bottom - WindowRect.top)
    {
        SurfaceFlags |= DWM_DX_REDIRECTION_GDI_SURFACE;
    }
    Result = DwmDxGetWindowSharedSurface(Window,
                                         CallbackData->AdapterLuid,
                                         NULL,
                                         SurfaceFlags,
                                         &Format,
                                         &SharedSurface,
                                         &UpdateId);
    if (FAILED(Result) && (SurfaceFlags & DWM_DX_REDIRECTION_GDI_SURFACE) != 0)
    {
        SurfaceFlags = CallbackData->SyncType;
        Result = DwmDxGetWindowSharedSurface(Window,
                                             CallbackData->AdapterLuid,
                                             NULL,
                                             SurfaceFlags,
                                             &Format,
                                             &SharedSurface,
                                             &UpdateId);
    }
    if ((SurfaceFlags & DWM_DX_REDIRECTION_GDI_SURFACE) != 0)
        UpdateRect = CallbackData->UpdateRect;
    if (Result == DWM_S_GDI_REDIRECTION_SURFACE_BLT_VIA_GDI)
        return wglPresentBuffersDirect(hdc, IcdData, CallbackData);
    if (Result == S_FALSE)
        return TRUE; /* compositor intentionally dropped this immediate frame */
    if (FAILED(Result))
    {
        if (Result == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED))
        {
            InterlockedExchange(&IcdData->PreferGpuSurface, 1);
            return IntPresentGpuSurface(hdc, Window, IcdData, CallbackData, NULL);
        }
        IntReportDwmDxPresentFailure("get_surface", Result);
        if (Result == HRESULT_FROM_WIN32(ERROR_NOT_READY) ||
            Result == DWM_E_COMPOSITIONDISABLED)
        {
            return wglPresentBuffersDirect(hdc, IcdData, CallbackData);
        }
        return FALSE;
    }
    if (SharedSurface == NULL || UpdateId == 0)
    {
        IntReportDwmDxPresentFailure("get_surface_contract", E_UNEXPECTED);
        return FALSE;
    }

    RtlZeroMemory(&PresentData, sizeof(PresentData));
    PresentData.hSurface = SharedSurface;
    PresentData.AdapterLuid = CallbackData->AdapterLuid;
    PresentData.PresentToken = UpdateId;
    PresentData.PrivateData = CallbackData->PrivateData;
    if (CallbackData->Version >= 3 && IcdData->DrvPresentBuffers2 != NULL)
    {
        /* NULL only means this frame publishes inline, which is correct but
         * slower; it is not a presentation failure. */
        AsyncPresent = IntAcquireDwmDxPublishRecord();
        if (AsyncPresent == NULL && DwmDxPublishQueue.Usable)
        {
            /* The queue is alive but has not drained. Dropping this frame
             * keeps the published order intact; an inline publish would not. */
            IntReportDwmDxPresentFailure("publish_congested", E_PENDING);
            goto Cancel;
        }
        if (AsyncPresent != NULL)
        {
            AsyncPresent->Window = Window;
            AsyncPresent->UpdateId = UpdateId;
            AsyncPresent->Flags = SurfaceFlags;
            AsyncPresent->UpdateRect = UpdateRect;
        }
    }

    if (DcData != NULL)
    {
        DcData->RedirectSurface = (SurfaceFlags & DWM_DX_REDIRECTION_GDI_SURFACE) ? SharedSurface : NULL;
        DcData->RedirectUpdateId = UpdateId;
        DcData->RedirectClientOffset.x = ClientOrigin.x - WindowRect.left;
        DcData->RedirectClientOffset.y = ClientOrigin.y - WindowRect.top;
        DcData->RedirectPresented = FALSE;
    }

    if (AsyncPresent != NULL)
    {
        RtlZeroMemory(&PresentData2, sizeof(PresentData2));
        PresentData2.Size = sizeof(PresentData2);
        PresentData2.Version = WGL_PRESENTBUFFERS2_VERSION;
        PresentData2.hSurface = PresentData.hSurface;
        PresentData2.AdapterLuid = PresentData.AdapterLuid;
        PresentData2.PresentToken = PresentData.PresentToken;
        PresentData2.PrivateData = PresentData.PrivateData;
        PresentData2.CompletionEvent = AsyncPresent->CompletionEvent;
        AsyncPresent->CompletionEventStale = TRUE;
        Result = IcdData->DrvPresentBuffers2(hdc, &PresentData2) ? S_OK : E_FAIL;
    }
    else
    {
        Result = IcdData->DrvPresentBuffers(hdc, &PresentData) ? S_OK : E_FAIL;
    }
    if (DcData != NULL)
    {
        Redirected = DcData->RedirectSurface != NULL && DcData->RedirectPresented;
        DcData->RedirectSurface = NULL;
        DcData->RedirectPresented = FALSE;
    }
    if (FAILED(Result))
    {
        BOOL GpuSurfaceUnavailable;
        BOOL Presented;

        if (AsyncPresent != NULL)
        {
            IntReleaseDwmDxPublishRecord(AsyncPresent);
            AsyncPresent = NULL;
        }
        (void)DwmDxUpdateWindowSharedSurface(Window,
                                             UpdateId,
                                             DWM_DX_UPDATE_CANCEL |
                                             (SurfaceFlags & DWM_DX_REDIRECTION_GDI_SURFACE),
                                             NULL,
                                             NULL);
        Presented = IntPresentGpuSurface(hdc, Window, IcdData, CallbackData, &GpuSurfaceUnavailable);
        if (!GpuSurfaceUnavailable)
        {
            InterlockedExchange(&IcdData->PreferGpuSurface, 1);
            return Presented;
        }
        IntReportDwmDxPresentFailure("icd_present", E_FAIL);
        return FALSE;
    }
    if (Redirected)
    {
        if (AsyncPresent != NULL)
            IntReleaseDwmDxPublishRecord(AsyncPresent);
        return TRUE;
    }
    if (AsyncPresent != NULL)
    {
        IntQueueDwmDxPublishRecord(AsyncPresent);
        return TRUE;
    }

    Result = DwmDxUpdateWindowSharedSurface(Window,
                                             UpdateId,
                                             SurfaceFlags,
                                             NULL,
                                             &UpdateRect);
    if (SUCCEEDED(Result))
        return TRUE;

    IntReportDwmDxPresentFailure("publish", Result);

Cancel:
    /* The record never reached the queue, so its event stays for reuse. */
    if (AsyncPresent != NULL)
        IntReleaseDwmDxPublishRecord(AsyncPresent);
    (void)DwmDxUpdateWindowSharedSurface(Window,
                                         UpdateId,
                                         DWM_DX_UPDATE_CANCEL |
                                         (SurfaceFlags & DWM_DX_REDIRECTION_GDI_SURFACE),
                                         NULL,
                                         NULL);
    return FALSE;
}

static BOOL APIENTRY
wglCheckFullscreenSupport(HDC hdc, PWGL_CHECKFULLSCREENSUPPORT_CB Arguments)
{
    UNREFERENCED_PARAMETER(hdc);
    UNREFERENCED_PARAMETER(Arguments);
    return FALSE;
}

static BOOL APIENTRY
wglPresentToRedirectionSurface(HDC hdc, PWGL_PRESENTTOREDIRECTIONSURFACE_CB Arguments)
{
    struct wgl_dc_data *DcData;
    D3DKMT_PRESENT Present;
    BOOL Redirected;
    NTSTATUS Status;
    UINT Index;

    if (hdc == NULL || Arguments == NULL || Arguments->hSource == 0 ||
        Arguments->BroadcastContextCount > WGL_MAX_BROADCAST_CONTEXT ||
        (Arguments->PrivateDriverDataSize != 0 && Arguments->PrivateDriverData == NULL))
    {
        return FALSE;
    }

    RtlZeroMemory(&Present, sizeof(Present));
    Present.hContext = Arguments->hContext;
    Present.hSource = Arguments->hSource;
    Present.hDestination = Arguments->hDestination;
    Present.SrcRect = Arguments->UpdateRect;
    Present.DstRect = Arguments->UpdateRect;
    Present.Flags.Blt = 1;
    Present.Flags.SrcRectValid = 1;
    Present.Flags.DstRectValid = 1;
    Present.BroadcastContextCount = Arguments->BroadcastContextCount;
    for (Index = 0; Index < Arguments->BroadcastContextCount; ++Index)
        Present.BroadcastContext[Index] = Arguments->BroadcastContext[Index];
    Present.BroadcastSrcAllocation = Arguments->BroadcastSrcAllocation;
    Present.BroadcastDstAllocation = Arguments->BroadcastDstAllocation;
    Present.PrivateDriverDataSize = Arguments->PrivateDriverDataSize;
    Present.pPrivateDriverData = Arguments->PrivateDriverData;
    Present.hWindow = WindowFromDC(hdc);

    DcData = IntGetDcData(hdc);
    Redirected = DcData != NULL && DcData->RedirectSurface != NULL &&
                 Arguments->hSharedHandle == DcData->RedirectSurface &&
                 Arguments->UpdateId == DcData->RedirectUpdateId;
    if (Redirected)
    {
        OffsetRect(&Present.DstRect, DcData->RedirectClientOffset.x, DcData->RedirectClientOffset.y);
        Present.PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_BLT;
        Present.PresentHistoryToken.Token.Blt.hLogicalSurface = (ULONG64)(ULONG_PTR)Arguments->hSharedHandle;
        Present.PresentHistoryToken.Token.Blt.hPhysicalSurface = (ULONG64)(ULONG_PTR)Arguments->hSharedHandle;
        Present.PresentHistoryToken.Token.Blt.EventId = Arguments->UpdateId;
        Present.PresentHistoryToken.Token.Blt.DirtyRegions.NumRects = 1;
        Present.PresentHistoryToken.Token.Blt.DirtyRegions.Rects[0] = Present.DstRect;
    }
    Status = D3DKMTPresent(&Present);
    if (NT_SUCCESS(Status) && Redirected)
        DcData->RedirectPresented = TRUE;
    return NT_SUCCESS(Status);
}

static BOOL APIENTRY
wglSubmitPresentToRedirectionSurface(HDC hdc, PWGL_SUBMITPRESENTTOREDIRECTIONSURFACE_CB Arguments)
{
    UNREFERENCED_PARAMETER(hdc);
    UNREFERENCED_PARAMETER(Arguments);
    return FALSE;
}

static BOOL
IntFindSoftwareIcd(
    D3DKMT_OPENGLINFO *OpenGlInfo,
    LUID *AdapterLuid)
{
    D3DKMT_ENUMADAPTERS2 EnumAdapters;
    D3DKMT_ADAPTERINFO Infos[16];
    BOOL Found = FALSE;
    ULONG Index;

    memset(&EnumAdapters, 0, sizeof(EnumAdapters));
    memset(Infos, 0, sizeof(Infos));
    EnumAdapters.NumAdapters = ARRAYSIZE(Infos);
    EnumAdapters.pAdapters = Infos;
    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&EnumAdapters)))
        return FALSE;

    for (Index = 0; Index < EnumAdapters.NumAdapters && Index < ARRAYSIZE(Infos); ++Index)
    {
        if (!Found)
        {
            D3DKMT_ADAPTERTYPE AdapterType;
            D3DKMT_QUERYADAPTERINFO QueryInfo;

            memset(&AdapterType, 0, sizeof(AdapterType));
            memset(&QueryInfo, 0, sizeof(QueryInfo));
            QueryInfo.hAdapter = Infos[Index].hAdapter;
            QueryInfo.Type = KMTQAITYPE_ADAPTERTYPE;
            QueryInfo.pPrivateDriverData = &AdapterType;
            QueryInfo.PrivateDriverDataSize = sizeof(AdapterType);
            if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&QueryInfo)) &&
                AdapterType.SoftwareDevice &&
                AdapterType.RenderSupported &&
                IntQueryWddmOpenGlInfo(Infos[Index].hAdapter, OpenGlInfo))
            {
                if (AdapterLuid)
                    *AdapterLuid = Infos[Index].AdapterLuid;
                Found = TRUE;
            }
        }
        IntCloseAdapter(Infos[Index].hAdapter);
    }

    return Found;
}

/* The software adapter names its ICD whether or not the image has it, and display-only adapters repeat the name. */
static BOOL
IntIsMissingSoftwareIcd(
    const WCHAR *DllName)
{
    D3DKMT_OPENGLINFO OpenGlInfo;

    return !SearchPathW(NULL, DllName, NULL, 0, NULL, NULL) &&
           IntFindSoftwareIcd(&OpenGlInfo, NULL) &&
           !_wcsicmp(OpenGlInfo.UmdOpenGlIcdFileName, DllName);
}

/*
 * WDDM display miniports publish their OpenGL ICD through the adapter's
 * software key.  Querying it through D3DKMT keeps the choice tied to the HDC
 * instead of applying a process-wide registry override, which is important
 * when a hardware miniport fails and BasicDisplay owns the desktop instead.
 */
static BOOL
IntGetWddmIcdInfo(
    HDC hdc,
    ICD_DRIVER_NAME *DrvInfo,
    WCHAR DllName[MAX_PATH],
    DWORD *Flags,
    LUID *AdapterLuid)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME OpenDisplayAdapter;
    D3DKMT_OPENADAPTERFROMHDC OpenAdapter;
    D3DKMT_OPENGLINFO OpenGlInfo;
    D3DKMT_HANDLE Adapter = 0;
    LUID SelectedLuid, SoftwareLuid;
    BOOL Found = FALSE;
    NTSTATUS Status = STATUS_NOT_FOUND;

    if (!hdc || !DrvInfo || !DllName || !Flags)
        return FALSE;

    SelectedLuid.LowPart = 0;
    SelectedLuid.HighPart = 0;

    memset(&OpenAdapter, 0, sizeof(OpenAdapter));
    OpenAdapter.hDc = hdc;
    Status = D3DKMTOpenAdapterFromHdc(&OpenAdapter);
    if (NT_SUCCESS(Status) && OpenAdapter.hAdapter != 0)
    {
        Adapter = OpenAdapter.hAdapter;
        SelectedLuid = OpenAdapter.AdapterLuid;
    }

    Found = IntQueryWddmOpenGlInfo(Adapter, &OpenGlInfo);
    IntCloseAdapter(Adapter);

    /* A redirected window DC is backed by a DIB, not by the scan-out PDEV.
     * Resolve that window's monitor when the HDC-selected adapter does not
     * publish an ICD, preserving the normal HDC path for direct display DCs. */
    if (!Found)
    {
        Status = IntOpenAdapterFromWindowMonitor(hdc, &OpenDisplayAdapter);
        if (NT_SUCCESS(Status) && OpenDisplayAdapter.hAdapter != 0)
        {
            SelectedLuid = OpenDisplayAdapter.AdapterLuid;
            Found = IntQueryWddmOpenGlInfo(OpenDisplayAdapter.hAdapter,
                                           &OpenGlInfo);
            IntCloseAdapter(OpenDisplayAdapter.hAdapter);
        }
    }

    if (!Found)
    {
        Found = IntFindSoftwareIcd(&OpenGlInfo, &SoftwareLuid);
        if (Found && SelectedLuid.LowPart == 0 && SelectedLuid.HighPart == 0)
            SelectedLuid = SoftwareLuid;
    }

    if (!Found)
        return FALSE;

    lstrcpynW(DllName, OpenGlInfo.UmdOpenGlIcdFileName, MAX_PATH);
    DrvInfo->Version = OpenGlInfo.Version;
    /* WDDM's query returns one ICD interface version.  The legacy loader's
     * validation callback consumes that value through DriverVersion. */
    DrvInfo->DriverVersion = OpenGlInfo.Version;
    lstrcpynW(DrvInfo->DriverName, OpenGlInfo.UmdOpenGlIcdFileName,
              ARRAYSIZE(DrvInfo->DriverName));
    *Flags = OpenGlInfo.Flags;
    if (AdapterLuid != NULL)
        *AdapterLuid = SelectedLuid;
    return TRUE;
}

extern INT APIENTRY GdiDescribePixelFormat(HDC hdc, INT ipfd, UINT cjpfd, PPIXELFORMATDESCRIPTOR ppfd);
extern BOOL APIENTRY GdiSetPixelFormat(HDC hdc, INT ipfd);
extern BOOL APIENTRY GdiSwapBuffers(HDC hdc);

/* Drivers keep this array and call through it later, from their own threads */
static PROC IcdCallbacks[] =
{
    (PROC)wglSetCurrentValue,
    (PROC)wglGetCurrentValue,
    (PROC)wglGetDHGLRC,
    NULL,
    (PROC)wglPresentBuffers,
    (PROC)wglGetAdapterLuid,
    (PROC)wglCheckFullscreenSupport,
    (PROC)wglPresentToRedirectionSurface,
    (PROC)wglSubmitPresentToRedirectionSurface,
};

static const struct
{
    PCSTR Name;
    SIZE_T Offset;
} IcdEntryPoints[] =
{
    { "DrvCopyContext", FIELD_OFFSET(struct ICD_Data, DrvCopyContext) },
    { "DrvCreateContext", FIELD_OFFSET(struct ICD_Data, DrvCreateContext) },
    { "DrvCreateLayerContext", FIELD_OFFSET(struct ICD_Data, DrvCreateLayerContext) },
    { "DrvDeleteContext", FIELD_OFFSET(struct ICD_Data, DrvDeleteContext) },
    { "DrvDescribeLayerPlane", FIELD_OFFSET(struct ICD_Data, DrvDescribeLayerPlane) },
    { "DrvDescribePixelFormat", FIELD_OFFSET(struct ICD_Data, DrvDescribePixelFormat) },
    { "DrvGetLayerPaletteEntries", FIELD_OFFSET(struct ICD_Data, DrvGetLayerPaletteEntries) },
    { "DrvGetProcAddress", FIELD_OFFSET(struct ICD_Data, DrvGetProcAddress) },
    { "DrvReleaseContext", FIELD_OFFSET(struct ICD_Data, DrvReleaseContext) },
    { "DrvRealizeLayerPalette", FIELD_OFFSET(struct ICD_Data, DrvRealizeLayerPalette) },
    { "DrvSetContext", FIELD_OFFSET(struct ICD_Data, DrvSetContext) },
    { "DrvSetLayerPaletteEntries", FIELD_OFFSET(struct ICD_Data, DrvSetLayerPaletteEntries) },
    { "DrvSetPixelFormat", FIELD_OFFSET(struct ICD_Data, DrvSetPixelFormat) },
    { "DrvShareLists", FIELD_OFFSET(struct ICD_Data, DrvShareLists) },
    { "DrvSwapBuffers", FIELD_OFFSET(struct ICD_Data, DrvSwapBuffers) },
    { "DrvSwapLayerBuffers", FIELD_OFFSET(struct ICD_Data, DrvSwapLayerBuffers) },
};

static BOOL
IntSelectIcd(
    HDC hdc,
    ICD_DRIVER_NAME *Driver,
    WCHAR DllName[MAX_PATH],
    LUID *AdapterLuid,
    BOOL *Wddm)
{
    DWORD Flags = 0;
    DWORD Escape;
    INT Result;

    RtlZeroMemory(Driver, sizeof(*Driver));
    DllName[0] = UNICODE_NULL;
    *Wddm = FALSE;

    if (IntIsSoftwareIcdDc(hdc))
    {
        *Driver = SoftwareIcdName;
        return TRUE;
    }
    if (IntGetWddmIcdInfo(hdc, Driver, DllName, &Flags, AdapterLuid))
    {
        /* TODO: the OpenGL flags the adapter reports */
        *Wddm = TRUE;
        return TRUE;
    }

    Escape = OPENGL_GETINFO;
    if (ExtEscape(hdc, QUERYESCSUPPORT, sizeof(Escape), (LPCSTR)&Escape, 0, NULL) <= 0)
    {
        *Driver = SoftwareIcdName;
        return TRUE;
    }
    Escape = OPENGL_GETINFO_DRVNAME;
    Result = ExtEscape(hdc, OPENGL_GETINFO, sizeof(Escape), (LPCSTR)&Escape, sizeof(*Driver), (LPSTR)Driver);
    if (Result <= 0)
    {
        ERR("The display driver supports OPENGL_GETINFO but returned %d\n", Result);
        return FALSE;
    }
    Driver->DriverName[ARRAYSIZE(Driver->DriverName) - 1] = UNICODE_NULL;
    return TRUE;
}

static BOOL
IntReadRegisteredVersion(
    HKEY Drivers,
    PCWSTR DriverName,
    PCWSTR ValueName,
    ULONG Expected)
{
    DWORD Value;
    DWORD Size = sizeof(Value);
    LSTATUS Error;

    Error = RegGetValueW(Drivers, DriverName, ValueName, RRF_RT_REG_DWORD, NULL, &Value, &Size);
    if (Error != ERROR_SUCCESS)
    {
        WARN("%S has no %S value, error %ld\n", DriverName, ValueName, Error);
        return TRUE;
    }
    if (Value != Expected)
    {
        ERR("%S registers %S %lu, the display driver reports %lu\n", DriverName, ValueName, Value, Expected);
        return FALSE;
    }
    return TRUE;
}

static BOOL
IntReadIcdRegistration(
    const ICD_DRIVER_NAME *Driver,
    WCHAR DllName[MAX_PATH])
{
    HKEY Drivers;
    DWORD Size = MAX_PATH * sizeof(WCHAR);
    LSTATUS Error;
    BOOL Valid;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, OpenGLDriversKey, 0, KEY_READ, &Drivers);
    if (Error != ERROR_SUCCESS)
    {
        ERR("Cannot open the OpenGL driver registrations, error %ld\n", Error);
        return FALSE;
    }

    /* TODO: the Flags value of the registration */
    Error = RegGetValueW(Drivers, Driver->DriverName, L"DLL", RRF_RT_REG_SZ, NULL, DllName, &Size);
    Valid = (Error == ERROR_SUCCESS);
    if (!Valid)
        ERR("%S registers no DLL, error %ld\n", Driver->DriverName, Error);
    Valid = Valid && IntReadRegisteredVersion(Drivers, Driver->DriverName, L"Version", Driver->Version);
    Valid = Valid && IntReadRegisteredVersion(Drivers, Driver->DriverName, L"DriverVersion", Driver->DriverVersion);
    RegCloseKey(Drivers);
    return Valid;
}

static VOID
IntFreeIcd(
    struct ICD_Data *Data)
{
    FreeLibrary(Data->hModule);
    HeapFree(GetProcessHeap(), 0, Data);
}

static struct ICD_Data *
IntLoadIcd(
    HDC hdc,
    const ICD_DRIVER_NAME *Driver,
    PCWSTR DllName,
    DWORD *LoadError)
{
    BOOL (WINAPI *DrvValidateVersion)(ULONG Version);
    VOID (WINAPI *DrvSetCallbackProcs)(INT Count, PROC *Procs);
    struct ICD_Data *Data;
    FARPROC Proc;
    SIZE_T Index;

    Data = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Data));
    if (Data == NULL)
    {
        *LoadError = ERROR_NOT_ENOUGH_MEMORY;
        return NULL;
    }
    Data->hModule = LoadLibraryW(DllName);
    if (Data->hModule == NULL)
    {
        *LoadError = GetLastError();
        HeapFree(GetProcessHeap(), 0, Data);
        return NULL;
    }

    DrvValidateVersion = (VOID *)GetProcAddress(Data->hModule, "DrvValidateVersion");
    if (DrvValidateVersion != NULL && !DrvValidateVersion(Driver->DriverVersion))
    {
        ERR("%S refuses driver version %lu\n", DllName, Driver->DriverVersion);
        IntFreeIcd(Data);
        return NULL;
    }
    DrvSetCallbackProcs = (VOID *)GetProcAddress(Data->hModule, "DrvSetCallbackProcs");
    if (DrvSetCallbackProcs != NULL)
        DrvSetCallbackProcs(ARRAYSIZE(IcdCallbacks), IcdCallbacks);

    for (Index = 0; Index < ARRAYSIZE(IcdEntryPoints); Index++)
    {
        Proc = GetProcAddress(Data->hModule, IcdEntryPoints[Index].Name);
        if (Proc == NULL)
        {
            ERR("%S lacks %s\n", DllName, IcdEntryPoints[Index].Name);
            IntFreeIcd(Data);
            return NULL;
        }
        *(FARPROC *)((PUCHAR)Data + IcdEntryPoints[Index].Offset) = Proc;
    }
    Data->DrvPresentBuffers = (VOID *)GetProcAddress(Data->hModule, "DrvPresentBuffers");
    Data->DrvPresentBuffers2 = (VOID *)GetProcAddress(Data->hModule, "DrvPresentBuffers2");

    /* FIXME: GDI takes the pixel formats over whenever the display driver reports any */
    if (GdiDescribePixelFormat(hdc, 0, 0, NULL) != 0)
    {
        Data->DrvDescribePixelFormat = GdiDescribePixelFormat;
        Data->DrvSetPixelFormat = GdiSetPixelFormat;
        Data->DrvSwapBuffers = GdiSwapBuffers;
    }

    lstrcpynW(Data->DriverName, Driver->DriverName, ARRAYSIZE(Data->DriverName));
    TRACE("Loaded %S for %S\n", DllName, Driver->DriverName);
    return Data;
}

static struct ICD_Data *
IntAcquireIcd(
    HDC hdc,
    const ICD_DRIVER_NAME *Driver,
    PCWSTR WddmDllName,
    DWORD *LoadError)
{
    WCHAR DllName[MAX_PATH];
    struct ICD_Data *Data;
    DWORD ThreadId = GetCurrentThreadId();

    *LoadError = ERROR_SUCCESS;
    if (wcslen(Driver->DriverName) >= RTL_NUMBER_OF_FIELD(struct ICD_Data, DriverName))
    {
        ERR("Driver name %S is too long\n", Driver->DriverName);
        return NULL;
    }

    EnterCriticalSection(&IcdListLock);

    /* An ICD that enumerates DXGI from DrvValidateVersion must get the software path until its dispatch is published */
    if (IcdLoadingThreadId == ThreadId)
    {
        LeaveCriticalSection(&IcdListLock);
        return NULL;
    }

    for (Data = IcdList; Data != NULL; Data = Data->next)
    {
        if (_wcsicmp(Data->DriverName, Driver->DriverName) == 0)
        {
            LeaveCriticalSection(&IcdListLock);
            return Data;
        }
    }

    if (WddmDllName != NULL)
    {
        lstrcpynW(DllName, WddmDllName, ARRAYSIZE(DllName));
    }
    else if (!IntReadIcdRegistration(Driver, DllName))
    {
        LeaveCriticalSection(&IcdListLock);
        return NULL;
    }

    IcdLoadingThreadId = ThreadId;
    Data = IntLoadIcd(hdc, Driver, DllName, LoadError);
    if (Data != NULL)
    {
        Data->next = IcdList;
        IcdList = Data;
    }
    IcdLoadingThreadId = 0;

    LeaveCriticalSection(&IcdListLock);
    return Data;
}

struct ICD_Data *
IntGetIcdData(
    HDC hdc,
    LUID *AdapterLuid,
    BOOL *AdapterLuidValid)
{
    ICD_DRIVER_NAME Driver;
    WCHAR WddmDllName[MAX_PATH];
    LUID WddmLuid = { 0, 0 };
    struct ICD_Data *Data;
    DWORD LoadError;
    BOOL Wddm;

    if (AdapterLuid != NULL)
        RtlZeroMemory(AdapterLuid, sizeof(*AdapterLuid));
    if (AdapterLuidValid != NULL)
        *AdapterLuidValid = FALSE;

    if (!IntSelectIcd(hdc, &Driver, WddmDllName, &WddmLuid, &Wddm))
        return NULL;
    if (Wddm)
    {
        if (AdapterLuid != NULL)
            *AdapterLuid = WddmLuid;
        if (AdapterLuidValid != NULL)
            *AdapterLuidValid = TRUE;
    }

    Data = IntAcquireIcd(hdc, &Driver, Wddm ? WddmDllName : NULL, &LoadError);
    if (Data == NULL && Wddm && LoadError == ERROR_MOD_NOT_FOUND && IntIsMissingSoftwareIcd(WddmDllName))
    {
        Driver = SoftwareIcdName;
        Data = IntAcquireIcd(hdc, &Driver, NULL, &LoadError);
    }
    if (Data == NULL && LoadError != ERROR_SUCCESS)
        ERR("Cannot load the ICD of %S, error %lu\n", Driver.DriverName, LoadError);
    return Data;
}

VOID
IntDeleteAllICDs(VOID)
{
    struct ICD_Data *Data;

    EnterCriticalSection(&IcdListLock);
    while (IcdList != NULL)
    {
        Data = IcdList;
        IcdList = Data->next;
        IntFreeIcd(Data);
    }
    LeaveCriticalSection(&IcdListLock);
}
