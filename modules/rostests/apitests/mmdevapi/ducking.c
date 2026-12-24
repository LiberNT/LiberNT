/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Other sounds during a call: which streams lower them, by how much, and who hears about it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>

static const GUID music_session = { 0x5d1a0e01, 0x6b1c, 0x4a55, { 1 } }, call_session = { 0x5d1a0e02, 0x6b1c, 0x4a55, { 2 } };

struct stream
{
    IAudioClient *client;
    IAudioRenderClient *render;
    WAVEFORMATEX *format;
    HANDLE event, stop, thread;
    UINT32 frames;
    float level;
    UINT64 position;
};

static HANDLE duck_event, unduck_event;
static WCHAR duck_id[600], unduck_id[600];
static UINT32 duck_count;
static LONG duck_calls, unduck_calls;

static HRESULT WINAPI notification_QueryInterface(IAudioVolumeDuckNotification *iface, REFIID iid, void **object)
{
    *object = iface;
    return S_OK;
}

static ULONG WINAPI notification_AddRef(IAudioVolumeDuckNotification *iface)
{
    return 2;
}

static ULONG WINAPI notification_Release(IAudioVolumeDuckNotification *iface)
{
    return 1;
}

static HRESULT WINAPI notification_Duck(IAudioVolumeDuckNotification *iface, LPCWSTR session, UINT32 count)
{
    lstrcpynW(duck_id, session, ARRAYSIZE(duck_id));
    duck_count = count;
    InterlockedIncrement(&duck_calls);
    SetEvent(duck_event);
    return S_OK;
}

static HRESULT WINAPI notification_Unduck(IAudioVolumeDuckNotification *iface, LPCWSTR session)
{
    lstrcpynW(unduck_id, session, ARRAYSIZE(unduck_id));
    InterlockedIncrement(&unduck_calls);
    SetEvent(unduck_event);
    return S_OK;
}

static IAudioVolumeDuckNotificationVtbl notification_vtbl =
{
    notification_QueryInterface, notification_AddRef, notification_Release, notification_Duck, notification_Unduck
};
static IAudioVolumeDuckNotification notification = { &notification_vtbl };

static DWORD WINAPI feed(void *parameter)
{
    struct stream *stream = parameter;
    HANDLE handles[] = { stream->stop, stream->event };
    UINT32 padding, count, i;
    WORD channel;
    float *data;

    while (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
    {
        if (FAILED(IAudioClient_GetCurrentPadding(stream->client, &padding)))
            continue;
        count = stream->frames - padding;
        if (!count || FAILED(IAudioRenderClient_GetBuffer(stream->render, count, (BYTE **)&data)))
            continue;
        for (i = 0; i < count; i++, stream->position++)
        {
            for (channel = 0; channel < stream->format->nChannels; channel++)
                *data++ = stream->level * (float)sin(2 * 3.14159265358979 * 1000 * stream->position / stream->format->nSamplesPerSec);
        }
        IAudioRenderClient_ReleaseBuffer(stream->render, count, 0);
    }
    return 0;
}

static BOOL open_stream(struct stream *stream, IMMDevice *device, const GUID *session, int category, float level)
{
    AudioClientProperties properties = { sizeof(properties) };
    IAudioClient2 *client2;
    HRESULT hr;

    ZeroMemory(stream, sizeof(*stream));
    stream->level = level;
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&stream->client);
    ok(hr == S_OK, "Activate: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    if (category >= 0 && SUCCEEDED(IAudioClient_QueryInterface(stream->client, &IID_IAudioClient2, (void **)&client2)))
    {
        properties.eCategory = category;
        hr = IAudioClient2_SetClientProperties(client2, &properties);
        ok(hr == S_OK, "category %d: %#lx\n", category, hr);
        IAudioClient2_Release(client2);
    }
    IAudioClient_GetMixFormat(stream->client, &stream->format);
    hr = IAudioClient_Initialize(stream->client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, stream->format, session);
    ok(hr == S_OK, "Initialize: %#lx\n", hr);
    stream->event = CreateEventW(NULL, FALSE, FALSE, NULL);
    stream->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    IAudioClient_SetEventHandle(stream->client, stream->event);
    IAudioClient_GetBufferSize(stream->client, &stream->frames);
    hr = IAudioClient_GetService(stream->client, &IID_IAudioRenderClient, (void **)&stream->render);
    ok(hr == S_OK, "IAudioRenderClient: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    stream->thread = CreateThread(NULL, 0, feed, stream, 0, NULL);
    return TRUE;
}

static void close_stream(struct stream *stream)
{
    if (stream->thread)
    {
        SetEvent(stream->stop);
        WaitForSingleObject(stream->thread, INFINITE);
        CloseHandle(stream->thread);
        IAudioClient_Stop(stream->client);
        IAudioRenderClient_Release(stream->render);
    }
    if (stream->client)
        IAudioClient_Release(stream->client);
    CloseHandle(stream->event);
    CloseHandle(stream->stop);
    CoTaskMemFree(stream->format);
}

struct recorder
{
    IAudioClient *client;
    IAudioCaptureClient *capture;
    WAVEFORMATEX *format;
    HANDLE event;
};

static BOOL open_recorder(struct recorder *recorder, IMMDevice *device)
{
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&recorder->client);
    ok(hr == S_OK, "Activate: %#lx\n", hr);
    IAudioClient_GetMixFormat(recorder->client, &recorder->format);
    recorder->event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IAudioClient_Initialize(recorder->client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                 10000000, 0, recorder->format, NULL);
    ok(hr == S_OK, "loopback Initialize: %#lx\n", hr);
    IAudioClient_SetEventHandle(recorder->client, recorder->event);
    hr = IAudioClient_GetService(recorder->client, &IID_IAudioCaptureClient, (void **)&recorder->capture);
    ok(hr == S_OK, "IAudioCaptureClient: %#lx\n", hr);
    return SUCCEEDED(hr) && SUCCEEDED(IAudioClient_Start(recorder->client));
}

static float record_peak(struct recorder *recorder, UINT32 skipped, UINT32 count)
{
    UINT32 frames, i, position = 0;
    float peak = 0.0f, *data;
    DWORD flags;

    while (position < skipped + count)
    {
        if (IAudioCaptureClient_GetBuffer(recorder->capture, (BYTE **)&data, &frames, &flags, NULL, NULL) != S_OK)
        {
            WaitForSingleObject(recorder->event, INFINITE);
            continue;
        }
        for (i = 0; i < frames * recorder->format->nChannels; i++)
        {
            if (position + i / recorder->format->nChannels >= skipped && !(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                peak = max(peak, fabsf(data[i]));
        }
        position += frames;
        IAudioCaptureClient_ReleaseBuffer(recorder->capture, frames);
    }
    return peak;
}

static void get_instance(struct stream *stream, WCHAR *id, UINT size)
{
    IAudioSessionControl2 *control2;
    IAudioSessionControl *control;
    WCHAR *text = NULL;

    id[0] = 0;
    if (FAILED(IAudioClient_GetService(stream->client, &IID_IAudioSessionControl, (void **)&control)))
        return;
    if (SUCCEEDED(IAudioSessionControl_QueryInterface(control, &IID_IAudioSessionControl2, (void **)&control2)))
    {
        if (SUCCEEDED(IAudioSessionControl2_GetSessionInstanceIdentifier(control2, &text)))
            lstrcpynW(id, text, size);
        CoTaskMemFree(text);
        IAudioSessionControl2_Release(control2);
    }
    IAudioSessionControl_Release(control);
}

static void test_call(struct recorder *recorder, IMMDevice *device, IMMDevice *call_device, const GUID *session, int category, BOOL ducks,
                      float expected)
{
    UINT32 second = recorder->format->nSamplesPerSec;
    LONG calls = duck_calls, returns = unduck_calls;
    struct stream call;
    WCHAR id[600];
    float peak;

    winetest_push_context("%s device, category %d, %s session", call_device == device ? "console" : "call", category,
                          session == &call_session ? "own" : "same");
    if (open_stream(&call, call_device, session, category, 0.0f))
    {
        get_instance(&call, id, ARRAYSIZE(id));
        ok(duck_calls == calls, "a stream that does not run called %ld times\n", duck_calls - calls);
        IAudioClient_Start(call.client);
        if (ducks)
        {
            WaitForSingleObject(duck_event, INFINITE);
            ok(duck_count == 1, "%u calls\n", duck_count);
            ok(!lstrcmpW(duck_id, id), "duck %s, expected %s\n", wine_dbgstr_w(duck_id), wine_dbgstr_w(id));
        }
        peak = record_peak(recorder, second, second / 10);
        ok(fabsf(peak - expected) < 0.002f, "peak %f, expected %f\n", peak, expected);
        ok(duck_calls == calls + !!ducks, "%ld notifications\n", duck_calls - calls);
        ok(unduck_calls == returns, "%ld early ends\n", unduck_calls - returns);
        IAudioClient_Stop(call.client);
        if (ducks)
        {
            WaitForSingleObject(unduck_event, INFINITE);
            ok(!lstrcmpW(unduck_id, id), "unduck %s, expected %s\n", wine_dbgstr_w(unduck_id), wine_dbgstr_w(id));
        }
        peak = record_peak(recorder, second, second / 10);
        ok(fabsf(peak - 0.5f) < 0.002f, "peak %f after the call\n", peak);
        ok(unduck_calls == returns + !!ducks, "%ld ends\n", unduck_calls - returns);
    }
    close_stream(&call);
    winetest_pop_context();
}

START_TEST(ducking)
{
    IMMDevice *device = NULL, *call_device = NULL;
    IMMDeviceEnumerator *enumerator;
    IAudioSessionManager2 *manager;
    struct recorder recorder = { 0 };
    struct stream music;
    float peak;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx: %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "MMDeviceEnumerator: %#lx\n", hr);
    if (FAILED(hr))
        return;
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eCommunications, &call_device);
    if (!device || !call_device)
    {
        skip("no render endpoint\n");
        return;
    }
    duck_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    unduck_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IMMDevice_Activate(device, &IID_IAudioSessionManager2, CLSCTX_ALL, NULL, (void **)&manager);
    ok(hr == S_OK, "IAudioSessionManager2: %#lx\n", hr);
    hr = IAudioSessionManager2_RegisterDuckNotification(manager, NULL, &notification);
    ok(hr == S_OK, "RegisterDuckNotification: %#lx\n", hr);

    if (open_recorder(&recorder, device) && open_stream(&music, device, &music_session, -1, 0.5f))
    {
        IAudioClient_Start(music.client);
        peak = record_peak(&recorder, recorder.format->nSamplesPerSec / 2, recorder.format->nSamplesPerSec / 10);
        ok(fabsf(peak - 0.5f) < 0.002f, "peak %f without a call\n", peak);
        test_call(&recorder, device, device, &call_session, -1, FALSE, 0.5f);
        test_call(&recorder, device, device, &call_session, AudioCategory_GameChat, FALSE, 0.5f);
        test_call(&recorder, device, device, &call_session, AudioCategory_Speech, FALSE, 0.5f);
        test_call(&recorder, device, device, &call_session, AudioCategory_Communications, TRUE, 0.0629f);
        test_call(&recorder, device, call_device, &call_session, -1, TRUE, 0.0629f);
        test_call(&recorder, device, device, &music_session, AudioCategory_Communications, TRUE, 0.5f);
        close_stream(&music);
    }
    hr = IAudioSessionManager2_UnregisterDuckNotification(manager, &notification);
    ok(hr == S_OK, "UnregisterDuckNotification: %#lx\n", hr);
    hr = IAudioSessionManager2_UnregisterDuckNotification(manager, &notification);
    ok(hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "second UnregisterDuckNotification: %#lx\n", hr);
    IAudioSessionManager2_Release(manager);
}
