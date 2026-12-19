/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An output without its streaming filter, as HDMI without a monitor, stays in the list as unplugged
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_LEAN_AND_MEAN
#include <stddef.h>

static unsigned short *copy_text(const unsigned short *text);
static int lower_letter(int letter);
static int print_pin(unsigned short *text, size_t size, const unsigned short *format, unsigned int pin);

#define wcsdup copy_text
#define towlower lower_letter
#define swprintf print_pin
#define wcsicmp _wcsicmp
#define _strtoui64 strtoull
#include "dll/win32/mmdevapi/ksdevice.c"
#undef swprintf

#define TOPOLOGY 1
#define WAVE 2
#define EVENT 0x77

static int checks, failures, open_handles, opened_files;
static BOOL wave_present, monitor;
static DWORD last_error;
static const WCHAR topology_path[] = L"\\\\?\\hdaudio#gpu#{audio}\\ehdmiouttopo", wave_path[] = L"\\\\?\\hdaudio#gpu#{audio}\\ehdmioutwave";
static const WCHAR topology_link[] = L"\\??\\hdaudio#gpu#{audio}\\eHDMIOutTopo", wave_link[] = L"\\??\\hdaudio#gpu#{audio}\\eHDMIOutWave";

#define CHECK(condition) do { checks++; if (!(condition)) { failures++; printf("%d: %s\n", __LINE__, #condition); } } while (0)

static unsigned short *copy_text(const unsigned short *text)
{
    size_t size = (wcslen(text) + 1) * sizeof(*text);
    unsigned short *copy = malloc(size);

    return copy ? memcpy(copy, text, size) : NULL;
}

static int lower_letter(int letter)
{
    return letter >= 'A' && letter <= 'Z' ? letter + 32 : letter;
}

static int print_pin(unsigned short *text, size_t size, const unsigned short *format, unsigned int pin)
{
    text[0] = '#';
    text[1] = (unsigned short)('0' + pin);
    text[2] = 0;
    return 2;
}

void WINAPI EnterCriticalSection(CRITICAL_SECTION *section) {}
void WINAPI LeaveCriticalSection(CRITICAL_SECTION *section) {}
DWORD WINAPI GetLastError(void) { return last_error; }
void WINAPI SetLastError(DWORD error) { last_error = error; }

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL state, LPCWSTR name)
{
    open_handles++;
    return (HANDLE)EVENT;
}

HANDLE WINAPI CreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES attributes, DWORD creation, DWORD flags, HANDLE template)
{
    open_handles++;
    opened_files++;
    return (HANDLE)(ULONG_PTR)(!_wcsicmp(path, topology_path) ? TOPOLOGY : WAVE);
}

BOOL WINAPI CloseHandle(HANDLE handle)
{
    open_handles--;
    return TRUE;
}

static ULONG interface_list(WCHAR *list)
{
    const WCHAR *paths[2] = { topology_path, wave_path };
    ULONG length = 0, i;

    for (i = 0; i < (wave_present ? 2u : 1u); i++)
    {
        if (list)
            wcscpy(list + length, paths[i]);
        length += (ULONG)wcslen(paths[i]) + 1;
    }
    if (list)
        list[length] = 0;
    return length + 1;
}

CONFIGRET WINAPI CM_Get_Device_Interface_List_SizeW(PULONG length, LPGUID class, DEVINSTID_W device, ULONG flags)
{
    *length = interface_list(NULL);
    return CR_SUCCESS;
}

CONFIGRET WINAPI CM_Get_Device_Interface_ListW(LPGUID class, DEVINSTID_W device, PZZWSTR list, ULONG length, ULONG flags)
{
    if (length < interface_list(NULL))
        return CR_BUFFER_SMALL;
    interface_list(list);
    return CR_SUCCESS;
}

HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *class, PCWSTR enumerator, HWND parent, DWORD flags)
{
    return (HDEVINFO)1;
}

BOOL WINAPI SetupDiEnumDeviceInterfaces(HDEVINFO set, PSP_DEVINFO_DATA device, const GUID *class, DWORD index, PSP_DEVICE_INTERFACE_DATA iface)
{
    iface->Reserved = index;
    return index < (wave_present ? 2 : 1);
}

BOOL WINAPI SetupDiGetDeviceInterfaceDetailW(HDEVINFO set, PSP_DEVICE_INTERFACE_DATA iface, PSP_DEVICE_INTERFACE_DETAIL_DATA_W detail, DWORD size,
                                             PDWORD needed, PSP_DEVINFO_DATA device)
{
    wcscpy(detail->DevicePath, iface->Reserved ? wave_path : topology_path);
    return TRUE;
}

BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO set)
{
    return TRUE;
}

static BOOL give(const void *value, DWORD value_size, void *output, DWORD size, DWORD *returned)
{
    *returned = value_size;
    if (size < value_size)
    {
        last_error = ERROR_MORE_DATA;
        return FALSE;
    }
    memcpy(output, value, value_size);
    return TRUE;
}

/* Wave: pin 0 streams, pin 1 leads to the topology. Topology: pin 0 comes from the wave filter, pin 1 is the connector */
BOOL WINAPI DeviceIoControl(HANDLE device, DWORD code, LPVOID input, DWORD input_size, LPVOID output, DWORD size, LPDWORD returned,
                            LPOVERLAPPED overlapped)
{
    const KSP_PIN *request = input;
    const BOOL topology = (ULONG_PTR)device == TOPOLOGY;
    struct { KSMULTIPLE_ITEM header; KSDATARANGE_AUDIO range; } ranges;
    struct { KSMULTIPLE_ITEM header; KSTOPOLOGY_CONNECTION link; } links;
    struct { KSMULTIPLE_ITEM header; KSJACK_DESCRIPTION jack; } jacks;
    union { KSPIN_PHYSICALCONNECTION connection; BYTE space[256]; } physical;
    ULONG number;

    if (code != IOCTL_KS_PROPERTY)
        abort();
    if (IsEqualGUID(&request->Property.Set, &topology_set) && request->Property.Id == KSPROPERTY_TOPOLOGY_CONNECTIONS)
    {
        memset(&links, 0, sizeof(links));
        links.header.Size = sizeof(links);
        links.header.Count = 1;
        links.link.FromNode = links.link.ToNode = KSFILTER_NODE;
        links.link.ToNodePin = 1;
        return give(&links, sizeof(links), output, size, returned);
    }
    if (IsEqualGUID(&request->Property.Set, &pin_set) && request->Property.Id == KSPROPERTY_PIN_CTYPES)
    {
        number = 2;
        return give(&number, sizeof(number), output, size, returned);
    }
    if (IsEqualGUID(&request->Property.Set, &pin_set) && request->Property.Id == KSPROPERTY_PIN_DATAFLOW)
    {
        number = request->PinId ? KSPIN_DATAFLOW_OUT : KSPIN_DATAFLOW_IN;
        return give(&number, sizeof(number), output, size, returned);
    }
    if (IsEqualGUID(&request->Property.Set, &pin_set) && request->Property.Id == KSPROPERTY_PIN_COMMUNICATION)
    {
        number = !topology && !request->PinId ? KSPIN_COMMUNICATION_SINK : KSPIN_COMMUNICATION_NONE;
        return give(&number, sizeof(number), output, size, returned);
    }
    if (IsEqualGUID(&request->Property.Set, &pin_set) && request->Property.Id == KSPROPERTY_PIN_PHYSICALCONNECTION && request->PinId != (ULONG)topology)
    {
        memset(&physical, 0, sizeof(physical));
        physical.connection.Pin = topology ? 1 : 0;
        wcscpy(physical.connection.SymbolicLinkName, topology ? wave_link : topology_link);
        physical.connection.Size = (ULONG)(offsetof(KSPIN_PHYSICALCONNECTION, SymbolicLinkName) +
                                           (wcslen(physical.connection.SymbolicLinkName) + 1) * sizeof(WCHAR));
        return give(&physical, physical.connection.Size, output, size, returned);
    }
    if (IsEqualGUID(&request->Property.Set, &pin_set) && request->Property.Id == KSPROPERTY_PIN_DATARANGES)
    {
        memset(&ranges, 0, sizeof(ranges));
        ranges.header.Size = sizeof(ranges);
        ranges.header.Count = 1;
        ranges.range.DataRange.FormatSize = sizeof(ranges.range);
        ranges.range.DataRange.MajorFormat = major_audio;
        ranges.range.DataRange.SubFormat = subtype_pcm;
        ranges.range.DataRange.Specifier = specifier_wave;
        return give(&ranges, sizeof(ranges), output, size, returned);
    }
    if (IsEqualGUID(&request->Property.Set, &jack_set) && topology)
    {
        memset(&jacks, 0, sizeof(jacks));
        jacks.header.Size = sizeof(jacks);
        jacks.header.Count = 1;
        jacks.jack.IsConnected = monitor;
        return give(&jacks, sizeof(jacks), output, size, returned);
    }
    last_error = ERROR_NOT_FOUND;
    *returned = 0;
    return FALSE;
}

static void expect(DWORD state, BOOL streams, const char *first_id)
{
    char id[KS_DEVICE_NAME_SIZE] = "";
    WCHAR *path;
    ULONG pin;
    int opened;

    ks_refresh_endpoints();
    opened = opened_files;
    CHECK(!ks_interfaces_changed() && opened_files == opened);
    CHECK(open_handles == 0);
    CHECK(ks_endpoint_count(eRender) == 1 && ks_endpoint_count(eCapture) == 0);
    CHECK(ks_endpoint_state(eRender, 0) == state);
    CHECK(ks_endpoint_id(eRender, 0, id, sizeof(id)) && (!first_id[0] || !strcmp(id, first_id)));
    path = ks_connector_filter(eRender, 0, &pin);
    CHECK(path && !wcscmp(path, topology_path) && pin == 1);
    free(path);
    path = ks_wave_filter(eRender, 0, &pin);
    CHECK(streams ? path && !wcscmp(path, wave_path) && pin == 0 : !path);
    free(path);
}

int main(void)
{
    char id[KS_DEVICE_NAME_SIZE] = "";

    expect(DEVICE_STATE_UNPLUGGED, FALSE, id);
    ks_endpoint_id(eRender, 0, id, sizeof(id));
    wave_present = monitor = TRUE;
    CHECK(ks_interfaces_changed());
    expect(DEVICE_STATE_ACTIVE, TRUE, id);
    monitor = FALSE;
    expect(DEVICE_STATE_UNPLUGGED, TRUE, id);
    wave_present = FALSE;
    CHECK(ks_interfaces_changed());
    expect(DEVICE_STATE_UNPLUGGED, FALSE, id);
    /* The jack may tell of the monitor before the filter arrives */
    monitor = TRUE;
    expect(DEVICE_STATE_UNPLUGGED, FALSE, id);
    wave_present = TRUE;
    expect(DEVICE_STATE_ACTIVE, TRUE, id);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
