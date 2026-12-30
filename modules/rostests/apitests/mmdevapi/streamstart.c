/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the first data of a stream is played without a gap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmsystem.h>
#include <math.h>

#define WAVE_BUFFERS 4
#define WAVE_FRAMES 512
#define WAVE_WRITES 200
#define WAIT_MILLISECONDS 2000
#define PERIODS 30
#define QUIET (1.0f / 65536.0f)

typedef struct _HEARD
{
    UINT32 frames;
    UINT32 holes;
    UINT32 silent;
    UINT32 stretch;
    UINT32 longest;
    UINT32 shortest;
    BOOL sounding;
} HEARD;

/* Follows the first channel: silence counts as a hole once sound comes after it */
static void follow_sound(IAudioCaptureClient *capture, const WAVEFORMATEX *format, HEARD *heard)
{
    UINT32 packet, frames, i;
    const float *data;
    BOOL silent;
    DWORD flags;
    BYTE *bytes;

    while (IAudioCaptureClient_GetNextPacketSize(capture, &packet) == S_OK && packet)
    {
        if (IAudioCaptureClient_GetBuffer(capture, &bytes, &frames, &flags, NULL, NULL) != S_OK)
            break;
        data = (const float *)bytes;
        for (i = 0; i < frames; ++i, data += format->nChannels)
        {
            silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) || fabsf(data[0]) <= 2 * QUIET;
            if (!silent && heard->sounding && heard->silent)
            {
                trace("%u silent frames after %u frames of sound\n", heard->silent, heard->frames);
                ++heard->holes;
                heard->shortest = heard->shortest ? min(heard->shortest, heard->silent) : heard->silent;
                heard->stretch = 0;
            }
            if (!silent)
            {
                heard->sounding = TRUE;
                heard->silent = 0;
                ++heard->frames;
                ++heard->stretch;
                heard->longest = max(heard->longest, heard->stretch);
            }
            else if (heard->sounding)
            {
                ++heard->silent;
            }
        }
        IAudioCaptureClient_ReleaseBuffer(capture, frames);
    }
}

static HRESULT write_level(IAudioRenderClient *render, UINT32 frames, const WAVEFORMATEX *format, float level)
{
    HRESULT hr;
    BYTE *data;
    UINT32 i;

    hr = IAudioRenderClient_GetBuffer(render, frames, &data);
    if (hr != S_OK)
        return hr;
    for (i = 0; i < frames * format->nChannels; ++i)
        ((float *)data)[i] = level;
    return IAudioRenderClient_ReleaseBuffer(render, frames, 0);
}

static HRESULT write_sound(IAudioRenderClient *render, UINT32 frames, const WAVEFORMATEX *format)
{
    return write_level(render, frames, format, 0.125f);
}

static void test_start(IMMDevice *device, REFERENCE_TIME duration)
{
    IAudioClient *client = NULL, *loopback = NULL;
    IAudioCaptureClient *capture = NULL;
    IAudioRenderClient *render = NULL;
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    UINT32 capacity = 0, padding, i, written;
    WAVEFORMATEX *format = NULL;
    HEARD heard = { 0 };
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    ok(hr == S_OK, "Activate %#lx\n", hr);
    if (hr == S_OK)
        hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&loopback);
    if (hr == S_OK)
        hr = IAudioClient_GetMixFormat(client, &format);
    ok(hr == S_OK, "GetMixFormat %#lx\n", hr);
    if (hr == S_OK)
    {
        ok(format->wBitsPerSample == 32, "the engine mixes %u bits\n", format->wBitsPerSample);
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration, 0, format, NULL);
        ok(hr == S_OK, "Initialize %#lx\n", hr);
    }
    if (hr == S_OK)
    {
        hr = IAudioClient_Initialize(loopback, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10000000, 0, format, NULL);
        ok(hr == S_OK, "Initialize loopback %#lx\n", hr);
    }
    if (hr == S_OK)
        hr = IAudioClient_SetEventHandle(client, event);
    if (hr == S_OK)
        hr = IAudioClient_GetBufferSize(client, &capacity);
    if (hr == S_OK)
        hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render);
    if (hr == S_OK)
        hr = IAudioClient_GetService(loopback, &IID_IAudioCaptureClient, (void **)&capture);
    if (hr == S_OK)
        hr = IAudioClient_Start(loopback);
    if (hr == S_OK)
        hr = write_sound(render, capacity, format);
    if (hr == S_OK)
        hr = IAudioClient_Start(client);
    ok(hr == S_OK, "the stream does not start %#lx\n", hr);
    written = capacity;
    for (i = 0; hr == S_OK && i < PERIODS; ++i)
    {
        ok(WaitForSingleObject(event, WAIT_MILLISECONDS) == WAIT_OBJECT_0, "period %u: no event\n", i);
        hr = IAudioClient_GetCurrentPadding(client, &padding);
        ok(hr == S_OK && padding <= capacity, "period %u: GetCurrentPadding %#lx, %u of %u\n", i, hr, padding, capacity);
        if (hr == S_OK && padding < capacity)
        {
            hr = write_sound(render, capacity - padding, format);
            ok(hr == S_OK, "period %u: write %#lx\n", i, hr);
            written += capacity - padding;
        }
        follow_sound(capture, format, &heard);
    }
    if (hr == S_OK)
    {
        IAudioClient_Stop(client);
        follow_sound(capture, format, &heard);
        trace("buffer %u frames: wrote %u, heard %u\n", capacity, written, heard.frames);
        ok(heard.frames >= capacity, "only %u frames of sound\n", heard.frames);
        ok(heard.holes == 0, "buffer %u frames: %u holes in the sound\n", capacity, heard.holes);
        IAudioClient_Stop(loopback);
    }
    if (capture) IAudioCaptureClient_Release(capture);
    if (render) IAudioRenderClient_Release(render);
    if (loopback) IAudioClient_Release(loopback);
    if (client) IAudioClient_Release(client);
    CoTaskMemFree(format);
    CloseHandle(event);
}

/* What the engine takes long before it is played cannot be replaced by the silence of a client that is late: it must not run ahead of the device */
static void test_lead(IMMDevice *device)
{
    UINT64 position, frequency = 0, played, taken, lead = 0;
    UINT32 capacity = 0, padding = 0, i;
    IAudioRenderClient *render = NULL;
    IAudioClient *client = NULL;
    IAudioClock *clock = NULL;
    WAVEFORMATEX *format = NULL;
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    if (hr == S_OK)
        hr = IAudioClient_GetMixFormat(client, &format);
    if (hr == S_OK)
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 3000000, 0, format, NULL);
    if (hr == S_OK)
        hr = IAudioClient_SetEventHandle(client, event);
    if (hr == S_OK)
        hr = IAudioClient_GetBufferSize(client, &capacity);
    if (hr == S_OK)
        hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render);
    if (hr == S_OK)
        hr = IAudioClient_GetService(client, &IID_IAudioClock, (void **)&clock);
    if (hr == S_OK)
        hr = IAudioClock_GetFrequency(clock, &frequency);
    if (hr == S_OK)
        hr = write_sound(render, capacity, format);
    if (hr == S_OK)
        hr = IAudioClient_Start(client);
    ok(hr == S_OK && capacity && frequency, "the stream does not start %#lx\n", hr);

    /* Nothing is written any more: every event comes after the engine has taken something */
    padding = capacity;
    for (i = 0; hr == S_OK && i < PERIODS && padding; ++i)
    {
        ok(WaitForSingleObject(event, WAIT_MILLISECONDS) == WAIT_OBJECT_0, "period %u: no event\n", i);
        hr = IAudioClient_GetCurrentPadding(client, &padding);
        taken = capacity - padding;
        if (hr == S_OK)
            hr = IAudioClock_GetPosition(clock, &position, NULL);
        ok(hr == S_OK, "period %u: position %#lx\n", i, hr);
        played = frequency ? position * format->nSamplesPerSec / frequency : 0;
        if (taken > played && taken - played > lead)
            lead = taken - played;
    }
    if (hr == S_OK)
    {
        trace("the engine is up to %u frames ahead\n", (UINT32)lead);
        ok(lead <= format->nSamplesPerSec / 20, "the engine is %u frames ahead of the device\n", (UINT32)lead);
        IAudioClient_Stop(client);
    }
    if (clock) IAudioClock_Release(clock);
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
    CoTaskMemFree(format);
    CloseHandle(event);
}

static IAudioCaptureClient *open_loopback(IMMDevice *device, IAudioClient **loopback, WAVEFORMATEX **format)
{
    IAudioCaptureClient *capture = NULL;
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)loopback);
    if (hr == S_OK)
        hr = IAudioClient_GetMixFormat(*loopback, format);
    if (hr == S_OK)
        hr = IAudioClient_Initialize(*loopback, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10000000, 0, *format, NULL);
    if (hr == S_OK)
        hr = IAudioClient_GetService(*loopback, &IID_IAudioCaptureClient, (void **)&capture);
    if (hr == S_OK)
        hr = IAudioClient_Start(*loopback);
    ok(hr == S_OK, "loopback %#lx\n", hr);
    return capture;
}

typedef struct _BACKGROUND
{
    IMMDevice *device;
    HANDLE ready;
    HANDLE stop;
    HRESULT hr;
    UINT32 refills;
} BACKGROUND;

/* A second stream, too quiet to count as sound, whose buffer is filled at every event */
static DWORD WINAPI background_thread(void *parameter)
{
    HANDLE handles[2] = { NULL, CreateEventW(NULL, FALSE, FALSE, NULL) };
    BACKGROUND *background = parameter;
    IAudioRenderClient *render = NULL;
    UINT32 capacity = 0, padding;
    IAudioClient *client = NULL;
    WAVEFORMATEX *format = NULL;
    HRESULT hr;

    handles[0] = background->stop;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = IMMDevice_Activate(background->device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    if (hr == S_OK)
        hr = IAudioClient_GetMixFormat(client, &format);
    if (hr == S_OK)
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, format, NULL);
    if (hr == S_OK)
        hr = IAudioClient_SetEventHandle(client, handles[1]);
    if (hr == S_OK)
        hr = IAudioClient_GetBufferSize(client, &capacity);
    if (hr == S_OK)
        hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render);
    if (hr == S_OK)
        hr = write_level(render, capacity, format, QUIET);
    if (hr == S_OK)
        hr = IAudioClient_Start(client);
    background->hr = hr;
    SetEvent(background->ready);
    while (hr == S_OK && WaitForMultipleObjects(2, handles, FALSE, WAIT_MILLISECONDS) == WAIT_OBJECT_0 + 1)
    {
        hr = IAudioClient_GetCurrentPadding(client, &padding);
        if (hr != S_OK || padding >= capacity)
            continue;
        hr = write_level(render, capacity - padding, format, QUIET);
        ++background->refills;
    }
    background->hr = hr;
    if (client) IAudioClient_Stop(client);
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
    CoTaskMemFree(format);
    CloseHandle(handles[1]);
    CoUninitialize();
    return 0;
}

/* Each buffer is written again as soon as it comes back */
static void test_wave_buffers(IMMDevice *device, UINT32 buffers, UINT32 length)
{
    WAVEFORMATEX wave = { WAVE_FORMAT_PCM, 1, 0, 0, sizeof(SHORT), 16, 0 };
    static SHORT data[WAVE_BUFFERS][WAVE_FRAMES];
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    WAVEHDR headers[WAVE_BUFFERS] = { { 0 } };
    IAudioCaptureClient *capture;
    IAudioClient *loopback = NULL;
    WAVEFORMATEX *format = NULL;
    HEARD heard = { 0 };
    HWAVEOUT out = NULL;
    MMRESULT result;
    UINT32 i;

    capture = open_loopback(device, &loopback, &format);
    if (!capture)
        goto done;
    wave.nSamplesPerSec = format->nSamplesPerSec;
    wave.nAvgBytesPerSec = wave.nSamplesPerSec * wave.nBlockAlign;
    result = waveOutOpen(&out, WAVE_MAPPER, &wave, (DWORD_PTR)event, 0, CALLBACK_EVENT);
    ok(result == MMSYSERR_NOERROR, "waveOutOpen %u\n", result);
    if (result != MMSYSERR_NOERROR)
        goto done;
    for (i = 0; i < buffers * WAVE_FRAMES; ++i)
        data[i / WAVE_FRAMES][i % WAVE_FRAMES] = 4096;
    for (i = 0; i < buffers; ++i)
    {
        headers[i].lpData = (char *)data[i];
        headers[i].dwBufferLength = length * sizeof(data[i][0]);
        result = waveOutPrepareHeader(out, &headers[i], sizeof(headers[i]));
        ok(result == MMSYSERR_NOERROR, "waveOutPrepareHeader %u\n", result);
        headers[i].dwFlags |= WHDR_DONE;
    }
    for (i = 0; i < WAVE_WRITES; ++i)
    {
        WAVEHDR *header = &headers[i % buffers];

        while (!(*(volatile DWORD *)&header->dwFlags & WHDR_DONE))
        {
            if (WaitForSingleObject(event, WAIT_MILLISECONDS) == WAIT_OBJECT_0)
                continue;
            ok(FALSE, "buffer %u does not come back\n", i);
            goto done;
        }
        header->dwFlags &= ~WHDR_DONE;
        result = waveOutWrite(out, header, sizeof(*header));
        if (result != MMSYSERR_NOERROR)
            break;
        follow_sound(capture, format, &heard);
    }
    ok(i == WAVE_WRITES, "write %u: %u\n", i, result);
    trace("%u buffers of %u frames: heard %u frames with %u holes, the shortest %u, up to %u without one\n", buffers, length,
          heard.frames, heard.holes, heard.shortest, heard.longest);
    ok(heard.frames >= (WAVE_WRITES - 2 * buffers) * length, "only %u frames of sound\n", heard.frames);
    /* A busy machine can be late for a buffer now and then */
    if (buffers == 1)
        ok(heard.shortest <= length * 3 / 2, "at least %u silent frames between two buffers\n", heard.shortest);
    else
        ok(heard.longest >= WAVE_WRITES / 10 * length, "at most %u frames without a hole\n", heard.longest);

done:
    if (out)
    {
        waveOutReset(out);
        waveOutClose(out);
    }
    if (loopback) IAudioClient_Stop(loopback);
    if (capture) IAudioCaptureClient_Release(capture);
    if (loopback) IAudioClient_Release(loopback);
    CoTaskMemFree(format);
    CloseHandle(event);
}

/* A stream that keeps its buffer full does not make the data of another one wait longer */
static void test_wave_with_background(IMMDevice *device)
{
    BACKGROUND background = { device };
    HANDLE thread;

    background.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    background.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    thread = CreateThread(NULL, 0, background_thread, &background, 0, NULL);
    ok(thread != NULL, "CreateThread %lu\n", GetLastError());
    if (thread)
    {
        SetThreadPriority(thread, THREAD_PRIORITY_TIME_CRITICAL);
        WaitForSingleObject(background.ready, INFINITE);
        ok(background.hr == S_OK, "the background stream does not start %#lx\n", background.hr);
        if (background.hr == S_OK)
            test_wave_buffers(device, 1, 480);
        SetEvent(background.stop);
        WaitForSingleObject(thread, INFINITE);
        ok(background.hr == S_OK, "the background stream ends with %#lx\n", background.hr);
        ok(background.refills >= WAVE_WRITES, "the background stream was filled only %u times\n", background.refills);
        CloseHandle(thread);
    }
    CloseHandle(background.stop);
    CloseHandle(background.ready);
}

/* A started stream that is given no data plays silence, and loopback hears all of it */
static void test_idle_loopback(IMMDevice *device)
{
    HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
    IAudioClient *client = NULL, *loopback = NULL;
    UINT32 packet, frames, period, total = 0, i;
    REFERENCE_TIME duration = 0;
    IAudioCaptureClient *capture;
    WAVEFORMATEX *format = NULL;
    DWORD flags;
    BYTE *bytes;
    HRESULT hr;

    capture = open_loopback(device, &loopback, &format);
    if (!capture)
        goto done;
    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    if (hr == S_OK)
        hr = IAudioClient_GetDevicePeriod(client, &duration, NULL);
    if (hr == S_OK)
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, format, NULL);
    if (hr == S_OK)
        hr = IAudioClient_SetEventHandle(client, event);
    if (hr == S_OK)
        hr = IAudioClient_Start(client);
    ok(hr == S_OK, "the stream does not start %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    period = (UINT32)(duration * format->nSamplesPerSec / 10000000);
    for (i = 0; i < 2 * PERIODS; ++i)
    {
        ok(WaitForSingleObject(event, WAIT_MILLISECONDS) == WAIT_OBJECT_0, "period %u: no event\n", i);
        if (i == PERIODS)
            total = 0;
        while (IAudioCaptureClient_GetNextPacketSize(capture, &packet) == S_OK && packet)
        {
            if (IAudioCaptureClient_GetBuffer(capture, &bytes, &frames, &flags, NULL, NULL) != S_OK)
                break;
            total += frames;
            IAudioCaptureClient_ReleaseBuffer(capture, frames);
        }
    }
    trace("loopback heard %u frames in %u periods of %u\n", total, PERIODS, period);
    ok(total >= (PERIODS - 3) * period, "loopback heard %u frames in %u periods of %u\n", total, PERIODS, period);
    IAudioClient_Stop(client);

done:
    if (loopback) IAudioClient_Stop(loopback);
    if (capture) IAudioCaptureClient_Release(capture);
    if (client) IAudioClient_Release(client);
    if (loopback) IAudioClient_Release(loopback);
    CoTaskMemFree(format);
    CloseHandle(event);
}

START_TEST(streamstart)
{
    IMMDeviceEnumerator *enumerator = NULL;
    IMMDevice *device = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx %#lx\n", hr);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "CoCreateInstance %#lx\n", hr);
    if (hr == S_OK)
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (hr == S_OK)
    {
        test_lead(device);
        test_start(device, 500000);
        test_start(device, 1000000);
        test_wave_buffers(device, WAVE_BUFFERS, WAVE_FRAMES);
        test_wave_buffers(device, 1, 480);
        test_wave_with_background(device);
        test_idle_loopback(device);
        IMMDevice_Release(device);
    }
    else
    {
        skip("there is no output device\n");
    }
    if (enumerator) IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}
