/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Endpoint notifications reach clients without holding the enumerator's locks
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>

/* mmdevapi watches the driver's own key, or the parent key when no driver is loaded */
static const WCHAR *DriverKeys[] = { L"Software\\Wine\\Drivers\\wdmaud.drv", L"Software\\Wine\\Drivers" };
static const WCHAR *UnknownIds[] =
{
    L"{0.0.0.00000000}.{3c1f7a2e-5d84-4b6a-9e0f-1a2b3c4d5e6f}",
    L"{0.0.0.00000000}.{8e2d4b61-0f3a-4c97-b5d8-6a1e2f3c4d5b}",
};

struct watch_client
{
    IMMNotificationClient IMMNotificationClient_iface;
    BOOL hold;
    HANDLE entered;
    HANDLE proceed;
};

static struct watch_client *impl_from_client(IMMNotificationClient *iface)
{
    return CONTAINING_RECORD(iface, struct watch_client, IMMNotificationClient_iface);
}

static HRESULT WINAPI client_QueryInterface(IMMNotificationClient *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMMNotificationClient))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI client_AddRef(IMMNotificationClient *iface)
{
    return 2;
}

static ULONG WINAPI client_Release(IMMNotificationClient *iface)
{
    return 1;
}

static HRESULT WINAPI client_OnDeviceStateChanged(IMMNotificationClient *iface, const WCHAR *id, DWORD state)
{
    return S_OK;
}

static HRESULT WINAPI client_OnDeviceAdded(IMMNotificationClient *iface, const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI client_OnDeviceRemoved(IMMNotificationClient *iface, const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI client_OnDefaultDeviceChanged(IMMNotificationClient *iface, EDataFlow flow, ERole role,
                                                    const WCHAR *id)
{
    struct watch_client *client = impl_from_client(iface);

    if (flow != eRender || role != eConsole || !client->hold)
        return S_OK;

    client->hold = FALSE;
    SetEvent(client->entered);
    WaitForSingleObject(client->proceed, INFINITE);
    return S_OK;
}

static HRESULT WINAPI client_OnPropertyValueChanged(IMMNotificationClient *iface, const WCHAR *id,
                                                    const PROPERTYKEY key)
{
    return S_OK;
}

static IMMNotificationClientVtbl client_vtbl =
{
    client_QueryInterface,
    client_AddRef,
    client_Release,
    client_OnDeviceStateChanged,
    client_OnDeviceAdded,
    client_OnDeviceRemoved,
    client_OnDefaultDeviceChanged,
    client_OnPropertyValueChanged,
};

struct enumerator_call
{
    IMMDeviceEnumerator *enumerator;
    struct watch_client *other;
    HRESULT registered;
    HRESULT unregistered;
    HRESULT default_endpoint;
};

static DWORD WINAPI enumerator_thread(void *param)
{
    struct enumerator_call *call = param;
    IMMDevice *device = NULL;

    call->registered = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(
        call->enumerator, &call->other->IMMNotificationClient_iface);
    call->unregistered = IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(
        call->enumerator, &call->other->IMMNotificationClient_iface);
    call->default_endpoint = IMMDeviceEnumerator_GetDefaultAudioEndpoint(call->enumerator, eRender, eConsole, &device);
    if (device)
        IMMDevice_Release(device);
    return 0;
}

static void set_default_output(const WCHAR *id)
{
    HKEY key;
    UINT i;

    for (i = 0; i < ARRAYSIZE(DriverKeys); i++)
    {
        if (RegCreateKeyExW(HKEY_CURRENT_USER, DriverKeys[i], 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
            continue;
        if (id)
            RegSetValueExW(key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)id, (lstrlenW(id) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(key, L"DefaultOutput");
        RegCloseKey(key);
    }
}

static BOOL get_default_output(UINT index, WCHAR *value, DWORD size)
{
    HKEY key;
    LSTATUS status;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, DriverKeys[index], 0, KEY_QUERY_VALUE, &key))
        return FALSE;
    status = RegQueryValueExW(key, L"DefaultOutput", NULL, NULL, (BYTE *)value, &size);
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

static void restore_default_output(UINT index, const WCHAR *value, BOOL present)
{
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, DriverKeys[index], 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
        return;
    if (present)
        RegSetValueExW(key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)value, (lstrlenW(value) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(key, L"DefaultOutput");
    RegCloseKey(key);
}

START_TEST(notifylock)
{
    struct watch_client holder = { { &client_vtbl } }, other = { { &client_vtbl } };
    struct enumerator_call call;
    IMMDeviceEnumerator *enumerator;
    WCHAR saved[ARRAYSIZE(DriverKeys)][128];
    BOOL present[ARRAYSIZE(DriverKeys)];
    HANDLE thread;
    DWORD wait;
    HRESULT hr;
    UINT i;

    if (!is_reactos())
    {
        skip("The default endpoint is changed through the LiberNT registry value\n");
        return;
    }

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                          (void **)&enumerator);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    holder.hold = TRUE;
    holder.entered = CreateEventW(NULL, TRUE, FALSE, NULL);
    holder.proceed = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(holder.entered && holder.proceed, "CreateEventW failed: %lu\n", GetLastError());

    hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(enumerator, &holder.IMMNotificationClient_iface);
    ok_hr(hr, S_OK);

    for (i = 0; i < ARRAYSIZE(DriverKeys); i++)
        present[i] = get_default_output(i, saved[i], sizeof(saved[i]));

    /* a change made before the watcher armed itself is not told, so change it until one is */
    for (i = 0, wait = WAIT_TIMEOUT; i < 30 && wait == WAIT_TIMEOUT; i++)
    {
        set_default_output(UnknownIds[i % ARRAYSIZE(UnknownIds)]);
        wait = WaitForSingleObject(holder.entered, 1000);
    }
    ok(wait == WAIT_OBJECT_0, "The default change was not told: %lu\n", wait);

    ZeroMemory(&call, sizeof(call));
    call.enumerator = enumerator;
    call.other = &other;
    thread = CreateThread(NULL, 0, enumerator_thread, &call, 0, NULL);
    ok(thread != NULL, "CreateThread failed: %lu\n", GetLastError());

    /* the bound only ends a deadlock: a free enumerator answers at once */
    wait = WaitForSingleObject(thread, 10000);
    ok(wait == WAIT_OBJECT_0, "The enumerator blocked while a client was being told: %lu\n", wait);

    SetEvent(holder.proceed);
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    ok_hr(call.registered, S_OK);
    ok_hr(call.unregistered, S_OK);
    ok(call.default_endpoint == S_OK || call.default_endpoint == E_NOTFOUND,
       "GetDefaultAudioEndpoint returned %08lx\n", call.default_endpoint);

    hr = IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(enumerator, &holder.IMMNotificationClient_iface);
    ok_hr(hr, S_OK);

    for (i = 0; i < ARRAYSIZE(DriverKeys); i++)
        restore_default_output(i, saved[i], present[i]);

    CloseHandle(holder.entered);
    CloseHandle(holder.proceed);
    IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}
