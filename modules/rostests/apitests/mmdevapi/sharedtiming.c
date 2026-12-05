/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared and exclusive render periods, buffer sizes and event cadence
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */
#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ks.h>
#include <ksmedia.h>
#include <setupapi.h>

static const GUID AudioCategory = { STATIC_KSCATEGORY_AUDIO };
static const GUID RenderCategory = { STATIC_KSCATEGORY_RENDER };
static const GUID CaptureCategory = { STATIC_KSCATEGORY_CAPTURE };
static const DEVPROPKEY PacketSizeConstraintsKey =
    { { 0x13e004d6, 0xb066, 0x43bd, { 0x91, 0x3b, 0xa4, 0x15, 0xcd, 0x13, 0xda, 0x87 } }, 2 };
static const PROPERTYKEY DeviceFormatKey =
    { { 0xf19f064d, 0x082c, 0x4e27, { 0xbc, 0x73, 0x68, 0x82, 0xa1, 0xbb, 0x8e, 0x4c } }, 0 };
static const PROPERTYKEY OEMFormatKey =
    { { 0xe4870e26, 0x3cc5, 0x4cd2, { 0xba, 0x46, 0xca, 0x0a, 0x9a, 0x70, 0xed, 0x04 } }, 3 };

static KSAUDIO_PACKETSIZE_CONSTRAINTS packet_constraints;
static BOOL have_packet_constraints;

static void test_packet_constraints(void)
{
    SP_DEVICE_INTERFACE_DATA iface, alias;
    BYTE buffer[512];
    DEVPROPTYPE type;
    DWORD size, index, wave = 0, published = 0;
    HDEVINFO set;
    BOOL is_wave, found;

    set = SetupDiGetClassDevsW(&AudioCategory, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW %lu\n", GetLastError());
    if (set == INVALID_HANDLE_VALUE) return;
    for (index = 0;; ++index)
    {
        iface.cbSize = sizeof(iface);
        if (!SetupDiEnumDeviceInterfaces(set, NULL, &AudioCategory, index, &iface)) break;
        alias.cbSize = sizeof(alias);
        is_wave = SetupDiGetDeviceInterfaceAlias(set, &iface, &RenderCategory, &alias) ||
                  SetupDiGetDeviceInterfaceAlias(set, &iface, &CaptureCategory, &alias);
        type = 0;
        size = 0;
        SetLastError(0xdeadbeef);
        found = SetupDiGetDeviceInterfacePropertyW(set, &iface, &PacketSizeConstraintsKey, &type, buffer,
                                                   sizeof(buffer), &size, 0);
        trace("interface %lu wave %d constraints %d error %lu type %#lx size %lu\n", index, is_wave, found,
              found ? 0 : GetLastError(), type, size);
        wave += is_wave;
        if (!found)
        {
            ok(GetLastError() == ERROR_NOT_FOUND, "interface %lu: error %lu\n", index, GetLastError());
            continue;
        }
        ++published;
        ok(is_wave, "interface %lu: constraints on a non-wave filter\n", index);
        ok(type == DEVPROP_TYPE_BINARY, "interface %lu: type %#lx\n", index, type);
        ok(size == sizeof(KSAUDIO_PACKETSIZE_CONSTRAINTS), "interface %lu: size %lu\n", index, size);
        if (size < FIELD_OFFSET(KSAUDIO_PACKETSIZE_CONSTRAINTS, ProcessingModeConstraints)) continue;
        memcpy(&packet_constraints, buffer, min(size, sizeof(packet_constraints)));
        ok(packet_constraints.MinPacketPeriodInHns > 0, "interface %lu: minimum %lu\n", index,
           packet_constraints.MinPacketPeriodInHns);
        ok(!(packet_constraints.PacketSizeFileAlignment & (packet_constraints.PacketSizeFileAlignment + 1)),
           "interface %lu: alignment %lu\n", index, packet_constraints.PacketSizeFileAlignment);
        ok(!packet_constraints.Reserved, "interface %lu: reserved %lu\n", index, packet_constraints.Reserved);
        ok(!packet_constraints.NumProcessingModeConstraints, "interface %lu: %lu modes\n", index,
           packet_constraints.NumProcessingModeConstraints);
        trace("interface %lu: min %lu hns align %lu reserved %lu modes %lu\n", index,
              packet_constraints.MinPacketPeriodInHns, packet_constraints.PacketSizeFileAlignment,
              packet_constraints.Reserved, packet_constraints.NumProcessingModeConstraints);
        have_packet_constraints = TRUE;
    }
    SetupDiDestroyDeviceInfoList(set);
    ok(wave > 0, "no wave filter\n");
    ok(published == wave, "%lu of %lu wave filters publish packet constraints\n", published, wave);
}

static UINT32 aligned_frames(UINT32 frames, const WAVEFORMATEX *device_format)
{
    UINT32 bytes = frames * device_format->nBlockAlign;

    bytes = (bytes + packet_constraints.PacketSizeFileAlignment) & ~packet_constraints.PacketSizeFileAlignment;
    return (bytes + device_format->nBlockAlign - 1) / device_format->nBlockAlign;
}

static REFERENCE_TIME frames_to_hns(UINT32 frames, UINT32 rate)
{
    return ((REFERENCE_TIME)frames * 10000000 + rate / 2) / rate;
}

static BOOL get_device_format(IMMDevice *device, WAVEFORMATEX *device_format)
{
    IPropertyStore *store = NULL;
    PROPVARIANT value;
    BOOL ret = FALSE;
    HRESULT hr;

    hr = IMMDevice_OpenPropertyStore(device, STGM_READ, &store);
    ok(hr == S_OK, "OpenPropertyStore %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    PropVariantInit(&value);
    hr = IPropertyStore_GetValue(store, &DeviceFormatKey, &value);
    ok(hr == S_OK && value.vt == VT_BLOB && value.blob.cbSize >= sizeof(WAVEFORMATEX),
       "DeviceFormat %#lx vt %u\n", hr, value.vt);
    if (hr == S_OK && value.vt == VT_BLOB && value.blob.cbSize >= sizeof(WAVEFORMATEX))
    {
        *device_format = *(WAVEFORMATEX *)value.blob.pBlobData;
        trace("device format %u Hz %u ch %u bits align %u\n", (UINT)device_format->nSamplesPerSec,
              device_format->nChannels, device_format->wBitsPerSample, device_format->nBlockAlign);
        ret = device_format->nBlockAlign && device_format->nSamplesPerSec;
    }
    PropVariantClear(&value);
    IPropertyStore_Release(store);
    return ret;
}

static UINT32 expected_default_frames(const WAVEFORMATEX *device_format)
{
    return aligned_frames(device_format->nSamplesPerSec / 100, device_format);
}

static UINT32 expected_minimum_frames(const WAVEFORMATEX *device_format)
{
    UINT32 frames = (UINT32)(((ULONGLONG)packet_constraints.MinPacketPeriodInHns * device_format->nSamplesPerSec +
                              10000000 - 1) / 10000000);

    return aligned_frames(frames, device_format);
}

static IAudioClient *activate_client(IMMDevice *device)
{
    IAudioClient *client = NULL;
    HRESULT hr;

    hr = IMMDevice_Activate(device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    ok(hr == S_OK, "Activate %#lx\n", hr);
    return SUCCEEDED(hr) ? client : NULL;
}

static void test_periods(IMMDevice *device, EDataFlow flow)
{
    REFERENCE_TIME def = 0, min = 0;
    WAVEFORMATEX device_format;
    IAudioClient *client;
    HRESULT hr;

    client = activate_client(device);
    if (!client) return;
    hr = IAudioClient_GetDevicePeriod(client, &def, &min);
    ok(hr == S_OK, "GetDevicePeriod %#lx\n", hr);
    trace("flow %u default period %lu minimum %lu\n", flow, (ULONG)def, (ULONG)min);
    ok(min > 0 && min <= def, "minimum period %lu\n", (ULONG)min);
    if (have_packet_constraints && get_device_format(device, &device_format))
    {
        ok(def == frames_to_hns(expected_default_frames(&device_format), device_format.nSamplesPerSec),
           "flow %u default period %lu\n", flow, (ULONG)def);
        ok(min == frames_to_hns(expected_minimum_frames(&device_format), device_format.nSamplesPerSec),
           "flow %u minimum period %lu\n", flow, (ULONG)min);
        if (device_format.nSamplesPerSec == 48000)
        {
            ok(def == 100000, "default period %lu\n", (ULONG)def);
            ok(min == 26667, "minimum period %lu\n", (ULONG)min);
        }
    }
    IAudioClient_Release(client);
}

static BOOL exclusive_supported(IAudioClient *client, DWORD rate)
{
    WAVEFORMATEXTENSIBLE format = { { WAVE_FORMAT_EXTENSIBLE, 2, rate, rate * 4, 4, 16,
                                      sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX) } };

    format.Samples.wValidBitsPerSample = 16;
    format.dwChannelMask = KSAUDIO_SPEAKER_STEREO;
    format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    return IAudioClient_IsFormatSupported(client, AUDCLNT_SHAREMODE_EXCLUSIVE, &format.Format, NULL) == S_OK;
}

static void test_default_format(IMMDevice *device, EDataFlow flow)
{
    WAVEFORMATEXTENSIBLE *mix = NULL;
    WAVEFORMATEX device_format;
    IPropertyStore *store = NULL;
    IAudioClient *client;
    PROPVARIANT oem;
    HRESULT hr;

    if (!get_device_format(device, &device_format)) return;
    client = activate_client(device);
    if (!client) return;
    hr = IAudioClient_GetMixFormat(client, (WAVEFORMATEX **)&mix);
    ok(hr == S_OK, "GetMixFormat %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(mix->Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE, "flow %u mix tag %#x\n", flow, mix->Format.wFormatTag);
        ok(IsEqualGUID(&mix->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) && mix->Format.wBitsPerSample == 32,
           "flow %u mix sub %08lx bits %u\n", flow, mix->SubFormat.Data1, mix->Format.wBitsPerSample);
        ok(mix->Format.nSamplesPerSec == device_format.nSamplesPerSec && mix->Format.nChannels == device_format.nChannels,
           "flow %u mix %lu Hz %u ch, device %lu Hz %u ch\n", flow, mix->Format.nSamplesPerSec, mix->Format.nChannels,
           device_format.nSamplesPerSec, device_format.nChannels);
    }
    hr = IMMDevice_OpenPropertyStore(device, STGM_READ, &store);
    ok(hr == S_OK, "OpenPropertyStore %#lx\n", hr);
    PropVariantInit(&oem);
    if (store) hr = IPropertyStore_GetValue(store, &OEMFormatKey, &oem);
    if (store)
    {
        ok(hr == S_OK && oem.vt == VT_EMPTY, "flow %u OEMFormat %#lx vt %u\n", flow, hr, oem.vt);
        if (exclusive_supported(client, 44100) && exclusive_supported(client, 48000) && device_format.wBitsPerSample == 16)
        {
            ok(device_format.nSamplesPerSec == (flow == eCapture ? 44100 : 48000), "flow %u device format %lu Hz\n",
               flow, device_format.nSamplesPerSec);
            ok(device_format.nChannels == 2 && device_format.nBlockAlign == 4 &&
               device_format.wFormatTag == WAVE_FORMAT_EXTENSIBLE, "flow %u device format tag %#x %u ch align %u\n",
               flow, device_format.wFormatTag, device_format.nChannels, device_format.nBlockAlign);
        }
        else
            skip("flow %u: 16-bit stereo 44.1 and 48 kHz not both supported\n", flow);
    }
    PropVariantClear(&oem);
    if (store) IPropertyStore_Release(store);
    CoTaskMemFree(mix);
    IAudioClient_Release(client);
}

static void test_buffer_sizes(IMMDevice *device, EDataFlow flow)
{
    static const REFERENCE_TIME durations[] = { 0, 1, 50000, 100000, 200000, 220000, 300000, 500000, 1000000, 20000000 };
    static const DWORD flags[] = { 0, AUDCLNT_STREAMFLAGS_EVENTCALLBACK };
    WAVEFORMATEX device_format;
    BOOL have_device_format;
    unsigned i, j;

    have_device_format = have_packet_constraints && get_device_format(device, &device_format);

    for (j = 0; j < ARRAY_SIZE(flags); ++j)
    {
        for (i = 0; i < ARRAY_SIZE(durations); ++i)
        {
            IAudioClient *client = activate_client(device);
            WAVEFORMATEX *format = NULL;
            REFERENCE_TIME latency = 0;
            UINT32 frames = 0;
            HRESULT hr;

            if (!client) return;
            hr = IAudioClient_GetMixFormat(client, &format);
            ok(hr == S_OK, "GetMixFormat %#lx\n", hr);
            if (FAILED(hr)) { IAudioClient_Release(client); return; }
            hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, flags[j], durations[i], 0, format, NULL);
            ok(hr == S_OK, "flags %#lx duration %lu: Initialize %#lx\n", flags[j], (ULONG)durations[i], hr);
            if (SUCCEEDED(hr))
            {
                UINT32 requested = (UINT32)(durations[i] * format->nSamplesPerSec / 10000000);

                hr = IAudioClient_GetBufferSize(client, &frames);
                ok(hr == S_OK, "GetBufferSize %#lx\n", hr);
                hr = IAudioClient_GetStreamLatency(client, &latency);
                ok(hr == S_OK, "GetStreamLatency %#lx\n", hr);
                ok(frames >= requested, "flags %#lx duration %lu: buffer %u\n", flags[j], (ULONG)durations[i], frames);
                if (flow == eRender && format->nSamplesPerSec == 48000)
                    ok(frames == max(requested, 1056), "flags %#lx duration %lu: buffer %u\n", flags[j],
                       (ULONG)durations[i], frames);
                if (have_device_format && device_format.nSamplesPerSec == format->nSamplesPerSec)
                    ok(frames == max(requested, 2 * expected_default_frames(&device_format) + format->nSamplesPerSec / 500),
                       "flow %u rate %lu flags %#lx duration %lu: buffer %u\n", flow, format->nSamplesPerSec, flags[j],
                       (ULONG)durations[i], frames);
            }
            CoTaskMemFree(format);
            IAudioClient_Release(client);
        }
    }
}

static void test_event_cadence(IMMDevice *device)
{
    IAudioClient *client = activate_client(device);
    IAudioRenderClient *render = NULL;
    WAVEFORMATEX *format = NULL;
    LARGE_INTEGER frequency, start, previous, now;
    LONGLONG gap, max_gap = 0, min_gap = MAXLONGLONG, period_ticks;
    REFERENCE_TIME period = 0;
    UINT32 period_frames;
    unsigned late = 0, irregular = 0, first_irregular = 0;
    UINT32 frames = 0, padding, last_padding, consumed, min_consumed = MAXDWORD, max_consumed = 0;
    unsigned wakes = 0, timeouts = 0, starved = 0;
    HANDLE event = NULL;
    BYTE *data;
    HRESULT hr;

    if (!client) return;
    hr = IAudioClient_GetMixFormat(client, &format);
    ok(hr == S_OK, "GetMixFormat %#lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, format, NULL);
    ok(hr == S_OK, "Initialize %#lx\n", hr);
    if (FAILED(hr)) goto done;
    IAudioClient_GetDevicePeriod(client, &period, NULL);
    period_frames = (UINT32)(period * format->nSamplesPerSec / 10000000);
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IAudioClient_SetEventHandle(client, event);
    ok(hr == S_OK, "SetEventHandle %#lx\n", hr);
    IAudioClient_GetBufferSize(client, &frames);
    hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render);
    ok(hr == S_OK, "GetService %#lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IAudioRenderClient_GetBuffer(render, frames, &data);
    ok(hr == S_OK, "GetBuffer %#lx\n", hr);
    if (FAILED(hr)) goto done;
    IAudioRenderClient_ReleaseBuffer(render, frames, AUDCLNT_BUFFERFLAGS_SILENT);
    ok(WaitForSingleObject(event, 0) == WAIT_TIMEOUT, "event signaled by the prefill ReleaseBuffer\n");

    QueryPerformanceFrequency(&frequency);
    period_ticks = period * frequency.QuadPart / 10000000;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    hr = IAudioClient_Start(client);
    ok(hr == S_OK, "Start %#lx\n", hr);
    QueryPerformanceCounter(&start);
    previous = start;
    last_padding = frames;
    for (;;)
    {
        if (WaitForSingleObject(event, 1000) != WAIT_OBJECT_0)
        {
            if (++timeouts > 2) break;
            continue;
        }
        QueryPerformanceCounter(&now);
        IAudioClient_GetCurrentPadding(client, &padding);
        consumed = last_padding - padding;
        if (++wakes > 1)
        {
            gap = now.QuadPart - previous.QuadPart;
            if (gap > max_gap) max_gap = gap;
            if (gap < min_gap) min_gap = gap;
            if (gap > 2 * period_ticks) ++late;
            if (consumed > max_consumed) max_consumed = consumed;
            if (consumed < min_consumed) min_consumed = consumed;
            if (!padding) ++starved;
            if (consumed != period_frames && !irregular++) first_irregular = wakes;
        }
        previous = now;
        if (frames > padding && SUCCEEDED(IAudioRenderClient_GetBuffer(render, frames - padding, &data)))
            IAudioRenderClient_ReleaseBuffer(render, frames - padding, AUDCLNT_BUFFERFLAGS_SILENT);
        last_padding = frames;
        if (now.QuadPart - start.QuadPart >= 2 * frequency.QuadPart) break;
    }
    IAudioClient_Stop(client);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    trace("irregular wakes %u, first at wake %u\n", irregular, first_irregular);
    trace("buffer %u wakes %u late %u gap min %lu max %lu us consumed min %u max %u\n", frames, wakes, late,
          (ULONG)(min_gap * 1000000 / frequency.QuadPart), (ULONG)(max_gap * 1000000 / frequency.QuadPart),
          min_consumed, max_consumed);
    ok(!timeouts, "%u event timeouts\n", timeouts);
    ok(wakes >= 190 && wakes <= 210, "%u wakes in 2 s\n", wakes);
    ok(min_consumed == period_frames && max_consumed == period_frames, "consumed %u to %u frames per wake, period %u\n",
       min_consumed, max_consumed, period_frames);
    ok(!starved, "%u starved wakes\n", starved);
    ok(!late, "%u wakes more than 2 periods late\n", late);

done:
    if (event) CloseHandle(event);
    if (render) IAudioRenderClient_Release(render);
    CoTaskMemFree(format);
    IAudioClient_Release(client);
}

static IAudioClient *initialize_exclusive(IMMDevice *device, const WAVEFORMATEX *format, REFERENCE_TIME period,
                                          UINT32 *frames)
{
    IAudioClient *client = activate_client(device);
    HRESULT hr;

    if (!client) return NULL;
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                 period, period, format, NULL);
    if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED)
    {
        IAudioClient_GetBufferSize(client, frames);
        IAudioClient_Release(client);
        trace("exclusive period %lu not aligned, %u frames\n", (ULONG)period, *frames);
        period = (REFERENCE_TIME)(10000000.0 * *frames / format->nSamplesPerSec + 0.5);
        client = activate_client(device);
        if (!client) return NULL;
        hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                     period, period, format, NULL);
    }
    ok(hr == S_OK || hr == AUDCLNT_E_DEVICE_IN_USE, "exclusive Initialize %#lx\n", hr);
    if (FAILED(hr))
    {
        if (hr == AUDCLNT_E_DEVICE_IN_USE) skip("exclusive device in use\n");
        IAudioClient_Release(client);
        return NULL;
    }
    hr = IAudioClient_GetBufferSize(client, frames);
    ok(hr == S_OK && *frames, "exclusive GetBufferSize %#lx %u\n", hr, *frames);
    return client;
}

static void test_exclusive_cadence(IMMDevice *device)
{
    IAudioClient *client;
    IAudioRenderClient *render = NULL;
    WAVEFORMATEX format;
    LARGE_INTEGER frequency, start, previous, now;
    LONGLONG gap, max_gap = 0, min_gap = MAXLONGLONG, period_ticks;
    REFERENCE_TIME period = 0;
    UINT32 frames = 0;
    unsigned wakes = 0, timeouts = 0, late = 0, early = 0, failed = 0;
    HANDLE event = NULL;
    DWORD wait;
    BYTE *data;
    HRESULT hr;

    ZeroMemory(&format, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = 48000;
    format.wBitsPerSample = 16;
    format.nBlockAlign = 4;
    format.nAvgBytesPerSec = 48000 * 4;
    client = activate_client(device);
    if (!client) return;
    IAudioClient_GetDevicePeriod(client, &period, NULL);
    IAudioClient_Release(client);
    client = initialize_exclusive(device, &format, period, &frames);
    if (!client || !frames) goto done;
    trace("exclusive device period %lu buffer %u\n", (ULONG)period, frames);
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IAudioClient_SetEventHandle(client, event);
    ok(hr == S_OK, "SetEventHandle %#lx\n", hr);
    hr = IAudioClient_GetService(client, &IID_IAudioRenderClient, (void **)&render);
    ok(hr == S_OK, "GetService %#lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IAudioRenderClient_GetBuffer(render, frames, &data);
    ok(hr == S_OK, "GetBuffer %#lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IAudioRenderClient_ReleaseBuffer(render, frames, AUDCLNT_BUFFERFLAGS_SILENT);
    ok(hr == S_OK, "ReleaseBuffer %#lx\n", hr);
    wait = WaitForSingleObject(event, 0);
    ok(wait == WAIT_TIMEOUT, "event signaled by the prefill ReleaseBuffer, %lu\n", wait);

    QueryPerformanceFrequency(&frequency);
    period_ticks = (LONGLONG)frames * frequency.QuadPart / format.nSamplesPerSec;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    hr = IAudioClient_Start(client);
    ok(hr == S_OK, "Start %#lx\n", hr);
    QueryPerformanceCounter(&start);
    previous = start;
    for (;;)
    {
        if (WaitForSingleObject(event, 1000) != WAIT_OBJECT_0)
        {
            if (++timeouts > 2) break;
            continue;
        }
        QueryPerformanceCounter(&now);
        if (++wakes > 1)
        {
            gap = now.QuadPart - previous.QuadPart;
            if (gap > max_gap) max_gap = gap;
            if (gap < min_gap) min_gap = gap;
            if (gap > 2 * period_ticks) ++late;
        }
        previous = now;
        if (SUCCEEDED(IAudioRenderClient_GetBuffer(render, frames, &data)))
        {
            IAudioRenderClient_ReleaseBuffer(render, frames, AUDCLNT_BUFFERFLAGS_SILENT);
            if (WaitForSingleObject(event, 0) == WAIT_OBJECT_0)
                ++early;
        }
        else
            ++failed;
        if (now.QuadPart - start.QuadPart >= 2 * frequency.QuadPart) break;
    }
    IAudioClient_Stop(client);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    trace("exclusive buffer %u wakes %u late %u early %u gap min %lu max %lu us\n", frames, wakes, late, early,
          (ULONG)(min_gap * 1000000 / frequency.QuadPart), (ULONG)(max_gap * 1000000 / frequency.QuadPart));
    ok(!timeouts, "%u exclusive event timeouts\n", timeouts);
    ok(!failed, "%u exclusive GetBuffer failures\n", failed);
    ok(wakes >= 2 * format.nSamplesPerSec / frames * 95 / 100 && wakes <= 2 * format.nSamplesPerSec / frames * 105 / 100,
       "%u exclusive wakes in 2 s, period %u frames\n", wakes, frames);
    ok(!early, "%u exclusive ReleaseBuffer calls left the event signaled\n", early);
    ok(!late, "%u exclusive wakes more than 2 periods late\n", late);

done:
    if (event) CloseHandle(event);
    if (render) IAudioRenderClient_Release(render);
    if (client) IAudioClient_Release(client);
}

static void test_capture_cadence(IMMDevice *device)
{
    IAudioClient *client = activate_client(device);
    IAudioCaptureClient *capture = NULL;
    WAVEFORMATEX *format = NULL;
    LARGE_INTEGER frequency, start, now;
    REFERENCE_TIME period = 0, min_period = 0;
    UINT32 frames = 0, packet, min_packet = MAXDWORD, max_packet = 0, total = 0;
    unsigned wakes = 0, timeouts = 0, packets = 0, empty = 0;
    DWORD flags;
    HANDLE event = NULL;
    BYTE *data;
    HRESULT hr;

    if (!client) return;
    hr = IAudioClient_GetDevicePeriod(client, &period, &min_period);
    ok(hr == S_OK, "capture GetDevicePeriod %#lx\n", hr);
    trace("capture default period %lu min %lu\n", (ULONG)period, (ULONG)min_period);
    hr = IAudioClient_GetMixFormat(client, &format);
    ok(hr == S_OK, "capture GetMixFormat %#lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, format, NULL);
    ok(hr == S_OK, "capture Initialize %#lx\n", hr);
    if (FAILED(hr)) goto done;
    IAudioClient_GetBufferSize(client, &frames);
    event = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = IAudioClient_SetEventHandle(client, event);
    ok(hr == S_OK, "capture SetEventHandle %#lx\n", hr);
    hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient, (void **)&capture);
    ok(hr == S_OK, "capture GetService %#lx\n", hr);
    if (FAILED(hr)) goto done;
    QueryPerformanceFrequency(&frequency);
    hr = IAudioClient_Start(client);
    ok(hr == S_OK, "capture Start %#lx\n", hr);
    QueryPerformanceCounter(&start);
    for (;;)
    {
        if (WaitForSingleObject(event, 1000) != WAIT_OBJECT_0)
        {
            if (++timeouts > 2) break;
            continue;
        }
        ++wakes;
        if (IAudioCaptureClient_GetNextPacketSize(capture, &packet) == S_OK && !packet) ++empty;
        while (IAudioCaptureClient_GetBuffer(capture, &data, &packet, &flags, NULL, NULL) == S_OK)
        {
            ++packets;
            total += packet;
            if (packet < min_packet) min_packet = packet;
            if (packet > max_packet) max_packet = packet;
            IAudioCaptureClient_ReleaseBuffer(capture, packet);
        }
        QueryPerformanceCounter(&now);
        if (now.QuadPart - start.QuadPart >= 2 * frequency.QuadPart) break;
    }
    IAudioClient_Stop(client);
    trace("capture rate %lu period %lu min %lu buffer %u wakes %u empty %u packets %u frames %u packet %u..%u\n",
          format->nSamplesPerSec, (ULONG)period, (ULONG)min_period, frames, wakes, empty, packets, total, min_packet, max_packet);
    ok(!timeouts, "%u capture event timeouts\n", timeouts);
    ok(wakes >= 150, "%u capture wakes in 2 s\n", wakes);
    ok(empty * 20 <= wakes, "%u of %u capture wakes found no packet\n", empty, wakes);
    ok(max_packet && max_packet <= frames, "capture packets %u..%u frames, buffer %u\n", min_packet, max_packet, frames);

done:
    if (event) CloseHandle(event);
    if (capture) IAudioCaptureClient_Release(capture);
    CoTaskMemFree(format);
    IAudioClient_Release(client);
}

START_TEST(sharedtiming)
{
    IMMDeviceEnumerator *enumerator = NULL;
    IMMDevice *device = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&enumerator);
    ok(hr == S_OK, "Create enumerator %#lx\n", hr);
    if (FAILED(hr)) goto done;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (FAILED(hr))
    {
        skip("No render endpoint, %#lx\n", hr);
        goto done;
    }
    test_packet_constraints();
    test_default_format(device, eRender);
    test_periods(device, eRender);
    test_buffer_sizes(device, eRender);
    test_event_cadence(device);
    test_exclusive_cadence(device);
    IMMDevice_Release(device);
    device = NULL;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eCapture, eConsole, &device);
    if (FAILED(hr))
    {
        skip("No capture endpoint, %#lx\n", hr);
        goto done;
    }
    test_default_format(device, eCapture);
    test_periods(device, eCapture);
    test_buffer_sizes(device, eCapture);
    test_capture_cadence(device);
done:
    if (device) IMMDevice_Release(device);
    if (enumerator) IMMDeviceEnumerator_Release(enumerator);
    CoUninitialize();
}
