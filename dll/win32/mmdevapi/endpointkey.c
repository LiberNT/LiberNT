/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names, GUIDs and registry keys of the audio endpoints; part of mmdevapi.dll and audioses.dll
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <winuser.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "ksdevice.h"

void endpoint_format_id(const struct endpoint *endpoint, WCHAR id[ENDPOINT_ID_LENGTH])
{
    lstrcpyW(id, endpoint->flow == eCapture ? L"{0.0.1.00000000}." : L"{0.0.0.00000000}.");
    StringFromGUID2(&endpoint->guid, id + 17, ENDPOINT_ID_LENGTH - 17);
    CharLowerW(id + 17);
}

BOOL endpoint_parse_id(const WCHAR *id, struct endpoint *endpoint)
{
    if (lstrlenW(id) != ENDPOINT_ID_LENGTH - 1)
        return FALSE;
    if (!wcsncmp(id, L"{0.0.0.00000000}.", 17))
        endpoint->flow = eRender;
    else if (!wcsncmp(id, L"{0.0.1.00000000}.", 17))
        endpoint->flow = eCapture;
    else
        return FALSE;
    return SUCCEEDED(CLSIDFromString(id + 17, &endpoint->guid));
}

static void format_key(const struct endpoint *endpoint, const WCHAR *subkey, WCHAR path[MAX_PATH])
{
    WCHAR guid[39];

    StringFromGUID2(&endpoint->guid, guid, ARRAYSIZE(guid));
    CharLowerW(guid);
    _snwprintf(path, MAX_PATH, L"%ls\\%ls\\%ls%ls%ls", ENDPOINTS_KEY, endpoint->flow == eCapture ? L"Capture" : L"Render",
               guid, subkey ? L"\\" : L"", subkey ? subkey : L"");
    path[MAX_PATH - 1] = 0;
}

HRESULT endpoint_open_key(const struct endpoint *endpoint, const WCHAR *subkey, REGSAM access, HKEY *key)
{
    WCHAR path[MAX_PATH];
    LSTATUS error;

    format_key(endpoint, subkey, path);
    /* A 32-bit program sees the endpoints of the 64-bit system */
    error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, access | KEY_WOW64_64KEY, key);
    return error == ERROR_FILE_NOT_FOUND ? E_NOTFOUND : HRESULT_FROM_WIN32(error);
}

HKEY endpoint_create_key(const struct endpoint *endpoint, const WCHAR *subkey)
{
    WCHAR path[MAX_PATH];
    HKEY key;

    format_key(endpoint, subkey, path);
    return RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                           NULL, &key, NULL) ? NULL : key;
}

static ULONG64 hash_text(ULONG64 hash, const char *text)
{
    while (*text)
        hash = (hash ^ (BYTE)*text++) * 0x100000001b3ULL;
    return hash;
}

/* The name of a connector does not change, so its endpoint keeps the same GUID on every start and after a new installation */
void endpoint_guid_from_device(EDataFlow flow, const char *id, GUID *guid)
{
    ULONG64 parts[2];

    parts[0] = hash_text(hash_text(0xcbf29ce484222325ULL, flow == eCapture ? "capture:" : "render:"), id);
    parts[1] = hash_text(hash_text(0x84222325cbf29ce4ULL, "endpoint:"), id) ^ (parts[0] >> 7);
    CopyMemory(guid, parts, sizeof(*guid));
    guid->Data3 = (guid->Data3 & 0x0fff) | 0x8000;
    guid->Data4[0] = (guid->Data4[0] & 0x3f) | 0x80;
}

BOOL endpoint_device_guid(EDataFlow flow, DWORD index, GUID *guid)
{
    char id[KS_DEVICE_NAME_SIZE];

    if (!ks_endpoint_id(flow, index, id, sizeof(id)))
        return FALSE;
    endpoint_guid_from_device(flow, id, guid);
    return TRUE;
}

BOOL endpoint_find_device(const GUID *guid, EDataFlow *flow, DWORD *index)
{
    static const EDataFlow flows[] = { eRender, eCapture };
    GUID candidate;
    UINT i;

    for (i = 0; i < ARRAYSIZE(flows); i++)
    {
        for (*index = 0; endpoint_device_guid(flows[i], *index, &candidate); (*index)++)
        {
            if (IsEqualGUID(&candidate, guid))
            {
                *flow = flows[i];
                return TRUE;
            }
        }
    }
    return FALSE;
}
