/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IAudioEndpointVolume on an endpoint whose filters have no volume node
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

static UINT tested;

static BOOL close_to(float value, float expected)
{
    return fabsf(value - expected) <= 0.0002f;
}

static void test_software_endpoint(IMMDevice *device, EDataFlow flow, UINT index)
{
    static const struct { float scalar, db; } taper[] =
    {
        { 0.0f, -96.0f }, { 0.01f, -67.4974f }, { 0.1f, -34.7547f }, { 0.25f, -20.9899f },
        { 0.5f, -10.5086f }, { 0.75f, -4.3637f }, { 0.99f, -0.1525f }, { 1.0f, 0.0f }
    };
    IAudioEndpointVolume *volume = NULL, *other = NULL;
    float mindb = 0, maxdb = 0, inc = 0, db = 0, scalar = 0, saved[2] = { 0 }, ch0 = 0, ch1 = 0;
    UINT channels = 0, step = 0, steps = 0, i;
    DWORD mask = ~0u;
    BOOL mute = -1, saved_mute = FALSE;
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&volume);
    ok(hr == S_OK, "flow %u endpoint %u: Activate %#lx\n", flow, index, hr);
    if (FAILED(hr)) return;
    hr = IAudioEndpointVolume_QueryHardwareSupport(volume, &mask);
    ok(hr == S_OK, "flow %u endpoint %u: hardware support %#lx\n", flow, index, hr);
    if (mask & ENDPOINT_HARDWARE_SUPPORT_VOLUME)
    {
        skip("flow %u endpoint %u: hardware volume\n", flow, index);
        goto done;
    }
    tested++;

    hr = IAudioEndpointVolume_GetVolumeRange(volume, &mindb, &maxdb, &inc);
    ok(hr == S_OK && mindb == -96.0f && maxdb == 0.0f && inc == 1.5f, "flow %u: range %#lx %f..%f %f\n", flow, hr, mindb, maxdb, inc);
    hr = IAudioEndpointVolume_GetChannelCount(volume, &channels);
    ok(hr == S_OK && channels >= 1, "flow %u: channels %#lx %u\n", flow, hr, channels);
    hr = IAudioEndpointVolume_GetMute(volume, &saved_mute);
    ok(hr == S_OK, "flow %u: mute %#lx\n", flow, hr);
    if (channels < 2)
    {
        skip("flow %u: one channel\n", flow);
        goto done;
    }
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 0, &saved[0]);
    IAudioEndpointVolume_GetChannelVolumeLevel(volume, 1, &saved[1]);
    IAudioEndpointVolume_GetVolumeStepInfo(volume, &step, &steps);
    ok(saved[0] == 0.0f && saved[1] == 0.0f && step == 50 && steps == 51, "flow %u: default %f %f step %u/%u\n",
       flow, saved[0], saved[1], step, steps);

    for (i = 0; i < ARRAY_SIZE(taper); i++)
    {
        hr = IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, taper[i].scalar, NULL);
        ok(hr == S_OK, "flow %u scalar %f: %#lx\n", flow, taper[i].scalar, hr);
        IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
        IAudioEndpointVolume_GetMasterVolumeLevelScalar(volume, &scalar);
        ok(close_to(db, taper[i].db) && close_to(scalar, taper[i].scalar), "flow %u scalar %f: %f dB, reads %f\n",
           flow, taper[i].scalar, db, scalar);
    }
    hr = IAudioEndpointVolume_SetMasterVolumeLevel(volume, -97.0f, NULL);
    ok(hr == E_INVALIDARG, "flow %u: -97 dB %#lx\n", flow, hr);
    hr = IAudioEndpointVolume_SetMasterVolumeLevel(volume, 1.0f, NULL);
    ok(hr == E_INVALIDARG, "flow %u: +1 dB %#lx\n", flow, hr);
    IAudioEndpointVolume_GetMasterVolumeLevel(volume, &db);
    ok(db == 0.0f, "flow %u: rejected sets changed the level to %f\n", flow, db);

    hr = IMMDevice_Activate(device, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&other);
    ok(hr == S_OK, "flow %u: second Activate %#lx\n", flow, hr);
    if (other)
    {
        IAudioEndpointVolume_SetMasterVolumeLevelScalar(volume, 0.5f, NULL);
        hr = IAudioEndpointVolume_SetChannelVolumeLevel(volume, 1, -20.0f, NULL);
        ok(hr == S_OK, "flow %u: channel 1 %#lx\n", flow, hr);
        IAudioEndpointVolume_GetChannelVolumeLevel(other, 0, &ch0);
        IAudioEndpointVolume_GetChannelVolumeLevel(other, 1, &ch1);
        ok(close_to(ch0, -10.5086f) && ch1 == -20.0f, "flow %u: second object reads %f %f\n", flow, ch0, ch1);
        hr = IAudioEndpointVolume_SetMute(volume, !saved_mute, NULL);
        ok(hr == S_OK, "flow %u: set mute %#lx\n", flow, hr);
        hr = IAudioEndpointVolume_GetMute(other, &mute);
        ok(hr == S_OK && mute == !saved_mute, "flow %u: second object mute %#lx %d\n", flow, hr, mute);
        IAudioEndpointVolume_SetMute(volume, saved_mute, NULL);
        IAudioEndpointVolume_Release(other);
    }
    IAudioEndpointVolume_SetChannelVolumeLevel(volume, 0, saved[0], NULL);
    IAudioEndpointVolume_SetChannelVolumeLevel(volume, 1, saved[1], NULL);
    for (i = 2; i < channels; i++)
        IAudioEndpointVolume_SetChannelVolumeLevel(volume, i, 0.0f, NULL);
done:
    IAudioEndpointVolume_Release(volume);
}

START_TEST(softwarevolume)
{
    IMMDeviceEnumerator *enumerator = NULL;
    IMMDeviceCollection *devices;
    IMMDevice *device;
    EDataFlow flow;
    UINT count, i;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "Create enumerator %#lx\n", hr);
    for (flow = eRender; enumerator && flow <= eCapture; flow++)
    {
        count = 0;
        if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(enumerator, flow, DEVICE_STATE_ACTIVE, &devices))) continue;
        IMMDeviceCollection_GetCount(devices, &count);
        for (i = 0; i < count; i++)
        {
            if (FAILED(IMMDeviceCollection_Item(devices, i, &device))) continue;
            test_software_endpoint(device, flow, i);
            IMMDevice_Release(device);
        }
        IMMDeviceCollection_Release(devices);
    }
    if (!tested) skip("No endpoint without a hardware volume\n");
    if (enumerator) IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}
