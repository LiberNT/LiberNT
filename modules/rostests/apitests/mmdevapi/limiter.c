/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared streams above full scale are turned down, not clipped
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS

#include <apitest.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>

#define TONE_HZ 1000
#define MAX_STREAMS 2
#define GIVE_UP_SECONDS 10
#define STALL_MS 30000

struct tone
{
    IAudioClient *client;
    IAudioRenderClient *render;
    WAVEFORMATEX *format;
    UINT32 size;
    UINT64 written;
    float level;
};

static HRESULT fill_tone(struct tone *tone)
{
    UINT32 padding, i;
    float *data;
    WORD channel;
    HRESULT hr;

    hr = IAudioClient_GetCurrentPadding(tone->client, &padding);
    if (FAILED(hr))
        ok(0, "GetCurrentPadding %#lx\n", hr);
    if (FAILED(hr) || padding == tone->size)
        return hr;
    hr = IAudioRenderClient_GetBuffer(tone->render, tone->size - padding, (BYTE **)&data);
    if (FAILED(hr))
    {
        ok(0, "GetBuffer %#lx, %u of %u padding\n", hr, padding, tone->size);
        return hr;
    }
    for (i = 0; i < tone->size - padding; ++i, ++tone->written)
    {
        float value = tone->level * (float)sin(2 * 3.14159265358979 * TONE_HZ *
                                               (double)(tone->written % tone->format->nSamplesPerSec) /
                                               tone->format->nSamplesPerSec);

        for (channel = 0; channel < tone->format->nChannels; ++channel)
            data[i * tone->format->nChannels + channel] = value;
    }
    hr = IAudioRenderClient_ReleaseBuffer(tone->render, tone->size - padding, 0);
    if (FAILED(hr))
        ok(0, "ReleaseBuffer %#lx, %u of %u padding\n", hr, padding, tone->size);
    return hr;
}

static BOOL open_tone(IMMDevice *device, struct tone *tone, float level)
{
    HRESULT hr;

    ZeroMemory(tone, sizeof(*tone));
    tone->level = level;
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&tone->client);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetMixFormat(tone->client, &tone->format);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(tone->client, AUDCLNT_SHAREMODE_SHARED, 0, 5000000, 0, tone->format, NULL);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetBufferSize(tone->client, &tone->size);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetService(tone->client, &IID_IAudioRenderClient, (void **)&tone->render);
    ok(hr == S_OK, "open_tone %#lx\n", hr);
    return SUCCEEDED(hr);
}

static void close_tone(struct tone *tone)
{
    if (tone->render)
        IAudioRenderClient_Release(tone->render);
    if (tone->client)
        IAudioClient_Release(tone->client);
    CoTaskMemFree(tone->format);
}

/* Records the mix of the streams once it is loud and returns its peak and the longest run of samples at that peak */
static BOOL record_mix(IMMDevice *device, struct tone *tones, unsigned int count, float *peak, UINT32 *flat)
{
    IAudioCaptureClient *capture = NULL;
    IAudioClient *client = NULL;
    WAVEFORMATEX *format = NULL;
    UINT32 frames, wanted, stored = 0, skipped = 0, i, run = 0;
    UINT64 captured = 0, played = 0;
    ULONGLONG progress;
    float *samples = NULL;
    BYTE *data;
    DWORD flags;
    unsigned int t;
    HRESULT hr;

    *peak = 0;
    *flat = 0;
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&client);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetMixFormat(client, &format);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 5000000, 0, format, NULL);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient, (void **)&capture);
    wanted = SUCCEEDED(hr) ? format->nSamplesPerSec / 2 : 0;
    samples = HeapAlloc(GetProcessHeap(), 0, wanted * sizeof(*samples));
    if (SUCCEEDED(hr) && samples)
        hr = IAudioClient_Start(client);
    for (t = 0; SUCCEEDED(hr) && t < count; ++t)
    {
        hr = fill_tone(&tones[t]);
        if (SUCCEEDED(hr))
            hr = IAudioClient_Start(tones[t].client);
    }

    progress = GetTickCount64();
    while (SUCCEEDED(hr) && samples && stored < wanted)
    {
        for (t = 0; t < count && SUCCEEDED(hr); ++t)
            hr = fill_tone(&tones[t]);
        if (tones[0].written != played)
        {
            played = tones[0].written;
            progress = GetTickCount64();
        }
        /* Enough was played for the whole recording, or playback itself stands still */
        if (SUCCEEDED(hr) && (played > (UINT64)GIVE_UP_SECONDS * tones[0].format->nSamplesPerSec ||
                              GetTickCount64() - progress > STALL_MS))
        {
            ok(0, "gave up: played %I64u frames, captured %I64u, %s, recorded %u of %u\n", played, captured,
               skipped ? "loud" : "never loud", stored, wanted);
            break;
        }
        if (SUCCEEDED(hr))
            hr = IAudioCaptureClient_GetBuffer(capture, &data, &frames, &flags, NULL, NULL);
        if (hr != S_OK)
        {
            SwitchToThread();
            continue;
        }
        for (i = 0; i < frames && stored < wanted; ++i)
        {
            float value = (flags & AUDCLNT_BUFFERFLAGS_SILENT) ? 0 : ((float *)data)[i * format->nChannels];

            if (skipped < wanted)
                skipped += skipped || fabsf(value) > 0.1f;
            else
                samples[stored++] = value;
        }
        captured += frames;
        hr = IAudioCaptureClient_ReleaseBuffer(capture, frames);
    }
    ok(SUCCEEDED(hr) && wanted && stored == wanted, "recorded %u of %u, %#lx\n", stored, wanted, hr);

    for (i = 0; i < stored; ++i)
        *peak = max(*peak, fabsf(samples[i]));
    for (i = 0; i < stored; ++i)
    {
        run = fabsf(samples[i]) >= *peak * 0.999f ? run + 1 : 0;
        *flat = max(*flat, run);
    }

    for (t = 0; t < count; ++t)
        IAudioClient_Stop(tones[t].client);
    HeapFree(GetProcessHeap(), 0, samples);
    if (capture)
        IAudioCaptureClient_Release(capture);
    if (client)
        IAudioClient_Release(client);
    CoTaskMemFree(format);
    return stored && stored == wanted;
}

static void test_level(IMMDevice *device, float level, unsigned int count, float expected)
{
    struct tone tones[MAX_STREAMS];
    unsigned int t;
    UINT32 flat;
    float peak;
    BOOL opened = TRUE;

    ZeroMemory(tones, sizeof(tones));
    for (t = 0; t < count && opened; ++t)
        opened = open_tone(device, &tones[t], level);
    if (opened && record_mix(device, tones, count, &peak, &flat))
    {
        /* A sine of 48 samples a period stays within 0.1 % of its peak for three samples at most */
        ok(flat <= 3, "%u streams at %.2f: %u samples in a row at the peak\n", count, level, flat);
        ok(peak > expected - 0.01f && peak < expected + 0.01f, "%u streams at %.2f: peak %f, expected %f\n", count,
           level, peak, expected);
    }
    for (t = 0; t < count; ++t)
        close_tone(&tones[t]);
}

START_TEST(limiter)
{
    IAudioEndpointVolume *volume;
    IMMDeviceEnumerator *enumerator;
    BOOL hardware = FALSE;
    IMMDevice *device;
    DWORD support;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (hr == S_OK)
    {
        hr = IMMDevice_Activate(device, &IID_IAudioEndpointVolume, CLSCTX_INPROC_SERVER, NULL, (void **)&volume);
        ok(hr == S_OK, "Activate %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IAudioEndpointVolume_QueryHardwareSupport(volume, &support);
            ok(hr == S_OK, "QueryHardwareSupport %#lx\n", hr);
            hardware = SUCCEEDED(hr) && (support & ENDPOINT_HARDWARE_SUPPORT_VOLUME);
            IAudioEndpointVolume_Release(volume);
        }

        /* Loopback gets the limited mix when the device has a volume control, else the mix as it is */
        trace("%s volume\n", hardware ? "hardware" : "software");
        test_level(device, 0.5f, 1, 0.5f);
        test_level(device, 0.97f, 1, 0.97f);
        test_level(device, 1.5f, 1, hardware ? 0.985f : 1.5f);
        test_level(device, 2.0f, 1, hardware ? 0.985f : 2.0f);
        test_level(device, 0.8f, 2, hardware ? 0.985f : 1.6f);
        IMMDevice_Release(device);
    }
    else
    {
        skip("No render endpoint\n");
    }
    IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}
