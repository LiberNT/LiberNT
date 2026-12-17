/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names under which the device layer knows the endpoints: "ks:render:" or "ks:capture:" and the id of the connector
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winreg.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "ksdevice.h"

static const char *const prefixes[] = { "ks:render:", "ks:capture:" };

BOOL get_device_name_from_guid(const GUID *guid, char **name, EDataFlow *flow)
{
    char id[KS_DEVICE_NAME_SIZE];
    SIZE_T size;
    DWORD index;

    if (!endpoint_find_device(guid, flow, &index) || !ks_endpoint_id(*flow, index, id, sizeof(id)))
        return FALSE;
    size = strlen(prefixes[*flow]) + strlen(id) + 1;
    if (!(*name = malloc(size)))
        return FALSE;
    snprintf(*name, size, "%s%s", prefixes[*flow], id);
    return TRUE;
}

void get_device_guid(EDataFlow flow, const char *name, GUID *guid)
{
    const char *id = strrchr(name, ':');

    endpoint_guid_from_device(flow, id ? id + 1 : name, guid);
}

/* The format that the user chose in the sound settings, or the first one that the endpoint was stored with */
BOOL reactos_user_device_format(EDataFlow flow, const char *name, WAVEFORMATEXTENSIBLE *format)
{
    struct endpoint endpoint = { { 0 }, flow };
    PROPVARIANT value;
    BOOL found = FALSE;
    HKEY key;

    get_device_guid(flow, name, &endpoint.guid);
    if (FAILED(endpoint_open_key(&endpoint, L"Properties", KEY_QUERY_VALUE, &key)))
        return FALSE;
    if (SUCCEEDED(property_read(key, &PKEY_AudioEngine_DeviceFormat, &value)) && value.vt == VT_BLOB &&
        value.blob.cbSize >= sizeof(WAVEFORMATEX) && value.blob.cbSize <= sizeof(*format))
    {
        ZeroMemory(format, sizeof(*format));
        CopyMemory(format, value.blob.pBlobData, value.blob.cbSize);
        found = format->Format.cbSize <= value.blob.cbSize - sizeof(WAVEFORMATEX);
    }
    PropVariantClear(&value);
    RegCloseKey(key);
    return found;
}
