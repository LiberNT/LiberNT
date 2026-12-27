/*
 * PROJECT:     LiberNT DirectInput tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check failed device lookups and joystick configuration queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <dinputd.h>
#include <wine/test.h>

static void test_find_device(IDirectInput7W *input7, IDirectInput8W *input8)
{
    static const struct
    {
        const GUID *class_id;
        const WCHAR *name;
        BOOL output;
        HRESULT expected;
    } cases[] =
    {
        {&GUID_NULL, L"Missing", TRUE, DIERR_DEVICENOTREG},
        {NULL, L"Missing", TRUE, E_POINTER},
        {&GUID_NULL, NULL, TRUE, DIERR_INVALIDPARAM},
        {&GUID_NULL, L"Missing", FALSE, E_POINTER},
    };
    GUID sentinel, instance;
    unsigned int i;

    memset(&sentinel, 0x55, sizeof(sentinel));
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        GUID *out = cases[i].output ? &instance : NULL;
        HRESULT hr;

        instance = sentinel;
        if (input7)
            hr = IDirectInput7_FindDevice(input7, cases[i].class_id, cases[i].name, out);
        else
            hr = IDirectInput8_FindDevice(input8, cases[i].class_id, cases[i].name, out);
        ok(hr == cases[i].expected, "FindDevice%u case %u returned %#lx, expected %#lx\n",
                input7 ? 7 : 8, i, hr, cases[i].expected);
        ok(IsEqualGUID(&instance, &sentinel), "FindDevice%u case %u changed the instance GUID\n", input7 ? 7 : 8, i);
    }
}

static void test_configuration(IDirectInput8W *input)
{
    static const struct
    {
        UINT index;
        DWORD size, flags;
        HRESULT expected;
    } cases[] =
    {
        {100, sizeof(DIJOYCONFIG), DIJC_GUIDINSTANCE, DIERR_NOMOREITEMS},
        {MAXDWORD, sizeof(DIJOYCONFIG), DIJC_GUIDINSTANCE, DIERR_NOMOREITEMS},
        {0, 0, DIJC_GUIDINSTANCE, DIERR_INVALIDPARAM},
        {0, sizeof(DIJOYCONFIG) - 1, DIJC_GUIDINSTANCE, DIERR_INVALIDPARAM},
        {0, sizeof(DIJOYCONFIG), 0x80000000, DIERR_INVALIDPARAM},
    };
    IDirectInputJoyConfig8 *joy = NULL;
    DIJOYCONFIG config, before;
    unsigned int i;
    HRESULT hr;

    hr = IDirectInput8_QueryInterface(input, &IID_IDirectInputJoyConfig8, (void **)&joy);
    ok(hr == DI_OK && joy, "IDirectInputJoyConfig8 returned %#lx, %p\n", hr, joy);
    if (FAILED(hr) || !joy) return;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        memset(&config, 0x55, sizeof(config));
        config.dwSize = cases[i].size;
        before = config;
        hr = IDirectInputJoyConfig8_GetConfig(joy, cases[i].index, &config, cases[i].flags);
        ok(hr == cases[i].expected, "GetConfig case %u returned %#lx, expected %#lx\n", i, hr, cases[i].expected);
        ok(!memcmp(&config, &before, sizeof(config)), "GetConfig case %u wrote the configuration\n", i);
    }
    hr = IDirectInputJoyConfig8_GetConfig(joy, 0, NULL, 0);
    ok(hr == E_POINTER, "GetConfig with NULL output returned %#lx\n", hr);
    IDirectInputJoyConfig8_Release(joy);
}

START_TEST(configuration)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    IDirectInput7W *input7 = NULL;
    IDirectInput8W *input8 = NULL;
    HRESULT hr, init;

    init = CoInitialize(NULL);
    ok(SUCCEEDED(init), "CoInitialize returned %#lx\n", init);
    hr = DirectInputCreateEx(instance, 0x700, &IID_IDirectInput7W, (void **)&input7, NULL);
    ok(hr == DI_OK && input7, "DirectInputCreateEx returned %#lx, %p\n", hr, input7);
    if (SUCCEEDED(hr) && input7)
    {
        test_find_device(input7, NULL);
        IDirectInput7_Release(input7);
    }

    hr = DirectInput8Create(instance, 0x800, &IID_IDirectInput8W, (void **)&input8, NULL);
    ok(hr == DI_OK && input8, "DirectInput8Create returned %#lx, %p\n", hr, input8);
    if (SUCCEEDED(hr) && input8)
    {
        test_find_device(NULL, input8);
        test_configuration(input8);
        IDirectInput8_Release(input8);
    }
    if (SUCCEEDED(init)) CoUninitialize();
}
