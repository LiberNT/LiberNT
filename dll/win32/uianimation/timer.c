/*
 * PROJECT:     LiberNT Windows Animation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Animation timer driven by a window timer of the creating thread
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uianimation_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(uianimation);

#define TIMER_ID 1
#define TIMER_INTERVAL 15
#define WM_UIANIMATION_SYNC (WM_USER + 1)
#define WM_UIANIMATION_DESTROY (WM_USER + 2)

static const WCHAR timer_class[] = L"ANIMATION_TIMER_HWND";
static SRWLOCK timer_window_lock = SRWLOCK_INIT;

struct timer;

/* Given to the update handler, so that it does not keep the timer alive */
struct timer_sink
{
    IUIAnimationTimerClientEventHandler IUIAnimationTimerClientEventHandler_iface;
    LONG ref;
    SRWLOCK lock;
    struct timer *timer;
};

struct timer
{
    IUIAnimationTimer IUIAnimationTimer_iface;
    IUIAnimationTimerClientEventHandler IUIAnimationTimerClientEventHandler_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    IUIAnimationTimerUpdateHandler *update_handler;
    UI_ANIMATION_IDLE_BEHAVIOR idle_behavior;
    IUIAnimationTimerEventHandler *event_handler;
    struct timer_sink *sink;
    HWND hwnd;
    BOOL enabled;
    UINT32 frame_rate_threshold;
    LARGE_INTEGER frequency;
};

static inline struct timer *impl_from_IUIAnimationTimer(IUIAnimationTimer *iface)
{
    return CONTAINING_RECORD(iface, struct timer, IUIAnimationTimer_iface);
}

static inline struct timer *impl_from_IUIAnimationTimerClientEventHandler(IUIAnimationTimerClientEventHandler *iface)
{
    return CONTAINING_RECORD(iface, struct timer, IUIAnimationTimerClientEventHandler_iface);
}

static inline struct timer_sink *sink_from_IUIAnimationTimerClientEventHandler(IUIAnimationTimerClientEventHandler *iface)
{
    return CONTAINING_RECORD(iface, struct timer_sink, IUIAnimationTimerClientEventHandler_iface);
}

static BOOL timer_addref_if_alive(struct timer *timer)
{
    LONG old;

    do
    {
        old = InterlockedCompareExchange(&timer->ref, 0, 0);
        if (!old)
            return FALSE;
    } while (InterlockedCompareExchange(&timer->ref, old + 1, old) != old);
    return TRUE;
}

static void timer_sync(struct timer *timer)
{
    BOOL enabled;

    EnterCriticalSection(&timer->cs);
    enabled = timer->enabled;
    LeaveCriticalSection(&timer->cs);
    if (enabled)
        SetTimer(timer->hwnd, TIMER_ID, TIMER_INTERVAL, NULL);
    else
        KillTimer(timer->hwnd, TIMER_ID);
}

static HRESULT timer_set_enabled(struct timer *timer, BOOL enabled)
{
    EnterCriticalSection(&timer->cs);
    if (timer->enabled == enabled)
    {
        LeaveCriticalSection(&timer->cs);
        return S_FALSE;
    }
    timer->enabled = enabled;
    LeaveCriticalSection(&timer->cs);

    if (!timer->hwnd)
        return S_OK;
    if (GetWindowThreadProcessId(timer->hwnd, NULL) == GetCurrentThreadId())
        timer_sync(timer);
    else
        PostMessageW(timer->hwnd, WM_UIANIMATION_SYNC, 0, 0);
    return S_OK;
}

static HRESULT timer_get_time(struct timer *timer, UI_ANIMATION_SECONDS *time)
{
    LARGE_INTEGER counter;

    if (!time)
        return E_POINTER;
    QueryPerformanceCounter(&counter);
    *time = (double)counter.QuadPart / (double)timer->frequency.QuadPart;
    return S_OK;
}

static void timer_client_status_changed(struct timer *timer, UI_ANIMATION_TIMER_CLIENT_STATUS status)
{
    UI_ANIMATION_IDLE_BEHAVIOR idle_behavior;

    EnterCriticalSection(&timer->cs);
    idle_behavior = timer->idle_behavior;
    LeaveCriticalSection(&timer->cs);
    if (status == UI_ANIMATION_TIMER_CLIENT_BUSY)
        timer_set_enabled(timer, TRUE);
    else if (idle_behavior == UI_ANIMATION_IDLE_BEHAVIOR_DISABLE)
        timer_set_enabled(timer, FALSE);
}

static void timer_tick(struct timer *timer)
{
    IUIAnimationTimerUpdateHandler *update_handler;
    IUIAnimationTimerEventHandler *event_handler;
    UI_ANIMATION_UPDATE_RESULT result;
    UI_ANIMATION_SECONDS now;

    EnterCriticalSection(&timer->cs);
    update_handler = timer->update_handler;
    if (update_handler)
        IUIAnimationTimerUpdateHandler_AddRef(update_handler);
    event_handler = timer->event_handler;
    if (event_handler)
        IUIAnimationTimerEventHandler_AddRef(event_handler);
    LeaveCriticalSection(&timer->cs);

    if (event_handler)
        IUIAnimationTimerEventHandler_OnPreUpdate(event_handler);
    if (update_handler)
    {
        timer_get_time(timer, &now);
        IUIAnimationTimerUpdateHandler_OnUpdate(update_handler, now, &result);
    }
    if (event_handler)
        IUIAnimationTimerEventHandler_OnPostUpdate(event_handler);
    /* TODO: report IUIAnimationTimerEventHandler::OnRenderingTooSlow below the frame rate threshold. */

    if (update_handler)
        IUIAnimationTimerUpdateHandler_Release(update_handler);
    if (event_handler)
        IUIAnimationTimerEventHandler_Release(event_handler);
}

static LRESULT CALLBACK timer_window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    struct timer *timer = NULL;

    switch (message)
    {
    case WM_TIMER:
    case WM_UIANIMATION_SYNC:
        if (message == WM_TIMER && wparam != TIMER_ID)
            break;
        AcquireSRWLockShared(&timer_window_lock);
        timer = (struct timer *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        if (timer && !timer_addref_if_alive(timer))
            timer = NULL;
        ReleaseSRWLockShared(&timer_window_lock);
        if (!timer)
        {
            KillTimer(hwnd, TIMER_ID);
            return 0;
        }
        if (message == WM_TIMER)
            timer_tick(timer);
        else
            timer_sync(timer);
        IUIAnimationTimer_Release(&timer->IUIAnimationTimer_iface);
        return 0;
    case WM_UIANIMATION_DESTROY:
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static HWND timer_create_window(void)
{
    WNDCLASSW wc = { 0 };

    wc.lpfnWndProc = timer_window_proc;
    wc.hInstance = uianimation_instance;
    wc.lpszClassName = timer_class;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;
    return CreateWindowExW(0, timer_class, NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, uianimation_instance, NULL);
}

/* Timer client event handler given to the update handler */

static HRESULT WINAPI sink_QueryInterface(IUIAnimationTimerClientEventHandler *iface, REFIID iid, void **out)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationTimerClientEventHandler))
    {
        *out = iface;
        IUIAnimationTimerClientEventHandler_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI sink_AddRef(IUIAnimationTimerClientEventHandler *iface)
{
    struct timer_sink *sink = sink_from_IUIAnimationTimerClientEventHandler(iface);
    LONG ref = InterlockedIncrement(&sink->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI sink_Release(IUIAnimationTimerClientEventHandler *iface)
{
    struct timer_sink *sink = sink_from_IUIAnimationTimerClientEventHandler(iface);
    LONG ref = InterlockedDecrement(&sink->ref);

    assert(ref >= 0);
    if (!ref)
    {
        assert(!sink->timer);
        HeapFree(GetProcessHeap(), 0, sink);
    }
    return ref;
}

static HRESULT WINAPI sink_OnTimerClientStatusChanged(IUIAnimationTimerClientEventHandler *iface,
                                                      UI_ANIMATION_TIMER_CLIENT_STATUS status,
                                                      UI_ANIMATION_TIMER_CLIENT_STATUS previous)
{
    struct timer_sink *sink = sink_from_IUIAnimationTimerClientEventHandler(iface);

    TRACE("(%p, %d, %d)\n", iface, status, previous);

    AcquireSRWLockShared(&sink->lock);
    if (sink->timer)
        timer_client_status_changed(sink->timer, status);
    ReleaseSRWLockShared(&sink->lock);
    return S_OK;
}

static const IUIAnimationTimerClientEventHandlerVtbl sink_vtbl =
{
    sink_QueryInterface,
    sink_AddRef,
    sink_Release,
    sink_OnTimerClientStatusChanged,
};

/* IUIAnimationTimer */

static HRESULT WINAPI timer_QueryInterface(IUIAnimationTimer *iface, REFIID iid, void **out)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);

    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationTimer))
        *out = &timer->IUIAnimationTimer_iface;
    else if (IsEqualIID(iid, &IID_IUIAnimationTimerClientEventHandler))
        *out = &timer->IUIAnimationTimerClientEventHandler_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI timer_AddRef(IUIAnimationTimer *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);
    LONG ref = InterlockedIncrement(&timer->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI timer_Release(IUIAnimationTimer *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);
    LONG ref = InterlockedDecrement(&timer->ref);

    assert(ref >= 0);
    if (!ref)
    {
        AcquireSRWLockExclusive(&timer->sink->lock);
        timer->sink->timer = NULL;
        ReleaseSRWLockExclusive(&timer->sink->lock);
        IUIAnimationTimerClientEventHandler_Release(&timer->sink->IUIAnimationTimerClientEventHandler_iface);

        if (timer->hwnd)
        {
            AcquireSRWLockExclusive(&timer_window_lock);
            SetWindowLongPtrW(timer->hwnd, GWLP_USERDATA, 0);
            ReleaseSRWLockExclusive(&timer_window_lock);
            if (GetWindowThreadProcessId(timer->hwnd, NULL) == GetCurrentThreadId())
                DestroyWindow(timer->hwnd);
            else
                PostMessageW(timer->hwnd, WM_UIANIMATION_DESTROY, 0, 0);
        }
        if (timer->update_handler)
        {
            IUIAnimationTimerUpdateHandler_ClearTimerClientEventHandler(timer->update_handler);
            IUIAnimationTimerUpdateHandler_Release(timer->update_handler);
        }
        if (timer->event_handler)
            IUIAnimationTimerEventHandler_Release(timer->event_handler);
        DeleteCriticalSection(&timer->cs);
        HeapFree(GetProcessHeap(), 0, timer);
    }
    return ref;
}

static HRESULT WINAPI timer_SetTimerUpdateHandler(IUIAnimationTimer *iface, IUIAnimationTimerUpdateHandler *handler,
                                                  UI_ANIMATION_IDLE_BEHAVIOR idle_behavior)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);
    IUIAnimationTimerUpdateHandler *previous;
    HRESULT hr = S_OK;

    TRACE("(%p, %p, %d)\n", iface, handler, idle_behavior);

    if (idle_behavior != UI_ANIMATION_IDLE_BEHAVIOR_CONTINUE && idle_behavior != UI_ANIMATION_IDLE_BEHAVIOR_DISABLE)
        return E_INVALIDARG;

    EnterCriticalSection(&timer->cs);
    previous = timer->update_handler;
    timer->update_handler = NULL;
    LeaveCriticalSection(&timer->cs);
    if (previous)
    {
        IUIAnimationTimerUpdateHandler_ClearTimerClientEventHandler(previous);
        IUIAnimationTimerUpdateHandler_Release(previous);
    }
    if (handler)
    {
        hr = IUIAnimationTimerUpdateHandler_SetTimerClientEventHandler(handler,
            &timer->sink->IUIAnimationTimerClientEventHandler_iface);
        if (FAILED(hr))
            return hr;
        IUIAnimationTimerUpdateHandler_AddRef(handler);
    }

    EnterCriticalSection(&timer->cs);
    timer->update_handler = handler;
    timer->idle_behavior = idle_behavior;
    LeaveCriticalSection(&timer->cs);
    return S_OK;
}

static HRESULT WINAPI timer_SetTimerEventHandler(IUIAnimationTimer *iface, IUIAnimationTimerEventHandler *handler)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);
    IUIAnimationTimerEventHandler *previous;

    TRACE("(%p, %p)\n", iface, handler);

    if (handler)
        IUIAnimationTimerEventHandler_AddRef(handler);
    EnterCriticalSection(&timer->cs);
    previous = timer->event_handler;
    timer->event_handler = handler;
    LeaveCriticalSection(&timer->cs);
    if (previous)
        IUIAnimationTimerEventHandler_Release(previous);
    return S_OK;
}

static HRESULT WINAPI timer_Enable(IUIAnimationTimer *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);

    TRACE("(%p)\n", iface);
    return timer_set_enabled(timer, TRUE);
}

static HRESULT WINAPI timer_Disable(IUIAnimationTimer *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);

    TRACE("(%p)\n", iface);
    return timer_set_enabled(timer, FALSE);
}

static HRESULT WINAPI timer_IsEnabled(IUIAnimationTimer *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);
    BOOL enabled;

    TRACE("(%p)\n", iface);

    EnterCriticalSection(&timer->cs);
    enabled = timer->enabled;
    LeaveCriticalSection(&timer->cs);
    return enabled ? S_OK : S_FALSE;
}

static HRESULT WINAPI timer_GetTime(IUIAnimationTimer *iface, UI_ANIMATION_SECONDS *time)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);

    TRACE("(%p, %p)\n", iface, time);
    return timer_get_time(timer, time);
}

static HRESULT WINAPI timer_SetFrameRateThreshold(IUIAnimationTimer *iface, UINT32 fps)
{
    struct timer *timer = impl_from_IUIAnimationTimer(iface);

    TRACE("(%p, %u)\n", iface, fps);

    EnterCriticalSection(&timer->cs);
    timer->frame_rate_threshold = fps;
    LeaveCriticalSection(&timer->cs);
    return S_OK;
}

static const IUIAnimationTimerVtbl timer_vtbl =
{
    timer_QueryInterface,
    timer_AddRef,
    timer_Release,
    timer_SetTimerUpdateHandler,
    timer_SetTimerEventHandler,
    timer_Enable,
    timer_Disable,
    timer_IsEnabled,
    timer_GetTime,
    timer_SetFrameRateThreshold,
};

/* IUIAnimationTimerClientEventHandler of the timer object */

static HRESULT WINAPI client_QueryInterface(IUIAnimationTimerClientEventHandler *iface, REFIID iid, void **out)
{
    struct timer *timer = impl_from_IUIAnimationTimerClientEventHandler(iface);

    return IUIAnimationTimer_QueryInterface(&timer->IUIAnimationTimer_iface, iid, out);
}

static ULONG WINAPI client_AddRef(IUIAnimationTimerClientEventHandler *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimerClientEventHandler(iface);

    return IUIAnimationTimer_AddRef(&timer->IUIAnimationTimer_iface);
}

static ULONG WINAPI client_Release(IUIAnimationTimerClientEventHandler *iface)
{
    struct timer *timer = impl_from_IUIAnimationTimerClientEventHandler(iface);

    return IUIAnimationTimer_Release(&timer->IUIAnimationTimer_iface);
}

static HRESULT WINAPI client_OnTimerClientStatusChanged(IUIAnimationTimerClientEventHandler *iface,
                                                        UI_ANIMATION_TIMER_CLIENT_STATUS status,
                                                        UI_ANIMATION_TIMER_CLIENT_STATUS previous)
{
    struct timer *timer = impl_from_IUIAnimationTimerClientEventHandler(iface);

    TRACE("(%p, %d, %d)\n", iface, status, previous);

    timer_client_status_changed(timer, status);
    return S_OK;
}

static const IUIAnimationTimerClientEventHandlerVtbl client_vtbl =
{
    client_QueryInterface,
    client_AddRef,
    client_Release,
    client_OnTimerClientStatusChanged,
};

HRESULT timer_create(REFIID iid, void **out)
{
    struct timer *timer;
    HRESULT hr;

    *out = NULL;
    timer = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*timer));
    if (!timer)
        return E_OUTOFMEMORY;
    timer->sink = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*timer->sink));
    if (!timer->sink)
    {
        HeapFree(GetProcessHeap(), 0, timer);
        return E_OUTOFMEMORY;
    }
    timer->sink->IUIAnimationTimerClientEventHandler_iface.lpVtbl = &sink_vtbl;
    timer->sink->ref = 1;
    InitializeSRWLock(&timer->sink->lock);
    timer->sink->timer = timer;

    timer->IUIAnimationTimer_iface.lpVtbl = &timer_vtbl;
    timer->IUIAnimationTimerClientEventHandler_iface.lpVtbl = &client_vtbl;
    timer->ref = 1;
    InitializeCriticalSection(&timer->cs);
    timer->idle_behavior = UI_ANIMATION_IDLE_BEHAVIOR_CONTINUE;
    QueryPerformanceFrequency(&timer->frequency);
    timer->hwnd = timer_create_window();
    if (timer->hwnd)
        SetWindowLongPtrW(timer->hwnd, GWLP_USERDATA, (LONG_PTR)timer);
    else
        WARN("No timer window, error %lu\n", GetLastError());

    hr = IUIAnimationTimer_QueryInterface(&timer->IUIAnimationTimer_iface, iid, out);
    IUIAnimationTimer_Release(&timer->IUIAnimationTimer_iface);
    return hr;
}
