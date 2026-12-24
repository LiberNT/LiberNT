/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Settings of the system effects of an audio endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <objbase.h>
#include <propidl.h>
#include <propsys.h>
#include <mmdeviceapi.h>

#include "endpoint.h"

struct change_client
{
    struct change_client *next;
    struct effects_store *store;
    IAudioSystemEffectsPropertyChangeNotificationClient *client;
};

struct effects_store
{
    IAudioSystemEffectsPropertyStore IAudioSystemEffectsPropertyStore_iface;
    LONG references;
    struct endpoint endpoint;
    GUID context;
};

static SRWLOCK clients_lock = SRWLOCK_INIT;
static struct change_client *clients;

static struct effects_store *store_from_interface(IAudioSystemEffectsPropertyStore *iface)
{
    return CONTAINING_RECORD(iface, struct effects_store, IAudioSystemEffectsPropertyStore_iface);
}

/* TODO: report the changes that other processes make */
void effects_notify_property(const struct endpoint *endpoint, const GUID *context, int kind, const PROPERTYKEY *property)
{
    IAudioSystemEffectsPropertyChangeNotificationClient **targets = NULL;
    struct change_client *entry;
    UINT count = 0, i = 0;

    AcquireSRWLockShared(&clients_lock);
    for (entry = clients; entry; entry = entry->next)
        count++;
    if (count && (targets = malloc(count * sizeof(*targets))))
    {
        for (entry = clients; entry; entry = entry->next)
        {
            if (entry->store->endpoint.flow != endpoint->flow || !IsEqualGUID(&entry->store->endpoint.guid, &endpoint->guid) ||
                !IsEqualGUID(&entry->store->context, context))
                continue;
            targets[i] = entry->client;
            targets[i]->lpVtbl->AddRef(targets[i]);
            i++;
        }
    }
    ReleaseSRWLockShared(&clients_lock);
    while (i--)
    {
        targets[i]->lpVtbl->OnPropertyChanged(targets[i], (AUDIO_SYSTEMEFFECTS_PROPERTYSTORE_TYPE)kind, *property);
        targets[i]->lpVtbl->Release(targets[i]);
    }
    free(targets);
}

static struct change_client *remove_client(struct effects_store *store, IAudioSystemEffectsPropertyChangeNotificationClient *client)
{
    struct change_client **link, *entry;

    AcquireSRWLockExclusive(&clients_lock);
    for (link = &clients; (entry = *link); link = &entry->next)
    {
        if (entry->store == store && (!client || entry->client == client))
        {
            *link = entry->next;
            break;
        }
    }
    ReleaseSRWLockExclusive(&clients_lock);
    return entry;
}

static HRESULT WINAPI store_QueryInterface(IAudioSystemEffectsPropertyStore *iface, REFIID iid, void **object)
{
    if (!object)
        return E_POINTER;
    *object = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAudioSystemEffectsPropertyStore))
        return E_NOINTERFACE;
    InterlockedIncrement(&store_from_interface(iface)->references);
    *object = iface;
    return S_OK;
}

static ULONG WINAPI store_AddRef(IAudioSystemEffectsPropertyStore *iface)
{
    return InterlockedIncrement(&store_from_interface(iface)->references);
}

static ULONG WINAPI store_Release(IAudioSystemEffectsPropertyStore *iface)
{
    struct effects_store *store = store_from_interface(iface);
    ULONG references = InterlockedDecrement(&store->references);
    struct change_client *entry;

    if (references)
        return references;
    while ((entry = remove_client(store, NULL)))
    {
        entry->client->lpVtbl->Release(entry->client);
        free(entry);
    }
    free(store);
    return 0;
}

static void format_subkey(const struct effects_store *store, const WCHAR *kind, WCHAR path[80])
{
    lstrcpyW(path, L"FxProperties\\");
    StringFromGUID2(&store->context, path + lstrlenW(path), 39);
    _wcslwr(path + ARRAYSIZE(L"FxProperties\\") - 1);
    lstrcatW(path, L"\\");
    lstrcatW(path, kind);
}

static HRESULT open_kind(struct effects_store *store, const WCHAR *name, int kind, BOOL create, DWORD access, IPropertyStore **result)
{
    WCHAR path[80];
    HRESULT hr;
    HKEY key;

    if (!result)
        return E_POINTER;
    format_subkey(store, name, path);
    hr = effects_open_store(&store->endpoint, path, &store->context, kind, access, result);
    if (hr != HRESULT_FROM_WIN32(ERROR_NOT_FOUND))
        return hr;
    if (!create || !(key = endpoint_create_key(&store->endpoint, path)))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    RegCloseKey(key);
    return effects_open_store(&store->endpoint, path, &store->context, kind, access, result);
}

static HRESULT WINAPI store_OpenDefaultPropertyStore(IAudioSystemEffectsPropertyStore *iface, DWORD access, IPropertyStore **result)
{
    return open_kind(store_from_interface(iface), L"Default", AUDIO_SYSTEMEFFECTS_PROPERTYSTORE_TYPE_DEFAULT, FALSE, access, result);
}

static HRESULT WINAPI store_OpenUserPropertyStore(IAudioSystemEffectsPropertyStore *iface, DWORD access, IPropertyStore **result)
{
    return open_kind(store_from_interface(iface), L"User", AUDIO_SYSTEMEFFECTS_PROPERTYSTORE_TYPE_USER, TRUE, access, result);
}

static HRESULT WINAPI store_OpenVolatilePropertyStore(IAudioSystemEffectsPropertyStore *iface, DWORD access, IPropertyStore **result)
{
    return open_kind(store_from_interface(iface), L"Volatile", AUDIO_SYSTEMEFFECTS_PROPERTYSTORE_TYPE_VOLATILE, FALSE, access, result);
}

static HRESULT reset_kind(struct effects_store *store, const WCHAR *name)
{
    WCHAR path[80], value[64];
    LSTATUS error;
    DWORD length;
    HRESULT hr;
    HKEY key;

    format_subkey(store, name, path);
    hr = endpoint_open_key(&store->endpoint, path, KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    if (FAILED(hr))
        return hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ? S_OK : hr;
    do
    {
        length = ARRAYSIZE(value);
        if (!(error = RegEnumValueW(key, 0, value, &length, NULL, NULL, NULL, NULL)))
            error = RegDeleteValueW(key, value);
    }
    while (!error);
    RegCloseKey(key);
    return error == ERROR_NO_MORE_ITEMS ? S_OK : HRESULT_FROM_WIN32(error);
}

static HRESULT WINAPI store_ResetUserPropertyStore(IAudioSystemEffectsPropertyStore *iface)
{
    return reset_kind(store_from_interface(iface), L"User");
}

static HRESULT WINAPI store_ResetVolatilePropertyStore(IAudioSystemEffectsPropertyStore *iface)
{
    return reset_kind(store_from_interface(iface), L"Volatile");
}

static HRESULT WINAPI store_RegisterPropertyChangeNotification(IAudioSystemEffectsPropertyStore *iface,
                                                               IAudioSystemEffectsPropertyChangeNotificationClient *client)
{
    struct change_client *entry;

    if (!client)
        return E_POINTER;
    if (!(entry = malloc(sizeof(*entry))))
        return E_OUTOFMEMORY;
    entry->store = store_from_interface(iface);
    entry->client = client;
    client->lpVtbl->AddRef(client);
    AcquireSRWLockExclusive(&clients_lock);
    entry->next = clients;
    clients = entry;
    ReleaseSRWLockExclusive(&clients_lock);
    return S_OK;
}

static HRESULT WINAPI store_UnregisterPropertyChangeNotification(IAudioSystemEffectsPropertyStore *iface,
                                                                 IAudioSystemEffectsPropertyChangeNotificationClient *client)
{
    struct change_client *entry;

    if (!client)
        return E_POINTER;
    if (!(entry = remove_client(store_from_interface(iface), client)))
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    entry->client->lpVtbl->Release(entry->client);
    free(entry);
    return S_OK;
}

static const IAudioSystemEffectsPropertyStoreVtbl store_vtbl =
{
    store_QueryInterface,
    store_AddRef,
    store_Release,
    store_OpenDefaultPropertyStore,
    store_OpenUserPropertyStore,
    store_OpenVolatilePropertyStore,
    store_ResetUserPropertyStore,
    store_ResetVolatilePropertyStore,
    store_RegisterPropertyChangeNotification,
    store_UnregisterPropertyChangeNotification
};

HRESULT effects_store_create(const struct endpoint *endpoint, const PROPVARIANT *context, void **result)
{
    struct effects_store *store;

    if (!context || context->vt != VT_CLSID || !context->puuid)
        return E_INVALIDARG;
    if (!(store = calloc(1, sizeof(*store))))
        return E_OUTOFMEMORY;
    store->IAudioSystemEffectsPropertyStore_iface.lpVtbl = &store_vtbl;
    store->references = 1;
    store->endpoint = *endpoint;
    store->context = *context->puuid;
    *result = &store->IAudioSystemEffectsPropertyStore_iface;
    return S_OK;
}
