/*
 * PROJECT:     LiberNT DXGI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Status registrations of factories and adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dxgi_private.h"

#include <initguid.h>
#include <cfgmgr32.h>
#include <powrprof.h>
#include <ntddvdeo.h>

DEFINE_GUID(GUID_CONSOLE_DISPLAY_STATE, 0x6fe69556, 0x704a, 0x47a0, 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47);

struct dxgi_status_entry
{
    HANDLE key;
    HANDLE event;
    HWND window;
    UINT message;
};

void dxgi_status_list_init(struct dxgi_status_list *list)
{
    InitializeSRWLock(&list->lock);
    list->entries = NULL;
    list->size = 0;
}

void dxgi_status_list_cleanup(struct dxgi_status_list *list)
{
    UINT i;

    for (i = 0; i < list->size; ++i)
    {
        if (list->entries[i].event)
            CloseHandle(list->entries[i].event);
    }
    free(list->entries);
    list->entries = NULL;
    list->size = 0;
}

static BOOL dxgi_status_entry_post(const struct dxgi_status_entry *entry)
{
    assert(entry->window);
    return PostMessageW(entry->window, entry->message, 0, 0);
}

void dxgi_status_list_notify(struct dxgi_status_list *list)
{
    UINT i;

    AcquireSRWLockShared(&list->lock);
    for (i = 0; i < list->size; ++i)
    {
        const struct dxgi_status_entry *entry = &list->entries[i];

        if (entry->event)
            SetEvent(entry->event);
        else if (entry->window)
            dxgi_status_entry_post(entry);
    }
    ReleaseSRWLockShared(&list->lock);
}

/* A cookie is the index of its entry plus one; the lowest free entry is used first. */
static HRESULT dxgi_status_list_add(struct dxgi_status_list *list, const struct dxgi_status_entry *entry,
        BOOL notify, DWORD *cookie)
{
    struct dxgi_status_entry *entries;
    HRESULT hr = S_OK;
    UINT i, slot;

    AcquireSRWLockExclusive(&list->lock);
    for (i = 0, slot = list->size; i < list->size; ++i)
    {
        const struct dxgi_status_entry *used = &list->entries[i];

        if (!used->event && !used->window)
            slot = min(slot, i);
        else if (used->key == entry->key && used->window == entry->window && used->message == entry->message)
            hr = DXGI_ERROR_INVALID_CALL;
    }
    if (SUCCEEDED(hr) && slot == list->size)
    {
        UINT size = max(4, list->size * 2);

        if ((entries = realloc(list->entries, size * sizeof(*entries))))
        {
            memset(&entries[list->size], 0, (size - list->size) * sizeof(*entries));
            list->entries = entries;
            list->size = size;
        }
        else
        {
            hr = E_OUTOFMEMORY;
        }
    }
    if (SUCCEEDED(hr))
    {
        assert(slot < list->size);
        assert(!list->entries[slot].event && !list->entries[slot].window);
        assert(!!entry->window != !!entry->event);
        list->entries[slot] = *entry;
        if (notify && entry->window && !dxgi_status_entry_post(entry))
        {
            memset(&list->entries[slot], 0, sizeof(*entry));
            hr = DXGI_ERROR_INVALID_CALL;
        }
        else
        {
            *cookie = slot + 1;
            if (notify && entry->event)
                SetEvent(entry->event);
        }
    }
    ReleaseSRWLockExclusive(&list->lock);
    return hr;
}

HRESULT dxgi_status_list_add_event(struct dxgi_status_list *list, HANDLE event, BOOL notify, DWORD *cookie)
{
    struct dxgi_status_entry entry = {0};
    HRESULT hr;

    if (!event || !cookie)
        return DXGI_ERROR_INVALID_CALL;
    entry.key = event;
    if (!DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &entry.event, EVENT_MODIFY_STATE, FALSE, 0))
        return DXGI_ERROR_INVALID_CALL;
    if (FAILED(hr = dxgi_status_list_add(list, &entry, notify, cookie)))
        CloseHandle(entry.event);
    return hr;
}

HRESULT dxgi_status_list_add_window(struct dxgi_status_list *list, HWND window, UINT message, DWORD *cookie)
{
    struct dxgi_status_entry entry = {0};

    if (!message || !cookie || window == HWND_BROADCAST || !IsWindow(window))
        return DXGI_ERROR_INVALID_CALL;
    entry.window = window;
    entry.message = message;
    return dxgi_status_list_add(list, &entry, TRUE, cookie);
}

BOOL dxgi_status_list_remove(struct dxgi_status_list *list, DWORD cookie)
{
    HANDLE event = NULL;
    BOOL found = FALSE;

    AcquireSRWLockExclusive(&list->lock);
    if (cookie && cookie <= list->size)
    {
        struct dxgi_status_entry *entry = &list->entries[cookie - 1];

        found = entry->event || entry->window;
        event = entry->event;
        memset(entry, 0, sizeof(*entry));
    }
    ReleaseSRWLockExclusive(&list->lock);
    if (event)
        CloseHandle(event);
    return found;
}

static DWORD CALLBACK dxgi_adapter_interface_changed(HCMNOTIFICATION notification, void *context,
        CM_NOTIFY_ACTION action, CM_NOTIFY_EVENT_DATA *data, DWORD size)
{
    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL || action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
        dxgi_status_list_notify(context);
    return ERROR_SUCCESS;
}

/* The list must stay valid until dxgi_status_stop(). */
HRESULT dxgi_status_watch_adapters(struct dxgi_status_list *list, void **watch)
{
    HCMNOTIFICATION notification;
    CM_NOTIFY_FILTER filter = {0};

    if (InterlockedCompareExchangePointer(watch, NULL, NULL))
        return S_OK;
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = GUID_DISPLAY_DEVICE_ARRIVAL;
    if (CM_Register_Notification(&filter, list, dxgi_adapter_interface_changed, &notification) != CR_SUCCESS)
        return E_FAIL;
    if (InterlockedCompareExchangePointer(watch, notification, NULL))
        CM_Unregister_Notification(notification);
    return S_OK;
}

static ULONG CALLBACK dxgi_display_power_changed(void *context, ULONG type, void *setting)
{
    struct dxgi_display_watch *watch = context;
    const POWERBROADCAST_SETTING *power = setting;
    DWORD state;

    if (type != PBT_POWERSETTINGCHANGE || !power || power->DataLength < sizeof(state))
        return ERROR_SUCCESS;
    memcpy(&state, power->Data, sizeof(state));
    /* The state at registration is reported first and is not a change. */
    if (InterlockedExchange(&watch->state, (LONG)state) != (LONG)state && InterlockedExchange(&watch->known, TRUE))
        dxgi_status_list_notify(watch->list);
    return ERROR_SUCCESS;
}

HRESULT dxgi_status_watch_display(struct dxgi_status_list *list, struct dxgi_display_watch *watch)
{
    DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS parameters;
    HPOWERNOTIFY handle;

    if (InterlockedCompareExchange(&watch->started, TRUE, FALSE))
        return S_OK;
    watch->list = list;
    watch->state = -1;
    watch->known = FALSE;
    parameters.Callback = dxgi_display_power_changed;
    parameters.Context = watch;
    if (PowerSettingRegisterNotification(&GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_CALLBACK, &parameters, &handle))
    {
        InterlockedExchange(&watch->started, FALSE);
        return E_FAIL;
    }
    watch->handle = handle;
    return S_OK;
}

/* Both calls wait for a running callback, so no list lock may be held here. */
void dxgi_status_stop(void *adapters, struct dxgi_display_watch *display)
{
    if (adapters)
        CM_Unregister_Notification(adapters);
    if (display->handle)
        PowerSettingUnregisterNotification(display->handle);
    display->handle = NULL;
}
