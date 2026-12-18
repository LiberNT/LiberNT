/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Notice that an audio device arrives or leaves, or that a jack changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdlib.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <winioctl.h>
#include <cfgmgr32.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "ksdevice.h"

struct jack
{
    struct jack *next;
    HANDLE filter; /* NULL after the system asked to remove the device */
    KSEVENTDATA event;
    HCMNOTIFICATION removal;
};

struct device_watch
{
    HANDLE changed;
    HCMNOTIFICATION interfaces;
    struct jack *jacks;
};

static DWORD CALLBACK interfaces_changed(HCMNOTIFICATION notification, void *context, CM_NOTIFY_ACTION action,
                                         CM_NOTIFY_EVENT_DATA *data, DWORD size)
{
    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL || action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
        SetEvent((HANDLE)context);
    return ERROR_SUCCESS;
}

/* Either the owner of the watch or the removal of the device closes the filter */
static void close_jack_filter(struct jack *jack)
{
    HANDLE filter = InterlockedExchangePointer(&jack->filter, NULL);
    DWORD returned;

    if (!filter)
        return;
    ks_ioctl(filter, IOCTL_KS_DISABLE_EVENT, &jack->event, sizeof(jack->event), NULL, 0, &returned);
    CloseHandle(filter);
}

static DWORD CALLBACK jack_device_changed(HCMNOTIFICATION notification, void *context, CM_NOTIFY_ACTION action,
                                          CM_NOTIFY_EVENT_DATA *data, DWORD size)
{
    struct jack *jack = context;

    /* An open filter keeps the device from leaving */
    if (action == CM_NOTIFY_ACTION_DEVICEQUERYREMOVE)
        close_jack_filter(jack);
    else if (action == CM_NOTIFY_ACTION_DEVICEQUERYREMOVEFAILED || action == CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE)
        SetEvent(jack->event.EventHandle.Event);
    return ERROR_SUCCESS;
}

static void watch_jack(struct device_watch *watch, EDataFlow flow, DWORD index)
{
    static const GUID jack_events = { STATIC_KSEVENTSETID_PinCapsChange };
    CM_NOTIFY_FILTER removal;
    struct jack *jack;
    KSE_PIN request;
    DWORD returned;
    WCHAR *path;
    ULONG pin;

    if (!(path = ks_connector_filter(flow, index, &pin)))
        return;
    if (!(jack = calloc(1, sizeof(*jack))))
    {
        free(path);
        return;
    }
    jack->filter = ks_open_filter(path);
    free(path);
    if (jack->filter == INVALID_HANDLE_VALUE)
    {
        free(jack);
        return;
    }
    ZeroMemory(&request, sizeof(request));
    request.Event.Set = jack_events;
    request.Event.Id = KSEVENT_PINCAPS_JACKINFOCHANGE;
    request.Event.Flags = KSEVENT_TYPE_ENABLE;
    request.PinId = pin;
    jack->event.NotificationType = KSEVENTF_EVENT_HANDLE;
    jack->event.EventHandle.Event = watch->changed;
    if (!ks_ioctl(jack->filter, IOCTL_KS_ENABLE_EVENT, &request, sizeof(request), &jack->event, sizeof(jack->event), &returned))
    {
        /* A connector that cannot tell */
        CloseHandle(jack->filter);
        free(jack);
        return;
    }
    ZeroMemory(&removal, sizeof(removal));
    removal.cbSize = sizeof(removal);
    removal.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE;
    removal.u.DeviceHandle.hTarget = jack->filter;
    if (CM_Register_Notification(&removal, jack, jack_device_changed, &jack->removal) != CR_SUCCESS)
    {
        close_jack_filter(jack);
        free(jack);
        return;
    }
    jack->next = watch->jacks;
    watch->jacks = jack;
}

/* Every change after this returns sets the event, so who looks at the devices only now misses none. A jack that arrives
 * with a new device is watched from the next call on. */
HRESULT device_watch_open(HANDLE changed, struct device_watch **result)
{
    static const GUID audio_interfaces = { STATIC_KSCATEGORY_AUDIO };
    static const EDataFlow flows[] = { eRender, eCapture };
    struct device_watch *watch;
    CM_NOTIFY_FILTER filter;
    DWORD index;
    UINT i;

    assert(changed);
    *result = NULL;
    if (!(watch = calloc(1, sizeof(*watch))))
        return E_OUTOFMEMORY;
    watch->changed = changed;
    ZeroMemory(&filter, sizeof(filter));
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    filter.u.DeviceInterface.ClassGuid = audio_interfaces;
    if (CM_Register_Notification(&filter, changed, interfaces_changed, &watch->interfaces) != CR_SUCCESS)
        watch->interfaces = NULL;

    ks_refresh_endpoints();
    for (i = 0; i < ARRAYSIZE(flows); i++)
    {
        for (index = 0; index < ks_endpoint_count(flows[i]); index++)
        {
            if (ks_endpoint_state(flows[i], index) != DEVICE_STATE_NOTPRESENT)
                watch_jack(watch, flows[i], index);
        }
    }
    *result = watch;
    return S_OK;
}

void device_watch_close(struct device_watch *watch)
{
    struct jack *jack;

    if (!watch)
        return;
    /* This waits for a callback that runs */
    if (watch->interfaces)
        CM_Unregister_Notification(watch->interfaces);
    while ((jack = watch->jacks))
    {
        watch->jacks = jack->next;
        CM_Unregister_Notification(jack->removal);
        close_jack_filter(jack);
        free(jack);
    }
    free(watch);
}
