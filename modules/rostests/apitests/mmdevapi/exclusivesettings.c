/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The exclusive mode settings of an endpoint, which the Advanced page of the Sound control panel changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propsys.h>

static const GUID exclusive_settings = { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } };
#define SETTING_ALLOWED 3
#define SETTING_PRIORITY 4

static BOOL read_setting(IMMDevice *device, DWORD id, PROPVARIANT *value)
{
    PROPERTYKEY key = { exclusive_settings, id };
    IPropertyStore *store;
    HRESULT hr;

    PropVariantInit(value);
    if (FAILED(IMMDevice_OpenPropertyStore(device, STGM_READ, &store)))
        return FALSE;
    hr = IPropertyStore_GetValue(store, &key, value);
    IPropertyStore_Release(store);
    return SUCCEEDED(hr);
}

static HRESULT write_setting(IMMDevice *device, DWORD id, DWORD number)
{
    PROPERTYKEY key = { exclusive_settings, id };
    IPropertyStore *store;
    PROPVARIANT value;
    HRESULT hr;

    if (FAILED(hr = IMMDevice_OpenPropertyStore(device, STGM_READWRITE, &store)))
        return hr;
    PropVariantInit(&value);
    value.vt = VT_UI4;
    value.ulVal = number;
    if (SUCCEEDED(hr = IPropertyStore_SetValue(store, &key, &value)))
        hr = IPropertyStore_Commit(store);
    IPropertyStore_Release(store);
    return hr;
}

static IAudioClient *activate(IMMDevice *device)
{
    IAudioClient *client = NULL;
    HRESULT hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);

    ok(hr == S_OK, "Activate: %#lx\n", hr);
    return client;
}

static void expect_exclusive(IMMDevice *device, const WAVEFORMATEX *format, HRESULT expected, const char *when)
{
    IAudioClient *client = activate(device);
    REFERENCE_TIME period = 0;
    HRESULT hr;

    if (!client)
        return;
    hr = IAudioClient_GetDevicePeriod(client, NULL, &period);
    ok(hr == S_OK, "%s: GetDevicePeriod %#lx\n", when, hr);
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, 4 * period, 4 * period, format, NULL);
    ok(hr == expected, "%s: exclusive Initialize %#lx, expected %#lx\n", when, hr, expected);
    IAudioClient_Release(client);
}

static void test_denied(IMMDevice *device, const WAVEFORMATEX *format, const WAVEFORMATEX *mix)
{
    WAVEFORMATEX broken = *format, unknown = *format;
    const WAVEFORMATEX *formats[] = { format, &broken, &unknown };
    IAudioClient *client;
    HRESULT hr;
    UINT i;

    broken.nBlockAlign = 3;
    unknown.nChannels = 1;
    unknown.nSamplesPerSec = 12345;
    unknown.nBlockAlign = 2;
    unknown.nAvgBytesPerSec = 24690;
    if (!(client = activate(device)))
        return;
    for (i = 0; i < ARRAYSIZE(formats); i++)
    {
        hr = IAudioClient_IsFormatSupported(client, AUDCLNT_SHAREMODE_EXCLUSIVE, formats[i], NULL);
        ok(hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED, "format %u: IsFormatSupported %#lx\n", i, hr);
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, 300000, 300000, formats[i], NULL);
        ok(hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED, "format %u: Initialize %#lx\n", i, hr);
    }
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, mix, NULL);
    ok(hr == S_OK, "shared Initialize %#lx\n", hr);
    IAudioClient_Release(client);
}

static void test_priority(IMMDevice *device, const WAVEFORMATEX *format, const WAVEFORMATEX *mix, DWORD flags)
{
    IAudioClient *shared = activate(device);
    UINT32 padding;
    HRESULT hr;

    if (!shared)
        return;
    expect_exclusive(device, format, S_OK, "a client without a stream");
    hr = IAudioClient_Initialize(shared, AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, mix, NULL);
    ok(hr == S_OK, "flags %#lx: shared Initialize %#lx\n", flags, hr);
    expect_exclusive(device, format, AUDCLNT_E_DEVICE_IN_USE, "a stream that never ran");
    hr = IAudioClient_Start(shared);
    ok(hr == S_OK, "flags %#lx: Start %#lx\n", flags, hr);
    expect_exclusive(device, format, AUDCLNT_E_DEVICE_IN_USE, "a stream that runs");
    hr = IAudioClient_GetCurrentPadding(shared, &padding);
    ok(hr == S_OK, "flags %#lx: the shared stream after the refusal %#lx\n", flags, hr);
    IAudioClient_Stop(shared);
    expect_exclusive(device, format, AUDCLNT_E_DEVICE_IN_USE, "a stream that stopped");
    IAudioClient_Release(shared);
    expect_exclusive(device, format, S_OK, "a stream that is gone");
}

static void test_endpoint(IMMDeviceEnumerator *enumerator, EDataFlow flow)
{
    WAVEFORMATEX format = { WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0 }, *mix = NULL;
    PROPVARIANT allowed, priority;
    IAudioClient *client;
    IMMDevice *device;
    HRESULT hr;

    if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, flow, eConsole, &device)))
    {
        skip("flow %d: no endpoint\n", flow);
        return;
    }
    if (!(client = activate(device)))
        goto done;
    hr = IAudioClient_IsFormatSupported(client, AUDCLNT_SHAREMODE_EXCLUSIVE, &format, NULL);
    IAudioClient_GetMixFormat(client, &mix);
    IAudioClient_Release(client);
    if (hr != S_OK || !mix || !read_setting(device, SETTING_ALLOWED, &allowed) || !read_setting(device, SETTING_PRIORITY, &priority))
    {
        skip("flow %d: no exclusive mode with this format, %#lx\n", flow, hr);
        goto done;
    }
    if (FAILED(hr = write_setting(device, SETTING_ALLOWED, 0)))
    {
        skip("flow %d: the settings cannot be written, %#lx\n", flow, hr);
        goto done;
    }
    test_denied(device, &format, mix);
    hr = write_setting(device, SETTING_ALLOWED, 1);
    ok(hr == S_OK, "flow %d: allow %#lx\n", flow, hr);
    hr = write_setting(device, SETTING_PRIORITY, 0);
    ok(hr == S_OK, "flow %d: no priority %#lx\n", flow, hr);
    test_priority(device, &format, mix, 0);
    if (flow == eRender)
        test_priority(device, &format, mix, AUDCLNT_STREAMFLAGS_LOOPBACK);

    hr = write_setting(device, SETTING_PRIORITY, 1);
    ok(hr == S_OK, "flow %d: priority %#lx\n", flow, hr);
    if ((client = activate(device)))
    {
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, mix, NULL);
        ok(hr == S_OK, "flow %d: shared Initialize %#lx\n", flow, hr);
        hr = IAudioClient_Start(client);
        ok(hr == S_OK, "flow %d: Start %#lx\n", flow, hr);
        expect_exclusive(device, &format, S_OK, "with priority");
        IAudioClient_Release(client);
    }
    write_setting(device, SETTING_ALLOWED, allowed.vt == VT_UI4 ? allowed.ulVal : 1);
    write_setting(device, SETTING_PRIORITY, priority.vt == VT_UI4 ? priority.ulVal : 1);

done:
    CoTaskMemFree(mix);
    IMMDevice_Release(device);
}

START_TEST(exclusivesettings)
{
    IMMDeviceEnumerator *enumerator;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx: %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "MMDeviceEnumerator: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        test_endpoint(enumerator, eRender);
        test_endpoint(enumerator, eCapture);
        IMMDeviceEnumerator_Release(enumerator);
    }
    CoUninitialize();
}
