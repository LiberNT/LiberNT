/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Arguments and order of the calls of an audio stream
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <mmreg.h>

#define ok_hr_is(call, expected) \
    do { HRESULT Hr_ = (call); ok(Hr_ == (expected), "%s " #call ": 0x%08lx, expected 0x%08lx\n", FlowName, Hr_, (HRESULT)(expected)); } while (0)

#define BUFFER_TIME 5000000 /* half a second */

static const IID UnknownService = { 0x2b7a6f54, 0x0c1d, 0x4c5e, { 0xa1, 0x33, 0x84, 0x5d, 0x6e, 0x7f, 0x80, 0x91 } };
static IMMDevice *Device;
static EDataFlow Flow;
static const char *FlowName;

static IAudioClient *Activate(void)
{
    IAudioClient *Client = NULL;

    ok_hr_is(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client), S_OK);
    return Client;
}

/* A client that is initialized in shared mode with the mix format */
static IAudioClient *Open(DWORD Flags, WAVEFORMATEX **Format)
{
    IAudioClient *Client = Activate();
    HRESULT hr;

    if (!Client)
        return NULL;
    hr = IAudioClient_GetMixFormat(Client, Format);
    ok(hr == S_OK, "%s GetMixFormat: 0x%08lx\n", FlowName, hr);
    if (SUCCEEDED(hr))
    {
        hr = IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, Flags, BUFFER_TIME, 0, *Format, NULL);
        ok(hr == S_OK, "%s Initialize with 0x%lx: 0x%08lx\n", FlowName, Flags, hr);
        if (SUCCEEDED(hr))
            return Client;
        CoTaskMemFree(*Format);
    }
    IAudioClient_Release(Client);
    return NULL;
}

static void TestBeforeInitialize(void)
{
    IAudioClient *Client = Activate();
    REFERENCE_TIME Normal = 0, Minimum = 0, Latency;
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    void *Service = (void *)1;
    UINT32 Frames;

    if (!Client)
        return;
    ok_hr_is(IAudioClient_GetBufferSize(Client, &Frames), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_GetCurrentPadding(Client, &Frames), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_GetStreamLatency(Client, &Latency), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_Start(Client), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_Stop(Client), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_Reset(Client), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_SetEventHandle(Client, Event), AUDCLNT_E_NOT_INITIALIZED);
    ok_hr_is(IAudioClient_GetService(Client, &IID_IAudioClock, &Service), AUDCLNT_E_NOT_INITIALIZED);
    ok(Service == NULL, "%s service %p\n", FlowName, Service);
    ok_hr_is(IAudioClient_GetService(Client, &IID_IAudioClock, NULL), E_POINTER);

    ok_hr_is(IAudioClient_GetMixFormat(Client, NULL), E_POINTER);
    ok_hr_is(IAudioClient_GetDevicePeriod(Client, NULL, NULL), E_POINTER);
    ok_hr_is(IAudioClient_GetDevicePeriod(Client, &Normal, NULL), S_OK);
    ok_hr_is(IAudioClient_GetDevicePeriod(Client, NULL, &Minimum), S_OK);
    ok(Minimum > 0 && Minimum <= Normal, "%s periods %I64d and %I64d\n", FlowName, Minimum, Normal);
    CloseHandle(Event);
    IAudioClient_Release(Client);
}

static void TestFormats(void)
{
    IAudioClient *Client = Activate();
    WAVEFORMATEX *Mix, *Closest;
    WAVEFORMATEX Odd = { WAVE_FORMAT_PCM, 2, 12345, 12345 * 4, 4, 16, 0 };
    HRESULT hr;

    if (!Client)
        return;
    if (IAudioClient_GetMixFormat(Client, &Mix) != S_OK)
    {
        IAudioClient_Release(Client);
        return;
    }
    Closest = (WAVEFORMATEX *)1;
    ok_hr_is(IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_SHARED, Mix, &Closest), S_OK);
    ok(Closest == NULL, "%s closest format %p\n", FlowName, Closest);
    ok_hr_is(IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_SHARED, NULL, &Closest), E_POINTER);
    ok_hr_is(IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_SHARED, Mix, NULL), E_POINTER);
    ok_hr_is(IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_EXCLUSIVE, NULL, NULL), E_POINTER);
    Closest = NULL;
    ok_hr_is(IAudioClient_IsFormatSupported(Client, (AUDCLNT_SHAREMODE)2, Mix, &Closest), E_INVALIDARG);

    Closest = NULL;
    hr = IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_SHARED, &Odd, &Closest);
    ok(hr == S_FALSE || hr == AUDCLNT_E_UNSUPPORTED_FORMAT, "%s shared at 12345 Hz: 0x%08lx\n", FlowName, hr);
    ok((hr == S_FALSE) == (Closest != NULL), "%s 0x%08lx with the closest format %p\n", FlowName, hr, Closest);
    if (hr == S_FALSE && Closest)
        ok(Closest->nSamplesPerSec == Mix->nSamplesPerSec, "%s closest rate %lu, mix rate %lu\n", FlowName,
           Closest->nSamplesPerSec, Mix->nSamplesPerSec);
    CoTaskMemFree(Closest);
    Closest = (WAVEFORMATEX *)1;
    ok_hr_is(IAudioClient_IsFormatSupported(Client, AUDCLNT_SHAREMODE_EXCLUSIVE, &Odd, &Closest), AUDCLNT_E_UNSUPPORTED_FORMAT);
    ok(Closest == NULL, "%s closest format %p in exclusive mode\n", FlowName, Closest);
    CoTaskMemFree(Mix);
    IAudioClient_Release(Client);
}

/* Every case gets a new client: one that failed once may refuse the next call */
static void CheckInitialize(AUDCLNT_SHAREMODE Share, DWORD Flags, REFERENCE_TIME Duration, REFERENCE_TIME Period,
                            const WAVEFORMATEX *Format, HRESULT Expected, const char *What)
{
    IAudioClient *Client = Activate();
    HRESULT hr;

    if (!Client)
        return;
    hr = IAudioClient_Initialize(Client, Share, Flags, Duration, Period, Format, NULL);
    ok(hr == Expected, "%s %s: 0x%08lx, expected 0x%08lx\n", FlowName, What, hr, Expected);
    IAudioClient_Release(Client);
}

static void TestInitialize(void)
{
    WAVEFORMATEX Odd = { WAVE_FORMAT_PCM, 2, 12345, 12345 * 4, 4, 16, 0 };
    IAudioClient *Client;
    WAVEFORMATEX *Mix;

    if (!(Client = Open(0, &Mix)))
        return;
    ok_hr_is(IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, 0, BUFFER_TIME, 0, Mix, NULL), AUDCLNT_E_ALREADY_INITIALIZED);
    IAudioClient_Release(Client);

    CheckInitialize(AUDCLNT_SHAREMODE_SHARED, 0, BUFFER_TIME, 0, NULL, E_POINTER, "no format");
    CheckInitialize((AUDCLNT_SHAREMODE)2, 0, BUFFER_TIME, 0, Mix, E_INVALIDARG, "unknown share mode");
    CheckInitialize(AUDCLNT_SHAREMODE_SHARED, 0, BUFFER_TIME, 0, &Odd, AUDCLNT_E_UNSUPPORTED_FORMAT, "12345 Hz");
    CheckInitialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_CROSSPROCESS, BUFFER_TIME, 0, Mix, E_INVALIDARG,
                    "a session of other processes in exclusive mode");
    CheckInitialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, BUFFER_TIME, 0, Mix,
                    Flow == eRender ? S_OK : AUDCLNT_E_WRONG_ENDPOINT_TYPE, "loopback");
    if (Flow == eRender)
        CheckInitialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_LOOPBACK, BUFFER_TIME, 0, Mix, E_INVALIDARG,
                        "loopback in exclusive mode");
    CoTaskMemFree(Mix);
}

static void TestStates(void)
{
    UINT32 Size = 0, Padding = MAXUINT32;
    REFERENCE_TIME Latency = -1;
    IAudioClient *Client;
    WAVEFORMATEX *Mix;
    HANDLE Event;

    if (!(Client = Open(0, &Mix)))
        return;
    ok_hr_is(IAudioClient_GetBufferSize(Client, NULL), E_POINTER);
    ok_hr_is(IAudioClient_GetBufferSize(Client, &Size), S_OK);
    ok(Size >= Mix->nSamplesPerSec / 2, "%s buffer of %u frames at %lu Hz\n", FlowName, Size, Mix->nSamplesPerSec);
    ok_hr_is(IAudioClient_GetCurrentPadding(Client, NULL), E_POINTER);
    ok_hr_is(IAudioClient_GetCurrentPadding(Client, &Padding), S_OK);
    ok(Padding == 0, "%s padding %u before the start\n", FlowName, Padding);
    ok_hr_is(IAudioClient_GetStreamLatency(Client, NULL), E_POINTER);
    ok_hr_is(IAudioClient_GetStreamLatency(Client, &Latency), S_OK);
    ok(Latency >= 0, "%s latency %I64d\n", FlowName, Latency);

    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok_hr_is(IAudioClient_SetEventHandle(Client, Event), AUDCLNT_E_EVENTHANDLE_NOT_EXPECTED);
    ok_hr_is(IAudioClient_Stop(Client), S_FALSE);
    ok_hr_is(IAudioClient_Start(Client), S_OK);
    ok_hr_is(IAudioClient_Start(Client), AUDCLNT_E_NOT_STOPPED);
    ok_hr_is(IAudioClient_Reset(Client), AUDCLNT_E_NOT_STOPPED);
    ok_hr_is(IAudioClient_Stop(Client), S_OK);
    ok_hr_is(IAudioClient_Stop(Client), S_FALSE);
    ok_hr_is(IAudioClient_Reset(Client), S_OK);
    IAudioClient_Release(Client);
    CoTaskMemFree(Mix);

    if ((Client = Open(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, &Mix)))
    {
        ok_hr_is(IAudioClient_Start(Client), AUDCLNT_E_EVENTHANDLE_NOT_SET);
        ok_hr_is(IAudioClient_SetEventHandle(Client, NULL), E_INVALIDARG);
        ok_hr_is(IAudioClient_SetEventHandle(Client, Event), S_OK);
        ok_hr_is(IAudioClient_Start(Client), S_OK);
        ok_hr_is(IAudioClient_Stop(Client), S_OK);
        IAudioClient_Release(Client);
        CoTaskMemFree(Mix);
    }
    CloseHandle(Event);
}

static void TestServices(void)
{
    static const IID *const Services[] = { &IID_IAudioClock, &IID_IAudioSessionControl, &IID_IAudioStreamVolume,
                                           &IID_IChannelAudioVolume, &IID_ISimpleAudioVolume };
    const IID *Right = Flow == eRender ? &IID_IAudioRenderClient : &IID_IAudioCaptureClient;
    const IID *Wrong = Flow == eRender ? &IID_IAudioCaptureClient : &IID_IAudioRenderClient;
    IUnknown *Service, *Again;
    IAudioClient *Client;
    WAVEFORMATEX *Mix;
    UINT i;

    if (!(Client = Open(0, &Mix)))
        return;
    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        Service = NULL;
        ok_hr_is(IAudioClient_GetService(Client, Services[i], (void **)&Service), S_OK);
        ok(Service != NULL, "%s service %u is missing\n", FlowName, i);
        if (Service)
            IUnknown_Release(Service);
    }
    Service = Again = NULL;
    ok_hr_is(IAudioClient_GetService(Client, Right, (void **)&Service), S_OK);
    ok_hr_is(IAudioClient_GetService(Client, Right, (void **)&Again), S_OK);
    ok(Service == Again, "%s two packet services, %p and %p\n", FlowName, Service, Again);
    if (Service)
        IUnknown_Release(Service);
    if (Again)
        IUnknown_Release(Again);
    Service = (IUnknown *)1;
    ok_hr_is(IAudioClient_GetService(Client, Wrong, (void **)&Service), AUDCLNT_E_WRONG_ENDPOINT_TYPE);
    ok(Service == NULL, "%s service %p of the other direction\n", FlowName, Service);
    Service = (IUnknown *)1;
    ok_hr_is(IAudioClient_GetService(Client, &UnknownService, (void **)&Service), E_NOINTERFACE);
    ok(Service == NULL, "%s unknown service %p\n", FlowName, Service);
    IAudioClient_Release(Client);
    CoTaskMemFree(Mix);
}

static void TestRenderPackets(void)
{
    UINT32 Size = 0, Padding = 0;
    IAudioRenderClient *Render;
    BYTE *Data, *Untouched = (BYTE *)1;
    IAudioClient *Client;
    WAVEFORMATEX *Mix;

    if (!(Client = Open(0, &Mix)))
        return;
    ok_hr_is(IAudioClient_GetBufferSize(Client, &Size), S_OK);
    if (IAudioClient_GetService(Client, &IID_IAudioRenderClient, (void **)&Render) == S_OK)
    {
        ok_hr_is(IAudioRenderClient_GetBuffer(Render, 16, NULL), E_POINTER);
        ok_hr_is(IAudioRenderClient_GetBuffer(Render, 0, &Untouched), S_OK);
        ok_hr_is(IAudioRenderClient_ReleaseBuffer(Render, 0, 0), S_OK);
        ok_hr_is(IAudioRenderClient_ReleaseBuffer(Render, 16, 0), AUDCLNT_E_OUT_OF_ORDER);
        ok_hr_is(IAudioRenderClient_GetBuffer(Render, Size + 1, &Data), AUDCLNT_E_BUFFER_TOO_LARGE);

        Data = NULL;
        ok_hr_is(IAudioRenderClient_GetBuffer(Render, 480, &Data), S_OK);
        ok(Data != NULL, "No data\n");
        ok_hr_is(IAudioRenderClient_GetBuffer(Render, 480, &Data), AUDCLNT_E_OUT_OF_ORDER);
        ok_hr_is(IAudioClient_Reset(Client), AUDCLNT_E_BUFFER_OPERATION_PENDING);
        ok_hr_is(IAudioRenderClient_ReleaseBuffer(Render, 481, 0), AUDCLNT_E_INVALID_SIZE);
        ok_hr_is(IAudioRenderClient_ReleaseBuffer(Render, 480, AUDCLNT_BUFFERFLAGS_SILENT), S_OK);
        ok_hr_is(IAudioClient_GetCurrentPadding(Client, &Padding), S_OK);
        ok(Padding == 480, "Padding %u after 480 frames\n", Padding);

        ok_hr_is(IAudioRenderClient_GetBuffer(Render, 480, &Data), S_OK);
        ok_hr_is(IAudioRenderClient_ReleaseBuffer(Render, 0, 0), S_OK);
        ok_hr_is(IAudioClient_GetCurrentPadding(Client, &Padding), S_OK);
        ok(Padding == 480, "Padding %u after a packet without frames\n", Padding);
        ok_hr_is(IAudioRenderClient_GetBuffer(Render, Size - 479, &Data), AUDCLNT_E_BUFFER_TOO_LARGE);
        ok_hr_is(IAudioClient_Reset(Client), S_OK);
        ok_hr_is(IAudioClient_GetCurrentPadding(Client, &Padding), S_OK);
        ok(Padding == 0, "Padding %u after the reset\n", Padding);
        IAudioRenderClient_Release(Render);
    }
    IAudioClient_Release(Client);
    CoTaskMemFree(Mix);
}

static void TestCapturePackets(void)
{
    IAudioCaptureClient *Capture;
    IAudioClient *Client;
    WAVEFORMATEX *Mix;
    UINT32 Frames = 5;
    DWORD Flags = 0;
    BYTE *Data;

    if (!(Client = Open(0, &Mix)))
        return;
    if (IAudioClient_GetService(Client, &IID_IAudioCaptureClient, (void **)&Capture) == S_OK)
    {
        ok_hr_is(IAudioCaptureClient_GetNextPacketSize(Capture, NULL), E_POINTER);
        ok_hr_is(IAudioCaptureClient_GetNextPacketSize(Capture, &Frames), S_OK);
        ok(Frames == 0, "A packet of %u frames before the start\n", Frames);
        ok_hr_is(IAudioCaptureClient_GetBuffer(Capture, NULL, &Frames, &Flags, NULL, NULL), E_POINTER);
        ok_hr_is(IAudioCaptureClient_GetBuffer(Capture, &Data, NULL, &Flags, NULL, NULL), E_POINTER);
        ok_hr_is(IAudioCaptureClient_GetBuffer(Capture, &Data, &Frames, NULL, NULL, NULL), E_POINTER);
        Frames = 5;
        ok_hr_is(IAudioCaptureClient_GetBuffer(Capture, &Data, &Frames, &Flags, NULL, NULL), AUDCLNT_S_BUFFER_EMPTY);
        ok(Frames == 0, "%u frames in an empty buffer\n", Frames);
        ok_hr_is(IAudioCaptureClient_ReleaseBuffer(Capture, 0), S_OK);
        ok_hr_is(IAudioCaptureClient_ReleaseBuffer(Capture, 480), AUDCLNT_E_OUT_OF_ORDER);
        IAudioCaptureClient_Release(Capture);
    }
    IAudioClient_Release(Client);
    CoTaskMemFree(Mix);
}

static void TestClock(void)
{
    UINT64 Frequency = 0, Position = 1, Time = 0;
    DWORD Characteristics = 0;
    IAudioClient *Client;
    IAudioClock *Clock;
    WAVEFORMATEX *Mix;

    if (!(Client = Open(0, &Mix)))
        return;
    if (IAudioClient_GetService(Client, &IID_IAudioClock, (void **)&Clock) == S_OK)
    {
        ok_hr_is(IAudioClock_GetFrequency(Clock, NULL), E_POINTER);
        ok_hr_is(IAudioClock_GetFrequency(Clock, &Frequency), S_OK);
        ok(Frequency != 0, "%s clock without a frequency\n", FlowName);
        ok_hr_is(IAudioClock_GetPosition(Clock, NULL, &Time), E_POINTER);
        ok_hr_is(IAudioClock_GetPosition(Clock, &Position, NULL), S_OK);
        ok(Position == 0, "%s position %I64u before the start\n", FlowName, Position);
        ok_hr_is(IAudioClock_GetCharacteristics(Clock, NULL), E_POINTER);
        ok_hr_is(IAudioClock_GetCharacteristics(Clock, &Characteristics), S_OK);
        ok(Characteristics == AUDIOCLOCK_CHARACTERISTIC_FIXED_FREQ, "%s characteristics 0x%lx\n", FlowName, Characteristics);
        IAudioClock_Release(Clock);
    }
    IAudioClient_Release(Client);
    CoTaskMemFree(Mix);
}

/* The volume outlives the pointer to the client */
static void TestStreamVolume(void)
{
    float Levels[32], Level = 0.0f;
    IAudioStreamVolume *Volume;
    IAudioClient *Client;
    WAVEFORMATEX *Mix;
    UINT32 Count = 0, i;

    if (!(Client = Open(0, &Mix)))
        return;
    Volume = NULL;
    ok_hr_is(IAudioClient_GetService(Client, &IID_IAudioStreamVolume, (void **)&Volume), S_OK);
    IAudioClient_Release(Client);
    if (!Volume)
    {
        CoTaskMemFree(Mix);
        return;
    }
    ok_hr_is(IAudioStreamVolume_GetChannelCount(Volume, NULL), E_POINTER);
    ok_hr_is(IAudioStreamVolume_GetChannelCount(Volume, &Count), S_OK);
    ok(Count == Mix->nChannels, "%s %u channels, %u in the format\n", FlowName, Count, Mix->nChannels);
    ok_hr_is(IAudioStreamVolume_GetChannelVolume(Volume, 0, NULL), E_POINTER);
    ok_hr_is(IAudioStreamVolume_GetChannelVolume(Volume, Count, &Level), E_INVALIDARG);
    ok_hr_is(IAudioStreamVolume_GetChannelVolume(Volume, 0, &Level), S_OK);
    ok(Level == 1.0f, "%s first level %f\n", FlowName, Level);
    ok_hr_is(IAudioStreamVolume_SetChannelVolume(Volume, Count, 0.5f), E_INVALIDARG);
    ok_hr_is(IAudioStreamVolume_SetChannelVolume(Volume, 0, -0.5f), E_INVALIDARG);
    ok_hr_is(IAudioStreamVolume_SetChannelVolume(Volume, 0, 1.5f), E_INVALIDARG);
    ok_hr_is(IAudioStreamVolume_SetChannelVolume(Volume, 0, 0.25f), S_OK);
    ok_hr_is(IAudioStreamVolume_GetChannelVolume(Volume, 0, &Level), S_OK);
    ok(Level == 0.25f, "%s level %f after 0.25\n", FlowName, Level);
    ok_hr_is(IAudioStreamVolume_GetAllVolumes(Volume, Count, NULL), E_POINTER);
    ok_hr_is(IAudioStreamVolume_SetAllVolumes(Volume, Count, NULL), E_POINTER);
    if (Count && Count < ARRAYSIZE(Levels))
    {
        for (i = 0; i <= Count; i++)
            Levels[i] = 0.5f;
        ok_hr_is(IAudioStreamVolume_SetAllVolumes(Volume, Count + 1, Levels), E_INVALIDARG);
        ok_hr_is(IAudioStreamVolume_SetAllVolumes(Volume, Count, Levels), S_OK);
        ok_hr_is(IAudioStreamVolume_GetAllVolumes(Volume, Count + 1, Levels), E_INVALIDARG);
        ZeroMemory(Levels, sizeof(Levels));
        ok_hr_is(IAudioStreamVolume_GetAllVolumes(Volume, Count, Levels), S_OK);
        for (i = 0; i < Count; i++)
            ok(Levels[i] == 0.5f, "%s level %f of channel %u\n", FlowName, Levels[i], i);
    }
    IAudioStreamVolume_Release(Volume);
    CoTaskMemFree(Mix);
}

static void TestEnginePeriod(void)
{
    UINT32 Normal = 0, Step = 0, Minimum = 0, Maximum = 0, Current = 0;
    WAVEFORMATEX *Mix = NULL, *Engine = NULL;
    IAudioClient3 *Client = NULL, *Next;
    HRESULT hr;

    hr = IMMDevice_Activate(Device, &IID_IAudioClient3, CLSCTX_INPROC_SERVER, NULL, (void **)&Client);
    ok(hr == S_OK, "%s IAudioClient3: 0x%08lx\n", FlowName, hr);
    if (!Client)
        return;
    if (IAudioClient3_GetMixFormat(Client, &Mix) != S_OK)
    {
        IAudioClient3_Release(Client);
        return;
    }
    ok_hr_is(IAudioClient3_GetSharedModeEnginePeriod(Client, Mix, &Normal, &Step, &Minimum, &Maximum), S_OK);
    ok(Step && Minimum && Minimum <= Normal && Normal <= Maximum, "%s periods %u, %u, %u in steps of %u\n", FlowName, Minimum,
       Normal, Maximum, Step);
    if (Step)
        ok(Minimum % Step == 0 && Normal % Step == 0 && Maximum % Step == 0, "%s periods %u, %u, %u in steps of %u\n", FlowName,
           Minimum, Normal, Maximum, Step);
    ok_hr_is(IAudioClient3_GetCurrentSharedModeEnginePeriod(Client, &Engine, &Current), S_OK);
    ok(Engine && Current, "%s engine format %p and period %u\n", FlowName, Engine, Current);
    CoTaskMemFree(Engine);
    ok_hr_is(IAudioClient3_InitializeSharedAudioStream(Client, 0, Maximum + Step, Mix, NULL), AUDCLNT_E_INVALID_DEVICE_PERIOD);
    IAudioClient3_Release(Client);

    Next = NULL;
    IMMDevice_Activate(Device, &IID_IAudioClient3, CLSCTX_INPROC_SERVER, NULL, (void **)&Next);
    if (Next)
    {
        ok_hr_is(IAudioClient3_InitializeSharedAudioStream(Next, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, Normal, Mix, NULL), S_OK);
        ok_hr_is(IAudioClient3_InitializeSharedAudioStream(Next, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, Normal, Mix, NULL),
                 AUDCLNT_E_ALREADY_INITIALIZED);
        IAudioClient3_Release(Next);
    }
    CoTaskMemFree(Mix);
}

START_TEST(clientrules)
{
    static const EDataFlow Flows[] = { eRender, eCapture };
    IMMDeviceEnumerator *Enumerator = NULL;
    HRESULT hr;
    UINT i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    ok(hr == S_OK, "The enumerator: 0x%08lx\n", hr);
    for (i = 0; Enumerator && i < ARRAYSIZE(Flows); i++)
    {
        Flow = Flows[i];
        FlowName = Flow == eRender ? "render" : "capture";
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, Flow, eConsole, &Device);
        if (hr != S_OK)
        {
            skip("No %s endpoint: 0x%08lx\n", FlowName, hr);
            continue;
        }
        TestBeforeInitialize();
        TestFormats();
        TestInitialize();
        TestStates();
        TestServices();
        if (Flow == eRender)
            TestRenderPackets();
        else
            TestCapturePackets();
        TestClock();
        TestStreamVolume();
        TestEnginePeriod();
        IMMDevice_Release(Device);
    }
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
