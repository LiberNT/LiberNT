/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep the stored audio endpoints in step with the connectors of the audio devices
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
#include <winioctl.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <devicetopology.h>
#include <ks.h>
#include <ksmedia.h>

#include "endpoint.h"
#include "ksdevice.h"
#include "endpointrank.h"

#define AUDIO_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio"
/* FIXME: the sound settings and the taskbar write the preferred endpoint here; Windows keeps it per machine */
#define PREFERRED_KEY L"Software\\Wine\\Drivers\\wdmaud.drv"

struct connector
{
    struct endpoint_traits traits;
    WCHAR name[128];
};

static const struct
{
    GUID category;
    EndpointFormFactor form_factor;
    const WCHAR *name;
} categories[] =
{
    { { STATIC_KSNODETYPE_SPEAKER }, Speakers, L"Speakers" },
    { { STATIC_KSNODETYPE_DESKTOP_SPEAKER }, Speakers, L"Speakers" },
    { { STATIC_KSNODETYPE_HEADPHONES }, Headphones, L"Headphones" },
    { { STATIC_KSNODETYPE_MICROPHONE }, Microphone, L"Microphone" },
    { { STATIC_KSNODETYPE_DESKTOP_MICROPHONE }, Microphone, L"Microphone" },
    { { STATIC_KSNODETYPE_MICROPHONE_ARRAY }, Microphone, L"Microphone Array" },
    { { STATIC_KSNODETYPE_HANDSET }, Handset, L"Handset" },
    { { STATIC_KSNODETYPE_LINE_CONNECTOR }, LineLevel, L"Line" },
    { { STATIC_KSNODETYPE_ANALOG_CONNECTOR }, LineLevel, L"Line" },
    { { STATIC_KSNODETYPE_SPDIF_INTERFACE }, SPDIF, L"SPDIF Interface" },
    { { 0xd1b9cc2a, 0xf519, 0x417f, { 0x91, 0xc9, 0x55, 0xfa, 0x65, 0x48, 0x10, 0x01 } }, DigitalAudioDisplayDevice, L"HDMI Output" },
    { { 0xe47e4031, 0x3ea6, 0x418d, { 0x8f, 0x9b, 0xb7, 0x38, 0x43, 0xcc, 0xba, 0x97 } }, DigitalAudioDisplayDevice, L"DisplayPort Output" },
    { { STATIC_KSNODETYPE_DIGITAL_AUDIO_INTERFACE }, UnknownDigitalPassthrough, L"Digital Audio Interface" },
};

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
    _snwprintf(path, MAX_PATH, L"%ls\\%ls\\%ls%ls%ls", AUDIO_KEY, endpoint->flow == eCapture ? L"Capture" : L"Render",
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

static BOOL device_guid(EDataFlow flow, DWORD index, GUID *guid)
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
        for (*index = 0; device_guid(flows[i], *index, &candidate); (*index)++)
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

static BOOL pin_property(HANDLE filter, const GUID *set, ULONG id, ULONG pin, void *data, DWORD size, DWORD *returned)
{
    KSP_PIN request;

    ZeroMemory(&request, sizeof(request));
    request.Property.Set = *set;
    request.Property.Id = id;
    request.Property.Flags = KSPROPERTY_TYPE_GET;
    request.PinId = pin;
    return ks_ioctl(filter, IOCTL_KS_PROPERTY, &request, sizeof(request), data, size, returned);
}

static enum endpoint_bus bus_from_path(const WCHAR *path)
{
    static const struct { const WCHAR *prefix; enum endpoint_bus bus; } buses[] =
    {
        { L"usb#", BUS_USB }, { L"hdaudio#", BUS_HDAUDIO }, { L"pci#", BUS_PCI }, { L"bthenum#", BUS_BTHENUM }, { L"bthhfenum#", BUS_BTHHFENUM },
    };
    UINT i;

    /* "\\?\" or "\??\" */
    if (lstrlenW(path) < 4)
        return BUS_UNKNOWN;
    for (i = 0; i < ARRAYSIZE(buses); i++)
    {
        if (!_wcsnicmp(path + 4, buses[i].prefix, lstrlenW(buses[i].prefix)))
            return buses[i].bus;
    }
    return BUS_UNKNOWN;
}

static void describe_connector(EDataFlow flow, DWORD index, struct connector *connector)
{
    static const GUID pin_set = { STATIC_KSPROPSETID_Pin }, jack_set = { STATIC_KSPROPSETID_Jack };
    BYTE jack[sizeof(KSMULTIPLE_ITEM) + 8 * max(sizeof(KSJACK_DESCRIPTION), sizeof(KSJACK_DESCRIPTION2))];
    const KSJACK_DESCRIPTION *places = (const KSJACK_DESCRIPTION *)(jack + sizeof(KSMULTIPLE_ITEM));
    const KSMULTIPLE_ITEM *items = (const KSMULTIPLE_ITEM *)jack;
    const KSJACK_DESCRIPTION2 *jacks = (const KSJACK_DESCRIPTION2 *)(items + 1);
    WCHAR name[ARRAYSIZE(connector->name)];
    DWORD returned = 0;
    HANDLE filter;
    WCHAR *path;
    ULONG pin;
    UINT i;

    ZeroMemory(connector, sizeof(*connector));
    connector->traits.form_factor = UnknownFormFactor;
    lstrcpynW(connector->name, flow == eCapture ? L"Microphone" : L"Speakers", ARRAYSIZE(connector->name));
    if (!(path = ks_connector_filter(flow, index, &pin)))
        return;
    connector->traits.bus = bus_from_path(path);
    filter = ks_open_filter(path);
    free(path);
    if (filter == INVALID_HANDLE_VALUE)
        return;

    if (pin_property(filter, &pin_set, KSPROPERTY_PIN_CATEGORY, pin, &connector->traits.category, sizeof(GUID), &returned) &&
        returned == sizeof(GUID))
    {
        for (i = 0; i < ARRAYSIZE(categories); i++)
        {
            if (!IsEqualGUID(&categories[i].category, &connector->traits.category))
                continue;
            connector->traits.form_factor = categories[i].form_factor;
            lstrcpynW(connector->name, categories[i].name, ARRAYSIZE(connector->name));
            break;
        }
    }
    returned = 0;
    if (pin_property(filter, &pin_set, KSPROPERTY_PIN_NAME, pin, name, sizeof(name) - sizeof(WCHAR), &returned) &&
        returned >= 2 * sizeof(WCHAR))
    {
        name[returned / sizeof(WCHAR)] = 0;
        lstrcpynW(connector->name, name, ARRAYSIZE(connector->name));
    }

    returned = 0;
    if (pin_property(filter, &jack_set, KSPROPERTY_JACK_DESCRIPTION2, pin, jack, sizeof(jack), &returned) &&
        returned >= sizeof(*items) + sizeof(*jacks) && items->Count)
        connector->traits.detects_jack = (jacks[0].JackCapabilities & JACKDESC2_PRESENCE_DETECT_CAPABILITY) != 0;
    returned = 0;
    if (pin_property(filter, &jack_set, KSPROPERTY_JACK_DESCRIPTION, pin, jack, sizeof(jack), &returned) &&
        returned >= sizeof(*items) + sizeof(*places) && items->Count)
    {
        connector->traits.has_location = TRUE;
        connector->traits.general_location = (EPcxGenLocation)places[0].GenLocation;
        connector->traits.geometric_location = (EPcxGeoLocation)places[0].GeoLocation;
    }
    CloseHandle(filter);
}

static void write_string(HKEY key, const PROPERTYKEY *property, const WCHAR *text)
{
    PROPVARIANT value;

    value.vt = VT_LPWSTR;
    value.pwszVal = (WCHAR *)text;
    property_write(key, property, &value);
}

static void write_number(HKEY key, const PROPERTYKEY *property, ULONG number)
{
    PROPVARIANT value;

    value.vt = VT_UI4;
    value.ulVal = number;
    property_write(key, property, &value);
}

static void write_device_path(HKEY key, const WCHAR *path)
{
    SIZE_T length = lstrlenW(path) + 5;
    WCHAR *text = malloc(length * sizeof(WCHAR));

    if (!text)
        return;
    lstrcpyW(text, L"{2}.");
    lstrcpyW(text + 4, path);
    write_string(key, &key_device_path, text);
    free(text);
}

static BOOL has_property(HKEY key, const PROPERTYKEY *property)
{
    PROPVARIANT value;
    BOOL present = SUCCEEDED(property_read(key, property, &value)) && value.vt != VT_EMPTY;

    PropVariantClear(&value);
    return present;
}

static HKEY create_key(const struct endpoint *endpoint, const WCHAR *subkey)
{
    WCHAR path[MAX_PATH];
    HKEY key;

    format_key(endpoint, subkey, path);
    return RegCreateKeyExW(HKEY_LOCAL_MACHINE, path, 0, NULL, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY,
                           NULL, &key, NULL) ? NULL : key;
}

/* A program without the right to write the endpoints works with what is stored */
static void store_endpoint(const struct endpoint *endpoint, DWORD index)
{
    DWORD state, stored = 0, size = sizeof(stored);
    struct connector connector;
    WAVEFORMATEXTENSIBLE format;
    WCHAR name[256], category[39], *path;
    PROPVARIANT value;
    ULONG pin;
    HKEY key;

    if (!(key = create_key(endpoint, NULL)))
        return;
    state = ks_endpoint_state(endpoint->flow, index);
    if (RegQueryValueExW(key, L"DeviceState", NULL, NULL, (BYTE *)&stored, &size))
        stored = 0;
    if ((stored & DEVICE_STATE_DISABLED) && state != DEVICE_STATE_NOTPRESENT)
        state = DEVICE_STATE_DISABLED;
    if (stored != state)
        RegSetValueExW(key, L"DeviceState", 0, REG_DWORD, (const BYTE *)&state, sizeof(state));
    RegCloseKey(key);

    if (state == DEVICE_STATE_NOTPRESENT || !(key = create_key(endpoint, L"Properties")))
        return;
    describe_connector(endpoint->flow, index, &connector);
    /* The user can rename an endpoint */
    if (!has_property(key, &key_description))
        write_string(key, &key_description, connector.name);
    if (ks_endpoint_name(endpoint->flow, index, name, ARRAYSIZE(name)))
        write_string(key, &key_adapter_name, name);
    if ((path = ks_connector_filter(endpoint->flow, index, &pin)))
    {
        write_device_path(key, path);
        free(path);
    }
    write_number(key, &PKEY_AudioEndpoint_FormFactor, connector.traits.form_factor);
    StringFromGUID2(&connector.traits.category, category, ARRAYSIZE(category));
    write_string(key, &PKEY_AudioEndpoint_JackSubType, category);
    if (!has_property(key, &PKEY_AudioEngine_DeviceFormat) && ks_default_format(endpoint->flow, index, &format))
    {
        value.vt = VT_BLOB;
        value.blob.cbSize = sizeof(format);
        value.blob.pBlobData = (BYTE *)&format;
        property_write(key, &PKEY_AudioEngine_DeviceFormat, &value);
        if (endpoint->flow == eRender)
            write_number(key, &PKEY_AudioEndpoint_PhysicalSpeakers, format.dwChannelMask);
    }
    RegCloseKey(key);
}

void endpoints_refresh(void)
{
    static const EDataFlow flows[] = { eRender, eCapture };
    struct endpoint endpoint;
    DWORD index;
    UINT i;

    ks_refresh_endpoints();
    for (i = 0; i < ARRAYSIZE(flows); i++)
    {
        endpoint.flow = flows[i];
        for (index = 0; device_guid(flows[i], index, &endpoint.guid); index++)
            store_endpoint(&endpoint, index);
    }
}

DWORD endpoint_get_state(const struct endpoint *endpoint)
{
    DWORD stored = 0, size = sizeof(stored), type, index, state;
    EDataFlow flow;
    HKEY key;

    if (!endpoint_find_device(&endpoint->guid, &flow, &index) || flow != endpoint->flow)
        return DEVICE_STATE_NOTPRESENT;
    state = ks_endpoint_state(flow, index);
    if (state == DEVICE_STATE_NOTPRESENT || FAILED(endpoint_open_key(endpoint, NULL, KEY_QUERY_VALUE, &key)))
        return state;
    if (!RegQueryValueExW(key, L"DeviceState", NULL, &type, (BYTE *)&stored, &size) && type == REG_DWORD &&
        (stored & DEVICE_STATE_DISABLED))
        state = DEVICE_STATE_DISABLED;
    RegCloseKey(key);
    return state;
}

BOOL endpoint_exists(const struct endpoint *endpoint)
{
    EDataFlow flow;
    DWORD index;
    HKEY key;

    if (SUCCEEDED(endpoint_open_key(endpoint, NULL, KEY_QUERY_VALUE, &key)))
    {
        RegCloseKey(key);
        return TRUE;
    }
    return endpoint_find_device(&endpoint->guid, &flow, &index) && flow == endpoint->flow;
}

static HRESULT add_to_list(struct endpoint_state **list, UINT *count, UINT *space, const struct endpoint *endpoint)
{
    struct endpoint_state *larger;
    UINT i;

    for (i = 0; i < *count; i++)
    {
        if ((*list)[i].endpoint.flow == endpoint->flow && IsEqualGUID(&(*list)[i].endpoint.guid, &endpoint->guid))
            return S_OK;
    }
    if (*count == *space)
    {
        if (!(larger = realloc(*list, (*space + 16) * sizeof(*larger))))
            return E_OUTOFMEMORY;
        *list = larger;
        *space += 16;
    }
    (*list)[*count].endpoint = *endpoint;
    (*list)[*count].state = endpoint_get_state(endpoint);
    (*count)++;
    return S_OK;
}

/* First the endpoints of present devices, in the order of the devices, then those that are only stored */
HRESULT endpoints_list(struct endpoint_state **list, UINT *count)
{
    static const EDataFlow flows[] = { eRender, eCapture };
    struct endpoint endpoint;
    UINT space = 0, i;
    WCHAR name[40], path[MAX_PATH];
    DWORD index, length;
    HRESULT hr = S_OK;
    HKEY key;

    *list = NULL;
    *count = 0;
    for (i = 0; i < ARRAYSIZE(flows) && SUCCEEDED(hr); i++)
    {
        endpoint.flow = flows[i];
        for (index = 0; SUCCEEDED(hr) && device_guid(flows[i], index, &endpoint.guid); index++)
            hr = add_to_list(list, count, &space, &endpoint);

        _snwprintf(path, ARRAYSIZE(path), L"%ls\\%ls", AUDIO_KEY, flows[i] == eCapture ? L"Capture" : L"Render");
        if (FAILED(hr) || RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_ENUMERATE_SUB_KEYS | KEY_WOW64_64KEY, &key))
            continue;
        for (index = 0; SUCCEEDED(hr); index++)
        {
            length = ARRAYSIZE(name);
            if (RegEnumKeyExW(key, index, name, &length, NULL, NULL, NULL, NULL) == ERROR_NO_MORE_ITEMS)
                break;
            name[ARRAYSIZE(name) - 1] = 0;
            if (length == 38 && SUCCEEDED(CLSIDFromString(name, &endpoint.guid)))
                hr = add_to_list(list, count, &space, &endpoint);
        }
        RegCloseKey(key);
    }
    if (FAILED(hr))
    {
        free(*list);
        *list = NULL;
        *count = 0;
    }
    return hr;
}

static BOOL get_preferred(EDataFlow flow, ERole role, struct endpoint *endpoint)
{
    const WCHAR *name = flow == eCapture ? (role == eCommunications ? L"DefaultVoiceInput" : L"DefaultInput") :
                                           (role == eCommunications ? L"DefaultVoiceOutput" : L"DefaultOutput");
    WCHAR id[ENDPOINT_ID_LENGTH];
    DWORD size = sizeof(id);

    return !RegGetValueW(HKEY_CURRENT_USER, PREFERRED_KEY, name, RRF_RT_REG_SZ, NULL, id, &size) &&
           endpoint_parse_id(id, endpoint) && endpoint->flow == flow;
}

/* FALSE for an endpoint that its driver keeps from being the default of this role */
static BOOL get_claim(const struct endpoint *endpoint, DWORD index, ERole role, struct endpoint_claim *claim)
{
    static const PROPERTYKEY never_default = { { 0xf3e80bef, 0x1723, 0x4ff2, { 0xbc, 0xc4, 0x7f, 0x83, 0xdc, 0x5e, 0x46, 0xd4 } }, 3 };
    ULONG mask = (endpoint->flow == eCapture ? 0x200 : 0x100) | 1u << role;
    struct connector connector;
    DWORD size = sizeof(claim->level), type;
    PROPVARIANT value;
    WCHAR name[16];
    BOOL allowed = TRUE;
    HKEY key;

    ZeroMemory(claim, sizeof(*claim));
    describe_connector(endpoint->flow, index, &connector);
    claim->rank = endpoint_rank(endpoint->flow, role, &connector.traits);
    if (SUCCEEDED(endpoint_open_key(endpoint, NULL, KEY_QUERY_VALUE, &key)))
    {
        /* TODO: write the levels when the user chooses a default */
        _snwprintf(name, ARRAYSIZE(name), L"Level:%u", role);
        claim->has_level = !RegQueryValueExW(key, name, NULL, &type, (BYTE *)&claim->level, &size) && type == REG_QWORD;
        RegCloseKey(key);
    }
    if (SUCCEEDED(endpoint_open_key(endpoint, L"Properties", KEY_QUERY_VALUE, &key)))
    {
        if (SUCCEEDED(property_read(key, &never_default, &value)) && value.vt == VT_UI4)
            allowed = (value.ulVal & mask) != mask;
        PropVariantClear(&value);
        RegCloseKey(key);
    }
    return allowed;
}

BOOL endpoint_get_default(EDataFlow flow, ERole role, struct endpoint *endpoint)
{
    struct endpoint_claim claim, best;
    struct endpoint candidate;
    BOOL found = FALSE;
    DWORD index;

    if (get_preferred(flow, role, &candidate) && endpoint_get_state(&candidate) == DEVICE_STATE_ACTIVE)
    {
        *endpoint = candidate;
        return TRUE;
    }
    if (role == eCommunications && get_preferred(flow, eConsole, &candidate) &&
        endpoint_get_state(&candidate) == DEVICE_STATE_ACTIVE)
    {
        *endpoint = candidate;
        return TRUE;
    }
    candidate.flow = flow;
    for (index = 0; device_guid(flow, index, &candidate.guid); index++)
    {
        if (endpoint_get_state(&candidate) != DEVICE_STATE_ACTIVE)
            continue;
        if (!get_claim(&candidate, index, role, &claim) || (found && !claims_before(&claim, &best)))
            continue;
        best = claim;
        *endpoint = candidate;
        found = TRUE;
    }
    return found;
}
