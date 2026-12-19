/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Volume and mute of endpoints whose filters have no control for them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS

#include <stdarg.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "windef.h"
#include "winbase.h"
#include "winreg.h"
#include "objbase.h"
#include "mmdeviceapi.h"
#include "audiopolicy.h"
#include "endpointvolume.h"
#include "wine/debug.h"

#include "backend.h"
#include "reactos_capture_engine.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#define SOFTWARE_VOLUME_VERSION 1

struct software_volume_values
{
    DWORD version;
    LONG mute;
    float levels[REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS];
};

struct shared_software_volume
{
    volatile LONG generation;
    struct software_volume_values values;
};

struct reactos_software_volume
{
    WCHAR guid[40];
    HANDLE mutex;
    HANDLE mapping;
    struct shared_software_volume *shared;
};

static const WCHAR software_volume_key[] = L"Software\\LiberNT\\CoreAudio\\EndpointVolume";

static BOOL lock_software_volume(const struct reactos_software_volume *volume)
{
    DWORD wait = WaitForSingleObject(volume->mutex, INFINITE);

    return wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
}

static BOOL software_values_valid(const struct software_volume_values *values)
{
    UINT i;

    if (values->version != SOFTWARE_VOLUME_VERSION)
        return FALSE;
    for (i = 0; i < ARRAYSIZE(values->levels); ++i)
    {
        if (!(values->levels[i] >= REACTOS_SOFTWARE_VOLUME_MIN_DB && values->levels[i] <= REACTOS_SOFTWARE_VOLUME_MAX_DB))
            return FALSE;
    }
    return TRUE;
}

static void load_software_values(const struct reactos_software_volume *volume, struct software_volume_values *values)
{
    DWORD type, size = sizeof(*values);
    LSTATUS status;
    HKEY key;
    UINT i;

    if (!RegOpenKeyExW(HKEY_CURRENT_USER, software_volume_key, 0, KEY_QUERY_VALUE, &key))
    {
        status = RegQueryValueExW(key, volume->guid, NULL, &type, (BYTE *)values, &size);
        RegCloseKey(key);
        if (!status && type == REG_BINARY && size == sizeof(*values) && software_values_valid(values))
            return;
    }
    values->version = SOFTWARE_VOLUME_VERSION;
    values->mute = FALSE;
    for (i = 0; i < ARRAYSIZE(values->levels); ++i)
        values->levels[i] = REACTOS_SOFTWARE_VOLUME_DEFAULT_DB;
}

static void save_software_values(const struct reactos_software_volume *volume, const struct software_volume_values *values)
{
    HKEY key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, software_volume_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL))
        return;
    RegSetValueExW(key, volume->guid, 0, REG_BINARY, (const BYTE *)values, sizeof(*values));
    RegCloseKey(key);
}

HRESULT reactos_software_volume_open(const GUID *endpoint, struct reactos_software_volume **out)
{
    struct reactos_software_volume *volume;
    WCHAR name[128];
    HRESULT hr;

    *out = NULL;
    if (!(volume = calloc(1, sizeof(*volume))))
        return E_OUTOFMEMORY;
    StringFromGUID2(endpoint, volume->guid, ARRAYSIZE(volume->guid));
    swprintf(name, ARRAYSIZE(name), L"%sLiberNT.CoreAudio.EndpointVolume.%s.v1", reactos_audio_namespace(), volume->guid);
    volume->mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, reactos_shared_object_security(), PAGE_READWRITE, 0,
                                         sizeof(*volume->shared), name);
    lstrcatW(name, L".Lock");
    volume->mutex = CreateMutexW(reactos_shared_object_security(), FALSE, name);
    if (volume->mapping)
        volume->shared = MapViewOfFile(volume->mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(*volume->shared));
    if (!volume->mutex || !volume->shared || !lock_software_volume(volume))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        reactos_software_volume_close(volume);
        WARN("Failed to open the software volume of %s, hr %#lx.\n", debugstr_guid(endpoint), hr);
        return FAILED(hr) ? hr : E_FAIL;
    }
    if (!volume->shared->generation)
    {
        load_software_values(volume, &volume->shared->values);
        InterlockedIncrement(&volume->shared->generation);
    }
    assert(software_values_valid(&volume->shared->values));
    ReleaseMutex(volume->mutex);
    *out = volume;
    return S_OK;
}

void reactos_software_volume_close(struct reactos_software_volume *volume)
{
    if (!volume)
        return;
    if (volume->shared)
        UnmapViewOfFile(volume->shared);
    if (volume->mapping)
        CloseHandle(volume->mapping);
    if (volume->mutex)
        CloseHandle(volume->mutex);
    free(volume);
}

LONG reactos_software_volume_generation(const struct reactos_software_volume *volume)
{
    return InterlockedCompareExchange(&volume->shared->generation, 0, 0);
}

HRESULT reactos_software_volume_get(const struct reactos_software_volume *volume, float *levels, UINT count, BOOL *mute)
{
    if (count > REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS)
        return E_INVALIDARG;
    if (!lock_software_volume(volume))
        return E_FAIL;
    if (levels)
        memcpy(levels, volume->shared->values.levels, count * sizeof(*levels));
    if (mute)
        *mute = volume->shared->values.mute ? TRUE : FALSE;
    ReleaseMutex(volume->mutex);
    return S_OK;
}

HRESULT reactos_software_volume_set(struct reactos_software_volume *volume, const float *levels, UINT count, const BOOL *mute)
{
    struct software_volume_values values;

    if (count > REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS)
        return E_INVALIDARG;
    if (!lock_software_volume(volume))
        return E_FAIL;
    values = volume->shared->values;
    if (levels)
        memcpy(values.levels, levels, count * sizeof(*levels));
    if (mute)
        values.mute = *mute ? TRUE : FALSE;
    if (!software_values_valid(&values))
    {
        ReleaseMutex(volume->mutex);
        return E_INVALIDARG;
    }
    volume->shared->values = values;
    /* Zero means the values were never loaded */
    if (!InterlockedIncrement(&volume->shared->generation))
        InterlockedIncrement(&volume->shared->generation);
    save_software_values(volume, &values);
    ReleaseMutex(volume->mutex);
    return S_OK;
}
