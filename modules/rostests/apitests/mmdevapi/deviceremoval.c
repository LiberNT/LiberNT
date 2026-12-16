/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Removing and restarting the audio adapter while the audio stack and a client hold it
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */
#define COBJMACROS
#include <apitest.h>
#include <audioclient.h>
#include <devicetopology.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <mmsystem.h>
#include <ks.h>
#include <ksmedia.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static const PROPERTYKEY DeviceFormatKey =
    {{0xf19f064d, 0x082c, 0x4e27, {0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c}}, 0};
static const PROPERTYKEY OemFormatKey =
    {{0xe4870e26, 0x3cc5, 0x4cd2, {0xba, 0x46, 0xca, 0x0a, 0x9a, 0x70, 0xed, 0x04}}, 3};
static const GUID TopologyCategory = { STATIC_KSCATEGORY_TOPOLOGY };

static BOOL find_adapter(DEVINST *adapter, WCHAR *id, ULONG id_size)
{
    BYTE buffer[sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) + MAX_PATH * sizeof(WCHAR)];
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buffer;
    SP_DEVICE_INTERFACE_DATA iface;
    SP_DEVINFO_DATA info;
    HDEVINFO set;
    BOOL found;

    set = SetupDiGetClassDevsW(&TopologyCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return FALSE;
    iface.cbSize = sizeof(iface);
    info.cbSize = sizeof(info);
    detail->cbSize = sizeof(*detail);
    found = SetupDiEnumDeviceInterfaces(set, NULL, &TopologyCategory, 0, &iface) &&
            SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, sizeof(buffer), NULL, &info);
    SetupDiDestroyDeviceInfoList(set);
    if (found)
    {
        *adapter = info.DevInst;
        found = CM_Get_Device_IDW(info.DevInst, id, id_size, 0) == CR_SUCCESS;
    }
    return found;
}

static IAudioEndpointVolume *activate_volume(IMMDeviceEnumerator *enumerator)
{
    IAudioEndpointVolume *volume = NULL;
    IMMDevice *device;

    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device)))
        return NULL;
    if (FAILED(IMMDevice_Activate(device, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&volume)))
        volume = NULL;
    IMMDevice_Release(device);
    return volume;
}

struct state_watch
{
    IMMNotificationClient IMMNotificationClient_iface;
    WCHAR id[MAX_PATH];
    DWORD expected;
    HANDLE event;
};

static struct state_watch *impl_from_IMMNotificationClient(IMMNotificationClient *iface)
{
    return CONTAINING_RECORD(iface, struct state_watch, IMMNotificationClient_iface);
}

static HRESULT WINAPI watch_QueryInterface(IMMNotificationClient *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IMMNotificationClient))
    {
        *out = iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI watch_AddRef(IMMNotificationClient *iface)
{
    return 2;
}

static ULONG WINAPI watch_Release(IMMNotificationClient *iface)
{
    return 1;
}

static HRESULT WINAPI watch_OnDeviceStateChanged(IMMNotificationClient *iface, const WCHAR *id, DWORD state)
{
    struct state_watch *watch = impl_from_IMMNotificationClient(iface);

    if (!wcscmp(id, watch->id) && state == watch->expected)
        SetEvent(watch->event);
    return S_OK;
}

static HRESULT WINAPI watch_OnDeviceAdded(IMMNotificationClient *iface, const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDeviceRemoved(IMMNotificationClient *iface, const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnDefaultDeviceChanged(IMMNotificationClient *iface, EDataFlow flow, ERole role,
                                                   const WCHAR *id)
{
    return S_OK;
}

static HRESULT WINAPI watch_OnPropertyValueChanged(IMMNotificationClient *iface, const WCHAR *id,
                                                   const PROPERTYKEY key)
{
    return S_OK;
}

static const IMMNotificationClientVtbl watch_vtbl =
{
    watch_QueryInterface,
    watch_AddRef,
    watch_Release,
    watch_OnDeviceStateChanged,
    watch_OnDeviceAdded,
    watch_OnDeviceRemoved,
    watch_OnDefaultDeviceChanged,
    watch_OnPropertyValueChanged,
};

static void check_endpoint_state(IMMDeviceEnumerator *enumerator, struct state_watch *watch, DWORD expected,
                                 const char *when)
{
    IMMDevice *device;
    DWORD state = 0;
    HRESULT hr;

    ok(WaitForSingleObject(watch->event, 5000) == WAIT_OBJECT_0, "no state %#lx notified %s\n", expected, when);
    hr = IMMDeviceEnumerator_GetDevice(enumerator, watch->id, &device);
    ok(hr == S_OK, "GetDevice %s %#lx\n", when, hr);
    if (FAILED(hr))
        return;
    hr = IMMDevice_GetState(device, &state);
    ok(hr == S_OK, "GetState %s %#lx\n", when, hr);
    ok(state == expected, "state %s %#lx, expected %#lx\n", when, state, expected);
    IMMDevice_Release(device);
}

static void open_wave_out(void)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, 48000, 48000 * 4, 4, 16, 0 };
    HWAVEOUT wave;
    MMRESULT mr;

    mr = waveOutOpen(&wave, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
    ok(mr == MMSYSERR_NOERROR, "waveOutOpen %u\n", mr);
    if (mr == MMSYSERR_NOERROR)
        ok(waveOutClose(wave) == MMSYSERR_NOERROR, "waveOutClose failed\n");
}

START_TEST(deviceremoval)
{
    IAudioEndpointVolume *held, *volume = NULL;
    IMMDeviceEnumerator *enumerator;
    PNP_VETO_TYPE veto = PNP_VetoTypeUnknown;
    WCHAR id[MAX_DEVICE_ID_LEN], name[MAX_PATH];
    ULONG status = 0, problem = 0, i;
    struct state_watch watch;
    IMMDevice *endpoint;
    WCHAR *endpoint_id;
    DEVINST adapter;
    CONFIGRET cr;
    float level;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance %#lx\n", hr);
    if (FAILED(hr))
        return;

    held = activate_volume(enumerator);
    if (!held || !find_adapter(&adapter, id, ARRAYSIZE(id)))
    {
        skip("No render endpoint on a KS topology filter\n");
        if (held)
            IAudioEndpointVolume_Release(held);
        IMMDeviceEnumerator_Release(enumerator);
        return;
    }
    trace("adapter %ls\n", id);
    watch.IMMNotificationClient_iface.lpVtbl = &watch_vtbl;
    watch.event = CreateEventW(NULL, FALSE, FALSE, NULL);
    watch.id[0] = 0;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &endpoint);
    ok(hr == S_OK, "GetDefaultAudioEndpoint %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IMMDevice_GetId(endpoint, &endpoint_id);
        ok(hr == S_OK, "GetId %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            lstrcpynW(watch.id, endpoint_id, ARRAYSIZE(watch.id));
            CoTaskMemFree(endpoint_id);
        }
        IMMDevice_Release(endpoint);
    }
    watch.expected = DEVICE_STATE_NOTPRESENT;
    hr = IMMDeviceEnumerator_RegisterEndpointNotificationCallback(enumerator, &watch.IMMNotificationClient_iface);
    ok(hr == S_OK, "RegisterEndpointNotificationCallback %#lx\n", hr);
    hr = IAudioEndpointVolume_GetMasterVolumeLevelScalar(held, &level);
    ok(hr == S_OK, "GetMasterVolumeLevelScalar before removal %#lx\n", hr);
    open_wave_out();

    name[0] = 0;
    cr = CM_Query_And_Remove_SubTreeW(adapter, &veto, name, ARRAYSIZE(name), CM_REMOVE_NO_RESTART);
    if (cr == CR_ACCESS_DENIED)
    {
        skip("Removing a device needs administrator rights\n");
        IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(enumerator, &watch.IMMNotificationClient_iface);
        CloseHandle(watch.event);
        IAudioEndpointVolume_Release(held);
        IMMDeviceEnumerator_Release(enumerator);
        return;
    }
    ok(cr == CR_SUCCESS, "CM_Query_And_Remove_SubTreeW %lu, veto %d %ls\n", cr, veto, name);
    ok(veto == PNP_VetoTypeUnknown, "veto %d %ls\n", veto, name);
    check_endpoint_state(enumerator, &watch, DEVICE_STATE_NOTPRESENT, "after the removal");
    watch.expected = DEVICE_STATE_ACTIVE;

    cr = CM_Setup_DevNode(adapter, CM_SETUP_DEVNODE_READY);
    ok(cr == CR_SUCCESS, "CM_Setup_DevNode %lu\n", cr);
    cr = CM_Get_DevNode_Status(&status, &problem, adapter, 0);
    ok(cr == CR_SUCCESS, "CM_Get_DevNode_Status %lu\n", cr);
    ok(status & DN_STARTED, "adapter not started: status %#lx problem %lu\n", status, problem);
    check_endpoint_state(enumerator, &watch, DEVICE_STATE_ACTIVE, "after the restart");

    for (i = 0; i < 100 && !volume; i++)
    {
        if (!(volume = activate_volume(enumerator)))
            Sleep(100);
    }
    ok(volume != NULL, "no render endpoint volume after the restart\n");
    if (volume)
    {
        hr = IAudioEndpointVolume_GetMasterVolumeLevelScalar(volume, &level);
        ok(hr == S_OK, "GetMasterVolumeLevelScalar after the restart %#lx\n", hr);
        IAudioEndpointVolume_Release(volume);
    }
    open_wave_out();

    hr = IAudioEndpointVolume_GetMasterVolumeLevelScalar(held, &level);
    ok(hr == S_OK, "GetMasterVolumeLevelScalar on the volume held across the restart %#lx\n", hr);

    hr = IMMDeviceEnumerator_UnregisterEndpointNotificationCallback(enumerator, &watch.IMMNotificationClient_iface);
    ok(hr == S_OK, "UnregisterEndpointNotificationCallback %#lx\n", hr);
    CloseHandle(watch.event);
    IAudioEndpointVolume_Release(held);
    IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}

/* The filter whose bridge pin the endpoint stands for, as a device interface path */
static BOOL get_filter_path(IMMDevice *endpoint, WCHAR *path, ULONG length)
{
    IDeviceTopology *topology;
    IConnector *connector;
    WCHAR *id = NULL;
    BOOL found = FALSE;

    if (FAILED(IMMDevice_Activate(endpoint, &IID_IDeviceTopology, CLSCTX_ALL, NULL, (void **)&topology)))
        return FALSE;
    if (SUCCEEDED(IDeviceTopology_GetConnector(topology, 0, &connector)))
    {
        if (SUCCEEDED(IConnector_GetDeviceIdConnectedTo(connector, &id)) && !wcsncmp(id, L"{2}.", 4))
        {
            lstrcpynW(path, id + 4, length);
            found = TRUE;
        }
        CoTaskMemFree(id);
        IConnector_Release(connector);
    }
    IDeviceTopology_Release(topology);
    return found;
}

static HKEY open_interface_key(const WCHAR *path)
{
    SP_DEVICE_INTERFACE_DATA iface = { sizeof(iface) };
    HKEY key = INVALID_HANDLE_VALUE;
    HDEVINFO set;

    set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (set == INVALID_HANDLE_VALUE)
        return key;
    if (SetupDiOpenDeviceInterfaceW(set, path, 0, &iface))
    {
        key = SetupDiOpenDeviceInterfaceRegKey(set, &iface, 0, KEY_READ | KEY_WRITE | DELETE);
        if (key == INVALID_HANDLE_VALUE)
        {
            trace("open %ls: error %#lx\n", path, GetLastError());
            key = SetupDiCreateDeviceInterfaceRegKeyW(set, &iface, 0, KEY_READ | KEY_WRITE | DELETE, NULL, NULL);
            if (key == INVALID_HANDLE_VALUE)
                trace("create: error %#lx\n", GetLastError());
        }
    }
    else
    {
        trace("no interface %ls: error %#lx\n", path, GetLastError());
    }
    SetupDiDestroyDeviceInfoList(set);
    return key;
}

/* What an INF writes with HKR,"EP\\0",{...},3: the variant type, the size and the format */
static LONG set_oem_format(HKEY key, const WCHAR *association, ULONG rate, WORD bits)
{
    struct { ULONG vt, size; WAVEFORMATEXTENSIBLE format; } value = { VT_BLOB, sizeof(value.format) };
    HKEY endpoint;
    LONG error;

    value.format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    value.format.Format.nChannels = 2;
    value.format.Format.nSamplesPerSec = rate;
    value.format.Format.wBitsPerSample = bits;
    value.format.Format.nBlockAlign = 2 * bits / 8;
    value.format.Format.nAvgBytesPerSec = rate * value.format.Format.nBlockAlign;
    value.format.Format.cbSize = sizeof(value.format) - sizeof(value.format.Format);
    value.format.Samples.wValidBitsPerSample = bits;
    value.format.dwChannelMask = KSAUDIO_SPEAKER_STEREO;
    value.format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;

    error = RegCreateKeyExW(key, L"EP\\0", 0, NULL, 0, KEY_READ | KEY_WRITE | DELETE, NULL, &endpoint, NULL);
    if (error)
        return error;
    error = RegSetValueExW(endpoint, L"{1DA5D803-D492-4EDD-8C23-E0C0FFEE7F0E},2", 0, REG_SZ, (const BYTE *)association,
                           (lstrlenW(association) + 1) * sizeof(WCHAR));
    if (!error)
        error = RegSetValueExW(endpoint, L"{E4870E26-3CC5-4CD2-BA46-CA0A9A70ED04},3", 0, REG_BINARY,
                               (const BYTE *)&value, sizeof(value));
    RegCloseKey(endpoint);
    return error;
}

static ULONG stored_rate(IMMDevice *endpoint, const PROPERTYKEY *key, WORD *bits)
{
    IPropertyStore *store;
    PROPVARIANT value;
    ULONG rate = 0;

    *bits = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(endpoint, STGM_READ, &store)))
        return 0;
    PropVariantInit(&value);
    if (SUCCEEDED(IPropertyStore_GetValue(store, key, &value)) && value.vt == VT_BLOB &&
        value.blob.cbSize >= sizeof(PCMWAVEFORMAT))
    {
        rate = ((WAVEFORMATEX *)value.blob.pBlobData)->nSamplesPerSec;
        *bits = ((WAVEFORMATEX *)value.blob.pBlobData)->wBitsPerSample;
    }
    PropVariantClear(&value);
    IPropertyStore_Release(store);
    return rate;
}

/* LiberNT stores the first format it sees, which then wins over the driver's default as a user's choice does */
static void exchange_device_format(IMMDeviceEnumerator *enumerator, const WCHAR *id, const PROPVARIANT *format, PROPVARIANT *old)
{
    IPropertyStore *store;
    IMMDevice *endpoint;
    HRESULT hr;

    if (!is_reactos())
        return;
    hr = IMMDeviceEnumerator_GetDevice(enumerator, id, &endpoint);
    ok(hr == S_OK, "GetDevice %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMMDevice_OpenPropertyStore(endpoint, STGM_READWRITE, &store);
    ok(hr == S_OK, "OpenPropertyStore %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        if (old)
        {
            hr = IPropertyStore_GetValue(store, &DeviceFormatKey, old);
            ok(hr == S_OK, "GetValue %#lx\n", hr);
        }
        hr = IPropertyStore_SetValue(store, &DeviceFormatKey, format);
        ok(hr == S_OK, "SetValue %#lx\n", hr);
        IPropertyStore_Release(store);
    }
    IMMDevice_Release(endpoint);
}

static ULONG report_formats(IMMDeviceEnumerator *enumerator, const WCHAR *id, const char *when)
{
    WORD device_bits, oem_bits;
    ULONG device_rate, oem_rate, rate = 0;
    WAVEFORMATEX *mix;
    IAudioClient *client;
    IMMDevice *endpoint;

    if (FAILED(IMMDeviceEnumerator_GetDevice(enumerator, id, &endpoint)))
        return 0;
    device_rate = stored_rate(endpoint, &DeviceFormatKey, &device_bits);
    oem_rate = stored_rate(endpoint, &OemFormatKey, &oem_bits);
    if (SUCCEEDED(IMMDevice_Activate(endpoint, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client)))
    {
        if (SUCCEEDED(IAudioClient_GetMixFormat(client, &mix)))
        {
            rate = mix->nSamplesPerSec;
            CoTaskMemFree(mix);
        }
        IAudioClient_Release(client);
    }
    trace("%s: mix %lu Hz, device %lu Hz %u bits, OEM %lu Hz %u bits\n", when, rate, device_rate, device_bits, oem_rate,
          oem_bits);
    IMMDevice_Release(endpoint);
    return rate;
}

START_TEST(oemformat)
{
    static const WCHAR any[] = L"{00000000-0000-0000-0000-000000000000}";
    static const WCHAR other[] = L"{DFF21BE3-F70F-11D0-B917-00A0C9223196}";
    static const struct { const WCHAR *association; ULONG rate; WORD bits; BOOL used; const char *name; } cases[] =
    {
        { any, 44100, 16, TRUE, "any connector, 44100" },
        { any, 96000, 16, TRUE, "any connector, 96000" },
        { other, 44100, 16, FALSE, "another connector, 44100" },
        { any, 11111, 16, FALSE, "a rate the device does not have" },
    };
    IMMDeviceEnumerator *enumerator;
    WCHAR path[512], *id;
    IMMDevice *endpoint;
    HKEY key, existing;
    BOOL had_settings = FALSE;
    PROPVARIANT empty, saved;
    ULONG original, expected, rate;
    ULONG i;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance %#lx\n", hr);
    if (FAILED(hr))
        return;
    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &endpoint)))
    {
        skip("No render endpoint\n");
        IMMDeviceEnumerator_Release(enumerator);
        return;
    }
    if (!get_filter_path(endpoint, path, ARRAYSIZE(path)) || FAILED(IMMDevice_GetId(endpoint, &id)))
    {
        skip("No render endpoint on a KS topology filter\n");
        IMMDevice_Release(endpoint);
        IMMDeviceEnumerator_Release(enumerator);
        return;
    }
    IMMDevice_Release(endpoint);
    key = open_interface_key(path);
    if (key == INVALID_HANDLE_VALUE)
    {
        skip("The interface key needs administrator rights, error %lu\n", GetLastError());
        CoTaskMemFree(id);
        IMMDeviceEnumerator_Release(enumerator);
        return;
    }
    trace("filter %ls\n", path);
    /* Keep the driver's own endpoint settings aside */
    if (!RegCreateKeyExW(key, L"EP.saved", 0, NULL, 0, KEY_READ | KEY_WRITE | DELETE, NULL, &existing, NULL))
    {
        had_settings = !RegCopyTreeW(key, L"EP", existing);
        RegCloseKey(existing);
    }
    trace("the driver %s endpoint settings\n", had_settings ? "has" : "has no");
    RegDeleteTreeW(key, L"EP");
    PropVariantInit(&empty);
    PropVariantInit(&saved);
    exchange_device_format(enumerator, id, &empty, &saved);
    original = report_formats(enumerator, id, "without a driver default");
    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        ok(!set_oem_format(key, cases[i].association, cases[i].rate, cases[i].bits), "cannot write the default\n");
        exchange_device_format(enumerator, id, &empty, NULL);
        rate = report_formats(enumerator, id, cases[i].name);
        /* Windows 11 reads the default only when it creates an endpoint, and this one exists already */
        expected = cases[i].used && is_reactos() ? cases[i].rate : original;
        ok(rate == expected, "%s: %lu Hz, expected %lu\n", cases[i].name, rate, expected);
    }
    ok(!RegDeleteTreeW(key, L"EP"), "cannot remove the default\n");
    if (had_settings && !RegCreateKeyExW(key, L"EP", 0, NULL, 0, KEY_READ | KEY_WRITE | DELETE, NULL, &existing, NULL))
    {
        ok(!RegCopyTreeW(key, L"EP.saved", existing), "cannot restore the endpoint settings\n");
        RegCloseKey(existing);
    }
    RegDeleteTreeW(key, L"EP.saved");
    exchange_device_format(enumerator, id, &empty, NULL);
    rate = report_formats(enumerator, id, "after removing the default");
    ok(rate == original, "%lu Hz after removing the default, expected %lu\n", rate, original);
    exchange_device_format(enumerator, id, &saved, NULL);
    PropVariantClear(&saved);

    RegCloseKey(key);
    CoTaskMemFree(id);
    IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}
