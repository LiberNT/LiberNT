/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Removing and restarting the audio adapter while the audio stack and a client hold it
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */
#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <mmsystem.h>
#include <ks.h>
#include <ksmedia.h>
#include <setupapi.h>
#include <cfgmgr32.h>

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
