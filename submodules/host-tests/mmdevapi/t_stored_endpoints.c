/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Listing the endpoints and choosing a default ask the devices only after a device came or went
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdio.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <initguid.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "ksdevice.h"

#define ENDPOINTS 3

static int checks, failures, refreshes, opened, listed;
static BOOL changed;
static DWORD stored_state = DEVICE_STATE_ACTIVE, chosen, calls;

#define CHECK(condition) do { checks++; if (!(condition)) { failures++; printf("%d: %s\n", __LINE__, #condition); } } while (0)

/* The devices */
void ks_refresh_endpoints(void) { refreshes++; changed = FALSE; }
BOOL ks_interfaces_changed(void) { return changed; }
DWORD ks_endpoint_state(EDataFlow flow, DWORD index) { return flow == eRender && index < ENDPOINTS ? DEVICE_STATE_ACTIVE : DEVICE_STATE_NOTPRESENT; }
HANDLE ks_open_filter(const WCHAR *path) { opened++; return (HANDLE)1; }
BOOL ks_endpoint_name(EDataFlow flow, DWORD index, WCHAR *name, UINT length) { return FALSE; }
BOOL ks_default_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *format) { return FALSE; }
WCHAR *ks_wave_filter(EDataFlow flow, DWORD index, ULONG *pin) { return NULL; }

WCHAR *ks_connector_filter(EDataFlow flow, DWORD index, ULONG *pin)
{
    *pin = 1;
    return calloc(8, sizeof(WCHAR));
}

BOOL ks_ioctl(HANDLE object, DWORD code, void *input, DWORD input_size, void *output, DWORD output_size, DWORD *returned)
{
    *returned = 0;
    return FALSE;
}

/* The registry */
BOOL endpoint_device_guid(EDataFlow flow, DWORD index, GUID *guid)
{
    memset(guid, 0, sizeof(*guid));
    guid->Data1 = index + 1;
    return flow == eRender && index < ENDPOINTS;
}

BOOL endpoint_find_device(const GUID *guid, EDataFlow *flow, DWORD *index)
{
    *flow = eRender;
    *index = guid->Data1 - 1;
    return guid->Data1 && guid->Data1 <= ENDPOINTS;
}

HRESULT endpoint_open_key(const struct endpoint *endpoint, const WCHAR *subkey, REGSAM access, HKEY *key)
{
    *key = (HKEY)2;
    return subkey ? E_FAIL : S_OK;
}

HKEY endpoint_create_key(const struct endpoint *endpoint, const WCHAR *subkey) { return NULL; }
HRESULT property_read(HKEY key, const PROPERTYKEY *property, PROPVARIANT *value) { return E_FAIL; }
BOOL endpoint_parse_id(const WCHAR *id, struct endpoint *endpoint) { return FALSE; }

LSTATUS WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    if (name[0] != 'D')
        return ERROR_FILE_NOT_FOUND;
    *type = REG_DWORD;
    memcpy(data, &stored_state, sizeof(stored_state));
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegGetValueW(HKEY key, LPCWSTR path, LPCWSTR name, DWORD flags, LPDWORD type, PVOID data, LPDWORD size) { return ERROR_FILE_NOT_FOUND; }
LSTATUS WINAPI RegOpenKeyExW(HKEY key, LPCWSTR path, DWORD options, REGSAM access, PHKEY result) { return ERROR_FILE_NOT_FOUND; }
LSTATUS WINAPI RegCloseKey(HKEY key) { return ERROR_SUCCESS; }
BOOL WINAPI CloseHandle(HANDLE handle) { return TRUE; }
HRESULT WINAPI PropVariantClear(PROPVARIANT *value) { return S_OK; }
LPWSTR WINAPI lstrcpynW(LPWSTR to, LPCWSTR from, int size) { to[0] = 0; return to; }
int WINAPI lstrlenW(LPCWSTR text) { return (int)wcslen(text); }
void WINAPI AcquireSRWLockExclusive(PSRWLOCK lock) {}
void WINAPI ReleaseSRWLockExclusive(PSRWLOCK lock) {}

BOOL WINAPI InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN function, PVOID parameter, LPVOID *context)
{
    static BOOL done;

    return done || (done = function(once, parameter, context));
}

/* The objects */
HRESULT device_create(const struct endpoint *endpoint, IMMDevice **device)
{
    chosen = endpoint->guid.Data1;
    return S_OK;
}

void device_set_calls(IMMDevice *device) { calls++; }

HRESULT device_collection_create(EDataFlow flow, DWORD states, IMMDeviceCollection **collection)
{
    struct endpoint_state *list;
    UINT count, i;

    if (FAILED(endpoints_list(&list, &count)))
        return E_FAIL;
    for (listed = 0, i = 0; i < count; i++)
        listed += (list[i].state & states) != 0;
    free(list);
    return S_OK;
}

int main(void)
{
    IMMDeviceEnumerator *enumerator;
    IMMDeviceCollection *collection;
    IMMDevice *device;
    int before;

    CHECK(enumerator_create(&IID_IMMDeviceEnumerator, (void **)&enumerator) == S_OK);
    CHECK(refreshes == 1);

    /* Nothing changed */
    CHECK(IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, eRender, DEVICE_STATE_ACTIVE, &collection) == S_OK && listed == ENDPOINTS);
    CHECK(IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, eRender, DEVICE_STATE_ACTIVE, &collection) == S_OK && listed == ENDPOINTS);
    CHECK(refreshes == 1);

    /* The service told of a jack */
    stored_state = DEVICE_STATE_UNPLUGGED;
    CHECK(IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, eRender, DEVICE_STATE_ACTIVE, &collection) == S_OK && listed == 0);
    CHECK(IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, eRender, DEVICE_STATE_UNPLUGGED, &collection) == S_OK && listed == ENDPOINTS);
    stored_state = DEVICE_STATE_ACTIVE;
    CHECK(refreshes == 1);

    /* The connectors are described once */
    CHECK(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device) == S_OK && chosen);
    before = opened;
    CHECK(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device) == S_OK);
    CHECK(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eCommunications, &device) == S_OK && calls == 1);
    CHECK(opened == before);

    /* A device came */
    changed = TRUE;
    CHECK(IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, eRender, DEVICE_STATE_ACTIVE, &collection) == S_OK);
    CHECK(refreshes == 2);
    CHECK(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device) == S_OK);
    CHECK(opened > before);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
