/* ReactOS DirectWrite monitor preferences tests. LGPL-2.1-or-later. */
#define COBJMACROS
#include <stdarg.h>
#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "winreg.h"
#include "initguid.h"
#include "dwrite.h"
#include "wine/test.h"

static BOOL read_monitor_contrast(HMONITOR monitor, float *contrast)
{
    IDWriteRenderingParams *params = NULL;
    IDWriteFactory *factory = NULL;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory);
    ok(hr == S_OK && factory, "contrast factory: %#lx\n", hr);
    if (!factory) return FALSE;
    hr = IDWriteFactory_CreateMonitorRenderingParams(factory, monitor, &params);
    ok(hr == S_OK && params, "contrast monitor parameters: %#lx\n", hr);
    IDWriteFactory_Release(factory);
    if (!params) return FALSE;
    *contrast = IDWriteRenderingParams_GetEnhancedContrast(params);
    IDWriteRenderingParams_Release(params);
    return TRUE;
}

static void test_monitor_contrast_limit(HKEY key, HMONITOR monitor)
{
    static const WCHAR name[] = L"EnhancedContrastLevel";
    static const DWORD samples[] = {400, 401};
    BYTE saved[1024];
    DWORD size = sizeof(saved), type;
    float fallback;
    unsigned int i;
    LONG original, status;

    original = RegQueryValueExW(key, name, NULL, &type, saved, &size);
    if (original && original != ERROR_FILE_NOT_FOUND)
    {
        skip("cannot preserve monitor contrast: %ld\n", original);
        return;
    }
    status = RegDeleteValueW(key, name);
    ok(!status || status == ERROR_FILE_NOT_FOUND, "cannot clear monitor contrast: %ld\n", status);
    if (status && status != ERROR_FILE_NOT_FOUND) return;

    if (read_monitor_contrast(monitor, &fallback))
    {
        for (i = 0; i < ARRAY_SIZE(samples); ++i)
        {
            float actual, expected = i ? fallback : 4.0f;

            status = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&samples[i], sizeof(samples[i]));
            ok(!status, "cannot set monitor contrast %lu: %ld\n", samples[i], status);
            if (!status && read_monitor_contrast(monitor, &actual))
                ok(actual == expected, "Monitor contrast limit %lu was %.9g, expected %.9g.\n",
                        samples[i], actual, expected);
        }
    }

    if (!original) status = RegSetValueExW(key, name, 0, type, saved, size);
    else status = RegDeleteValueW(key, name);
    ok(!status || (original == ERROR_FILE_NOT_FOUND && status == ERROR_FILE_NOT_FOUND),
            "failed to restore monitor contrast: %ld\n", status);
}

START_TEST(rendering)
{
    static const struct
    {
        const WCHAR *name;
        DWORD value;
        float expected;
    } settings[] =
    {
        {L"GammaLevel", 1800, 1.80000007f},
        {L"EnhancedContrastLevel", 49, 0.48999998f},
        {L"ClearTypeLevel", 73, 0.72999996f},
    };
    IDWriteFactory *factory = NULL;
    IDWriteRenderingParams *params = NULL;
    MONITORINFOEXW info = { sizeof(info) };
    POINT point = {0, 0};
    HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY);
    HKEY key;
    WCHAR path[128];
    const WCHAR *device;
    BYTE saved[1024];
    DWORD disposition;
    unsigned int i;
    LONG status;
    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory);
    ok(hr == S_OK, "factory: %#lx\n", hr);
    if (!factory) return;
    hr = IDWriteFactory_CreateMonitorRenderingParams(factory, monitor, &params);
    ok(hr == S_OK && params, "monitor rendering parameters: %#lx\n", hr);
    if (params) IDWriteRenderingParams_Release(params);
    if (!GetMonitorInfoW(monitor, (MONITORINFO *)&info)) goto done;
    device = info.szDevice;
    if (!wcsncmp(device, L"\\\\.\\", 4)) device += 4;
    wcscpy(path, L"Software\\Microsoft\\Avalon.Graphics\\");
    wcscat(path, device);
    status = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_READ | KEY_WRITE, NULL, &key, &disposition);
    if (status) { skip("cannot open monitor settings: %ld\n", status); goto done; }
    for (i = 0; i < ARRAY_SIZE(settings); ++i)
    {
        DWORD size = sizeof(saved), type;
        BOOL present;

        status = RegQueryValueExW(key, settings[i].name, NULL, &type, saved, &size);
        present = status == ERROR_SUCCESS;
        if (status && status != ERROR_FILE_NOT_FOUND)
        {
            skip("cannot preserve monitor setting %u: %ld\n", i, status);
            continue;
        }
        status = RegSetValueExW(key, settings[i].name, 0, REG_DWORD,
                (const BYTE *)&settings[i].value, sizeof(settings[i].value));
        if (status)
        {
            skip("cannot set monitor setting %u: %ld\n", i, status);
            continue;
        }

        if (factory) IDWriteFactory_Release(factory);
        factory = NULL;
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory);
        ok(hr == S_OK, "new factory: %#lx\n", hr);
        if (factory)
        {
            params = NULL;
            hr = IDWriteFactory_CreateMonitorRenderingParams(factory, monitor, &params);
            ok(hr == S_OK && params, "configured monitor: %#lx\n", hr);
            if (params)
            {
                float actual;

                if (!i)
                    actual = IDWriteRenderingParams_GetGamma(params);
                else if (i == 1)
                    actual = IDWriteRenderingParams_GetEnhancedContrast(params);
                else
                    actual = IDWriteRenderingParams_GetClearTypeLevel(params);
                ok(actual == settings[i].expected, "monitor setting %u was %.9g, expected %.9g\n",
                        i, actual, settings[i].expected);
                IDWriteRenderingParams_Release(params);
            }
        }
        if (present) status = RegSetValueExW(key, settings[i].name, 0, type, saved, size);
        else status = RegDeleteValueW(key, settings[i].name);
        ok(!status, "failed to restore monitor setting %u: %ld\n", i, status);
    }
    test_monitor_contrast_limit(key, monitor);
    RegCloseKey(key);
    if (disposition == REG_CREATED_NEW_KEY) RegDeleteKeyW(HKEY_CURRENT_USER, path);
done:
    if (factory) IDWriteFactory_Release(factory);
}
