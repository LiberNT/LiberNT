/*
 * PROJECT:     LiberNT XInput tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check XInput 1.3 headset GUID outputs on errors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <xinput.h>
#include <wine/test.h>

START_TEST(audio_guids)
{
    static const DWORD indices[] = {0, 1, 2, 3, XUSER_MAX_COUNT, XUSER_INDEX_ANY, MAXDWORD};
    DWORD (WINAPI *get_guids)(DWORD, GUID *, GUID *);
    DWORD (WINAPI *get_state)(DWORD, XINPUT_STATE *);
    HMODULE module = LoadLibraryA("xinput1_3.dll");
    GUID render, capture, first, second;
    struct
    {
        GUID *render, *capture;
    } outputs[] =
    {
        {&render, &capture},
        {NULL, &capture},
        {&render, NULL},
        {NULL, NULL},
        {&render, &render},
    };
    unsigned int i, mode;

    if (!module)
    {
        win_skip("XInput 1.3 unavailable, error %lu\n", GetLastError());
        return;
    }
    get_guids = (void *)GetProcAddress(module, "XInputGetDSoundAudioDeviceGuids");
    get_state = (void *)GetProcAddress(module, "XInputGetState");
    ok(get_guids && get_state, "missing XInput entry point\n");
    memset(&first, 0x55, sizeof(first));
    memset(&second, 0x77, sizeof(second));
    for (i = 0; get_guids && get_state && i < ARRAY_SIZE(indices); ++i)
    {
        DWORD index = indices[i], status = ERROR_BAD_ARGUMENTS;
        XINPUT_STATE state;

        if (index < XUSER_MAX_COUNT)
        {
            status = get_state(index, &state);
            ok(status == ERROR_SUCCESS || status == ERROR_DEVICE_NOT_CONNECTED,
                    "index %lu, XInputGetState returned %lu\n", index, status);
        }
        for (mode = 0; mode < ARRAY_SIZE(outputs); ++mode)
        {
            DWORD result, expected = outputs[mode].render && outputs[mode].capture ? status : ERROR_BAD_ARGUMENTS;

            if (expected == ERROR_SUCCESS)
                continue;
            render = first;
            capture = second;
            result = get_guids(index, outputs[mode].render, outputs[mode].capture);
            ok(result == expected, "index %lu, mode %u returned %lu, expected %lu\n", index, mode, result, expected);
            ok(IsEqualGUID(&render, &first), "index %lu, mode %u changed render GUID\n", index, mode);
            ok(IsEqualGUID(&capture, &second), "index %lu, mode %u changed capture GUID\n", index, mode);
        }
    }
    FreeLibrary(module);
}
