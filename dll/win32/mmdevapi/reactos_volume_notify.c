/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Announces volume and mute changes of an endpoint to every process that listens
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS

#include <stdarg.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "mmdeviceapi.h"
#include "audiopolicy.h"
#include "endpointvolume.h"
#include "wine/debug.h"
#include "wine/list.h"

#include "mmdevapi_private.h"
#include "reactos_capture_engine.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#define NOTIFY_RECORDS 64
#define NOTIFY_LISTENERS 64

struct notify_listener_slot
{
    DWORD process_id;
    LONG cookie;
};

struct shared_volume_notify
{
    ULONG sequence;
    struct notify_listener_slot listeners[NOTIFY_LISTENERS];
    struct reactos_volume_change changes[NOTIFY_RECORDS];
};

C_ASSERT((NOTIFY_RECORDS & (NOTIFY_RECORDS - 1)) == 0);

struct notify_callback
{
    struct list entry;
    IAudioEndpointVolumeCallback *callback;
    ULONG first;
};

struct reactos_volume_notify
{
    LONG ref;
    WCHAR name[128];
    HANDLE mutex;
    HANDLE mapping;
    struct shared_volume_notify *shared;
    CRITICAL_SECTION lock;
    struct list callbacks;
    HANDLE event;
    LONG cookie;
    ULONG next;
    LONG stop;
};

static LONG notify_cookie;

static BOOL lock_notify(const struct reactos_volume_notify *notify)
{
    DWORD wait = WaitForSingleObject(notify->mutex, INFINITE);

    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

static void format_listener_event(const struct reactos_volume_notify *notify, const struct notify_listener_slot *slot,
                                  WCHAR *name, size_t count)
{
    swprintf(name, count, L"%s.%lu.%ld", notify->name, slot->process_id, slot->cookie);
}

static void wake_listeners_locked(const struct reactos_volume_notify *notify)
{
    WCHAR name[128];
    HANDLE event;
    UINT i;

    for (i = 0; i < NOTIFY_LISTENERS; ++i)
    {
        struct notify_listener_slot *slot = &notify->shared->listeners[i];

        if (!slot->process_id)
            continue;
        format_listener_event(notify, slot, name, ARRAY_SIZE(name));
        if ((event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name)))
        {
            SetEvent(event);
            CloseHandle(event);
        }
        else if (GetLastError() == ERROR_FILE_NOT_FOUND)
            memset(slot, 0, sizeof(*slot));
    }
}

static void release_notify(struct reactos_volume_notify *notify)
{
    struct notify_callback *entry, *next;
    LONG ref = InterlockedDecrement(&notify->ref);

    assert(ref >= 0);
    if (ref)
        return;
    LIST_FOR_EACH_ENTRY_SAFE(entry, next, &notify->callbacks, struct notify_callback, entry)
    {
        list_remove(&entry->entry);
        IAudioEndpointVolumeCallback_Release(entry->callback);
        free(entry);
    }
    if (notify->shared)
        UnmapViewOfFile(notify->shared);
    if (notify->mapping)
        CloseHandle(notify->mapping);
    if (notify->mutex)
        CloseHandle(notify->mutex);
    if (notify->event)
        CloseHandle(notify->event);
    DeleteCriticalSection(&notify->lock);
    free(notify);
}

static void deliver_change(struct reactos_volume_notify *notify, ULONG sequence, const struct reactos_volume_change *change)
{
    union
    {
        AUDIO_VOLUME_NOTIFICATION_DATA data;
        BYTE bytes[sizeof(AUDIO_VOLUME_NOTIFICATION_DATA) + (REACTOS_VOLUME_CHANGE_CHANNELS - 1) * sizeof(float)];
    } buffer;
    IAudioEndpointVolumeCallback **callbacks = NULL;
    struct notify_callback *entry;
    UINT count = 0, i;

    if (!change->channels || change->channels > REACTOS_VOLUME_CHANGE_CHANNELS)
    {
        WARN("dropping a volume change of %u channels\n", change->channels);
        return;
    }
    EnterCriticalSection(&notify->lock);
    if (!list_empty(&notify->callbacks))
        callbacks = malloc(list_count(&notify->callbacks) * sizeof(*callbacks));
    if (callbacks)
    {
        LIST_FOR_EACH_ENTRY(entry, &notify->callbacks, struct notify_callback, entry)
        {
            if ((LONG)(sequence - entry->first) < 0)
                continue;
            callbacks[count] = entry->callback;
            IAudioEndpointVolumeCallback_AddRef(callbacks[count]);
            ++count;
        }
    }
    LeaveCriticalSection(&notify->lock);

    for (i = 0; i < count; ++i)
    {
        buffer.data.guidEventContext = change->context;
        buffer.data.bMuted = change->mute;
        buffer.data.fMasterVolume = change->master;
        buffer.data.nChannels = change->channels;
        memcpy(buffer.data.afChannelVolumes, change->levels, change->channels * sizeof(*change->levels));
        IAudioEndpointVolumeCallback_OnNotify(callbacks[i], &buffer.data);
        IAudioEndpointVolumeCallback_Release(callbacks[i]);
    }
    free(callbacks);
}

static BOOL next_change(struct reactos_volume_notify *notify, ULONG *sequence, struct reactos_volume_change *change)
{
    ULONG pending;

    if (!lock_notify(notify))
        return FALSE;
    pending = notify->shared->sequence - notify->next;
    if (pending > NOTIFY_RECORDS)
    {
        WARN("%lu volume changes came too fast to announce\n", pending - NOTIFY_RECORDS);
        notify->next = notify->shared->sequence - NOTIFY_RECORDS;
    }
    if (pending)
    {
        *sequence = notify->next++;
        *change = notify->shared->changes[*sequence % NOTIFY_RECORDS];
    }
    ReleaseMutex(notify->mutex);
    return pending != 0;
}

static DWORD WINAPI notify_thread(void *context)
{
    struct reactos_volume_notify *notify = context;
    struct reactos_volume_change change;
    HMODULE module = NULL;
    ULONG sequence;
    HRESULT hr;

    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (const WCHAR *)notify_thread, &module);
    assert(module);
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    while (WaitForSingleObject(notify->event, INFINITE) == WAIT_OBJECT_0)
    {
        while (!ReadAcquire(&notify->stop) && next_change(notify, &sequence, &change))
            deliver_change(notify, sequence, &change);
        if (ReadAcquire(&notify->stop))
            break;
    }
    release_notify(notify);
    if (SUCCEEDED(hr))
        CoUninitialize();
    FreeLibraryAndExitThread(module, 0);
    return 0;
}

static HRESULT start_listening_locked(struct reactos_volume_notify *notify)
{
    struct notify_listener_slot listener, *slot = NULL;
    HMODULE module;
    HANDLE thread;
    WCHAR name[128];
    UINT i;

    listener.process_id = GetCurrentProcessId();
    listener.cookie = InterlockedIncrement(&notify_cookie);
    for (i = 0; i < NOTIFY_LISTENERS; ++i)
    {
        struct notify_listener_slot *candidate = &notify->shared->listeners[i];

        if (!memcmp(candidate, &listener, sizeof(listener)))
        {
            slot = candidate;
            break;
        }
        if (!candidate->process_id && !slot)
            slot = candidate;
    }
    if (!slot)
        return E_OUTOFMEMORY;
    format_listener_event(notify, &listener, name, ARRAY_SIZE(name));
    if (!(notify->event = CreateEventW(reactos_shared_object_security(), FALSE, FALSE, name)))
        return HRESULT_FROM_WIN32(GetLastError());
    notify->next = notify->shared->sequence;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (const WCHAR *)notify_thread, &module))
        goto failed;
    InterlockedIncrement(&notify->ref);
    if (!(thread = CreateThread(NULL, 0, notify_thread, notify, 0, NULL)))
    {
        InterlockedDecrement(&notify->ref);
        FreeLibrary(module);
        goto failed;
    }
    CloseHandle(thread);
    notify->cookie = listener.cookie;
    *slot = listener;
    return S_OK;

failed:
    CloseHandle(notify->event);
    notify->event = NULL;
    return E_OUTOFMEMORY;
}

HRESULT reactos_volume_notify_open(const GUID *endpoint, struct reactos_volume_notify **out)
{
    struct reactos_volume_notify *notify;
    WCHAR guid[40], name[136];
    HRESULT hr;

    *out = NULL;
    if (!(notify = calloc(1, sizeof(*notify))))
        return E_OUTOFMEMORY;
    notify->ref = 1;
    list_init(&notify->callbacks);
    InitializeCriticalSection(&notify->lock);
    StringFromGUID2(endpoint, guid, ARRAY_SIZE(guid));
    swprintf(notify->name, ARRAY_SIZE(notify->name), L"%sLiberNT.CoreAudio.VolumeNotify.%s.v1", reactos_audio_namespace(), guid);
    swprintf(name, ARRAY_SIZE(name), L"%s.Lock", notify->name);
    notify->mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, reactos_shared_object_security(), PAGE_READWRITE, 0,
                                         sizeof(*notify->shared), notify->name);
    if (notify->mapping)
        notify->mutex = CreateMutexW(reactos_shared_object_security(), FALSE, name);
    if (notify->mutex)
        notify->shared = MapViewOfFile(notify->mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(*notify->shared));
    if (!notify->shared)
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        WARN("Failed to open the volume announcements of %s, hr %#lx.\n", debugstr_guid(endpoint), hr);
        release_notify(notify);
        return FAILED(hr) ? hr : E_FAIL;
    }
    *out = notify;
    return S_OK;
}

void reactos_volume_notify_close(struct reactos_volume_notify *notify)
{
    UINT i;

    if (notify->event)
    {
        if (lock_notify(notify))
        {
            for (i = 0; i < NOTIFY_LISTENERS; ++i)
            {
                struct notify_listener_slot *slot = &notify->shared->listeners[i];

                if (slot->process_id == GetCurrentProcessId() && slot->cookie == notify->cookie)
                    memset(slot, 0, sizeof(*slot));
            }
            ReleaseMutex(notify->mutex);
        }
        WriteRelease(&notify->stop, TRUE);
        SetEvent(notify->event);
    }
    release_notify(notify);
}

HRESULT reactos_volume_notify_register(struct reactos_volume_notify *notify, IAudioEndpointVolumeCallback *callback)
{
    struct notify_callback *entry, *known;
    HRESULT hr = S_OK;

    if (!(entry = malloc(sizeof(*entry))))
        return E_OUTOFMEMORY;
    if (!lock_notify(notify))
    {
        free(entry);
        return E_FAIL;
    }
    EnterCriticalSection(&notify->lock);
    LIST_FOR_EACH_ENTRY(known, &notify->callbacks, struct notify_callback, entry)
    {
        if (known->callback == callback)
            goto done;
    }
    if (!notify->event && FAILED(hr = start_listening_locked(notify)))
        goto done;
    entry->callback = callback;
    entry->first = notify->shared->sequence;
    IAudioEndpointVolumeCallback_AddRef(callback);
    list_add_tail(&notify->callbacks, &entry->entry);
    entry = NULL;

done:
    LeaveCriticalSection(&notify->lock);
    ReleaseMutex(notify->mutex);
    free(entry);
    return hr;
}

HRESULT reactos_volume_notify_unregister(struct reactos_volume_notify *notify, IAudioEndpointVolumeCallback *callback)
{
    struct notify_callback *entry;

    EnterCriticalSection(&notify->lock);
    LIST_FOR_EACH_ENTRY(entry, &notify->callbacks, struct notify_callback, entry)
    {
        if (entry->callback == callback)
        {
            list_remove(&entry->entry);
            LeaveCriticalSection(&notify->lock);
            IAudioEndpointVolumeCallback_Release(callback);
            free(entry);
            return S_OK;
        }
    }
    LeaveCriticalSection(&notify->lock);
    return E_INVALIDARG;
}

/* The state is read under the lock, so the last change announced always carries the final state */
HRESULT reactos_volume_notify_announce(struct reactos_volume_notify *notify, reactos_volume_change_reader read, void *context,
                                       const GUID *event_context)
{
    struct reactos_volume_change change;
    HRESULT hr;

    memset(&change, 0, sizeof(change));
    if (event_context)
        change.context = *event_context;
    if (!lock_notify(notify))
        return E_FAIL;
    if (SUCCEEDED(hr = read(context, &change)))
    {
        notify->shared->changes[notify->shared->sequence % NOTIFY_RECORDS] = change;
        ++notify->shared->sequence;
        wake_listeners_locked(notify);
    }
    ReleaseMutex(notify->mutex);
    return hr;
}
