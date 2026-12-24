/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The enhancements of the Sound control panel change what a render endpoint plays
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propsys.h>

/* The settings of the inbox effects of Windows */
static const GUID effects_context = { 0xb13412ee, 0x07af, 0x4c57, { 0xb0, 0x8b, 0xe3, 0x27, 0xf8, 0xdb, 0x08, 0x5b } };
static const GUID effects_store_iid = { 0x302ae7f9, 0xd7e0, 0x43e4, { 0x97, 0x1b, 0x1f, 0x82, 0x93, 0x61, 0x3d, 0x2a } };

typedef struct effects_store
{
    const struct effects_store_vtbl *lpVtbl;
} effects_store;

struct effects_store_vtbl
{
    HRESULT (WINAPI *QueryInterface)(effects_store *, REFIID, void **);
    ULONG (WINAPI *AddRef)(effects_store *);
    ULONG (WINAPI *Release)(effects_store *);
    HRESULT (WINAPI *OpenDefaultPropertyStore)(effects_store *, DWORD, IPropertyStore **);
    HRESULT (WINAPI *OpenUserPropertyStore)(effects_store *, DWORD, IPropertyStore **);
    HRESULT (WINAPI *OpenVolatilePropertyStore)(effects_store *, DWORD, IPropertyStore **);
    HRESULT (WINAPI *ResetUserPropertyStore)(effects_store *);
    HRESULT (WINAPI *ResetVolatilePropertyStore)(effects_store *);
};

enum { BASS_STRENGTH, BASS_FREQUENCY, BASS_MODE, SURROUND, LOUDNESS, RELEASE_TIME, SETTINGS };
static const PROPERTYKEY settings[SETTINGS] =
{
    { { 0xae7f0b2a, 0x96fc, 0x493a, { 0x92, 0x47, 0xa0, 0x19, 0xf1, 0xf7, 0x01, 0xe1 } }, 3 },
    { { 0x61e8acb9, 0xf04f, 0x4f40, { 0xa6, 0x5f, 0x8f, 0x49, 0xfa, 0xb3, 0xba, 0x10 } }, 4 },
    { { 0x1864a4e0, 0xefc1, 0x45e6, { 0xa6, 0x75, 0x57, 0x86, 0xcb, 0xf3, 0xb9, 0xf0 } }, 4 },
    { { 0x1b5c2483, 0x0839, 0x4523, { 0xba, 0x87, 0x95, 0xf8, 0x9d, 0x27, 0xbd, 0x8c } }, 3 },
    { { 0xfc52a749, 0x4be9, 0x4510, { 0x89, 0x6e, 0x96, 0x6b, 0xa6, 0x52, 0x59, 0x80 } }, 3 },
    { { 0x9c00eeed, 0xedce, 0x4cd8, { 0xae, 0x08, 0xcb, 0x05, 0xe8, 0xef, 0x57, 0xa0 } }, 3 },
};

static effects_store *open_effects(IMMDevice *device)
{
    effects_store *store = NULL;
    IPropertyStore *properties;
    GUID context = effects_context;
    PROPVARIANT parameter;
    DWORD count = 0;
    HRESULT hr;

    hr = IMMDevice_Activate(device, &effects_store_iid, CLSCTX_INPROC_SERVER, NULL, (void **)&store);
    ok(hr == E_INVALIDARG && !store, "no context: %#lx\n", hr);
    PropVariantInit(&parameter);
    parameter.vt = VT_CLSID;
    parameter.puuid = &context;
    hr = IMMDevice_Activate(device, &effects_store_iid, CLSCTX_INPROC_SERVER, &parameter, (void **)&store);
    ok(hr == S_OK && store, "effects store: %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = store->lpVtbl->OpenUserPropertyStore(store, STGM_READ, &properties);
    ok(hr == S_OK, "user store: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IPropertyStore_GetCount(properties, &count);
        IPropertyStore_Release(properties);
    }
    if (count)
    {
        skip("the user has %lu settings\n", count);
        store->lpVtbl->Release(store);
        return NULL;
    }
    return store;
}

static void write_setting(effects_store *store, UINT setting, VARTYPE type, LONG number)
{
    IPropertyStore *properties;
    PROPVARIANT value, stored;
    HRESULT hr;

    hr = store->lpVtbl->OpenUserPropertyStore(store, STGM_READWRITE, &properties);
    ok(hr == S_OK, "setting %u: open %#lx\n", setting, hr);
    if (FAILED(hr))
        return;
    PropVariantInit(&value);
    value.vt = type;
    if (type == VT_BOOL)
        value.boolVal = (VARIANT_BOOL)number;
    else
        value.lVal = number;
    hr = IPropertyStore_SetValue(properties, &settings[setting], &value);
    ok(hr == S_OK, "setting %u: SetValue %#lx\n", setting, hr);
    hr = IPropertyStore_Commit(properties);
    ok(hr == S_OK, "setting %u: Commit %#lx\n", setting, hr);
    PropVariantInit(&stored);
    hr = IPropertyStore_GetValue(properties, &settings[setting], &stored);
    ok(hr == S_OK && stored.vt == type && (type == VT_BOOL ? stored.boolVal == value.boolVal : stored.lVal == number),
       "setting %u: %#lx, type %u, value %ld\n", setting, hr, stored.vt, stored.lVal);
    IPropertyStore_Release(properties);
}

static IAudioClient *open_client(IMMDevice *device, DWORD flags, HANDLE event, WAVEFORMATEX **format)
{
    IAudioClient *client = NULL;
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    ok(hr == S_OK, "Activate: %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    IAudioClient_GetMixFormat(client, format);
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 10000000, 0, *format, NULL);
    ok(hr == S_OK, "Initialize: %#lx\n", hr);
    IAudioClient_SetEventHandle(client, event);
    return client;
}

static float measure(IMMDevice *device, double frequency, float level, UINT32 milliseconds)
{
    WAVEFORMATEX *format = NULL, *recorded = NULL;
    IAudioClient *player, *recorder;
    IAudioRenderClient *render = NULL;
    IAudioCaptureClient *capture = NULL;
    HANDLE events[2];
    UINT32 size = 0, padding, frames, i, position = 0, played = 0, end, start;
    float *data, peak = 0.0f;
    WORD channel;
    DWORD flags;

    events[0] = CreateEventW(NULL, FALSE, FALSE, NULL);
    events[1] = CreateEventW(NULL, FALSE, FALSE, NULL);
    recorder = open_client(device, AUDCLNT_STREAMFLAGS_LOOPBACK, events[0], &recorded);
    player = open_client(device, 0, events[1], &format);
    if (player && recorder)
    {
        IAudioClient_GetService(player, &IID_IAudioRenderClient, (void **)&render);
        IAudioClient_GetService(recorder, &IID_IAudioCaptureClient, (void **)&capture);
    }
    if (render && capture)
    {
        IAudioClient_GetBufferSize(player, &size);
        end = format->nSamplesPerSec / 1000 * milliseconds;
        start = end - format->nSamplesPerSec / 10;
        IAudioClient_Start(recorder);
        IAudioClient_Start(player);
        SetEvent(events[1]);
        while (position < end)
        {
            WaitForMultipleObjects(2, events, FALSE, INFINITE);
            if (SUCCEEDED(IAudioClient_GetCurrentPadding(player, &padding)) && padding < size &&
                SUCCEEDED(IAudioRenderClient_GetBuffer(render, size - padding, (BYTE **)&data)))
            {
                for (i = 0; i < size - padding; i++, played++)
                {
                    for (channel = 0; channel < format->nChannels; channel++)
                        *data++ = level * (float)sin(2 * 3.14159265358979 * frequency * played / format->nSamplesPerSec);
                }
                IAudioRenderClient_ReleaseBuffer(render, size - padding, 0);
            }
            while (IAudioCaptureClient_GetBuffer(capture, (BYTE **)&data, &frames, &flags, NULL, NULL) == S_OK)
            {
                for (i = 0; i < frames * recorded->nChannels; i++)
                {
                    if (position + i / recorded->nChannels >= start && !(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                        peak = max(peak, fabsf(data[i]));
                }
                position += frames;
                IAudioCaptureClient_ReleaseBuffer(capture, frames);
            }
        }
        IAudioClient_Stop(player);
        IAudioClient_Stop(recorder);
    }
    if (render)
        IAudioRenderClient_Release(render);
    if (capture)
        IAudioCaptureClient_Release(capture);
    if (player)
        IAudioClient_Release(player);
    if (recorder)
        IAudioClient_Release(recorder);
    CoTaskMemFree(format);
    CoTaskMemFree(recorded);
    CloseHandle(events[0]);
    CloseHandle(events[1]);
    return peak / level;
}

static void expect_gain(IMMDevice *device, const char *when, double frequency, float level, UINT32 milliseconds, float lowest, float highest)
{
    float gain = measure(device, frequency, level, milliseconds);

    ok(gain >= lowest && gain <= highest, "%s, %.0f Hz at %.2f: gain %.4f, expected %.4f to %.4f\n", when, frequency, level, gain, lowest,
       highest);
}

START_TEST(enhancements)
{
    static const struct { double frequency; float gain; } bass[] =
    {
        { 40, 1.10f }, { 80, 1.1644f }, { 100, 0.9708f }, { 160, 0.6363f }, { 1000, 0.5503f }
    };
    IMMDeviceEnumerator *enumerator;
    IMMDevice *device = NULL;
    effects_store *store;
    HRESULT hr;
    UINT i;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx: %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "MMDeviceEnumerator: %#lx\n", hr);
    if (FAILED(hr))
        return;
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (!device || !(store = open_effects(device)))
    {
        skip("no render endpoint whose settings can be changed\n");
        return;
    }

    expect_gain(device, "nothing", 80, 0.1f, 500, 0.999f, 1.001f);
    expect_gain(device, "nothing", 1000, 0.1f, 500, 0.999f, 1.001f);

    write_setting(store, BASS_FREQUENCY, VT_I4, 80);
    write_setting(store, BASS_MODE, VT_I4, 2);
    write_setting(store, BASS_STRENGTH, VT_I4, 1);
    for (i = 0; i < ARRAYSIZE(bass); i++)
        expect_gain(device, "bass boost", bass[i].frequency, 0.1f, 500, bass[i].gain - 0.005f, bass[i].gain + 0.005f);
    write_setting(store, BASS_STRENGTH, VT_I4, 0);
    expect_gain(device, "bass boost of 3 dB", 1000, 0.1f, 500, 0.7422f - 0.003f, 0.7422f + 0.003f);
    write_setting(store, BASS_STRENGTH, VT_I4, 7);
    expect_gain(device, "bass boost of 24 dB", 1000, 0.1f, 500, 0.1147f - 0.003f, 0.1147f + 0.003f);
    write_setting(store, BASS_STRENGTH, VT_I4, 8);
    expect_gain(device, "bass boost of a wrong level", 1000, 0.1f, 500, 0.5503f - 0.003f, 0.5503f + 0.003f);
    write_setting(store, BASS_MODE, VT_I4, 1);
    expect_gain(device, "bass removal", 40, 0.1f, 500, 0.0588f - 0.003f, 0.0588f + 0.003f);
    expect_gain(device, "bass removal", 1000, 0.1f, 500, 0.999f, 1.001f);
    write_setting(store, BASS_MODE, VT_I4, 3);
    expect_gain(device, "an unknown bass mode", 80, 0.1f, 500, 0.999f, 1.001f);
    write_setting(store, BASS_MODE, VT_I4, 0);
    expect_gain(device, "bass as it is", 80, 0.1f, 500, 0.999f, 1.001f);

    write_setting(store, SURROUND, VT_I4, 4);
    expect_gain(device, "virtual surround of two channels", 1000, 0.1f, 500, 0.999f, 1.001f);
    write_setting(store, SURROUND, VT_I4, 0);

    write_setting(store, RELEASE_TIME, VT_I4, 4);
    write_setting(store, LOUDNESS, VT_BOOL, VARIANT_TRUE);
    expect_gain(device, "loudness equalization", 1000, 0.001f, 500, 9.9f, 10.1f);
    expect_gain(device, "loudness equalization", 1000, 0.03f, 500, 9.9f, 10.1f);
    expect_gain(device, "loudness equalization", 1000, 0.1f, 500, 4.5f, 5.4f);
    expect_gain(device, "loudness equalization", 1000, 0.2f, 500, 2.5f, 3.1f);
    expect_gain(device, "loudness equalization", 1000, 0.5f, 500, 1.2f, 1.5f);
    write_setting(store, RELEASE_TIME, VT_I4, 1);
    expect_gain(device, "loudness equalization of the shortest release", 1000, 0.5f, 500, 1.9f, 1.98f);

    hr = store->lpVtbl->ResetUserPropertyStore(store);
    ok(hr == S_OK, "reset: %#lx\n", hr);
    expect_gain(device, "after the reset", 1000, 0.1f, 500, 0.999f, 1.001f);
    store->lpVtbl->Release(store);
    IMMDevice_Release(device);
    IMMDeviceEnumerator_Release(enumerator);
}
