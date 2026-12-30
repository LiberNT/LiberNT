/*
 * PROJECT:     LiberNT OpenGL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WDDM installable client driver discovery and the compositor present path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "wingdi.h"
#include "winuser.h"
#include <d3dkmthk.h>
#include <libernt/dwmframe.h>

#include "icdp.h"

WINE_DEFAULT_DEBUG_CHANNEL(opengl);

typedef HRESULT (WINAPI *PFN_DWM_DX_GET_WINDOW_SHARED_SURFACE)( HWND, LUID, HMONITOR, DWORD, UINT *, HANDLE *, ULONGLONG * );
typedef HRESULT (WINAPI *PFN_DWM_DX_UPDATE_WINDOW_SHARED_SURFACE)( HWND, ULONGLONG, DWORD, HMONITOR, const RECT * );
typedef HRESULT (WINAPI *PFN_DWM_DX_PUBLISH_WINDOW_SURFACE)( HWND, LUID, HANDLE, UINT, UINT, HANDLE, DWORD );
typedef HRESULT (WINAPI *PFN_DWM_DX_GET_WINDOW_GPU_SURFACE)( HWND, LUID, HANDLE * );
typedef HRESULT (WINAPI *PFN_DWM_DX_PUBLISH_WINDOW_GPU_SURFACE)( HWND );
typedef HRESULT (WINAPI *PFN_DWM_DX_BEGIN_DIRECT_PRESENT)( HWND );

static INIT_ONCE dwm_dx_once = INIT_ONCE_STATIC_INIT;
static PFN_DWM_DX_GET_WINDOW_SHARED_SURFACE dwm_get_window_shared_surface;
static PFN_DWM_DX_UPDATE_WINDOW_SHARED_SURFACE dwm_update_window_shared_surface;
static PFN_DWM_DX_PUBLISH_WINDOW_SURFACE dwm_publish_window_surface;
static PFN_DWM_DX_GET_WINDOW_GPU_SURFACE dwm_get_window_gpu_surface;
static PFN_DWM_DX_PUBLISH_WINDOW_GPU_SURFACE dwm_publish_window_gpu_surface;
static PFN_DWM_DX_BEGIN_DIRECT_PRESENT dwm_begin_direct_present;
static LONG dwm_present_failure_logged;

struct async_present
{
    LIST_ENTRY entry;
    HWND window;
    HANDLE completion_event;
    BOOL completion_event_stale;
    ULONGLONG update_id;
    DWORD flags;
    RECT update_rect;
    PWGL_PRESENTBUFFERS_CB_RETAINED retained;
    WGL_PRESENTBUFFERS_CB_RETAINED retained_data;
};

#define PUBLISH_QUEUE_LIMIT 8
#define PUBLISH_QUEUE_STALL_MS 5000

struct publish_queue
{
    CRITICAL_SECTION lock;
    LIST_ENTRY pending;
    LIST_ENTRY spare;
    HANDLE wake;
    HANDLE thread;
    HMODULE module;
    BOOL usable;
    volatile LONG in_flight;
    volatile LONG slot_waiters;
    HANDLE slot_freed;
    volatile LONG worker_idle;
};

static struct publish_queue publish_queue;
static INIT_ONCE publish_queue_once = INIT_ONCE_STATIC_INIT;

static void report_present_failure( const char *stage, HRESULT hr )
{
    if (!InterlockedCompareExchange( &dwm_present_failure_logged, 1, 0 ))
        ERR( "DWM shared-surface present failed at %s, hr %#lx, error %lu\n", stage, (ULONG)hr, GetLastError() );
}

static BOOL acquire_publish_slot( void )
{
    DWORD start = GetTickCount(), elapsed;
    LONG in_flight;

    for (;;)
    {
        in_flight = ReadAcquire( &publish_queue.in_flight );
        if (in_flight < PUBLISH_QUEUE_LIMIT)
        {
            if (InterlockedCompareExchange( &publish_queue.in_flight, in_flight + 1, in_flight ) == in_flight) return TRUE;
            continue;
        }

        InterlockedIncrement( &publish_queue.slot_waiters );
        if (InterlockedCompareExchange( &publish_queue.in_flight, 0, 0 ) >= PUBLISH_QUEUE_LIMIT)
        {
            elapsed = GetTickCount() - start;
            if (elapsed >= PUBLISH_QUEUE_STALL_MS ||
                WaitForSingleObject( publish_queue.slot_freed, PUBLISH_QUEUE_STALL_MS - elapsed ) != WAIT_OBJECT_0)
            {
                InterlockedDecrement( &publish_queue.slot_waiters );
                return FALSE;
            }
        }
        InterlockedDecrement( &publish_queue.slot_waiters );
    }
}

static void release_publish_slot( void )
{
    LONG in_flight = InterlockedDecrement( &publish_queue.in_flight );

    assert( in_flight >= 0 );
    if (InterlockedCompareExchange( &publish_queue.slot_waiters, 0, 0 )) SetEvent( publish_queue.slot_freed );
}

static void release_publish_record( struct async_present *present )
{
    EnterCriticalSection( &publish_queue.lock );
    InsertHeadList( &publish_queue.spare, &present->entry );
    LeaveCriticalSection( &publish_queue.lock );
    release_publish_slot();
}

static DWORD publish_flags( const WGL_PRESENTBUFFERS_CB_RETAINED *retained )
{
    return (retained->Flags & WGL_PRESENTBUFFERS_SCANOUT) ? DWM_DX_PUBLISH_SCANOUT : 0;
}

static HRESULT publish_retained( HWND window, const WGL_PRESENTBUFFERS_CB_RETAINED *retained )
{
    HRESULT hr = E_FAIL;

    if (WaitForSingleObject( retained->CompletionEvent, INFINITE ) == WAIT_OBJECT_0)
        hr = dwm_publish_window_surface( window, retained->Base.AdapterLuid, retained->SharedSurface,
                                         retained->Width, retained->Height, retained->ReleaseEvent,
                                         publish_flags( retained ) );
    if (FAILED(hr)) SetEvent( retained->ReleaseEvent );
    return hr;
}

static void cancel_shared_update( HWND window, ULONGLONG update_id, DWORD flags )
{
    dwm_update_window_shared_surface( window, update_id, DWM_DX_UPDATE_CANCEL | (flags & DWM_DX_REDIRECTION_GDI_SURFACE),
                                      NULL, NULL );
}

static HRESULT publish_shared( struct async_present *present )
{
    HRESULT hr;

    if (WaitForSingleObject( present->completion_event, INFINITE ) != WAIT_OBJECT_0)
    {
        hr = HRESULT_FROM_WIN32( GetLastError() );
        report_present_failure( "completion_wait", hr );
    }
    else
    {
        present->completion_event_stale = FALSE;
        hr = dwm_update_window_shared_surface( present->window, present->update_id, present->flags, NULL,
                                               &present->update_rect );
        if (FAILED(hr)) report_present_failure( "publish", hr );
    }
    if (FAILED(hr)) cancel_shared_update( present->window, present->update_id, present->flags );
    return hr;
}

static void publish_record( struct async_present *present )
{
    if (present->retained) publish_retained( present->window, present->retained );
    else publish_shared( present );

    present->retained = NULL;
    release_publish_record( present );
}

static struct async_present *next_pending_record( void )
{
    struct async_present *present = NULL;

    EnterCriticalSection( &publish_queue.lock );
    if (!IsListEmpty( &publish_queue.pending ))
        present = CONTAINING_RECORD( RemoveHeadList( &publish_queue.pending ), struct async_present, entry );
    LeaveCriticalSection( &publish_queue.lock );
    return present;
}

static BOOL publish_queue_empty( void )
{
    BOOL empty;

    EnterCriticalSection( &publish_queue.lock );
    empty = IsListEmpty( &publish_queue.pending );
    LeaveCriticalSection( &publish_queue.lock );
    return empty;
}

static DWORD WINAPI publish_queue_thread( void *param )
{
    struct async_present *present;

    for (;;)
    {
        if ((present = next_pending_record()))
        {
            publish_record( present );
            continue;
        }

        InterlockedExchange( &publish_queue.worker_idle, 1 );
        if (publish_queue_empty()) WaitForSingleObject( publish_queue.wake, INFINITE );
        InterlockedExchange( &publish_queue.worker_idle, 0 );
    }
    return 0;
}

static BOOL start_publish_queue( void )
{
    DWORD tid;

    if (!(publish_queue.wake = CreateEventW( NULL, FALSE, FALSE, NULL ))) return FALSE;
    if (!(publish_queue.slot_freed = CreateEventW( NULL, FALSE, FALSE, NULL ))) return FALSE;
    if (!GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (const WCHAR *)publish_queue_thread,
                             &publish_queue.module ))
        return FALSE;
    publish_queue.thread = CreateThread( NULL, 0, publish_queue_thread, NULL, 0, &tid );
    return publish_queue.thread != NULL;
}

static BOOL CALLBACK init_publish_queue( INIT_ONCE *once, void *param, void **context )
{
    InitializeListHead( &publish_queue.pending );
    InitializeListHead( &publish_queue.spare );
    if (!InitializeCriticalSectionAndSpinCount( &publish_queue.lock, 4000 )) return TRUE;

    if (start_publish_queue())
    {
        publish_queue.usable = TRUE;
        return TRUE;
    }

    if (publish_queue.module) FreeLibrary( publish_queue.module );
    if (publish_queue.wake) CloseHandle( publish_queue.wake );
    if (publish_queue.slot_freed) CloseHandle( publish_queue.slot_freed );
    publish_queue.module = NULL;
    publish_queue.wake = publish_queue.slot_freed = NULL;
    DeleteCriticalSection( &publish_queue.lock );
    return TRUE;
}

static struct async_present *acquire_publish_record( void )
{
    struct async_present *present = NULL;

    InitOnceExecuteOnce( &publish_queue_once, init_publish_queue, NULL, NULL );
    if (!publish_queue.usable) return NULL;
    if (!acquire_publish_slot()) return NULL;

    EnterCriticalSection( &publish_queue.lock );
    if (!IsListEmpty( &publish_queue.spare ))
        present = CONTAINING_RECORD( RemoveHeadList( &publish_queue.spare ), struct async_present, entry );
    LeaveCriticalSection( &publish_queue.lock );

    if (present)
    {
        if (!present->completion_event_stale || ResetEvent( present->completion_event ))
        {
            present->completion_event_stale = FALSE;
            return present;
        }
        release_publish_record( present );
        return NULL;
    }

    if ((present = calloc( 1, sizeof(*present) )))
    {
        if ((present->completion_event = CreateEventW( NULL, FALSE, FALSE, NULL ))) return present;
        free( present );
    }
    release_publish_slot();
    return NULL;
}

static void queue_publish_record( struct async_present *present )
{
    EnterCriticalSection( &publish_queue.lock );
    InsertTailList( &publish_queue.pending, &present->entry );
    LeaveCriticalSection( &publish_queue.lock );
    if (InterlockedExchange( &publish_queue.worker_idle, 0 )) SetEvent( publish_queue.wake );
}

static BOOL CALLBACK load_dwm_dx_callbacks( INIT_ONCE *once, void *param, void **context )
{
    HMODULE module;

    if (!(module = LoadLibraryW( L"dwmapi.dll" ))) return TRUE;
    dwm_get_window_shared_surface = (void *)GetProcAddress( module, (const char *)(ULONG_PTR)100 );
    dwm_update_window_shared_surface = (void *)GetProcAddress( module, (const char *)(ULONG_PTR)101 );
    dwm_publish_window_surface = (void *)GetProcAddress( module, "DwmpDxPublishWindowSurface" );
    dwm_get_window_gpu_surface = (void *)GetProcAddress( module, "DwmpDxGetWindowGpuSurface" );
    dwm_publish_window_gpu_surface = (void *)GetProcAddress( module, "DwmpDxPublishWindowGpuSurface" );
    dwm_begin_direct_present = (void *)GetProcAddress( module, "DwmpDxBeginDirectPresent" );
    return TRUE;
}

NTSTATUS icd_open_adapter_from_window_monitor( HDC hdc, D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *open )
{
    MONITORINFOEXW info;
    HMONITOR monitor;
    HWND hwnd;

    if (!(hwnd = WindowFromDC( hdc ))) return STATUS_INVALID_HANDLE;
    if (!(monitor = MonitorFromWindow( hwnd, MONITOR_DEFAULTTONEAREST ))) return STATUS_NOT_FOUND;

    memset( &info, 0, sizeof(info) );
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW( monitor, (MONITORINFO *)&info ) || !info.szDevice[0]) return STATUS_NOT_FOUND;

    memset( open, 0, sizeof(*open) );
    lstrcpynW( open->DeviceName, info.szDevice, ARRAY_SIZE(open->DeviceName) );
    return D3DKMTOpenAdapterFromGdiDisplayName( open );
}

void icd_close_adapter( D3DKMT_HANDLE adapter )
{
    D3DKMT_CLOSEADAPTER close = {0};

    if (!adapter) return;
    close.hAdapter = adapter;
    D3DKMTCloseAdapter( &close );
}

static BOOL query_opengl_info( D3DKMT_HANDLE adapter, D3DKMT_OPENGLINFO *info )
{
    D3DKMT_QUERYADAPTERINFO query = {0};
    NTSTATUS status;

    if (!adapter) return FALSE;
    memset( info, 0, sizeof(*info) );
    query.hAdapter = adapter;
    query.Type = KMTQAITYPE_UMOPENGLINFO;
    query.pPrivateDriverData = info;
    query.PrivateDriverDataSize = sizeof(*info);
    status = D3DKMTQueryAdapterInfo( &query );
    info->UmdOpenGlIcdFileName[ARRAY_SIZE(info->UmdOpenGlIcdFileName) - 1] = 0;
    return NT_SUCCESS(status) && info->UmdOpenGlIcdFileName[0];
}

static BOOL is_software_render_adapter( D3DKMT_HANDLE adapter )
{
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_ADAPTERTYPE type;

    memset( &type, 0, sizeof(type) );
    query.hAdapter = adapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    return NT_SUCCESS(D3DKMTQueryAdapterInfo( &query )) && type.SoftwareDevice && type.RenderSupported;
}

static BOOL find_software_render_icd( D3DKMT_OPENGLINFO *info, LUID *luid )
{
    D3DKMT_ADAPTERINFO adapters[16];
    D3DKMT_ENUMADAPTERS2 enum_adapters = {0};
    BOOL found = FALSE;
    ULONG i;

    memset( adapters, 0, sizeof(adapters) );
    enum_adapters.NumAdapters = ARRAY_SIZE(adapters);
    enum_adapters.pAdapters = adapters;
    if (!NT_SUCCESS(D3DKMTEnumAdapters2( &enum_adapters ))) return FALSE;

    for (i = 0; i < enum_adapters.NumAdapters && i < ARRAY_SIZE(adapters); i++)
    {
        if (!found && is_software_render_adapter( adapters[i].hAdapter ) &&
            query_opengl_info( adapters[i].hAdapter, info ))
        {
            if (!luid->LowPart && !luid->HighPart) *luid = adapters[i].AdapterLuid;
            found = TRUE;
        }
        icd_close_adapter( adapters[i].hAdapter );
    }
    return found;
}

BOOL icd_query_wddm_icd( HDC hdc, WCHAR dll_name[MAX_PATH], ULONG *version, ULONG *flags, LUID *adapter_luid )
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open_display;
    D3DKMT_OPENADAPTERFROMHDC open_hdc = {0};
    D3DKMT_OPENGLINFO info;
    LUID luid = {0};
    BOOL found = FALSE;

    if (!hdc) return FALSE;

    open_hdc.hDc = hdc;
    if (NT_SUCCESS(D3DKMTOpenAdapterFromHdc( &open_hdc )) && open_hdc.hAdapter)
    {
        luid = open_hdc.AdapterLuid;
        found = query_opengl_info( open_hdc.hAdapter, &info );
        icd_close_adapter( open_hdc.hAdapter );
    }

    if (!found && NT_SUCCESS(icd_open_adapter_from_window_monitor( hdc, &open_display )) && open_display.hAdapter)
    {
        luid = open_display.AdapterLuid;
        found = query_opengl_info( open_display.hAdapter, &info );
        icd_close_adapter( open_display.hAdapter );
    }

    if (!found) found = find_software_render_icd( &info, &luid );
    if (!found) return FALSE;

    lstrcpynW( dll_name, info.UmdOpenGlIcdFileName, MAX_PATH );
    *version = info.Version;
    *flags = info.Flags;
    if (adapter_luid) *adapter_luid = luid;
    return TRUE;
}

static struct icd_driver *present_driver( HDC hdc, struct icd_dc **dc_ret )
{
    struct icd_dc *dc = icd_get_dc( hdc );

    *dc_ret = dc;
    return dc ? dc->driver : NULL;
}

static BOOL present_direct( HDC hdc, struct icd_driver *driver, const WGL_PRESENTBUFFERS_CB *data )
{
    WGL_PRESENTBUFFERS present;

    memset( &present, 0, sizeof(present) );
    present.AdapterLuid = data->AdapterLuid;
    present.PrivateData = data->PrivateData;
    return driver->DrvPresentBuffers( hdc, &present );
}

static void wait_for_queued_frames( void )
{
    DWORD start = GetTickCount(), elapsed;

    if (!publish_queue.usable) return;
    InterlockedIncrement( &publish_queue.slot_waiters );
    while (InterlockedCompareExchange( &publish_queue.in_flight, 0, 0 ))
    {
        elapsed = GetTickCount() - start;
        if (elapsed >= PUBLISH_QUEUE_STALL_MS ||
            WaitForSingleObject( publish_queue.slot_freed, PUBLISH_QUEUE_STALL_MS - elapsed ) != WAIT_OBJECT_0)
            break;
    }
    InterlockedDecrement( &publish_queue.slot_waiters );
}

/* GDI draws into a window whose frames are presented: the next frame goes into the same picture, after the queued ones */
static BOOL begin_direct_present( HWND window )
{
    if (!dwm_begin_direct_present || !GetPropW( window, DWM_PROP_DIRECT_PRESENT )) return FALSE;
    wait_for_queued_frames();
    return dwm_begin_direct_present( window ) == S_OK;
}

static BOOL present_retained_direct( HDC hdc, struct icd_driver *driver, const WGL_PRESENTBUFFERS_CB_RETAINED *retained )
{
    BOOL ret = present_direct( hdc, driver, &retained->Base );

    SetEvent( retained->ReleaseEvent );
    return ret;
}

static BOOL present_retained_composed( HDC hdc, HWND window, struct icd_driver *driver,
                                       const WGL_PRESENTBUFFERS_CB_RETAINED *retained )
{
    struct async_present *present;
    HRESULT hr;

    if (!dwm_publish_window_surface || !retained->SharedSurface) return present_retained_direct( hdc, driver, retained );

    if ((present = acquire_publish_record()))
    {
        present->window = window;
        present->retained_data = *retained;
        present->retained = &present->retained_data;
        queue_publish_record( present );
        return TRUE;
    }
    if (publish_queue.usable)
    {
        report_present_failure( "publish_congested", E_PENDING );
        SetEvent( retained->ReleaseEvent );
        return FALSE;
    }

    hr = publish_retained( window, retained );
    if (FAILED(hr)) report_present_failure( "publish_retained", hr );
    return SUCCEEDED(hr);
}

static BOOL present_retained( HDC hdc, const WGL_PRESENTBUFFERS_CB_RETAINED *retained )
{
    HWND window = WindowFromDC( hdc );
    struct icd_driver *driver;
    struct icd_dc *dc;
    RECT client;

    driver = present_driver( hdc, &dc );
    if (!window || !driver || !driver->DrvPresentBuffers || !GetClientRect( window, &client ))
    {
        SetEvent( retained->ReleaseEvent );
        return FALSE;
    }

    if (IsIconic( window ) || IsRectEmpty( &client ) || !IsWindowVisible( window ) ||
        GetPropW( window, DWM_PROP_GPU_OUTPUT ))
        return present_retained_direct( hdc, driver, retained );

    InitOnceExecuteOnce( &dwm_dx_once, load_dwm_dx_callbacks, NULL, NULL );
    if (begin_direct_present( window )) return present_retained_direct( hdc, driver, retained );
    return present_retained_composed( hdc, window, driver, retained );
}

static BOOL present_gpu_surface( HDC hdc, HWND window, struct icd_driver *driver, const WGL_PRESENTBUFFERS_CB *data,
                                 BOOL *unavailable )
{
    WGL_PRESENTBUFFERS present;
    HANDLE surface = NULL;
    HRESULT hr;

    if (unavailable) *unavailable = FALSE;
    if (!dwm_get_window_gpu_surface || !dwm_publish_window_gpu_surface)
    {
        if (unavailable) *unavailable = TRUE;
        else report_present_failure( "gpu_callbacks", E_NOINTERFACE );
        return FALSE;
    }

    hr = dwm_get_window_gpu_surface( window, data->AdapterLuid, &surface );
    if (FAILED(hr) || !surface)
    {
        if (unavailable) *unavailable = TRUE;
        else report_present_failure( "gpu_surface", hr );
        return FALSE;
    }

    memset( &present, 0, sizeof(present) );
    present.hSurface = surface;
    present.AdapterLuid = data->AdapterLuid;
    present.PrivateData = data->PrivateData;
    if (!driver->DrvPresentBuffers( hdc, &present ))
    {
        report_present_failure( "icd_present_gpu", E_FAIL );
        return FALSE;
    }
    if (FAILED(hr = dwm_publish_window_gpu_surface( window )))
    {
        report_present_failure( "publish_gpu", hr );
        return FALSE;
    }
    return TRUE;
}

struct shared_present
{
    HWND window;
    POINT client_origin;
    RECT window_rect;
    RECT client_rect;
    RECT update_rect;
    HANDLE surface;
    ULONGLONG update_id;
    DWORD flags;
};

static HRESULT get_shared_surface( const WGL_PRESENTBUFFERS_CB *data, struct shared_present *sp )
{
    UINT format = 0;
    HRESULT hr;

    sp->flags = data->SyncType;
    if (sp->client_origin.x != sp->window_rect.left || sp->client_origin.y != sp->window_rect.top ||
        sp->client_rect.right != sp->window_rect.right - sp->window_rect.left ||
        sp->client_rect.bottom != sp->window_rect.bottom - sp->window_rect.top)
        sp->flags |= DWM_DX_REDIRECTION_GDI_SURFACE;

    hr = dwm_get_window_shared_surface( sp->window, data->AdapterLuid, NULL, sp->flags, &format, &sp->surface, &sp->update_id );
    if (FAILED(hr) && (sp->flags & DWM_DX_REDIRECTION_GDI_SURFACE))
    {
        sp->flags = data->SyncType;
        hr = dwm_get_window_shared_surface( sp->window, data->AdapterLuid, NULL, sp->flags, &format, &sp->surface, &sp->update_id );
    }
    if (sp->flags & DWM_DX_REDIRECTION_GDI_SURFACE) sp->update_rect = data->UpdateRect;
    return hr;
}

static void begin_redirect( struct icd_dc *dc, const struct shared_present *sp )
{
    if (!dc) return;
    dc->redirect_surface = (sp->flags & DWM_DX_REDIRECTION_GDI_SURFACE) ? sp->surface : NULL;
    dc->redirect_update_id = sp->update_id;
    dc->redirect_client_offset.x = sp->client_origin.x - sp->window_rect.left;
    dc->redirect_client_offset.y = sp->client_origin.y - sp->window_rect.top;
    dc->redirect_presented = FALSE;
}

static BOOL end_redirect( struct icd_dc *dc )
{
    BOOL redirected;

    if (!dc) return FALSE;
    redirected = dc->redirect_surface && dc->redirect_presented;
    dc->redirect_surface = NULL;
    dc->redirect_presented = FALSE;
    return redirected;
}

static BOOL icd_present( HDC hdc, struct icd_driver *driver, const WGL_PRESENTBUFFERS_CB *data,
                         const struct shared_present *sp, struct async_present *async )
{
    WGL_PRESENTBUFFERS present;
    WGL_PRESENTBUFFERS2 present2;

    if (async)
    {
        memset( &present2, 0, sizeof(present2) );
        present2.Size = sizeof(present2);
        present2.Version = WGL_PRESENTBUFFERS2_VERSION;
        present2.hSurface = sp->surface;
        present2.AdapterLuid = data->AdapterLuid;
        present2.PresentToken = sp->update_id;
        present2.PrivateData = data->PrivateData;
        present2.CompletionEvent = async->completion_event;
        async->completion_event_stale = TRUE;
        return driver->DrvPresentBuffers2( hdc, &present2 );
    }

    memset( &present, 0, sizeof(present) );
    present.hSurface = sp->surface;
    present.AdapterLuid = data->AdapterLuid;
    present.PresentToken = sp->update_id;
    present.PrivateData = data->PrivateData;
    return driver->DrvPresentBuffers( hdc, &present );
}

static BOOL present_failed_shared( HDC hdc, struct icd_driver *driver, const WGL_PRESENTBUFFERS_CB *data,
                                   const struct shared_present *sp, struct async_present *async )
{
    BOOL unavailable, ret;

    if (async) release_publish_record( async );
    cancel_shared_update( sp->window, sp->update_id, sp->flags );
    ret = present_gpu_surface( hdc, sp->window, driver, data, &unavailable );
    if (!unavailable)
    {
        InterlockedExchange( &driver->prefer_gpu_surface, 1 );
        return ret;
    }
    report_present_failure( "icd_present", E_FAIL );
    return FALSE;
}

static BOOL present_shared( HDC hdc, struct icd_dc *dc, struct icd_driver *driver, const WGL_PRESENTBUFFERS_CB *data,
                            struct shared_present *sp )
{
    struct async_present *async = NULL;
    HRESULT hr;

    hr = get_shared_surface( data, sp );
    if (hr == S_FALSE) return TRUE;
    if (FAILED(hr))
    {
        if (hr == HRESULT_FROM_WIN32( ERROR_NOT_SUPPORTED ))
        {
            InterlockedExchange( &driver->prefer_gpu_surface, 1 );
            return present_gpu_surface( hdc, sp->window, driver, data, NULL );
        }
        report_present_failure( "get_surface", hr );
        if (hr == HRESULT_FROM_WIN32( ERROR_NOT_READY ) || hr == DWM_E_COMPOSITIONDISABLED)
            return present_direct( hdc, driver, data );
        return FALSE;
    }
    if (!sp->surface || !sp->update_id)
    {
        report_present_failure( "get_surface_contract", E_UNEXPECTED );
        return FALSE;
    }

    if (data->Version >= 3 && driver->DrvPresentBuffers2)
    {
        async = acquire_publish_record();
        if (!async && publish_queue.usable)
        {
            report_present_failure( "publish_congested", E_PENDING );
            cancel_shared_update( sp->window, sp->update_id, sp->flags );
            return FALSE;
        }
        if (async)
        {
            async->window = sp->window;
            async->update_id = sp->update_id;
            async->flags = sp->flags;
            async->update_rect = sp->update_rect;
        }
    }

    begin_redirect( dc, sp );
    if (!icd_present( hdc, driver, data, sp, async ))
    {
        end_redirect( dc );
        return present_failed_shared( hdc, driver, data, sp, async );
    }
    if (end_redirect( dc ))
    {
        if (async) release_publish_record( async );
        return TRUE;
    }
    if (async)
    {
        queue_publish_record( async );
        return TRUE;
    }

    hr = dwm_update_window_shared_surface( sp->window, sp->update_id, sp->flags, NULL, &sp->update_rect );
    if (SUCCEEDED(hr)) return TRUE;

    report_present_failure( "publish", hr );
    cancel_shared_update( sp->window, sp->update_id, sp->flags );
    return FALSE;
}

BOOL APIENTRY icd_present_buffers( HDC hdc, WGL_PRESENTBUFFERS_CB *data )
{
    struct shared_present sp = {0};
    struct icd_driver *driver;
    struct icd_dc *dc;
    BOOL unavailable, ret;

    if (!hdc || !data || data->SyncType > 1) return FALSE;
    if (data->Version != 2 && data->Version != 3 && data->Version != WGL_PRESENTBUFFERS_CB_RETAINED_VERSION) return FALSE;
    if (data->Version == WGL_PRESENTBUFFERS_CB_RETAINED_VERSION)
        return present_retained( hdc, CONTAINING_RECORD( data, WGL_PRESENTBUFFERS_CB_RETAINED, Base ) );

    if (!(sp.window = WindowFromDC( hdc ))) return FALSE;
    if (!ClientToScreen( sp.window, &sp.client_origin ) || !GetWindowRect( sp.window, &sp.window_rect )) return FALSE;
    sp.update_rect = data->UpdateRect;
    OffsetRect( &sp.update_rect, sp.window_rect.left - sp.client_origin.x, sp.window_rect.top - sp.client_origin.y );

    driver = present_driver( hdc, &dc );
    if (!driver || !driver->DrvPresentBuffers)
    {
        report_present_failure( "icd_callback", E_NOINTERFACE );
        return FALSE;
    }

    if (!GetClientRect( sp.window, &sp.client_rect )) return FALSE;
    if (IsIconic( sp.window ) || IsRectEmpty( &sp.client_rect ) || !IsWindowVisible( sp.window ))
        return present_direct( hdc, driver, data );
    if (GetPropW( sp.window, DWM_PROP_GPU_OUTPUT )) return present_direct( hdc, driver, data );

    InitOnceExecuteOnce( &dwm_dx_once, load_dwm_dx_callbacks, NULL, NULL );
    if (!dwm_get_window_shared_surface || !dwm_update_window_shared_surface)
    {
        report_present_failure( "load_callbacks", E_NOINTERFACE );
        return present_direct( hdc, driver, data );
    }

    if (begin_direct_present( sp.window )) return present_direct( hdc, driver, data );

    if (InterlockedCompareExchange( &driver->prefer_gpu_surface, 0, 0 ))
    {
        ret = present_gpu_surface( hdc, sp.window, driver, data, &unavailable );
        if (!unavailable) return ret;
    }
    return present_shared( hdc, dc, driver, data, &sp );
}

/* TODO: exclusive fullscreen flips for the ICD */
BOOL APIENTRY icd_check_fullscreen_support( HDC hdc, PWGL_CHECKFULLSCREENSUPPORT_CB data )
{
    return FALSE;
}

BOOL APIENTRY icd_present_to_redirection_surface( HDC hdc, PWGL_PRESENTTOREDIRECTIONSURFACE_CB data )
{
    D3DKMT_PRESENT present;
    struct icd_dc *dc;
    BOOL redirected;
    NTSTATUS status;
    UINT i;

    if (!hdc || !data || !data->hSource || !data->hDestination) return FALSE;
    if (data->BroadcastContextCount > WGL_MAX_BROADCAST_CONTEXT) return FALSE;
    if (data->PrivateDriverDataSize && !data->PrivateDriverData) return FALSE;

    memset( &present, 0, sizeof(present) );
    present.hContext = data->hContext;
    present.hSource = data->hSource;
    present.hDestination = data->hDestination;
    present.SrcRect = data->UpdateRect;
    present.DstRect = data->UpdateRect;
    present.Flags.Blt = 1;
    present.Flags.SrcRectValid = 1;
    present.Flags.DstRectValid = 1;
    present.BroadcastContextCount = data->BroadcastContextCount;
    for (i = 0; i < data->BroadcastContextCount; i++) present.BroadcastContext[i] = data->BroadcastContext[i];
    present.BroadcastSrcAllocation = data->BroadcastSrcAllocation;
    present.BroadcastDstAllocation = data->BroadcastDstAllocation;
    present.PrivateDriverDataSize = data->PrivateDriverDataSize;
    present.pPrivateDriverData = data->PrivateDriverData;
    present.hWindow = WindowFromDC( hdc );

    dc = icd_get_dc( hdc );
    redirected = dc && dc->redirect_surface && data->hSharedHandle == dc->redirect_surface &&
                 data->UpdateId == dc->redirect_update_id;
    if (redirected)
    {
        OffsetRect( &present.DstRect, dc->redirect_client_offset.x, dc->redirect_client_offset.y );
        present.PresentHistoryToken.Model = D3DKMT_PM_REDIRECTED_BLT;
        present.PresentHistoryToken.Token.Blt.hLogicalSurface = (ULONG64)(ULONG_PTR)data->hSharedHandle;
        present.PresentHistoryToken.Token.Blt.hPhysicalSurface = (ULONG64)(ULONG_PTR)data->hSharedHandle;
        present.PresentHistoryToken.Token.Blt.EventId = data->UpdateId;
        present.PresentHistoryToken.Token.Blt.DirtyRegions.NumRects = 1;
        present.PresentHistoryToken.Token.Blt.DirtyRegions.Rects[0] = present.DstRect;
    }

    status = D3DKMTPresent( &present );
    if (NT_SUCCESS(status) && redirected) dc->redirect_presented = TRUE;
    return NT_SUCCESS(status);
}

/* TODO: the submit half of the redirection-surface present */
BOOL APIENTRY icd_submit_present_to_redirection_surface( HDC hdc, PWGL_SUBMITPRESENTTOREDIRECTIONSURFACE_CB data )
{
    return FALSE;
}
