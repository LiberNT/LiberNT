/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wave devices stay usable after the default output device changes under an initialized winmm
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <stdio.h>

/* mmdevapi looks for the default endpoint again when this key changes */
static const WCHAR DriverKey[] = L"Software\\Wine\\Drivers\\wdmaud.drv";
/* The roles for which an endpoint is never the default, with 0x100 for render endpoints */
static const PROPERTYKEY NeverDefaultKey = { { 0xf3e80bef, 0x1723, 0x4ff2, { 0xbc, 0xc4, 0x7f, 0x83, 0xdc, 0x5e, 0x46, 0xd4 } }, 3 };
#define MANUAL_CHANGE_TIMEOUT 120000

static const WCHAR UnknownId[] = L"{0.0.0.00000000}.{6a5f0c3e-9b1d-4f6e-8c2a-3d7e1b9f0a44}";

struct watch_client
{
    IMMNotificationClient IMMNotificationClient_iface;
    HANDLE changed;
};

static struct watch_client *impl_from_client(IMMNotificationClient *iface)
{
    return CONTAINING_RECORD(iface, struct watch_client, IMMNotificationClient_iface);
}

static HRESULT WINAPI watch_QueryInterface(IMMNotificationClient *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMMNotificationClient))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI watch_AddRef(IMMNotificationClient *iface)
{
    return 2;
}

static ULONG WINAPI watch_Release(IMMNotificationClient *iface)
{
    return 1;
}

static HRESULT WINAPI watch_OnDeviceStateChanged(IMMNotificationClient *iface, const WCHAR *id, DWORD state)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDeviceAdded(IMMNotificationClient *iface, const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDeviceRemoved(IMMNotificationClient *iface, const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDefaultDeviceChanged(IMMNotificationClient *iface, EDataFlow flow, ERole role, const WCHAR *id)
{
    if (flow == eRender && role == eConsole)
        SetEvent(impl_from_client(iface)->changed);
    return S_OK;
}

static HRESULT WINAPI watch_OnPropertyValueChanged(IMMNotificationClient *iface, const WCHAR *id, const PROPERTYKEY key)
{
    return S_OK;
}

static IMMNotificationClientVtbl watch_vtbl =
{
    watch_QueryInterface,
    watch_AddRef,
    watch_Release,
    watch_OnDeviceStateChanged,
    watch_OnDeviceAdded,
    watch_OnDeviceRemoved,
    watch_OnDefaultDeviceChanged,
    watch_OnPropertyValueChanged,
};

static void check_wave_out(UINT expected_count)
{
    WAVEOUTCAPSW caps;
    MMRESULT mr;

    ok(waveOutGetNumDevs() == expected_count, "waveOutGetNumDevs %u, expected %u\n", waveOutGetNumDevs(), expected_count);
    mr = waveOutGetDevCapsW(WAVE_MAPPER, &caps, sizeof(caps));
    if (expected_count)
        ok(mr == MMSYSERR_NOERROR, "waveOutGetDevCaps(WAVE_MAPPER) %u\n", mr);
    else
        ok(mr == MMSYSERR_BADDEVICEID || mr == MMSYSERR_NODRIVER, "waveOutGetDevCaps(WAVE_MAPPER) %u\n", mr);
}

struct driver_key
{
    HKEY key;
    BYTE saved[512];
    DWORD saved_size;
    DWORD saved_type;
    BOOL had_value;
};

static BOOL save_default(struct driver_key *key, const WCHAR *path)
{
    LSTATUS status;

    status = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key->key, NULL);
    ok(status == ERROR_SUCCESS, "RegCreateKeyEx %ls: %ld\n", path, status);
    if (status != ERROR_SUCCESS)
    {
        key->key = NULL;
        return FALSE;
    }
    key->saved_size = sizeof(key->saved);
    status = RegQueryValueExW(key->key, L"DefaultOutput", NULL, &key->saved_type, key->saved, &key->saved_size);
    key->had_value = status == ERROR_SUCCESS;
    if (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND)
        return TRUE;
    ok(0, "DefaultOutput under %ls could not be saved: %ld\n", path, status);
    RegCloseKey(key->key);
    key->key = NULL;
    return FALSE;
}

static void restore_default(struct driver_key *key, const WCHAR *path)
{
    BYTE data[sizeof(key->saved)];
    DWORD size = sizeof(data), type;
    LSTATUS status;

    if (key->had_value)
        status = RegSetValueExW(key->key, L"DefaultOutput", 0, key->saved_type, key->saved, key->saved_size);
    else
        status = RegDeleteValueW(key->key, L"DefaultOutput");
    ok(status == ERROR_SUCCESS || (!key->had_value && status == ERROR_FILE_NOT_FOUND),
       "DefaultOutput under %ls was not restored: %ld\n", path, status);

    status = RegQueryValueExW(key->key, L"DefaultOutput", NULL, &type, data, &size);
    if (key->had_value)
        ok(status == ERROR_SUCCESS && type == key->saved_type && size == key->saved_size && !memcmp(data, key->saved, size),
           "DefaultOutput under %ls differs after the test: %ld\n", path, status);
    else
        ok(status == ERROR_FILE_NOT_FOUND, "DefaultOutput under %ls is left after the test: %ld\n", path, status);
    RegCloseKey(key->key);
}

static BOOL set_never_default(IMMDevice *device, BOOL never)
{
    IPropertyStore *store;
    PROPVARIANT value;
    HRESULT hr;

    hr = IMMDevice_OpenPropertyStore(device, STGM_READWRITE, &store);
    ok(hr == S_OK, "OpenPropertyStore %08lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    value.vt = never ? VT_UI4 : VT_EMPTY;
    value.ulVal = never ? 0x107 : 0;
    hr = IPropertyStore_SetValue(store, &NeverDefaultKey, &value);
    ok(hr == S_OK, "SetValue %08lx\n", hr);
    IPropertyStore_Release(store);
    return SUCCEEDED(hr);
}

/* The default endpoint loses its place, or gets it back */
static BOOL change_default(struct driver_key *key, struct watch_client *watch, IMMDevice *device, BOOL never)
{
    LSTATUS status;

    ResetEvent(watch->changed);
    if (!set_never_default(device, never))
        return FALSE;
    if (never)
        status = RegSetValueExW(key->key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)UnknownId, sizeof(UnknownId));
    else
        status = RegDeleteValueW(key->key, L"DefaultOutput");
    ok(status == ERROR_SUCCESS, "DefaultOutput %s: %ld\n", never ? "set" : "delete", status);
    return status == ERROR_SUCCESS && WaitForSingleObject(watch->changed, 30000) == WAIT_OBJECT_0;
}

static void change_and_check(struct watch_client *watch, IMMDevice *device, UINT count)
{
    struct driver_key key;

    if (!save_default(&key, DriverKey))
        return;
    ok(change_default(&key, watch, device, TRUE), "no default device change told for the lost default\n");
    check_wave_out(count);
    ok(change_default(&key, watch, device, FALSE), "no default device change told for the returned default\n");
    check_wave_out(count);
    restore_default(&key, DriverKey);
}

static IMMDeviceEnumerator *watch_start(struct watch_client *watch)
{
    IMMDeviceEnumerator *devenum;
    HRESULT hr;

    watch->changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(watch->changed != NULL, "CreateEvent %lu\n", GetLastError());
    if (!watch->changed)
        return NULL;
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&devenum);
    ok(hr == S_OK, "CoCreateInstance %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(devenum, &watch->IMMNotificationClient_iface);
        ok(hr == S_OK, "RegisterEndpointNotificationCallback %08lx\n", hr);
        if (SUCCEEDED(hr))
            return devenum;
        IMMDeviceEnumerator_Release(devenum);
    }
    CloseHandle(watch->changed);
    return NULL;
}

static void watch_stop(struct watch_client *watch, IMMDeviceEnumerator *devenum)
{
    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(devenum, &watch->IMMNotificationClient_iface);
    IMMDeviceEnumerator_Release(devenum);
    CloseHandle(watch->changed);
}

static void child(void)
{
    struct watch_client watch = { { &watch_vtbl }, NULL };
    IMMDeviceEnumerator *devenum;
    IMMDevice *device;
    HRESULT hr;
    UINT count;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %08lx\n", hr);
    if (FAILED(hr))
        return;

    count = waveOutGetNumDevs();
    trace("%u wave output device(s)\n", count);

    devenum = watch_start(&watch);
    if (devenum)
    {
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(devenum, eRender, eConsole, &device);
        ok(hr == (count ? S_OK : E_NOTFOUND), "GetDefaultAudioEndpoint %08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            change_and_check(&watch, device, count);
            IMMDevice_Release(device);
        }
        else
            skip("no default output to change\n");
        watch_stop(&watch, devenum);
    }
    CoUninitialize();
}

static BOOL run_child(const char *exe, const char *arg)
{
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    char cmd[MAX_PATH + 32];
    BOOL started;

    sprintf(cmd, "\"%s\" defaultchange %s", exe, arg);
    started = CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
    ok(started, "CreateProcess %lu\n", GetLastError());
    if (!started)
        return FALSE;
    winetest_wait_child_process(pi.hProcess);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return TRUE;
}

/* Output 0, which WAVE_MAPPER selects, belongs to the default endpoint */
static void check_first_output(IMMDeviceEnumerator *devenum)
{
    WCHAR first[256] = L"", *id = NULL;
    IMMDevice *device;
    MMRESULT mr;
    HRESULT hr;

    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(devenum, eRender, eConsole, &device);
    ok(hr == S_OK, "GetDefaultAudioEndpoint %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMMDevice_GetId(device, &id);
    ok(hr == S_OK, "GetId %08lx\n", hr);
    mr = waveOutMessage((HWAVEOUT)0, DRV_QUERYFUNCTIONINSTANCEID, (DWORD_PTR)first, sizeof(first));
    ok(mr == MMSYSERR_NOERROR, "DRV_QUERYFUNCTIONINSTANCEID %u\n", mr);
    trace("default endpoint %ls, output 0 %ls\n", id ? id : L"(none)", first);
    ok(id && !wcscmp(first, id), "output 0 is not the default endpoint\n");
    CoTaskMemFree(id);
    IMMDevice_Release(device);
}

/* "winmm_apitest defaultchange manual": a person changes the default output once, so this also runs on Windows */
static void manual(const char *exe)
{
    struct watch_client watch = { { &watch_vtbl }, NULL };
    IMMDeviceEnumerator *devenum;
    BOOL changed;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %08lx\n", hr);
    if (FAILED(hr))
        return;
    devenum = watch_start(&watch);
    if (devenum)
    {
        check_first_output(devenum);
        printf("Choose another default output device within %d seconds.\n", MANUAL_CHANGE_TIMEOUT / 1000);
        fflush(stdout);
        changed = WaitForSingleObject(watch.changed, MANUAL_CHANGE_TIMEOUT) == WAIT_OBJECT_0;
        ok(changed, "no default output change was told\n");
        if (changed)
        {
            trace("after the change, in a process that used winmm before it:\n");
            check_first_output(devenum);
            trace("after the change, in a new process:\n");
            run_child(exe, "first");
        }
        watch_stop(&watch, devenum);
    }
    CoUninitialize();
}

static void first(void)
{
    IMMDeviceEnumerator *devenum;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&devenum);
    ok(hr == S_OK, "CoCreateInstance %08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        check_first_output(devenum);
        IMMDeviceEnumerator_Release(devenum);
    }
    CoUninitialize();
}

START_TEST(defaultchange)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc >= 3)
    {
        if (!strcmp(argv[2], "manual"))
            manual(argv[0]);
        else if (!strcmp(argv[2], "first"))
            first();
        else
            child();
        return;
    }
    if (!is_reactos())
    {
        skip("Windows does not take the default output from %ls\n", DriverKey);
        return;
    }
    run_child(argv[0], "child");
}
