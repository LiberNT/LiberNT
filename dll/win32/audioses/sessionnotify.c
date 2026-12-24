/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells calls and the events of sessions to the programs that registered for them, in every process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <mmreg.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>

#include "backend.h"
#include "reactos_capture_engine.h"

#define NOTIFY_RECORDS 64
#define NOTIFY_LISTENERS 64
#define NOTIFY_NAME L"LiberNT.CoreAudio.SessionNotify.v1"

struct notify_record
{
    BOOL call;
    union
    {
        struct
        {
            UINT32 count;
            WCHAR session[2 * MAX_PATH + 160];
        } duck;
        struct
        {
            DWORD origin;
            struct shared_session_event event;
        } session;
    };
};

struct shared_notify
{
    ULONG sequence;
    DWORD listeners[NOTIFY_LISTENERS];
    struct notify_record records[NOTIFY_RECORDS];
};

C_ASSERT((NOTIFY_RECORDS & (NOTIFY_RECORDS - 1)) == 0);

struct duck_client
{
    struct duck_client *next;
    void *owner;
    IAudioVolumeDuckNotification *notification;
    ULONG first;
};

static INIT_ONCE notify_once = INIT_ONCE_STATIC_INIT;
static struct shared_notify *shared;
static HANDLE shared_mutex;
/* Taken inside the mutex: the clients and the listening thread of this process */
static SRWLOCK clients_lock = SRWLOCK_INIT;
static struct duck_client *clients;
static HANDLE wake_event;
static ULONG next_record;

static BOOL CALLBACK open_shared(INIT_ONCE *once, void *parameter, void **context)
{
    WCHAR name[96], mutex_name[104];
    HANDLE mapping;

    swprintf(name, ARRAYSIZE(name), L"%s" NOTIFY_NAME, reactos_audio_namespace());
    swprintf(mutex_name, ARRAYSIZE(mutex_name), L"%s.Lock", name);
    if (!(shared_mutex = CreateMutexW(reactos_shared_object_security(), FALSE, mutex_name)))
        return FALSE;
    /* The name lives as long as a handle, so this one stays open */
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, reactos_shared_object_security(), PAGE_READWRITE, 0, sizeof(*shared), name);
    if (mapping && (shared = MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(*shared))))
        return TRUE;
    if (mapping)
        CloseHandle(mapping);
    CloseHandle(shared_mutex);
    shared_mutex = NULL;
    return FALSE;
}

static BOOL lock_shared(void)
{
    DWORD wait;

    if (!InitOnceExecuteOnce(&notify_once, open_shared, NULL, NULL))
        return FALSE;
    wait = WaitForSingleObject(shared_mutex, INFINITE);
    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

static void format_event(DWORD process, WCHAR *name, UINT size)
{
    swprintf(name, size, L"%s" NOTIFY_NAME L".%lu", reactos_audio_namespace(), process);
}

static void deliver_call(ULONG sequence, const struct notify_record *record)
{
    IAudioVolumeDuckNotification **targets = NULL;
    struct duck_client *client;
    UINT count = 0, i = 0;

    AcquireSRWLockShared(&clients_lock);
    for (client = clients; client; client = client->next)
        count++;
    if (count && (targets = malloc(count * sizeof(*targets))))
    {
        for (client = clients; client; client = client->next)
        {
            if ((LONG)(sequence - client->first) < 0)
                continue;
            targets[i] = client->notification;
            IAudioVolumeDuckNotification_AddRef(targets[i]);
            i++;
        }
        assert(i <= count);
    }
    ReleaseSRWLockShared(&clients_lock);
    for (count = i, i = 0; i < count; i++)
    {
        if (record->duck.count)
            IAudioVolumeDuckNotification_OnVolumeDuckNotification(targets[i], record->duck.session, record->duck.count);
        else
            IAudioVolumeDuckNotification_OnVolumeUnduckNotification(targets[i], record->duck.session);
        IAudioVolumeDuckNotification_Release(targets[i]);
    }
    free(targets);
}

static BOOL take_record(ULONG *sequence, struct notify_record *record)
{
    ULONG pending;

    if (!lock_shared())
        return FALSE;
    pending = shared->sequence - next_record;
    if (pending > NOTIFY_RECORDS)
        next_record = shared->sequence - NOTIFY_RECORDS;
    if (pending)
    {
        *sequence = next_record++;
        *record = shared->records[*sequence % NOTIFY_RECORDS];
    }
    ReleaseMutex(shared_mutex);
    return pending != 0;
}

static DWORD WINAPI notify_thread(void *parameter)
{
    struct notify_record record;
    ULONG sequence;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    while (WaitForSingleObject(wake_event, INFINITE) == WAIT_OBJECT_0)
    {
        while (take_record(&sequence, &record))
        {
            if (record.call)
            {
                record.duck.session[ARRAYSIZE(record.duck.session) - 1] = 0;
                deliver_call(sequence, &record);
            }
            else if (record.session.origin != GetCurrentProcessId())
            {
                record.session.event.endpoint[ARRAYSIZE(record.session.event.endpoint) - 1] = 0;
                record.session.event.text[ARRAYSIZE(record.session.event.text) - 1] = 0;
                record.session.event.levels = min(record.session.event.levels, ARRAYSIZE(record.session.event.channel_levels));
                session_deliver_event(&record.session.event);
            }
        }
    }
    return 0;
}

/* The caller holds the mutex and the lock */
static HRESULT listen_locked(void)
{
    DWORD process = GetCurrentProcessId(), *slot = NULL;
    HANDLE event, thread;
    HMODULE module;
    WCHAR name[96];
    UINT i;

    if (wake_event)
        return S_OK;
    for (i = 0; i < NOTIFY_LISTENERS && !slot; i++)
    {
        if (!shared->listeners[i] || shared->listeners[i] == process)
            slot = &shared->listeners[i];
    }
    if (!slot || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (const WCHAR *)notify_thread, &module))
        return E_OUTOFMEMORY;
    format_event(process, name, ARRAYSIZE(name));
    if (!(event = CreateEventW(reactos_shared_object_security(), FALSE, FALSE, name)))
        return HRESULT_FROM_WIN32(GetLastError());
    next_record = shared->sequence;
    wake_event = event;
    if (!(thread = CreateThread(NULL, 0, notify_thread, NULL, 0, NULL)))
    {
        wake_event = NULL;
        CloseHandle(event);
        return E_OUTOFMEMORY;
    }
    CloseHandle(thread);
    *slot = process;
    return S_OK;
}

HRESULT duck_notify_register(void *owner, IAudioVolumeDuckNotification *notification)
{
    struct duck_client *client;
    HRESULT hr;

    if (!(client = malloc(sizeof(*client))))
        return E_OUTOFMEMORY;
    if (!lock_shared())
    {
        free(client);
        return E_FAIL;
    }
    AcquireSRWLockExclusive(&clients_lock);
    if (SUCCEEDED(hr = listen_locked()))
    {
        client->owner = owner;
        client->notification = notification;
        client->first = shared->sequence;
        IAudioVolumeDuckNotification_AddRef(notification);
        client->next = clients;
        clients = client;
    }
    ReleaseSRWLockExclusive(&clients_lock);
    ReleaseMutex(shared_mutex);
    if (FAILED(hr))
        free(client);
    return hr;
}

static struct duck_client *remove_client(void *owner, IAudioVolumeDuckNotification *notification)
{
    struct duck_client **link, *client;

    AcquireSRWLockExclusive(&clients_lock);
    for (link = &clients; (client = *link); link = &client->next)
    {
        if (client->owner == owner && (!notification || client->notification == notification))
        {
            *link = client->next;
            break;
        }
    }
    ReleaseSRWLockExclusive(&clients_lock);
    return client;
}

HRESULT duck_notify_unregister(void *owner, IAudioVolumeDuckNotification *notification)
{
    struct duck_client *client = remove_client(owner, notification);

    if (!client)
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    IAudioVolumeDuckNotification_Release(client->notification);
    free(client);
    return S_OK;
}

void duck_notify_unregister_all(void *owner)
{
    struct duck_client *client;

    while ((client = remove_client(owner, NULL)))
    {
        IAudioVolumeDuckNotification_Release(client->notification);
        free(client);
    }
}

HRESULT session_notify_listen(void)
{
    HRESULT hr;

    if (!lock_shared())
        return E_FAIL;
    AcquireSRWLockExclusive(&clients_lock);
    hr = listen_locked();
    ReleaseSRWLockExclusive(&clients_lock);
    ReleaseMutex(shared_mutex);
    return hr;
}

static struct notify_record *begin_record(BOOL call)
{
    struct notify_record *record;

    if (!lock_shared())
        return NULL;
    record = &shared->records[shared->sequence % NOTIFY_RECORDS];
    ZeroMemory(record, sizeof(*record));
    record->call = call;
    return record;
}

static void send_record(void)
{
    WCHAR name[96];
    HANDLE event;
    UINT i;

    shared->sequence++;
    for (i = 0; i < NOTIFY_LISTENERS; i++)
    {
        if (!shared->listeners[i])
            continue;
        format_event(shared->listeners[i], name, ARRAYSIZE(name));
        if ((event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name)))
        {
            SetEvent(event);
            CloseHandle(event);
        }
        else if (GetLastError() == ERROR_FILE_NOT_FOUND)
            shared->listeners[i] = 0;
    }
    ReleaseMutex(shared_mutex);
}

void duck_notify_announce(const WCHAR *session, UINT32 call_count)
{
    struct notify_record *record = begin_record(TRUE);

    if (!record)
        return;
    record->duck.count = call_count;
    lstrcpynW(record->duck.session, session, ARRAYSIZE(record->duck.session));
    send_record();
}

void session_notify_announce(const struct shared_session_event *event)
{
    struct notify_record *record = begin_record(FALSE);

    if (!record)
        return;
    record->session.origin = GetCurrentProcessId();
    record->session.event = *event;
    send_record();
}
