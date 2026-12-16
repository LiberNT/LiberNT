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

static HRESULT read_monitor_params(HMONITOR monitor, IDWriteRenderingParams **params)
{
    IDWriteFactory *factory = NULL;
    HRESULT hr;

    *params = NULL;
    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&factory);
    ok(hr == S_OK && factory, "rendering factory: %#lx\n", hr);
    if (!factory) return hr;
    hr = IDWriteFactory_CreateMonitorRenderingParams(factory, monitor, params);
    ok(hr == S_OK && *params, "monitor parameters: %#lx\n", hr);
    IDWriteFactory_Release(factory);
    return hr;
}

static BOOL read_monitor_contrast(HMONITOR monitor, float *contrast)
{
    IDWriteRenderingParams *params;

    read_monitor_params(monitor, &params);
    if (!params) return FALSE;
    *contrast = IDWriteRenderingParams_GetEnhancedContrast(params);
    IDWriteRenderingParams_Release(params);
    return TRUE;
}

struct monitor_setting
{
    const WCHAR *name;
    DWORD size, type;
    BYTE data[1024];
    LONG original;
};

static void test_monitor_geometry(HKEY key, const WCHAR *path, HMONITOR monitor)
{
    static const struct
    {
        UINT orientation;
        DWRITE_PIXEL_GEOMETRY geometry;
    } cases[] =
    {
        {FE_FONTSMOOTHINGORIENTATIONRGB, DWRITE_PIXEL_GEOMETRY_RGB},
        {FE_FONTSMOOTHINGORIENTATIONBGR, DWRITE_PIXEL_GEOMETRY_BGR},
    };
    IDWriteRenderingParams *params;
    DWRITE_PIXEL_GEOMETRY actual;
    DWORD value, size = sizeof(value);
    UINT saved;
    unsigned int i;
    LONG status;
    BOOL set;

    status = RegGetValueW(HKEY_LOCAL_MACHINE, path, L"PixelStructure", RRF_RT_REG_DWORD, NULL, &value, &size);
    if (!status && value <= DWRITE_PIXEL_GEOMETRY_BGR)
    {
        skip("Monitor has an explicit machine-level pixel geometry.\n");
        return;
    }
    if (!SystemParametersInfoW(SPI_GETFONTSMOOTHINGORIENTATION, 0, &saved, 0))
    {
        skip("Cannot read the font smoothing orientation.\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        set = SystemParametersInfoW(SPI_SETFONTSMOOTHINGORIENTATION, 0, (void *)(ULONG_PTR)cases[i].orientation, 0);
        ok(set, "Cannot set smoothing orientation %u.\n", cases[i].orientation);
        if (set && SUCCEEDED(read_monitor_params(monitor, &params)) && params)
        {
            actual = IDWriteRenderingParams_GetPixelGeometry(params);
            ok(actual == cases[i].geometry, "Default monitor geometry for orientation %u was %u.\n",
                    cases[i].orientation, actual);
            IDWriteRenderingParams_Release(params);
        }
    }

    value = DWRITE_PIXEL_GEOMETRY_FLAT;
    status = RegSetValueExW(key, L"PixelStructure", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    ok(!status, "Cannot set pixel geometry: %ld.\n", status);
    if (!status && SUCCEEDED(read_monitor_params(monitor, &params)) && params)
    {
        actual = IDWriteRenderingParams_GetPixelGeometry(params);
        ok(actual == DWRITE_PIXEL_GEOMETRY_FLAT, "Configured monitor geometry was %u.\n", actual);
        IDWriteRenderingParams_Release(params);
    }
    set = SystemParametersInfoW(SPI_SETFONTSMOOTHINGORIENTATION, 0, (void *)(ULONG_PTR)saved, 0);
    ok(set, "Cannot restore font smoothing orientation.\n");
}

static void test_monitor_defaults(HKEY key, const WCHAR *path, HMONITOR monitor)
{
    struct monitor_setting settings[] =
    {
        {.name = L"GammaLevel"}, {.name = L"EnhancedContrastLevel"},
        {.name = L"ClearTypeLevel"}, {.name = L"PixelStructure"},
    };
    IDWriteRenderingParams *params;
    unsigned int i;
    DWORD gamma, size = sizeof(gamma);
    LONG status;

    for (i = 0; i < ARRAY_SIZE(settings); ++i)
    {
        struct monitor_setting *setting = &settings[i];

        setting->size = sizeof(setting->data);
        setting->original = RegQueryValueExW(key, setting->name, NULL, &setting->type, setting->data, &setting->size);
        if (setting->original && setting->original != ERROR_FILE_NOT_FOUND)
        {
            skip("Cannot preserve monitor setting %u: %ld.\n", i, setting->original);
            return;
        }
    }
    for (i = 0; i < ARRAY_SIZE(settings); ++i)
    {
        status = RegDeleteValueW(key, settings[i].name);
        ok(!status || status == ERROR_FILE_NOT_FOUND, "Cannot clear monitor setting %u: %ld.\n", i, status);
        if (status && status != ERROR_FILE_NOT_FOUND) goto restore;
    }

    if (SUCCEEDED(read_monitor_params(monitor, &params)) && params)
    {
        float actual = IDWriteRenderingParams_GetGamma(params);

        status = RegGetValueW(HKEY_LOCAL_MACHINE, path, L"GammaLevel", RRF_RT_REG_DWORD, NULL, &gamma, &size);
        if (status || gamma < 1000 || gamma > 2200)
            ok(actual == 1.8f, "Default monitor gamma was %.9g.\n", actual);
        actual = IDWriteRenderingParams_GetEnhancedContrast(params);
        ok(actual == 0.5f, "Default monitor contrast was %.9g.\n", actual);
        actual = IDWriteRenderingParams_GetClearTypeLevel(params);
        ok(actual == 1.0f, "Default monitor ClearType level was %.9g.\n", actual);
        IDWriteRenderingParams_Release(params);
    }
    test_monitor_geometry(key, path, monitor);

restore:
    for (i = 0; i < ARRAY_SIZE(settings); ++i)
    {
        const struct monitor_setting *setting = &settings[i];

        if (!setting->original) status = RegSetValueExW(key, setting->name, 0, setting->type, setting->data, setting->size);
        else status = RegDeleteValueW(key, setting->name);
        ok(!status || (setting->original == ERROR_FILE_NOT_FOUND && status == ERROR_FILE_NOT_FOUND),
                "Failed to restore monitor setting %u: %ld.\n", i, status);
    }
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
            if (!status && read_monitor_contrast(NULL, &actual))
                ok(actual == expected, "Primary monitor contrast limit %lu was %.9g, expected %.9g.\n",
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
    test_monitor_defaults(key, path, monitor);
    test_monitor_contrast_limit(key, monitor);
    RegCloseKey(key);
    if (disposition == REG_CREATED_NEW_KEY) RegDeleteKeyW(HKEY_CURRENT_USER, path);
done:
    if (factory) IDWriteFactory_Release(factory);
}
