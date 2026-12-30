/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Wave mapper preferred device and device interface paths
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <setupapi.h>
#include <ks.h>
#include <ksmedia.h>
#include <stdio.h>

static const GUID AudioCategory = { STATIC_KSCATEGORY_AUDIO };
static const GUID RenderCategory = { STATIC_KSCATEGORY_RENDER };
static const GUID CaptureCategory = { STATIC_KSCATEGORY_CAPTURE };
static const GUID RealtimeCategory = { 0xeb115ffc, 0x10c8, 0x4964, { 0x83, 0x1d, 0x6d, 0xcb, 0x02, 0xe6, 0xf2, 0x3f } };
static const PROPERTYKEY DeviceInterfaceKey = { { 0x233164c8, 0x1b2c, 0x4c7d, { 0xbc, 0x68, 0xb6, 0x71, 0x68, 0x7a, 0x25, 0x67 } }, 1 };

static UINT wave_message(BOOL out, UINT id, UINT msg, DWORD_PTR p1, DWORD_PTR p2)
{
    if (out)
        return waveOutMessage((HWAVEOUT)(UINT_PTR)id, msg, p1, p2);
    return waveInMessage((HWAVEIN)(UINT_PTR)id, msg, p1, p2);
}

static void child(BOOL out, BOOL voice)
{
    DWORD dev = 0xdeadbeef, flags = 0xdeadbeef;
    UINT ret, count;

    ret = wave_message(out, WAVE_MAPPER, voice ? DRVM_MAPPER_CONSOLEVOICECOM_GET : DRVM_MAPPER_PREFERRED_GET,
                       (DWORD_PTR)&dev, (DWORD_PTR)&flags);
    count = out ? waveOutGetNumDevs() : waveInGetNumDevs();
    trace("%s%s: ret %u dev %ld flags 0x%lx count %u\n", out ? "out" : "in", voice ? " voice" : "", ret, (LONG)dev, flags, count);
    ok(ret == MMSYSERR_NOERROR, "ret %u\n", ret);
    if (!count)
    {
        skip("no %s devices\n", out ? "output" : "input");
        return;
    }
    ok(dev == 0, "dev %ld of %u\n", (LONG)dev, count);
    ok(flags == 0, "flags 0x%lx\n", flags);
}

static void run_child(const char *exe, const char *arg)
{
    char cmd[MAX_PATH + 64];
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;

    sprintf(cmd, "\"%s\" mapper %s", exe, arg);
    ok(CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi), "CreateProcess %lu\n", GetLastError());
    winetest_wait_child_process(pi.hProcess);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
}

static BOOL find_ks_interface(const WCHAR *path, BOOL out)
{
    HDEVINFO set;
    SP_DEVICE_INTERFACE_DATA data, alias;
    BYTE buf[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + MAX_PATH * sizeof(WCHAR) * 2];
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buf;
    DWORD i;
    BOOL found = FALSE;

    set = SetupDiGetClassDevsW(&AudioCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevs %lu\n", GetLastError());
    if (set == INVALID_HANDLE_VALUE)
        return FALSE;
    data.cbSize = sizeof(data);
    for (i = 0; !found && SetupDiEnumDeviceInterfaces(set, NULL, &AudioCategory, i, &data); i++)
    {
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &data, detail, sizeof(buf), NULL, NULL))
            continue;
        if (_wcsicmp(detail->DevicePath, path))
            continue;
        found = TRUE;
        alias.cbSize = sizeof(alias);
        ok(SetupDiGetDeviceInterfaceAlias(set, &data, out ? &RenderCategory : &CaptureCategory, &alias),
           "%ls has no %s alias %lu\n", path, out ? "render" : "capture", GetLastError());
        ok(SetupDiGetDeviceInterfaceAlias(set, &data, &RealtimeCategory, &alias),
           "%ls has no realtime alias %lu\n", path, GetLastError());
        alias.Flags = 0;
        SetLastError(0xdeadbeef);
        if (SetupDiGetDeviceInterfaceAlias(set, &data, out ? &CaptureCategory : &RenderCategory, &alias))
            ok(!(alias.Flags & SPINT_ACTIVE), "%ls has an active %s alias\n", path, out ? "capture" : "render");
        else
            ok(GetLastError() == ERROR_NO_SUCH_DEVICE_INTERFACE, "error %lu\n", GetLastError());
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

static void test_endpoint_property(BOOL out, const WCHAR *path)
{
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    IPropertyStore *store;
    PROPVARIANT pv;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, out ? eRender : eCapture, eConsole, &device);
    ok(hr == S_OK, "GetDefaultAudioEndpoint 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IMMDevice_OpenPropertyStore(device, STGM_READ, &store);
        ok(hr == S_OK, "OpenPropertyStore 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            PropVariantInit(&pv);
            hr = IPropertyStore_GetValue(store, &DeviceInterfaceKey, &pv);
            ok(hr == S_OK, "GetValue 0x%08lx\n", hr);
            ok(pv.vt == VT_LPWSTR, "vt %u\n", pv.vt);
            if (pv.vt == VT_LPWSTR)
            {
                trace("%s endpoint: %ls\n", out ? "out" : "in", pv.pwszVal);
                ok(!wcsncmp(pv.pwszVal, L"{2}.", 4) && !_wcsicmp(pv.pwszVal + 4, path),
                   "%s endpoint value %ls, wave path %ls\n", out ? "out" : "in", pv.pwszVal, path);
            }
            PropVariantClear(&pv);
            IPropertyStore_Release(store);
        }
        IMMDevice_Release(device);
    }
    IMMDeviceEnumerator_Release(enumerator);
}

static void test_interface_of_each_device(BOOL out)
{
    UINT i, ret, count = out ? waveOutGetNumDevs() : waveInGetNumDevs();
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device;
    IPropertyStore *store;
    WCHAR path[1024], id[256];
    PROPVARIANT pv;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < count; i++)
    {
        ret = wave_message(out, i, DRV_QUERYDEVICEINTERFACE, (DWORD_PTR)path, sizeof(path));
        ok(ret == MMSYSERR_NOERROR, "%u: path ret %u\n", i, ret);
        if (ret)
            continue;
        ret = wave_message(out, i, DRV_QUERYFUNCTIONINSTANCEID, (DWORD_PTR)id, sizeof(id));
        ok(ret == MMSYSERR_NOERROR, "%u: id ret %u\n", i, ret);
        if (ret)
            continue;
        hr = IMMDeviceEnumerator_GetDevice(enumerator, id, &device);
        ok(hr == S_OK, "%u: GetDevice(%ls) 0x%08lx\n", i, id, hr);
        if (FAILED(hr))
            continue;
        hr = IMMDevice_OpenPropertyStore(device, STGM_READ, &store);
        ok(hr == S_OK, "%u: OpenPropertyStore 0x%08lx\n", i, hr);
        if (SUCCEEDED(hr))
        {
            PropVariantInit(&pv);
            hr = IPropertyStore_GetValue(store, &DeviceInterfaceKey, &pv);
            ok(hr == S_OK && pv.vt == VT_LPWSTR, "%u: GetValue 0x%08lx, vt %u\n", i, hr, pv.vt);
            if (hr == S_OK && pv.vt == VT_LPWSTR)
                ok(!wcsncmp(pv.pwszVal, L"{2}.", 4) && !_wcsicmp(pv.pwszVal + 4, path),
                   "%s %u: endpoint value %ls, wave path %ls\n", out ? "out" : "in", i, pv.pwszVal, path);
            PropVariantClear(&pv);
            IPropertyStore_Release(store);
        }
        IMMDevice_Release(device);
    }
    IMMDeviceEnumerator_Release(enumerator);
}

static void test_interface(BOOL out)
{
    WCHAR path[1024], full[1024];
    DWORD size = 0xdeadbeef;
    UINT ret, count = out ? waveOutGetNumDevs() : waveInGetNumDevs();

    ret = wave_message(out, WAVE_MAPPER, DRV_QUERYDEVICEINTERFACESIZE, (DWORD_PTR)&size, 0);
    ok(ret == MMSYSERR_NOERROR, "mapper size ret %u\n", ret);
    ok(size == sizeof(WCHAR), "mapper size %lu\n", size);

    if (!count)
    {
        skip("no %s devices\n", out ? "output" : "input");
        return;
    }

    size = 0;
    ret = wave_message(out, 0, DRV_QUERYDEVICEINTERFACESIZE, (DWORD_PTR)&size, 0);
    ok(ret == MMSYSERR_NOERROR, "size ret %u\n", ret);
    ok(size > sizeof(WCHAR) && size <= sizeof(path) && !(size % sizeof(WCHAR)), "size %lu\n", size);
    memset(path, 0xcc, sizeof(path));
    ret = wave_message(out, 0, DRV_QUERYDEVICEINTERFACE, (DWORD_PTR)path, size);
    ok(ret == MMSYSERR_NOERROR, "ret %u\n", ret);
    if (ret)
        return;
    ok((wcslen(path) + 1) * sizeof(WCHAR) == size, "length %Iu size %lu\n", wcslen(path), size);
    trace("%s 0: %ls\n", out ? "out" : "in", path);
    ok(find_ks_interface(path, out),
       "%s 0 path %ls is not a KSCATEGORY_AUDIO %s filter\n", out ? "out" : "in", path, out ? "render" : "capture");

    test_endpoint_property(out, path);

    memcpy(full, path, size);
    ret = wave_message(out, 0, DRV_QUERYDEVICEINTERFACE, (DWORD_PTR)path, size - sizeof(WCHAR));
    ok(ret == MMSYSERR_MOREDATA, "short buffer ret %u\n", ret);
    ok(wcslen(path) + 2 == size / sizeof(WCHAR) && !wcsncmp(path, full, wcslen(path)), "short buffer got %ls\n", path);
}

static void test_mapper_name(void)
{
    WAVEOUTCAPSW oc;
    WAVEINCAPSW ic;

    ok(waveOutGetDevCapsW(WAVE_MAPPER, &oc, sizeof(oc)) == MMSYSERR_NOERROR, "waveOutGetDevCaps failed\n");
    ok(!wcscmp(oc.szPname, L"Microsoft Sound Mapper"), "out mapper name %ls\n", oc.szPname);
    ok(waveInGetDevCapsW(WAVE_MAPPER, &ic, sizeof(ic)) == MMSYSERR_NOERROR, "waveInGetDevCaps failed\n");
    ok(!wcscmp(ic.szPname, L"Microsoft Sound Mapper"), "in mapper name %ls\n", ic.szPname);
}

START_TEST(mapper)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc >= 3)
    {
        child(!strcmp(argv[2], "out") || !strcmp(argv[2], "outvoice"), strstr(argv[2], "voice") != NULL);
        return;
    }

    run_child(argv[0], "out");
    run_child(argv[0], "in");
    run_child(argv[0], "outvoice");
    run_child(argv[0], "invoice");
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    test_interface(TRUE);
    test_interface(FALSE);
    test_interface_of_each_device(TRUE);
    test_interface_of_each_device(FALSE);
    test_mapper_name();
    CoUninitialize();
}
