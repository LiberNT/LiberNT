/*
 * PROJECT:     LiberNT Security Host
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Waiting for service states and service change subscriptions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define WINADVAPI
#include <stdarg.h>
#include <stdlib.h>
#include "windef.h"
#include "winbase.h"
#include "winsvc.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(service);

#define SERVICE_NOTIFY_ALL_STATES (SERVICE_NOTIFY_STOPPED | SERVICE_NOTIFY_START_PENDING | SERVICE_NOTIFY_STOP_PENDING | \
                                   SERVICE_NOTIFY_RUNNING | SERVICE_NOTIFY_CONTINUE_PENDING | SERVICE_NOTIFY_PAUSE_PENDING | \
                                   SERVICE_NOTIFY_PAUSED)

struct pending_notify
{
    SERVICE_NOTIFYW notify;
    LONG abandoned;
    LONG fired;
    void *owner;
};

static DWORD state_to_notify(DWORD state)
{
    if (state < SERVICE_STOPPED || state > SERVICE_PAUSED) return 0;
    return 1u << (state - 1);
}

static SC_HANDLE open_private_service(SC_HANDLE service, SC_HANDLE *scm)
{
    QUERY_SERVICE_CONFIGW *config = NULL;
    WCHAR name[257];
    DWORD size = 0, len = ARRAY_SIZE(name);
    SC_HANDLE handle = NULL;

    *scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!*scm) return NULL;
    if (!QueryServiceConfigW(service, NULL, 0, &size) && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
        (config = malloc(size)) && QueryServiceConfigW(service, config, size, &size) &&
        GetServiceKeyNameW(*scm, config->lpDisplayName, name, &len))
        handle = OpenServiceW(*scm, name, SERVICE_QUERY_STATUS);
    free(config);
    if (!handle)
    {
        CloseServiceHandle(*scm);
        *scm = NULL;
    }
    return handle;
}

static void WINAPI wait_notify_callback(void *param)
{
    struct pending_notify *pending = CONTAINING_RECORD(param, struct pending_notify, notify);

    if (pending->notify.pszServiceNames)
    {
        LocalFree(pending->notify.pszServiceNames);
        pending->notify.pszServiceNames = NULL;
    }
    if (pending->abandoned)
    {
        free(pending);
        return;
    }
    pending->fired = TRUE;
}

static DWORD wait_service_state(SC_HANDLE hService, DWORD dwNotify, DWORD dwTimeout, HANDLE hCancelEvent,
                                DWORD *state)
{
    SERVICE_STATUS_PROCESS status;
    struct pending_notify *pending = NULL;
    SC_HANDLE scm = NULL, private_service = NULL;
    ULONGLONG deadline = 0;
    DWORD size, result, wait, err;

    if (!hService) return ERROR_INVALID_HANDLE;
    dwNotify &= SERVICE_NOTIFY_ALL_STATES;
    if (!QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, (BYTE *)&status, sizeof(status), &size))
        return GetLastError();
    if (state_to_notify(status.dwCurrentState) & dwNotify)
    {
        *state = status.dwCurrentState;
        return ERROR_SUCCESS;
    }
    if (!dwTimeout) return ERROR_TIMEOUT;
    if (dwTimeout != INFINITE) deadline = GetTickCount64() + dwTimeout;

    if (!(private_service = open_private_service(hService, &scm))) return GetLastError();

    for (;;)
    {
        if (!(pending = calloc(1, sizeof(*pending))))
        {
            result = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        pending->notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
        pending->notify.pfnNotifyCallback = wait_notify_callback;
        pending->notify.pContext = pending;
        if ((err = NotifyServiceStatusChangeW(private_service, dwNotify | SERVICE_NOTIFY_DELETE_PENDING, &pending->notify)))
        {
            free(pending);
            pending = NULL;
            result = err;
            break;
        }

        for (;;)
        {
            if (deadline)
            {
                ULONGLONG now = GetTickCount64();
                wait = now >= deadline ? 0 : (DWORD)(deadline - now);
            }
            else
                wait = INFINITE;
            if (hCancelEvent)
                result = WaitForSingleObjectEx(hCancelEvent, wait, TRUE);
            else
                result = SleepEx(wait, TRUE) == WAIT_IO_COMPLETION ? WAIT_IO_COMPLETION : WAIT_TIMEOUT;
            if (result != WAIT_IO_COMPLETION || pending->fired) break;
        }

        if (result == WAIT_IO_COMPLETION && pending->fired)
        {
            DWORD triggered = pending->notify.dwNotificationTriggered;
            DWORD notify_status = pending->notify.dwNotificationStatus;

            free(pending);
            pending = NULL;
            if (notify_status != ERROR_SUCCESS)
            {
                result = notify_status;
                break;
            }
            if (triggered & SERVICE_NOTIFY_DELETE_PENDING)
            {
                result = ERROR_SERVICE_MARKED_FOR_DELETE;
                break;
            }
            if (triggered & dwNotify)
            {
                if (QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, (BYTE *)&status, sizeof(status), &size))
                    *state = status.dwCurrentState;
                result = ERROR_SUCCESS;
                break;
            }
            continue;
        }

        pending->abandoned = TRUE;
        pending = NULL;
        result = (result == WAIT_OBJECT_0) ? ERROR_CANCELLED : (result == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError());
        break;
    }

    CloseServiceHandle(private_service);
    CloseServiceHandle(scm);
    return result;
}

DWORD WINAPI WaitServiceState(SC_HANDLE hService, DWORD dwNotify, DWORD dwTimeout, HANDLE hCancelEvent)
{
    DWORD state = 0, err;

    TRACE("%p %#lx %lu %p\n", hService, dwNotify, dwTimeout, hCancelEvent);

    err = wait_service_state(hService, dwNotify, dwTimeout, hCancelEvent, &state);
    if (err != ERROR_SUCCESS)
    {
        SetLastError(err);
        return 0;
    }
    return state;
}

struct _SC_NOTIFICATION_REGISTRATION
{
    SC_HANDLE scm;
    SC_HANDLE service;
    SC_EVENT_TYPE type;
    PSC_NOTIFICATION_CALLBACK callback;
    void *context;
    HANDLE stop;
    HANDLE armed;
    HANDLE thread;
    DWORD thread_id;
    LONG unsubscribed;
    BOOL skip_first;
};

static void WINAPI subscription_callback(void *param)
{
    struct pending_notify *pending = CONTAINING_RECORD(param, struct pending_notify, notify);
    struct _SC_NOTIFICATION_REGISTRATION *sub = pending->owner;
    DWORD status = pending->notify.dwNotificationStatus, triggered = pending->notify.dwNotificationTriggered;

    if (pending->notify.pszServiceNames)
        LocalFree(pending->notify.pszServiceNames);
    if (pending->abandoned)
    {
        free(pending);
        return;
    }
    pending->fired = TRUE;
    free(pending);
    if (status != ERROR_SUCCESS) return;
    if (sub->skip_first)
    {
        sub->skip_first = FALSE;
        return;
    }
    if (sub->callback)
        sub->callback(sub->type == SC_EVENT_DATABASE_CHANGE ? 0 : triggered, sub->context);
}

static void free_subscription(struct _SC_NOTIFICATION_REGISTRATION *sub)
{
    if (sub->service) CloseServiceHandle(sub->service);
    if (sub->scm) CloseServiceHandle(sub->scm);
    if (sub->stop) CloseHandle(sub->stop);
    if (sub->armed) CloseHandle(sub->armed);
    if (sub->thread) CloseHandle(sub->thread);
    free(sub);
}

static DWORD WINAPI subscription_thread(void *param)
{
    struct _SC_NOTIFICATION_REGISTRATION *sub = param;
    DWORD mask = sub->type == SC_EVENT_DATABASE_CHANGE ? (SERVICE_NOTIFY_CREATED | SERVICE_NOTIFY_DELETED) : SERVICE_NOTIFY_ALL_STATES;

    while (!sub->unsubscribed)
    {
        struct pending_notify *pending = calloc(1, sizeof(*pending));
        DWORD result;

        if (!pending) break;
        pending->notify.dwVersion = SERVICE_NOTIFY_STATUS_CHANGE;
        pending->notify.pfnNotifyCallback = subscription_callback;
        pending->notify.pContext = pending;
        pending->owner = sub;
        if (NotifyServiceStatusChangeW(sub->service, mask, &pending->notify))
        {
            free(pending);
            break;
        }
        SetEvent(sub->armed);
        result = WaitForSingleObjectEx(sub->stop, INFINITE, TRUE);
        if (result != WAIT_IO_COMPLETION)
        {
            pending->abandoned = TRUE;
            break;
        }
    }

    if (sub->unsubscribed == 2)
        free_subscription(sub);
    return 0;
}

DWORD WINAPI SubscribeServiceChangeNotifications(SC_HANDLE hService, SC_EVENT_TYPE eEventType,
                                                 PSC_NOTIFICATION_CALLBACK pCallback, PVOID pCallbackContext,
                                                 PSC_NOTIFICATION_REGISTRATION *pSubscription)
{
    struct _SC_NOTIFICATION_REGISTRATION *sub;

    TRACE("%p %d %p %p %p\n", hService, eEventType, pCallback, pCallbackContext, pSubscription);

    if (!hService) return ERROR_INVALID_HANDLE;
    if (!pSubscription) return ERROR_INVALID_PARAMETER;
    if (eEventType != SC_EVENT_DATABASE_CHANGE && eEventType != SC_EVENT_STATUS_CHANGE)
    {
        if (eEventType == SC_EVENT_PROPERTY_CHANGE)
            FIXME("service property change notifications are not supported\n");
        return eEventType == SC_EVENT_PROPERTY_CHANGE ? ERROR_NOT_SUPPORTED : ERROR_INVALID_PARAMETER;
    }

    if (!(sub = calloc(1, sizeof(*sub)))) return ERROR_NOT_ENOUGH_MEMORY;
    sub->type = eEventType;
    sub->callback = pCallback;
    sub->context = pCallbackContext;
    sub->skip_first = eEventType == SC_EVENT_STATUS_CHANGE;
    if (eEventType == SC_EVENT_DATABASE_CHANGE)
        sub->service = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    else
        sub->service = open_private_service(hService, &sub->scm);
    if (!sub->service || !(sub->stop = CreateEventW(NULL, TRUE, FALSE, NULL)) ||
        !(sub->armed = CreateEventW(NULL, TRUE, FALSE, NULL)))
    {
        DWORD err = GetLastError();
        free_subscription(sub);
        return err ? err : ERROR_NOT_ENOUGH_MEMORY;
    }
    if (!(sub->thread = CreateThread(NULL, 0, subscription_thread, sub, 0, &sub->thread_id)))
    {
        DWORD err = GetLastError();
        free_subscription(sub);
        return err;
    }
    {
        HANDLE ready[2] = { sub->armed, sub->thread };
        WaitForMultipleObjects(ARRAY_SIZE(ready), ready, FALSE, INFINITE);
    }
    *pSubscription = sub;
    return ERROR_SUCCESS;
}

void WINAPI UnsubscribeServiceChangeNotifications(PSC_NOTIFICATION_REGISTRATION pSubscription)
{
    struct _SC_NOTIFICATION_REGISTRATION *sub = pSubscription;

    TRACE("%p\n", pSubscription);

    if (!sub) return;
    if (GetCurrentThreadId() == sub->thread_id)
    {
        sub->unsubscribed = 2;
        SetEvent(sub->stop);
        return;
    }
    sub->unsubscribed = 1;
    SetEvent(sub->stop);
    WaitForSingleObject(sub->thread, INFINITE);
    free_subscription(sub);
}
