/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The wave devices stay usable after the default output device changes under an initialized winmm
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <mmsystem.h>
#include <stdio.h>

/* mmdevapi watches the key of its audio driver, and Drivers itself when no driver could be loaded */
static const WCHAR *DriverKeys[] = { L"Software\\Wine\\Drivers\\wdmaud.drv", L"Software\\Wine\\Drivers" };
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
    WCHAR saved[256];
    DWORD saved_size;
    BOOL had_value;
};

static BOOL change_default(struct driver_key *keys, struct watch_client *watch, const WCHAR *id)
{
    LSTATUS status;
    BOOL changed = TRUE;
    UINT i;

    ResetEvent(watch->changed);
    for (i = 0; i < ARRAYSIZE(DriverKeys); i++)
    {
        if (id)
            status = RegSetValueExW(keys[i].key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)id,
                                    (DWORD)((wcslen(id) + 1) * sizeof(WCHAR)));
        else
            status = RegDeleteValueW(keys[i].key, L"DefaultOutput");
        ok(status == ERROR_SUCCESS, "DefaultOutput %s under %ls: %ld\n", id ? "set" : "delete", DriverKeys[i], status);
        changed = changed && status == ERROR_SUCCESS;
    }
    return changed && WaitForSingleObject(watch->changed, 30000) == WAIT_OBJECT_0;
}

static void child(void)
{
    struct watch_client watch = { { &watch_vtbl }, NULL };
    struct driver_key keys[ARRAYSIZE(DriverKeys)];
    IMMDeviceEnumerator *devenum;
    DWORD type;
    UINT count, i;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    count = waveOutGetNumDevs();
    trace("%u wave output device(s)\n", count);

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&devenum);
    ok(hr == S_OK, "CoCreateInstance %08lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    watch.changed = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(watch.changed != NULL, "CreateEvent %lu\n", GetLastError());
    hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(devenum, &watch.IMMNotificationClient_iface);
    ok(hr == S_OK, "RegisterEndpointNotificationCallback %08lx\n", hr);

    for (i = 0; i < ARRAYSIZE(DriverKeys); i++)
    {
        ok(RegCreateKeyExW(HKEY_CURRENT_USER, DriverKeys[i], 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &keys[i].key,
                           NULL) == ERROR_SUCCESS,
           "RegCreateKeyEx %ls failed\n", DriverKeys[i]);
        keys[i].saved_size = sizeof(keys[i].saved);
        keys[i].had_value = RegQueryValueExW(keys[i].key, L"DefaultOutput", NULL, &type, (BYTE *)keys[i].saved,
                                             &keys[i].saved_size) == ERROR_SUCCESS && type == REG_SZ;
    }

    if (!is_reactos())
    {
        skip("Windows does not take the default output from %ls\n", DriverKeys[0]);
    }
    else if (change_default(keys, &watch, UnknownId))
    {
        check_wave_out(count);
        ok(change_default(keys, &watch, NULL), "no default device change told for the deleted DefaultOutput\n");
        check_wave_out(count);
    }
    else
    {
        ok(0, "no default device change told for DefaultOutput %ls\n", UnknownId);
    }

    for (i = 0; i < ARRAYSIZE(DriverKeys); i++)
    {
        if (keys[i].had_value)
            RegSetValueExW(keys[i].key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)keys[i].saved, keys[i].saved_size);
        else
            RegDeleteValueW(keys[i].key, L"DefaultOutput");
        RegCloseKey(keys[i].key);
    }

    IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(devenum, &watch.IMMNotificationClient_iface);
    IMMDeviceEnumerator_Release(devenum);
    CloseHandle(watch.changed);
    CoUninitialize();
}

START_TEST(defaultchange)
{
    char **argv, cmd[MAX_PATH + 32];
    int argc = winetest_get_mainargs(&argv);
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;

    if (argc >= 3)
    {
        child();
        return;
    }

    sprintf(cmd, "\"%s\" defaultchange child", argv[0]);
    ok(CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), "CreateProcess %lu\n", GetLastError());
    winetest_wait_child_process(pi.hProcess);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}
