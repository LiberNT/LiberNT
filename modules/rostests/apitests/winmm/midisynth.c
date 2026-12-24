/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the software synthesizer that plays MIDI without a MIDI device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <math.h>

#define RECORD_FRAMES 24000
#define NOTE_ON(Channel, Key) (0x90 | (Channel) | (Key) << 8 | 0x7F0000)
#define NOTE_OFF(Channel, Key) (0x80 | (Channel) | (Key) << 8)

static IAudioClient *Client;
static IAudioCaptureClient *Capture;
static WAVEFORMATEX *Format;
static HANDLE Event;
static float Recording[RECORD_FRAMES];

static BOOL
OpenLoopback(void)
{
    IMMDeviceEnumerator *Enumerator;
    IMMDevice *Device;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                          (void **)&Enumerator);
    if (FAILED(hr))
        return FALSE;
    hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    IMMDeviceEnumerator_Release(Enumerator);
    if (FAILED(hr))
        return FALSE;
    hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_INPROC_SERVER, NULL, (void **)&Client);
    IMMDevice_Release(Device);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetMixFormat(Client, &Format);
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED,
                                     AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                     5000000, 0, Format, NULL);
    if (SUCCEEDED(hr))
        hr = IAudioClient_SetEventHandle(Client, Event);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetService(Client, &IID_IAudioCaptureClient, (void **)&Capture);
    if (SUCCEEDED(hr))
        hr = IAudioClient_Start(Client);
    ok(hr == S_OK, "The loopback returned 0x%lx\n", hr);
    return SUCCEEDED(hr);
}

static BOOL
Record(float Threshold)
{
    UINT32 Frames, Done = 0, Skipped = 0, Index;
    BOOL Heard = Threshold == 0.0f;
    DWORD Flags;
    float *Data;

    while (Done < RECORD_FRAMES)
    {
        if (FAILED(IAudioCaptureClient_GetNextPacketSize(Capture, &Frames)))
            return FALSE;
        if (!Frames)
        {
            WaitForSingleObject(Event, INFINITE);
            continue;
        }
        if (FAILED(IAudioCaptureClient_GetBuffer(Capture, (BYTE **)&Data, &Frames, &Flags, NULL, NULL)))
            return FALSE;
        for (Index = 0; Index < Frames && Done < RECORD_FRAMES; Index++)
        {
            float Value = Flags & AUDCLNT_BUFFERFLAGS_SILENT ? 0.0f : Data[Index * Format->nChannels];

            if (!Heard && fabs(Value) < Threshold)
            {
                if (++Skipped < 5 * Format->nSamplesPerSec)
                    continue;
                IAudioCaptureClient_ReleaseBuffer(Capture, Frames);
                return FALSE;
            }
            Heard = TRUE;
            Recording[Done++] = Value;
        }
        IAudioCaptureClient_ReleaseBuffer(Capture, Frames);
    }
    return TRUE;
}

static double
Level(double Frequency)
{
    double Real = 0, Imaginary = 0, Angle = 2 * 3.14159265358979 * Frequency / Format->nSamplesPerSec, Window;
    unsigned int Index, Count = RECORD_FRAMES / 2;

    for (Index = 0; Index < Count; Index++)
    {
        Window = 0.5 - 0.5 * cos(2 * 3.14159265358979 * Index / Count);
        Real += Recording[Count + Index] * Window * cos(Angle * Index);
        Imaginary += Recording[Count + Index] * Window * sin(Angle * Index);
    }
    return sqrt(Real * Real + Imaginary * Imaginary) / Count;
}

static void
TestCaps(void)
{
    MIDIOUTCAPSA Caps;
    DWORD Volume;

    ok_int(midiOutGetDevCapsA(0, &Caps, sizeof(Caps)), MMSYSERR_NOERROR);
    ok(!strcmp(Caps.szPname, "Microsoft GS Wavetable Synth"), "The name is %s\n", Caps.szPname);
    ok(Caps.wMid == MM_MICROSOFT && Caps.wPid == 27 && Caps.vDriverVersion == 0x100, "The identity is %u %u %x\n",
       Caps.wMid, Caps.wPid, Caps.vDriverVersion);
    ok(Caps.wTechnology == MOD_SWSYNTH && Caps.wVoices == 32 && Caps.wNotes == 32 && Caps.wChannelMask == 0xFFFF &&
       Caps.dwSupport == MIDICAPS_VOLUME, "The caps are %u %u %u %x %lx\n",
       Caps.wTechnology, Caps.wVoices, Caps.wNotes, Caps.wChannelMask, Caps.dwSupport);
    ok_int(midiOutGetVolume((HMIDIOUT)0, &Volume), MMSYSERR_NODRIVER);
}

static void
TestNotes(void)
{
    static const struct { BYTE Program, Key; } Notes[] = { { 19, 69 }, { 73, 81 }, { 48, 57 }, { 80, 69 } };
    double Pitch, Tone, Above, Below;
    unsigned int Index;
    HMIDIOUT Output;
    DWORD Volume;

    ok_int(midiOutOpen(&Output, 0, 0, 0, CALLBACK_NULL), MMSYSERR_NOERROR);
    Volume = 0;
    ok_int(midiOutGetVolume(Output, &Volume), MMSYSERR_NOERROR);
    ok(Volume == 0xFFFFFFFF, "The volume is 0x%lx\n", Volume);

    for (Index = 0; Index < ARRAYSIZE(Notes); Index++)
    {
        Pitch = 440.0 * pow(2, (Notes[Index].Key - 69) / 12.0);
        ok_int(midiOutShortMsg(Output, 0xC0 | Notes[Index].Program << 8), MMSYSERR_NOERROR);
        ok_int(midiOutShortMsg(Output, NOTE_ON(0, Notes[Index].Key)), MMSYSERR_NOERROR);
        ok(Record(0.002f), "Program %u stays silent\n", Notes[Index].Program);
        Tone = Level(Pitch);
        Below = Level(Pitch * 0.9439);
        Above = Level(Pitch * 1.0595);
        ok(Tone > 0.001 && Tone > 4 * Below && Tone > 4 * Above, "Program %u: %f at the pitch, %f and %f beside it\n",
           Notes[Index].Program, Tone, Below, Above);
        ok_int(midiOutShortMsg(Output, NOTE_OFF(0, Notes[Index].Key)), MMSYSERR_NOERROR);
        ok_int(midiOutReset(Output), MMSYSERR_NOERROR);
        do
        {
            if (!Record(0.0f))
                break;
        } while (Level(Pitch) > 0.0002);
    }

    ok_int(midiOutShortMsg(Output, 0x99 | 38 << 8 | 0x7F0000), MMSYSERR_NOERROR);
    ok(Record(0.002f), "The drum stays silent\n");
    ok_int(midiOutClose(Output), MMSYSERR_NOERROR);
}

START_TEST(midisynth)
{
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (!waveOutGetNumDevs())
    {
        skip("There is no playback device\n");
        return;
    }
    ok(midiOutGetNumDevs() >= 1, "There is no MIDI output\n");
    if (midiOutGetNumDevs())
    {
        TestCaps();
        if (OpenLoopback())
            TestNotes();
    }
    CoUninitialize();
}
