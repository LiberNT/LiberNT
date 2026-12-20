/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio endpoints of the kernel streaming filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ntstatus.h"
#define COBJMACROS
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winternl.h"
#include "winioctl.h"
#include "winreg.h"
#include "mmsystem.h"
#include "mmreg.h"
#include "mmdeviceapi.h"
#include "audioclient.h"
#include "setupapi.h"
#include "cfgmgr32.h"
#include "ks.h"
#include "ksmedia.h"

#include "wine/debug.h"

#include "ksdevice.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#endif

struct ks_pin
{
    KSPIN_DATAFLOW flow;
    KSPIN_COMMUNICATION communication;
    BOOL wave;
    BOOL visited;
    /* The pin of another filter that the hardware wires to this one */
    WCHAR *peer_path;
    ULONG peer_pin;
};

struct ks_filter
{
    WCHAR *path;
    HANDLE handle;
    ULONG pin_count;
    struct ks_pin *pins;
    ULONG node_count;
    BOOL *visited_nodes;
    KSMULTIPLE_ITEM *connections;
};

struct ks_endpoint
{
    EDataFlow flow;
    ULONG64 id;
    DWORD state;
    BOOL found;
    WCHAR *wave_path;
    ULONG wave_pin;
    WCHAR *connector_path;
    ULONG connector_pin;
};

static CRITICAL_SECTION ks_lock;
static CRITICAL_SECTION_DEBUG ks_lock_debug =
{
    0, 0, &ks_lock, {&ks_lock_debug.ProcessLocksList, &ks_lock_debug.ProcessLocksList},
    0, 0, {(DWORD_PTR)(__FILE__ ": ks_lock")}
};
static CRITICAL_SECTION ks_lock = {&ks_lock_debug, -1, 0, 0, 0, 0};

static struct ks_endpoint *endpoints;
static UINT endpoint_total;
/* The interfaces that were there at the last look, as a list of strings */
static WCHAR *known_interfaces;
static ULONG known_length;

static const GUID audio_category = {STATIC_KSCATEGORY_AUDIO};
static const GUID pin_set = {STATIC_KSPROPSETID_Pin};
static const GUID topology_set = {STATIC_KSPROPSETID_Topology};
static const GUID jack_set = {STATIC_KSPROPSETID_Jack};
static const GUID connection_set = {STATIC_KSPROPSETID_Connection};
static const GUID audio_set = {STATIC_KSPROPSETID_Audio};
static const GUID major_audio = {STATIC_KSDATAFORMAT_TYPE_AUDIO};
static const GUID subtype_pcm = {STATIC_KSDATAFORMAT_SUBTYPE_PCM};
static const GUID specifier_wave = {STATIC_KSDATAFORMAT_SPECIFIER_WAVEFORMATEX};
static const GUID standard_interface = {STATIC_KSINTERFACESETID_Standard};
static const GUID standard_medium = {STATIC_KSMEDIUMSETID_Standard};

static BOOL is_wildcard(const GUID *guid)
{
    return IsEqualGUID(guid, &GUID_NULL);
}

/* Handles of filters and pins are asynchronous, so each request brings its own event */
BOOL ks_ioctl(HANDLE object, DWORD code, void *input, DWORD input_size, void *output, DWORD output_size, DWORD *returned)
{
    OVERLAPPED overlapped;
    DWORD size = 0, error;
    BOOL ret;

    ZeroMemory(&overlapped, sizeof(overlapped));
    if (!(overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL)))
        return FALSE;
    ret = DeviceIoControl(object, code, input, input_size, output, output_size, &size, &overlapped);
    if (!ret && GetLastError() == ERROR_IO_PENDING)
        ret = GetOverlappedResult(object, &overlapped, &size, TRUE);
    error = ret ? ERROR_SUCCESS : GetLastError();
    CloseHandle(overlapped.hEvent);
    if (returned)
        *returned = size;
    if (!ret)
        SetLastError(error);
    return ret;
}

static BOOL get_property(HANDLE object, void *request, DWORD request_size, void *data, DWORD size)
{
    DWORD returned;

    return ks_ioctl(object, IOCTL_KS_PROPERTY, request, request_size, data, size, &returned) && returned >= size;
}

static void init_pin_request(KSP_PIN *request, const GUID *set, ULONG id, ULONG pin)
{
    ZeroMemory(request, sizeof(*request));
    request->Property.Set = *set;
    request->Property.Id = id;
    request->Property.Flags = KSPROPERTY_TYPE_GET;
    request->PinId = pin;
}

static BOOL get_pin_property(HANDLE filter, const GUID *set, ULONG id, ULONG pin, void *data, DWORD size)
{
    KSP_PIN request;

    init_pin_request(&request, set, id, pin);
    return get_property(filter, &request, sizeof(request), data, size);
}

/* A value whose size the driver tells first; the caller frees it */
static void *get_sized_property(HANDLE filter, void *request, DWORD request_size, DWORD minimum, DWORD *returned)
{
    DWORD size = 0;
    void *data;

    if (!ks_ioctl(filter, IOCTL_KS_PROPERTY, request, request_size, NULL, 0, &size) &&
        GetLastError() != ERROR_MORE_DATA && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    if (size < minimum || !(data = malloc(size)))
        return NULL;
    if (ks_ioctl(filter, IOCTL_KS_PROPERTY, request, request_size, data, size, returned) && *returned >= minimum)
        return data;
    free(data);
    return NULL;
}

static KSMULTIPLE_ITEM *check_items(KSMULTIPLE_ITEM *items, DWORD returned, ULONG item_size)
{
    if (!items)
        return NULL;
    if (items->Size >= sizeof(*items) && items->Size <= returned && items->Count <= (items->Size - sizeof(*items)) / item_size)
        return items;
    free(items);
    return NULL;
}

static KSMULTIPLE_ITEM *get_pin_items(HANDLE filter, const GUID *set, ULONG id, ULONG pin, ULONG item_size)
{
    KSMULTIPLE_ITEM *items;
    DWORD returned = 0;
    KSP_PIN request;

    init_pin_request(&request, set, id, pin);
    items = get_sized_property(filter, &request, sizeof(request), sizeof(KSMULTIPLE_ITEM), &returned);
    return check_items(items, returned, item_size);
}

static const KSDATARANGE *next_range(const KSMULTIPLE_ITEM *items, const KSDATARANGE *range, ULONG *left)
{
    const BYTE *next, *end = (const BYTE *)items + items->Size;

    next = range ? (const BYTE *)range + ((range->FormatSize + 7) & ~7) : (const BYTE *)(items + 1);
    if (!*left || next + sizeof(*range) > end || next + ((const KSDATARANGE *)next)->FormatSize > end ||
        ((const KSDATARANGE *)next)->FormatSize < sizeof(*range))
        return NULL;
    (*left)--;
    return (const KSDATARANGE *)next;
}

static const KSDATARANGE_AUDIO *wave_range(const KSDATARANGE *range)
{
    if (range->FormatSize < sizeof(KSDATARANGE_AUDIO) || !IsEqualGUID(&range->MajorFormat, &major_audio) ||
        (!IsEqualGUID(&range->Specifier, &specifier_wave) && !is_wildcard(&range->Specifier)))
        return NULL;
    return (const KSDATARANGE_AUDIO *)range;
}

static BOOL streams_wave(HANDLE filter, ULONG pin)
{
    KSMULTIPLE_ITEM *items = get_pin_items(filter, &pin_set, KSPROPERTY_PIN_DATARANGES, pin, sizeof(KSDATARANGE));
    const KSDATARANGE *range = NULL;
    BOOL found = FALSE;
    ULONG left;

    if (!items)
        return FALSE;
    left = items->Count;
    while (!found && (range = next_range(items, range, &left)))
        found = wave_range(range) != NULL;
    free(items);
    return found;
}

/* The requests to a filter need no access, and a sandboxed process may not ask for write access */
HANDLE ks_open_filter(const WCHAR *path)
{
    return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
}

static void load_pin(struct ks_filter *filter, ULONG id)
{
    struct ks_pin *pin = &filter->pins[id];
    KSPIN_PHYSICALCONNECTION *connection;
    KSP_PIN request;
    DWORD returned;
    size_t length;

    if (!get_pin_property(filter->handle, &pin_set, KSPROPERTY_PIN_DATAFLOW, id, &pin->flow, sizeof(pin->flow)) ||
        !get_pin_property(filter->handle, &pin_set, KSPROPERTY_PIN_COMMUNICATION, id, &pin->communication, sizeof(pin->communication)))
    {
        pin->communication = KSPIN_COMMUNICATION_SOURCE;
        return;
    }
    if (pin->communication == KSPIN_COMMUNICATION_SINK || pin->communication == KSPIN_COMMUNICATION_BOTH)
    {
        pin->wave = streams_wave(filter->handle, id);
        return;
    }

    init_pin_request(&request, &pin_set, KSPROPERTY_PIN_PHYSICALCONNECTION, id);
    connection = get_sized_property(filter->handle, &request, sizeof(request), FIELD_OFFSET(KSPIN_PHYSICALCONNECTION, SymbolicLinkName[1]), &returned);
    if (!connection)
        return;
    length = (returned - FIELD_OFFSET(KSPIN_PHYSICALCONNECTION, SymbolicLinkName)) / sizeof(WCHAR);
    if ((pin->peer_path = malloc((length + 1) * sizeof(WCHAR))))
    {
        memcpy(pin->peer_path, connection->SymbolicLinkName, length * sizeof(WCHAR));
        pin->peer_path[length] = 0;
        pin->peer_pin = connection->Pin;
    }
    free(connection);
}

static void free_filter(struct ks_filter *filter)
{
    ULONG i;

    for (i = 0; filter->pins && i < filter->pin_count; i++)
        free(filter->pins[i].peer_path);
    free(filter->pins);
    free(filter->visited_nodes);
    free(filter->connections);
    free(filter->path);
    if (filter->handle != INVALID_HANDLE_VALUE)
        CloseHandle(filter->handle);
}

static KSMULTIPLE_ITEM *get_topology(HANDLE filter, ULONG id, ULONG item_size)
{
    KSMULTIPLE_ITEM *items;
    KSPROPERTY request;
    DWORD returned = 0;

    request.Set = topology_set;
    request.Id = id;
    request.Flags = KSPROPERTY_TYPE_GET;
    items = get_sized_property(filter, &request, sizeof(request), sizeof(KSMULTIPLE_ITEM), &returned);
    return check_items(items, returned, item_size);
}

static BOOL load_filter(struct ks_filter *filter, const WCHAR *path)
{
    KSMULTIPLE_ITEM *nodes;
    ULONG i;

    ZeroMemory(filter, sizeof(*filter));
    filter->handle = ks_open_filter(path);
    if (filter->handle == INVALID_HANDLE_VALUE)
    {
        WARN("Cannot open %s, error %lu\n", debugstr_w(path), GetLastError());
        return FALSE;
    }
    if (!(filter->path = wcsdup(path)) ||
        !get_pin_property(filter->handle, &pin_set, KSPROPERTY_PIN_CTYPES, 0, &filter->pin_count, sizeof(filter->pin_count)) ||
        !filter->pin_count || !(filter->pins = calloc(filter->pin_count, sizeof(*filter->pins))) ||
        !(filter->connections = get_topology(filter->handle, KSPROPERTY_TOPOLOGY_CONNECTIONS, sizeof(KSTOPOLOGY_CONNECTION))))
    {
        WARN("%s does not describe itself, error %lu\n", debugstr_w(path), GetLastError());
        free_filter(filter);
        return FALSE;
    }
    if ((nodes = get_topology(filter->handle, KSPROPERTY_TOPOLOGY_NODES, sizeof(GUID))))
    {
        filter->node_count = nodes->Count;
        free(nodes);
    }
    if (filter->node_count && !(filter->visited_nodes = calloc(filter->node_count, sizeof(*filter->visited_nodes))))
    {
        free_filter(filter);
        return FALSE;
    }
    for (i = 0; i < filter->pin_count; i++)
        load_pin(filter, i);
    return TRUE;
}

/* The kernel writes \??\ where a program writes \\?\ */
static BOOL same_interface(const WCHAR *left, const WCHAR *right)
{
    return wcslen(left) > 4 && wcslen(right) > 4 && !wcsicmp(left + 4, right + 4);
}

static struct ks_filter *find_filter(struct ks_filter *filters, UINT count, const WCHAR *path)
{
    UINT i;

    for (i = 0; i < count; i++)
    {
        if (same_interface(filters[i].path, path))
            return &filters[i];
    }
    return NULL;
}

static BOOL find_host_pin(struct ks_filter *filters, UINT count, struct ks_filter *filter, ULONG pin, EDataFlow flow,
                          struct ks_filter **host, ULONG *host_pin);

/* Goes against the stream for a connector that plays, and with it for one that records */
static BOOL follow_connections(struct ks_filter *filters, UINT count, struct ks_filter *filter, ULONG node, ULONG pin, EDataFlow flow,
                               struct ks_filter **host, ULONG *host_pin)
{
    const KSTOPOLOGY_CONNECTION *items = (const KSTOPOLOGY_CONNECTION *)(filter->connections + 1);
    ULONG i, next_node, next_pin;

    for (i = 0; i < filter->connections->Count; i++)
    {
        if (flow == eRender ? (items[i].ToNode != node || (node == KSFILTER_NODE && items[i].ToNodePin != pin)) :
                              (items[i].FromNode != node || (node == KSFILTER_NODE && items[i].FromNodePin != pin)))
            continue;
        next_node = flow == eRender ? items[i].FromNode : items[i].ToNode;
        next_pin = flow == eRender ? items[i].FromNodePin : items[i].ToNodePin;
        if (next_node == KSFILTER_NODE)
        {
            if (find_host_pin(filters, count, filter, next_pin, flow, host, host_pin))
                return TRUE;
            continue;
        }
        if (next_node >= filter->node_count || filter->visited_nodes[next_node])
            continue;
        filter->visited_nodes[next_node] = TRUE;
        if (follow_connections(filters, count, filter, next_node, 0, flow, host, host_pin))
            return TRUE;
    }
    return FALSE;
}

static BOOL find_host_pin(struct ks_filter *filters, UINT count, struct ks_filter *filter, ULONG id, EDataFlow flow,
                          struct ks_filter **host, ULONG *host_pin)
{
    struct ks_filter *peer;
    struct ks_pin *pin;

    if (id >= filter->pin_count || filter->pins[id].visited)
        return FALSE;
    pin = &filter->pins[id];
    pin->visited = TRUE;
    if (pin->communication == KSPIN_COMMUNICATION_SINK || pin->communication == KSPIN_COMMUNICATION_BOTH)
    {
        *host = filter;
        *host_pin = id;
        return pin->wave;
    }
    if (!pin->peer_path || !(peer = find_filter(filters, count, pin->peer_path)) || pin->peer_pin >= peer->pin_count ||
        peer->pins[pin->peer_pin].visited)
        return FALSE;
    peer->pins[pin->peer_pin].visited = TRUE;
    return follow_connections(filters, count, peer, KSFILTER_NODE, pin->peer_pin, flow, host, host_pin);
}

static BOOL trace_connector(struct ks_filter *filters, UINT count, struct ks_filter *filter, ULONG pin, EDataFlow flow,
                            struct ks_filter **host, ULONG *host_pin)
{
    ULONG j;
    UINT i;

    for (i = 0; i < count; i++)
    {
        for (j = 0; j < filters[i].pin_count; j++)
            filters[i].pins[j].visited = FALSE;
        if (filters[i].node_count)
            ZeroMemory(filters[i].visited_nodes, filters[i].node_count * sizeof(*filters[i].visited_nodes));
    }
    filter->pins[pin].visited = TRUE;
    return follow_connections(filters, count, filter, KSFILTER_NODE, pin, flow, host, host_pin);
}

/* After a trace without success: it ended at a pin whose filter is not there */
static BOOL lacks_filter(struct ks_filter *filters, UINT count)
{
    ULONG j;
    UINT i;

    for (i = 0; i < count; i++)
    {
        for (j = 0; j < filters[i].pin_count; j++)
        {
            if (filters[i].pins[j].visited && filters[i].pins[j].peer_path && !find_filter(filters, count, filters[i].pins[j].peer_path))
                return TRUE;
        }
    }
    return FALSE;
}

static DWORD jack_state(HANDLE filter, ULONG pin)
{
    KSMULTIPLE_ITEM *items = get_pin_items(filter, &jack_set, KSPROPERTY_JACK_DESCRIPTION, pin, sizeof(KSJACK_DESCRIPTION));
    const KSJACK_DESCRIPTION *jacks;
    DWORD state = DEVICE_STATE_ACTIVE;
    ULONG i;

    if (items && items->Count)
    {
        jacks = (const KSJACK_DESCRIPTION *)(items + 1);
        state = DEVICE_STATE_UNPLUGGED;
        for (i = 0; i < items->Count; i++)
        {
            if (jacks[i].IsConnected)
                state = DEVICE_STATE_ACTIVE;
        }
    }
    free(items);
    return state;
}

static ULONG64 hash_text(ULONG64 hash, const WCHAR *text)
{
    for (; *text; text++)
        hash = (hash ^ towlower(*text)) * 0x100000001b3ull;
    return hash;
}

/* The path of an interface names the place of its device, so the identifier survives a restart */
static ULONG64 connector_id(const WCHAR *path, ULONG pin)
{
    WCHAR number[16];

    swprintf(number, ARRAY_SIZE(number), L"#%lu", pin);
    return hash_text(hash_text(0xcbf29ce484222325ull, path + 4), number);
}

static void replace_path(WCHAR **path, const WCHAR *value)
{
    WCHAR *copy;

    if ((*path && value && !wcscmp(*path, value)) || (!(copy = value ? wcsdup(value) : NULL) && value))
        return;
    free(*path);
    *path = copy;
}

/* host is NULL while the filter that streams is not there, as for an HDMI output without a monitor */
static void add_endpoint(EDataFlow flow, const struct ks_filter *filter, ULONG pin, const struct ks_filter *host, ULONG host_pin)
{
    ULONG64 id = connector_id(filter->path, pin);
    struct ks_endpoint *endpoint = NULL, *grown;
    UINT i;

    for (i = 0; i < endpoint_total && !endpoint; i++)
    {
        if (endpoints[i].flow == flow && endpoints[i].id == id)
            endpoint = &endpoints[i];
    }
    if (!endpoint)
    {
        if (!(grown = realloc(endpoints, (endpoint_total + 1) * sizeof(*endpoints))))
            return;
        endpoints = grown;
        endpoint = &endpoints[endpoint_total++];
        ZeroMemory(endpoint, sizeof(*endpoint));
        endpoint->flow = flow;
        endpoint->id = id;
    }
    replace_path(&endpoint->connector_path, filter->path);
    endpoint->connector_pin = pin;
    replace_path(&endpoint->wave_path, host ? host->path : NULL);
    endpoint->wave_pin = host_pin;
    endpoint->found = endpoint->connector_path && (endpoint->wave_path || !host);
    if (endpoint->found)
        endpoint->state = host ? jack_state(filter->handle, pin) : DEVICE_STATE_UNPLUGGED;
}

static UINT load_filters(struct ks_filter **result)
{
    BYTE buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + 512 * sizeof(WCHAR)];
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buffer;
    SP_DEVICE_INTERFACE_DATA iface;
    struct ks_filter *filters = NULL, *grown;
    UINT count = 0;
    HDEVINFO set;
    DWORD i;

    *result = NULL;
    set = SetupDiGetClassDevsW(&audio_category, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    iface.cbSize = sizeof(iface);
    for (i = 0; SetupDiEnumDeviceInterfaces(set, NULL, &audio_category, i, &iface); i++)
    {
        detail->cbSize = sizeof(*detail);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, sizeof(buffer), NULL, NULL))
        {
            WARN("Interface %lu has no path, error %lu\n", i, GetLastError());
            continue;
        }
        if (!(grown = realloc(filters, (count + 1) * sizeof(*filters))))
            break;
        filters = grown;
        if (load_filter(&filters[count], detail->DevicePath))
            count++;
    }
    SetupDiDestroyDeviceInfoList(set);
    *result = filters;
    return count;
}

/* This asks no device */
static WCHAR *list_interfaces(ULONG *length)
{
    CONFIGRET result;
    WCHAR *list;

    do
    {
        if (CM_Get_Device_Interface_List_SizeW(length, (GUID *)&audio_category, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS ||
            !(list = malloc(*length * sizeof(*list))))
            return NULL;
        result = CM_Get_Device_Interface_ListW((GUID *)&audio_category, NULL, list, *length, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (result == CR_SUCCESS)
            return list;
        free(list);
    } while (result == CR_BUFFER_SMALL);
    return NULL;
}

/* TRUE when a device came or went after the last look at the devices */
BOOL ks_interfaces_changed(void)
{
    ULONG length = 0;
    WCHAR *list = list_interfaces(&length);
    BOOL changed;

    EnterCriticalSection(&ks_lock);
    changed = !list || !known_interfaces || length != known_length || memcmp(list, known_interfaces, length * sizeof(*list));
    LeaveCriticalSection(&ks_lock);
    free(list);
    return changed;
}

/* The endpoints are the connectors that no other filter continues, with the host pin that the stream starts or ends at */
void ks_refresh_endpoints(void)
{
    struct ks_filter *filters, *host;
    ULONG pin, host_pin;
    EDataFlow flow;
    UINT count, i;

    EnterCriticalSection(&ks_lock);
    /* First the list, so that a device that comes during the look is found by the next one */
    free(known_interfaces);
    known_interfaces = list_interfaces(&known_length);
    for (i = 0; i < endpoint_total; i++)
        endpoints[i].found = FALSE;
    count = load_filters(&filters);
    for (i = 0; i < count; i++)
    {
        for (pin = 0; pin < filters[i].pin_count; pin++)
        {
            if (filters[i].pins[pin].peer_path || (filters[i].pins[pin].communication != KSPIN_COMMUNICATION_NONE &&
                                                   filters[i].pins[pin].communication != KSPIN_COMMUNICATION_BRIDGE))
                continue;
            flow = filters[i].pins[pin].flow == KSPIN_DATAFLOW_OUT ? eRender : eCapture;
            /* TODO: list connectors without a way to a host pin as not present */
            if (trace_connector(filters, count, &filters[i], pin, flow, &host, &host_pin))
                add_endpoint(flow, &filters[i], pin, host, host_pin);
            else if (lacks_filter(filters, count))
                add_endpoint(flow, &filters[i], pin, NULL, ~0u);
        }
    }
    for (i = 0; i < count; i++)
        free_filter(&filters[i]);
    free(filters);
    for (i = 0; i < endpoint_total; i++)
    {
        if (!endpoints[i].found)
            endpoints[i].state = DEVICE_STATE_NOTPRESENT;
    }
    LeaveCriticalSection(&ks_lock);
}

/* The caller holds the lock */
static struct ks_endpoint *get_endpoint(EDataFlow flow, DWORD index)
{
    UINT i;

    for (i = 0; i < endpoint_total; i++)
    {
        if (endpoints[i].flow == flow && !index--)
            return &endpoints[i];
    }
    return NULL;
}

UINT ks_endpoint_count(EDataFlow flow)
{
    UINT count = 0, i;

    EnterCriticalSection(&ks_lock);
    for (i = 0; i < endpoint_total; i++)
        count += endpoints[i].flow == flow;
    LeaveCriticalSection(&ks_lock);
    return count;
}

static BOOL find_id(EDataFlow flow, ULONG64 id, DWORD *index)
{
    BOOL found = FALSE;
    DWORD position = 0;
    UINT i;

    EnterCriticalSection(&ks_lock);
    for (i = 0; i < endpoint_total && !found; i++)
    {
        if (endpoints[i].flow != flow)
            continue;
        if ((found = endpoints[i].id == id))
            *index = position;
        position++;
    }
    LeaveCriticalSection(&ks_lock);
    return found;
}

BOOL ks_find_endpoint(EDataFlow flow, const char *id, DWORD *index)
{
    ULONG64 value;
    char *end;

    if (strlen(id) != 16)
        return FALSE;
    value = _strtoui64(id, &end, 16);
    if (*end)
        return FALSE;
    if (find_id(flow, value, index))
        return TRUE;
    /* A name from the registry, in a process that has not looked at the devices yet */
    ks_refresh_endpoints();
    return find_id(flow, value, index);
}

BOOL ks_endpoint_id(EDataFlow flow, DWORD index, char *id, size_t size)
{
    struct ks_endpoint *endpoint;
    BOOL found;

    EnterCriticalSection(&ks_lock);
    if ((found = (endpoint = get_endpoint(flow, index)) != NULL))
        snprintf(id, size, "%08x%08x", (UINT)(endpoint->id >> 32), (UINT)endpoint->id);
    LeaveCriticalSection(&ks_lock);
    return found;
}

DWORD ks_endpoint_state(EDataFlow flow, DWORD index)
{
    struct ks_endpoint *endpoint;
    DWORD state;

    EnterCriticalSection(&ks_lock);
    endpoint = get_endpoint(flow, index);
    state = endpoint ? endpoint->state : DEVICE_STATE_NOTPRESENT;
    LeaveCriticalSection(&ks_lock);
    return state;
}

WCHAR *ks_wave_filter(EDataFlow flow, DWORD index, ULONG *pin)
{
    struct ks_endpoint *endpoint;
    WCHAR *path = NULL;

    EnterCriticalSection(&ks_lock);
    if ((endpoint = get_endpoint(flow, index)))
    {
        path = endpoint->wave_path ? wcsdup(endpoint->wave_path) : NULL;
        *pin = endpoint->wave_pin;
    }
    LeaveCriticalSection(&ks_lock);
    return path;
}

WCHAR *ks_connector_filter(EDataFlow flow, DWORD index, ULONG *pin)
{
    struct ks_endpoint *endpoint;
    WCHAR *path = NULL;

    EnterCriticalSection(&ks_lock);
    if ((endpoint = get_endpoint(flow, index)))
    {
        path = wcsdup(endpoint->connector_path);
        *pin = endpoint->connector_pin;
    }
    LeaveCriticalSection(&ks_lock);
    return path;
}

/* The name of the device that the endpoint belongs to */
BOOL ks_endpoint_name(EDataFlow flow, DWORD index, WCHAR *name, UINT length)
{
    SP_DEVICE_INTERFACE_DATA iface;
    SP_DEVINFO_DATA device;
    BOOL found = FALSE;
    HDEVINFO set;
    WCHAR *path;
    ULONG pin;

    if (!length || (!(path = ks_wave_filter(flow, index, &pin)) && !(path = ks_connector_filter(flow, index, &pin))))
        return FALSE;
    name[0] = 0;
    if ((set = SetupDiCreateDeviceInfoList(NULL, NULL)) == INVALID_HANDLE_VALUE)
    {
        free(path);
        return FALSE;
    }
    iface.cbSize = sizeof(iface);
    device.cbSize = sizeof(device);
    if (SetupDiOpenDeviceInterfaceW(set, path, 0, &iface))
    {
        if (SetupDiGetDeviceInterfaceDetailW(set, &iface, NULL, 0, NULL, &device) || GetLastError() == ERROR_INSUFFICIENT_BUFFER)
            found = SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_FRIENDLYNAME, NULL, (BYTE *)name, length * sizeof(WCHAR), NULL) ||
                    SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_DEVICEDESC, NULL, (BYTE *)name, length * sizeof(WCHAR), NULL);
    }
    SetupDiDestroyDeviceInfoList(set);
    free(path);
    return found && name[0];
}

static KSMULTIPLE_ITEM *load_ranges(EDataFlow flow, DWORD index)
{
    KSMULTIPLE_ITEM *items;
    HANDLE filter;
    WCHAR *path;
    ULONG pin;

    if (!(path = ks_wave_filter(flow, index, &pin)))
        return NULL;
    filter = ks_open_filter(path);
    free(path);
    if (filter == INVALID_HANDLE_VALUE)
        return NULL;
    items = get_pin_items(filter, &pin_set, KSPROPERTY_PIN_DATARANGES, pin, sizeof(KSDATARANGE));
    CloseHandle(filter);
    return items;
}

static BOOL ranges_admit(const KSMULTIPLE_ITEM *items, const GUID *subtype, ULONG channels, ULONG bits, ULONG rate)
{
    const KSDATARANGE *range = NULL;
    const KSDATARANGE_AUDIO *wave;
    ULONG left = items->Count;

    while ((range = next_range(items, range, &left)))
    {
        if ((wave = wave_range(range)) && (IsEqualGUID(&range->SubFormat, subtype) || is_wildcard(&range->SubFormat)) &&
            channels <= wave->MaximumChannels && bits >= wave->MinimumBitsPerSample && bits <= wave->MaximumBitsPerSample &&
            rate >= wave->MinimumSampleFrequency && rate <= wave->MaximumSampleFrequency)
            return TRUE;
    }
    return FALSE;
}

static void fill_pcm_format(WAVEFORMATEXTENSIBLE *format, ULONG channels, ULONG bits, ULONG rate)
{
    ZeroMemory(format, sizeof(*format));
    format->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format->Format.nChannels = (WORD)channels;
    format->Format.nSamplesPerSec = rate;
    format->Format.wBitsPerSample = (WORD)((bits + 7) & ~7);
    format->Format.nBlockAlign = (WORD)(channels * format->Format.wBitsPerSample / 8);
    format->Format.nAvgBytesPerSec = rate * format->Format.nBlockAlign;
    format->Format.cbSize = sizeof(*format) - sizeof(format->Format);
    format->Samples.wValidBitsPerSample = (WORD)bits;
    format->dwChannelMask = channels == 1 ? KSAUDIO_SPEAKER_MONO : channels == 2 ? KSAUDIO_SPEAKER_STEREO : channels == 4 ? KSAUDIO_SPEAKER_QUAD :
                            channels == 6 ? KSAUDIO_SPEAKER_5POINT1 : channels == 8 ? KSAUDIO_SPEAKER_7POINT1 : KSAUDIO_SPEAKER_DIRECTOUT;
    format->SubFormat = subtype_pcm;
}

/* Windows 11 opens capture endpoints at 44.1 kHz and render endpoints at 48 kHz when the pin admits both */
BOOL ks_default_format(EDataFlow flow, DWORD index, WAVEFORMATEXTENSIBLE *format)
{
    static const ULONG render_rates[] = {48000, 44100, 96000, 32000, 22050, 16000, 11025, 8000};
    static const ULONG capture_rates[] = {44100, 48000, 96000, 32000, 22050, 16000, 11025, 8000};
    static const ULONG widths[] = {16, 24, 32, 8};
    const ULONG *rates = flow == eCapture ? capture_rates : render_rates;
    KSMULTIPLE_ITEM *items = load_ranges(flow, index);
    const KSDATARANGE_AUDIO *wave = NULL;
    const KSDATARANGE *range = NULL;
    ULONG channels, width, rate, left;

    if (!items)
        return FALSE;
    for (channels = 2; channels; channels--)
    {
        for (width = 0; width < ARRAY_SIZE(widths); width++)
        {
            for (rate = 0; rate < ARRAY_SIZE(render_rates); rate++)
            {
                if (!ranges_admit(items, &subtype_pcm, channels, widths[width], rates[rate]))
                    continue;
                fill_pcm_format(format, channels, widths[width], rates[rate]);
                free(items);
                return TRUE;
            }
        }
    }

    left = items->Count;
    while (!wave && (range = next_range(items, range, &left)))
        wave = wave_range(range);
    if (wave && wave->MaximumChannels)
        fill_pcm_format(format, wave->MaximumChannels == ~0u ? 2 : wave->MaximumChannels, wave->MaximumBitsPerSample, wave->MaximumSampleFrequency);
    free(items);
    return wave && wave->MaximumChannels;
}

BOOL ks_supports_format(EDataFlow flow, DWORD index, const WAVEFORMATEX *format)
{
    const WAVEFORMATEXTENSIBLE *extensible = (const WAVEFORMATEXTENSIBLE *)format;
    KSMULTIPLE_ITEM *items;
    GUID subtype;
    BOOL ret;

    if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    {
        subtype = extensible->SubFormat;
    }
    else
    {
        /* Every format tag has an identifier that differs from that of PCM only in its first part */
        subtype = subtype_pcm;
        subtype.Data1 = format->wFormatTag;
    }
    if (!(items = load_ranges(flow, index)))
        return FALSE;
    ret = ranges_admit(items, &subtype, format->nChannels, format->wBitsPerSample, format->nSamplesPerSec);
    free(items);
    return ret;
}

/* A buffer that the client and the device share repeats; a stream of packets does not */
static ULONG choose_interface(HANDLE filter, ULONG pin)
{
    KSMULTIPLE_ITEM *items = get_pin_items(filter, &pin_set, KSPROPERTY_PIN_INTERFACES, pin, sizeof(KSPIN_INTERFACE));
    const KSPIN_INTERFACE *interfaces;
    ULONG chosen = KSINTERFACE_STANDARD_STREAMING, i;

    if (!items)
        return chosen;
    interfaces = (const KSPIN_INTERFACE *)(items + 1);
    for (i = 0; i < items->Count; i++)
    {
        if (IsEqualGUID(&interfaces[i].Set, &standard_interface) && interfaces[i].Id == KSINTERFACE_STANDARD_LOOPED_STREAMING)
            chosen = KSINTERFACE_STANDARD_LOOPED_STREAMING;
    }
    free(items);
    return chosen;
}

struct ks_connect
{
    KSPIN_CONNECT connect;
    KSDATAFORMAT format;
    WAVEFORMATEXTENSIBLE wave;
};

C_ASSERT(FIELD_OFFSET(struct ks_connect, format) == sizeof(KSPIN_CONNECT));
C_ASSERT(FIELD_OFFSET(struct ks_connect, wave) == sizeof(KSPIN_CONNECT) + sizeof(KSDATAFORMAT));

HRESULT ks_open_pin(EDataFlow flow, DWORD index, const WAVEFORMATEXTENSIBLE *format, HANDLE *pin)
{
    struct ks_connect request;
    HANDLE filter;
    ULONG pin_id;
    WCHAR *path;
    DWORD error;

    *pin = NULL;
    if (!(path = ks_wave_filter(flow, index, &pin_id)))
        return AUDCLNT_E_DEVICE_INVALIDATED;
    filter = ks_open_filter(path);
    if (filter == INVALID_HANDLE_VALUE)
    {
        WARN("Cannot open %s, error %lu\n", debugstr_w(path), GetLastError());
        free(path);
        return AUDCLNT_E_DEVICE_INVALIDATED;
    }

    ZeroMemory(&request, sizeof(request));
    request.connect.Interface.Set = standard_interface;
    request.connect.Interface.Id = choose_interface(filter, pin_id);
    request.connect.Medium.Set = standard_medium;
    request.connect.Medium.Id = KSMEDIUM_TYPE_ANYINSTANCE;
    request.connect.PinId = pin_id;
    request.connect.Priority.PriorityClass = KSPRIORITY_NORMAL;
    request.connect.Priority.PrioritySubClass = 1;
    request.format.FormatSize = sizeof(request.format) + sizeof(request.wave);
    request.format.SampleSize = format->Format.nBlockAlign;
    request.format.MajorFormat = major_audio;
    request.format.SubFormat = format->SubFormat;
    request.format.Specifier = specifier_wave;
    request.wave = *format;
    request.wave.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    request.wave.Format.cbSize = sizeof(request.wave) - sizeof(request.wave.Format);

    error = KsCreatePin(filter, &request.connect, flow == eCapture ? GENERIC_READ : GENERIC_WRITE, pin);
    if (error && IsEqualGUID(&format->SubFormat, &subtype_pcm) && format->Format.nChannels <= 2 && format->Format.wBitsPerSample <= 16)
    {
        /* Older drivers know PCM only by its old description */
        request.format.FormatSize = sizeof(request.format) + sizeof(request.wave.Format);
        request.wave.Format.wFormatTag = WAVE_FORMAT_PCM;
        request.wave.Format.cbSize = 0;
        error = KsCreatePin(filter, &request.connect, flow == eCapture ? GENERIC_READ : GENERIC_WRITE, pin);
    }
    CloseHandle(filter);
    if (error)
    {
        WARN("Pin %lu of %s refuses a stream, error %lu\n", pin_id, debugstr_w(path), error);
        free(path);
        *pin = NULL;
        SetLastError(error);
        return error == ERROR_ACCESS_DENIED ? E_ACCESSDENIED : AUDCLNT_E_ENDPOINT_CREATE_FAILED;
    }
    free(path);
    assert(*pin && *pin != INVALID_HANDLE_VALUE);
    return S_OK;
}

BOOL ks_set_pin_state(HANDLE pin, KSSTATE state)
{
    KSPROPERTY request;

    request.Set = connection_set;
    request.Id = KSPROPERTY_CONNECTION_STATE;
    request.Flags = KSPROPERTY_TYPE_SET;
    return ks_ioctl(pin, IOCTL_KS_PROPERTY, &request, sizeof(request), &state, sizeof(state), NULL);
}

BOOL ks_pin_position(HANDLE pin, KSAUDIO_POSITION *position)
{
    KSPROPERTY request;

    request.Set = audio_set;
    request.Id = KSPROPERTY_AUDIO_POSITION;
    request.Flags = KSPROPERTY_TYPE_GET;
    return get_property(pin, &request, sizeof(request), position, sizeof(*position));
}
