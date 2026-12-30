/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A change of an audio device is seen at every step of the watch, and each filter is closed once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include "dll/win32/mmdevapi/devicechanges.c"

#include <stdio.h>

#define MAX_FILTERS 8
#define MAX_REGISTRATIONS 16

static int checks, failures;

#define CHECK(condition) do { checks++; if (!(condition)) { failures++; \
    printf("%s:%d: %s: %s\n", __FILE__, __LINE__, scenario, #condition); } } while (0)

struct registration
{
    BOOL active;
    CM_NOTIFY_FILTER filter;
    void *context;
    PCM_NOTIFY_CALLBACK callback;
};

static const char *scenario;
static struct registration registrations[MAX_REGISTRATIONS];
static int registration_count;
static int open_count[MAX_FILTERS], armed[MAX_FILTERS], bad_calls, changed_event, changes, refreshes;
static UINT render_count, capture_count;
static BOOL capture_absent, jack_is_mute, refuse_interfaces, refuse_removal, refuse_open, remove_before_unregister;
static void (*at_refresh)(void);

static HANDLE filter_handle(int index)
{
    return (HANDLE)(ULONG_PTR)(0x100 + index);
}

static int filter_index(HANDLE handle)
{
    int index = (int)(ULONG_PTR)handle - 0x100;

    if (index >= 0 && index < MAX_FILTERS && open_count[index] > 0)
        return index;
    bad_calls++;
    return -1;
}

BOOL WINAPI SetEvent(HANDLE event)
{
    if (event != (HANDLE)&changed_event)
        bad_calls++;
    changes++;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE handle)
{
    int index = filter_index(handle);

    if (index < 0)
        return FALSE;
    open_count[index]--;
    return TRUE;
}

HANDLE ks_open_filter(const WCHAR *path)
{
    if (refuse_open)
        return INVALID_HANDLE_VALUE;
    open_count[path[0] - '0']++;
    return filter_handle(path[0] - '0');
}

BOOL ks_ioctl(HANDLE object, DWORD code, void *input, DWORD input_size, void *output, DWORD output_size, DWORD *returned)
{
    int index = filter_index(object);

    if (index < 0)
        return FALSE;
    if (code == IOCTL_KS_DISABLE_EVENT)
    {
        if (input_size != sizeof(KSEVENTDATA) || armed[index] < 1)
            bad_calls++;
        armed[index]--;
        return TRUE;
    }
    if (code != IOCTL_KS_ENABLE_EVENT || input_size != sizeof(KSE_PIN) || output_size != sizeof(KSEVENTDATA) ||
        ((KSE_PIN *)input)->PinId != (ULONG)index + 10 ||
        ((KSEVENTDATA *)output)->EventHandle.Event != (HANDLE)&changed_event)
        bad_calls++;
    if (jack_is_mute)
        return FALSE;
    armed[index]++;
    return TRUE;
}

void ks_refresh_endpoints(void)
{
    refreshes++;
    if (at_refresh)
        at_refresh();
}

UINT ks_endpoint_count(EDataFlow flow)
{
    return flow == eRender ? render_count : capture_count;
}

DWORD ks_endpoint_state(EDataFlow flow, DWORD index)
{
    return flow == eCapture && capture_absent ? DEVICE_STATE_NOTPRESENT : DEVICE_STATE_ACTIVE;
}

WCHAR *ks_connector_filter(EDataFlow flow, DWORD index, ULONG *pin)
{
    int filter = (flow == eRender ? 0 : 4) + index;
    WCHAR *path = calloc(2, sizeof(*path));

    if (path)
        path[0] = (WCHAR)('0' + filter);
    *pin = filter + 10;
    return path;
}

CONFIGRET WINAPI CM_Register_Notification(PCM_NOTIFY_FILTER filter, PVOID context, PCM_NOTIFY_CALLBACK callback, PHCMNOTIFICATION result)
{
    struct registration *registration;

    if (filter->FilterType == CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE ? refuse_interfaces : refuse_removal)
        return CR_FAILURE;
    if (filter->cbSize != sizeof(*filter) || registration_count == MAX_REGISTRATIONS)
    {
        bad_calls++;
        return CR_FAILURE;
    }
    registration = &registrations[registration_count++];
    registration->active = TRUE;
    registration->filter = *filter;
    registration->context = context;
    registration->callback = callback;
    *result = (HCMNOTIFICATION)registration;
    return CR_SUCCESS;
}

CONFIGRET WINAPI CM_Unregister_Notification(HCMNOTIFICATION notification)
{
    struct registration *registration = (struct registration *)notification;

    if (!registration || !registration->active)
    {
        bad_calls++;
        return CR_FAILURE;
    }
    /* The callback that the call has to wait for */
    if (remove_before_unregister && registration->filter.FilterType == CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE)
        registration->callback(notification, registration->context, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE, NULL, 0);
    registration->active = FALSE;
    return CR_SUCCESS;
}

static void tell(CM_NOTIFY_FILTER_TYPE type, CM_NOTIFY_ACTION action)
{
    int i;

    for (i = 0; i < registration_count; i++)
    {
        if (registrations[i].active && registrations[i].filter.FilterType == type)
            registrations[i].callback((HCMNOTIFICATION)&registrations[i], registrations[i].context, action, NULL, 0);
    }
}

static void device_arrives(void)
{
    tell(CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE, CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL);
}

static int total(const int *counts)
{
    int i, sum = 0;

    for (i = 0; i < MAX_FILTERS; i++)
        sum += counts[i];
    return sum;
}

static int active_registrations(void)
{
    int i, sum = 0;

    for (i = 0; i < registration_count; i++)
        sum += registrations[i].active;
    return sum;
}

static void begin(const char *name)
{
    scenario = name;
    ZeroMemory(registrations, sizeof(registrations));
    registration_count = bad_calls = changes = refreshes = 0;
    ZeroMemory(open_count, sizeof(open_count));
    ZeroMemory(armed, sizeof(armed));
    render_count = 2;
    capture_count = 1;
    capture_absent = jack_is_mute = refuse_interfaces = refuse_removal = refuse_open = remove_before_unregister = FALSE;
    at_refresh = NULL;
}

static void check_all_released(void)
{
    CHECK(total(open_count) == 0);
    CHECK(total(armed) == 0);
    CHECK(active_registrations() == 0);
    CHECK(bad_calls == 0);
}

int main(void)
{
    HANDLE changed = (HANDLE)&changed_event;
    struct device_watch *watch, *next;

    begin("every jack is watched");
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(refreshes == 1);
    CHECK(total(open_count) == 3 && total(armed) == 3);
    CHECK(active_registrations() == 4);
    CHECK(changes == 0);
    device_arrives();
    CHECK(changes == 1);
    tell(CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE, CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL);
    CHECK(changes == 2);
    device_watch_close(watch);
    check_all_released();

    begin("a device arrives during the look");
    at_refresh = device_arrives;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(changes == 1);
    device_watch_close(watch);
    check_all_released();

    begin("a device arrives between two watches");
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(device_watch_open(changed, &next) == S_OK);
    device_watch_close(watch);
    CHECK(total(open_count) == 3 && total(armed) == 3);
    device_arrives();
    CHECK(changes == 1);
    device_watch_close(next);
    check_all_released();

    begin("an absent endpoint has no jack");
    capture_absent = TRUE;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(total(open_count) == 2);
    device_watch_close(watch);
    check_all_released();

    begin("the device is asked to leave");
    CHECK(device_watch_open(changed, &watch) == S_OK);
    tell(CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE);
    CHECK(total(open_count) == 0 && total(armed) == 0);
    tell(CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE, CM_NOTIFY_ACTION_DEVICEREMOVECOMPLETE);
    CHECK(changes == 3);
    device_watch_close(watch);
    check_all_released();

    begin("the device stays after all");
    CHECK(device_watch_open(changed, &watch) == S_OK);
    tell(CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE, CM_NOTIFY_ACTION_DEVICEQUERYREMOVE);
    tell(CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE, CM_NOTIFY_ACTION_DEVICEQUERYREMOVEFAILED);
    CHECK(changes == 3);
    CHECK(device_watch_open(changed, &next) == S_OK);
    CHECK(total(open_count) == 3 && total(armed) == 3);
    device_watch_close(watch);
    device_watch_close(next);
    check_all_released();

    begin("the device leaves while the watch ends");
    remove_before_unregister = TRUE;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    device_watch_close(watch);
    check_all_released();

    begin("a connector that cannot tell");
    jack_is_mute = TRUE;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(total(open_count) == 0);
    CHECK(active_registrations() == 1);
    device_watch_close(watch);
    check_all_released();

    begin("a filter that does not open");
    refuse_open = TRUE;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    device_watch_close(watch);
    check_all_released();

    begin("no notice of the removal");
    refuse_removal = TRUE;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(total(open_count) == 0 && total(armed) == 0);
    device_watch_close(watch);
    check_all_released();

    begin("no notice of new devices");
    refuse_interfaces = TRUE;
    CHECK(device_watch_open(changed, &watch) == S_OK);
    CHECK(total(open_count) == 3);
    device_watch_close(watch);
    check_all_released();

    device_watch_close(NULL);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
