/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mute an endpoint whose driver has a mute per channel, and one whose driver has a single mute
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/audioses/ksbackend.c"
#include <hostcheck.h>

static BOOL single, mutes[3];
static int open_filters;

HANDLE WINAPI CreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES attributes, DWORD creation, DWORD flags, HANDLE template)
{
    open_filters++;
    return (HANDLE)1;
}

BOOL WINAPI CloseHandle(HANDLE handle)
{
    open_filters--;
    return TRUE;
}

DWORD WINAPI GetLastError(void)
{
    return ERROR_INVALID_PARAMETER;
}

/* HD Audio: channels 0 and 1, and an error for -1. NVIDIA: only channel -1 */
BOOL WINAPI DeviceIoControl(HANDLE device, DWORD code, LPVOID input, DWORD input_size, LPVOID output, DWORD output_size, LPDWORD returned,
                            LPOVERLAPPED overlapped)
{
    const KSNODEPROPERTY_AUDIO_CHANNEL *request = input;

    *returned = 0;
    if (code != IOCTL_KS_PROPERTY || request->NodeProperty.Property.Id != KSPROPERTY_AUDIO_MUTE || output_size != sizeof(BOOL))
        abort();
    if (single ? request->Channel != -1 : request->Channel < 0 || request->Channel > 1)
        return FALSE;
    if (request->NodeProperty.Property.Flags & KSPROPERTY_TYPE_SET)
        mutes[request->Channel + 1] = *(BOOL *)output;
    else
        *(BOOL *)output = mutes[request->Channel + 1];
    *returned = sizeof(BOOL);
    return TRUE;
}

int main(void)
{
    static WCHAR path[] = L"filter";
    struct reactos_endpoint_volume_state state = { path };
    BOOL mute;

    state.mute_supported = TRUE;
    for (single = FALSE; single <= TRUE; single++)
    {
        ZeroMemory(mutes, sizeof(mutes));
        HOST_CHECK(reactos_endpoint_mute_set(&state, TRUE) == S_OK);
        HOST_CHECK(single ? mutes[0] : mutes[1] && mutes[2]);
        mute = FALSE;
        HOST_CHECK(reactos_endpoint_mute_get(&state, &mute) == S_OK && mute);
        HOST_CHECK(reactos_endpoint_mute_set(&state, FALSE) == S_OK);
        HOST_CHECK(reactos_endpoint_mute_get(&state, &mute) == S_OK && !mute);
        HOST_CHECK(!open_filters);
    }
    return HOST_CHECK_DONE();
}
