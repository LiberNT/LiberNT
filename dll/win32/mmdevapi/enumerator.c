/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IMMDeviceEnumerator and the notifications about audio endpoints
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <assert.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <devicetopology.h>
#include <spatialaudioclient.h>

#include "endpoint.h"
#include "activate.h"

/* FIXME: builder.c has the same key; Windows keeps the preferred endpoint per machine */
#define PREFERRED_KEY L"Software\\Wine\\Drivers\\wdmaud.drv"

struct enumerator
{
    IMMDeviceEnumerator IMMDeviceEnumerator_iface;
    LONG references;
};

/* A registration stays on the list, and so keeps its neighbour, until nobody walks over it and it is removed */
struct registration
{
    struct registration *next;
    struct enumerator *owner;
    IMMNotificationClient *client;
    LONG references;
    BOOL removed;
};

/* A callback that runs; on the stack of its thread */
struct active_call
{
    struct active_call *next;
    const struct registration *registration;
    DWORD thread;
};

struct defaults
{
    BOOL found[2][ERole_enum_count];
    struct endpoint endpoint[2][ERole_enum_count];
};

struct notification
{
    enum { DEVICE_ADDED, DEVICE_REMOVED, STATE_CHANGED, DEFAULT_CHANGED, PROPERTY_CHANGED } kind;
    EDataFlow flow;
    ERole role;
    DWORD state;
    PROPERTYKEY property;
    const WCHAR *id;
};

extern HRESULT reactos_wait_endpoint_change(void);

static SRWLOCK clients_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE call_done = CONDITION_VARIABLE_INIT;
static struct registration *clients;
static struct active_call *active_calls;
static INIT_ONCE watch_once = INIT_ONCE_STATIC_INIT;
static INIT_ONCE refresh_once = INIT_ONCE_STATIC_INIT;
static HANDLE devices_changed;

/* The caller holds the lock */
static void release_registration(struct registration *registration)
{
    struct registration **link;

    assert(registration->references > 0);
    if (--registration->references)
        return;
    assert(registration->removed);
    for (link = &clients; *link != registration; link = &(*link)->next)
        assert(*link);
    *link = registration->next;
    free(registration);
}

/* The caller holds the lock */
static BOOL runs_elsewhere(const struct registration *registration)
{
    const struct active_call *call;

    for (call = active_calls; call; call = call->next)
    {
        if (call->registration == registration && call->thread != GetCurrentThreadId())
            return TRUE;
    }
    return FALSE;
}

/* The caller holds the lock; after this no callback of the client runs or starts, except the one that the caller is in */
static void remove_registration(struct registration *registration)
{
    registration->removed = TRUE;
    while (runs_elsewhere(registration))
        SleepConditionVariableSRW(&call_done, &clients_lock, INFINITE, 0);
    release_registration(registration);
}

static void call_client(IMMNotificationClient *client, const struct notification *notification)
{
    switch (notification->kind)
    {
        case DEVICE_ADDED:
            IMMNotificationClient_OnDeviceAdded(client, notification->id);
            break;
        case DEVICE_REMOVED:
            IMMNotificationClient_OnDeviceRemoved(client, notification->id);
            break;
        case STATE_CHANGED:
            IMMNotificationClient_OnDeviceStateChanged(client, notification->id, notification->state);
            break;
        case DEFAULT_CHANGED:
            IMMNotificationClient_OnDefaultDeviceChanged(client, notification->flow, notification->role, notification->id);
            break;
        case PROPERTY_CHANGED:
            IMMNotificationClient_OnPropertyValueChanged(client, notification->id, notification->property);
            break;
    }
}

/* Clients are called without the lock: they may register, unregister and make objects */
static void notify_clients(const struct notification *notification)
{
    struct registration *registration, *next;
    struct active_call call, **link;

    AcquireSRWLockExclusive(&clients_lock);
    if ((registration = clients))
        registration->references++;
    while (registration)
    {
        if (!registration->removed)
        {
            call.registration = registration;
            call.thread = GetCurrentThreadId();
            call.next = active_calls;
            active_calls = &call;
            ReleaseSRWLockExclusive(&clients_lock);
            call_client(registration->client, notification);
            AcquireSRWLockExclusive(&clients_lock);
            for (link = &active_calls; *link != &call; link = &(*link)->next)
                assert(*link);
            *link = call.next;
            WakeAllConditionVariable(&call_done);
        }
        if ((next = registration->next))
            next->references++;
        release_registration(registration);
        registration = next;
    }
    ReleaseSRWLockExclusive(&clients_lock);
}

void enumerator_notify_property(const struct endpoint *endpoint, const PROPERTYKEY *property)
{
    struct notification notification = { PROPERTY_CHANGED };
    WCHAR id[ENDPOINT_ID_LENGTH];

    /* TODO: tell the clients in other processes */
    endpoint_format_id(endpoint, id);
    notification.id = id;
    notification.property = *property;
    notify_clients(&notification);
}

static void get_defaults(struct defaults *defaults)
{
    UINT flow, role;

    for (flow = 0; flow < 2; flow++)
    {
        for (role = 0; role < ERole_enum_count; role++)
            defaults->found[flow][role] = endpoint_get_default((EDataFlow)flow, (ERole)role, &defaults->endpoint[flow][role]);
    }
}

static const struct endpoint_state *find_state(const struct endpoint_state *list, UINT count, const struct endpoint *endpoint)
{
    UINT i;

    for (i = 0; i < count; i++)
    {
        if (list[i].endpoint.flow == endpoint->flow && IsEqualGUID(&list[i].endpoint.guid, &endpoint->guid))
            return &list[i];
    }
    return NULL;
}

static void report_endpoints(const struct endpoint_state *old_list, UINT old_count, const struct endpoint_state *new_list, UINT new_count)
{
    struct notification notification = { DEVICE_ADDED };
    const struct endpoint_state *previous;
    WCHAR id[ENDPOINT_ID_LENGTH];
    UINT i;

    notification.id = id;
    for (i = 0; i < new_count; i++)
    {
        previous = find_state(old_list, old_count, &new_list[i].endpoint);
        if (previous && previous->state == new_list[i].state)
            continue;
        endpoint_format_id(&new_list[i].endpoint, id);
        notification.kind = previous ? STATE_CHANGED : DEVICE_ADDED;
        notification.state = new_list[i].state;
        notify_clients(&notification);
    }
    notification.kind = DEVICE_REMOVED;
    for (i = 0; i < old_count; i++)
    {
        if (find_state(new_list, new_count, &old_list[i].endpoint))
            continue;
        endpoint_format_id(&old_list[i].endpoint, id);
        notify_clients(&notification);
    }
}

static void report_defaults(const struct defaults *old_defaults, const struct defaults *new_defaults)
{
    struct notification notification = { DEFAULT_CHANGED };
    const struct endpoint *before, *after;
    WCHAR id[ENDPOINT_ID_LENGTH];
    UINT flow, role;
    BOOL found;

    for (flow = 0; flow < 2; flow++)
    {
        for (role = 0; role < ERole_enum_count; role++)
        {
            before = &old_defaults->endpoint[flow][role];
            after = &new_defaults->endpoint[flow][role];
            found = new_defaults->found[flow][role];
            if (found == old_defaults->found[flow][role] && (!found || IsEqualGUID(&before->guid, &after->guid)))
                continue;
            if (found)
                endpoint_format_id(after, id);
            notification.flow = (EDataFlow)flow;
            notification.role = (ERole)role;
            notification.id = found ? id : NULL;
            notify_clients(&notification);
        }
    }
}

static DWORD WINAPI wait_for_devices(void *context)
{
    while (SUCCEEDED(reactos_wait_endpoint_change()))
        SetEvent(devices_changed);
    return 0;
}

static DWORD WINAPI report_changes(void *context)
{
    struct endpoint_state *old_list = NULL, *new_list;
    struct defaults old_defaults, new_defaults;
    UINT old_count = 0, new_count, waits = 1;
    HANDLE events[2] = { devices_changed };
    HKEY key = NULL;

    if (!RegCreateKeyExW(HKEY_CURRENT_USER, PREFERRED_KEY, 0, NULL, 0, KEY_NOTIFY, NULL, &key, NULL) &&
        (events[1] = CreateEventW(NULL, FALSE, FALSE, NULL)))
        waits = 2;
    if (waits == 2 && RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, events[1], TRUE))
        waits = 1;
    endpoints_list(&old_list, &old_count);
    get_defaults(&old_defaults);
    SetEvent((HANDLE)context);

    while (WaitForMultipleObjects(waits, events, FALSE, INFINITE) < WAIT_OBJECT_0 + waits)
    {
        if (waits == 2 && RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, events[1], TRUE))
            waits = 1;
        endpoints_refresh();
        if (FAILED(endpoints_list(&new_list, &new_count)))
            continue;
        get_defaults(&new_defaults);
        report_endpoints(old_list, old_count, new_list, new_count);
        report_defaults(&old_defaults, &new_defaults);
        free(old_list);
        old_list = new_list;
        old_count = new_count;
        old_defaults = new_defaults;
    }
    return 0;
}

/* The threads stay for the life of the process, so the library does too */
static BOOL CALLBACK start_watch(INIT_ONCE *once, void *parameter, void **context)
{
    HANDLE ready, thread;
    HMODULE module;

    if (!(devices_changed = CreateEventW(NULL, FALSE, FALSE, NULL)))
        return FALSE;
    if (!(ready = CreateEventW(NULL, TRUE, FALSE, NULL)) ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (WCHAR *)start_watch, &module) ||
        !(thread = CreateThread(NULL, 0, report_changes, ready, 0, NULL)))
    {
        if (ready)
            CloseHandle(ready);
        CloseHandle(devices_changed);
        devices_changed = NULL;
        return FALSE;
    }
    /* A change after the registration returns is reported */
    WaitForSingleObject(ready, INFINITE);
    CloseHandle(ready);
    CloseHandle(thread);
    if ((thread = CreateThread(NULL, 0, wait_for_devices, NULL, 0, NULL)))
        CloseHandle(thread);
    return TRUE;
}

static BOOL CALLBACK refresh_first(INIT_ONCE *once, void *parameter, void **context)
{
    endpoints_refresh();
    return TRUE;
}

static struct enumerator *enumerator_from_interface(IMMDeviceEnumerator *iface)
{
    return CONTAINING_RECORD(iface, struct enumerator, IMMDeviceEnumerator_iface);
}

static HRESULT WINAPI enumerator_QueryInterface(IMMDeviceEnumerator *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMMDeviceEnumerator))
        return E_NOINTERFACE;
    IMMDeviceEnumerator_AddRef(iface);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI enumerator_AddRef(IMMDeviceEnumerator *iface)
{
    return InterlockedIncrement(&enumerator_from_interface(iface)->references);
}

static ULONG WINAPI enumerator_Release(IMMDeviceEnumerator *iface)
{
    struct enumerator *enumerator = enumerator_from_interface(iface);
    ULONG references = InterlockedDecrement(&enumerator->references);
    struct registration *registration;

    if (references)
        return references;
    /* A client that was not unregistered gets no calls from an enumerator that is gone */
    AcquireSRWLockExclusive(&clients_lock);
    registration = clients;
    while (registration)
    {
        if (registration->owner != enumerator || registration->removed)
        {
            registration = registration->next;
            continue;
        }
        remove_registration(registration);
        registration = clients;
    }
    ReleaseSRWLockExclusive(&clients_lock);
    free(enumerator);
    return 0;
}

static HRESULT WINAPI enumerator_EnumAudioEndpoints(IMMDeviceEnumerator *iface, EDataFlow flow, DWORD states,
                                                    IMMDeviceCollection **collection)
{
    endpoints_refresh();
    return device_collection_create(flow, states, collection);
}

static HRESULT WINAPI enumerator_GetDefaultAudioEndpoint(IMMDeviceEnumerator *iface, EDataFlow flow, ERole role, IMMDevice **device)
{
    struct endpoint endpoint;

    if (!device)
        return E_POINTER;
    *device = NULL;
    if ((flow != eRender && flow != eCapture) || (UINT)role >= ERole_enum_count)
        return E_INVALIDARG;
    if (!endpoint_get_default(flow, role, &endpoint))
        return E_NOTFOUND;
    return device_create(&endpoint, device);
}

static HRESULT WINAPI enumerator_GetDevice(IMMDeviceEnumerator *iface, const WCHAR *id, IMMDevice **device)
{
    struct endpoint endpoint;

    if (!id || !device)
        return E_POINTER;
    *device = NULL;
    if (!wcsncmp(id, L"{2}.", 4))
        return reactos_filter_device_get(id, device);
    if (!endpoint_parse_id(id, &endpoint))
        return E_INVALIDARG;
    if (!endpoint_exists(&endpoint))
        return E_NOTFOUND;
    return device_create(&endpoint, device);
}

static HRESULT WINAPI enumerator_Register(IMMDeviceEnumerator *iface, IMMNotificationClient *client)
{
    struct registration *registration;

    if (!client)
        return E_POINTER;
    if (!(registration = calloc(1, sizeof(*registration))))
        return E_OUTOFMEMORY;
    if (!InitOnceExecuteOnce(&watch_once, start_watch, NULL, NULL))
    {
        free(registration);
        return E_OUTOFMEMORY;
    }
    registration->owner = enumerator_from_interface(iface);
    registration->client = client;
    registration->references = 1;
    AcquireSRWLockExclusive(&clients_lock);
    registration->next = clients;
    clients = registration;
    ReleaseSRWLockExclusive(&clients_lock);
    return S_OK;
}

static HRESULT WINAPI enumerator_Unregister(IMMDeviceEnumerator *iface, IMMNotificationClient *client)
{
    struct enumerator *enumerator = enumerator_from_interface(iface);
    struct registration *registration;

    if (!client)
        return E_POINTER;
    AcquireSRWLockExclusive(&clients_lock);
    for (registration = clients; registration; registration = registration->next)
    {
        if (registration->client == client && registration->owner == enumerator && !registration->removed)
            break;
    }
    if (registration)
        remove_registration(registration);
    ReleaseSRWLockExclusive(&clients_lock);
    return registration ? S_OK : E_NOTFOUND;
}

static const IMMDeviceEnumeratorVtbl enumerator_vtbl =
{
    enumerator_QueryInterface,
    enumerator_AddRef,
    enumerator_Release,
    enumerator_EnumAudioEndpoints,
    enumerator_GetDefaultAudioEndpoint,
    enumerator_GetDevice,
    enumerator_Register,
    enumerator_Unregister
};

HRESULT enumerator_create(REFIID iid, void **object)
{
    struct enumerator *enumerator;
    HRESULT hr;

    *object = NULL;
    if (!(enumerator = calloc(1, sizeof(*enumerator))))
        return E_OUTOFMEMORY;
    enumerator->IMMDeviceEnumerator_iface.lpVtbl = &enumerator_vtbl;
    enumerator->references = 1;
    InitOnceExecuteOnce(&refresh_once, refresh_first, NULL, NULL);
    hr = IMMDeviceEnumerator_QueryInterface(&enumerator->IMMDeviceEnumerator_iface, iid, object);
    IMMDeviceEnumerator_Release(&enumerator->IMMDeviceEnumerator_iface);
    return hr;
}
