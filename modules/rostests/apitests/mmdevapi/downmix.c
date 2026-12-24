/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every channel of a shared stream with many of them is heard on a stereo endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>

#define RATE 48000
#define LEVEL 0.2
#define FREQUENCY 500
#define CONVERT 0x80000000 /* AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM */
#define WANTED (RATE / 10)

static IMMDevice *Device;
static const GUID FloatFormat = { 3, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };

static BOOL Refill(IAudioClient *Client, IAudioRenderClient *Render, UINT32 Size, WORD Channels, WORD Loud, UINT64 *Position)
{
    UINT32 Padding, i;
    float *Data;

    if (FAILED(IAudioClient_GetCurrentPadding(Client, &Padding)) || FAILED(IAudioRenderClient_GetBuffer(Render, Size - Padding, (BYTE **)&Data)))
        return FALSE;
    ZeroMemory(Data, (Size - Padding) * Channels * sizeof(float));
    for (i = 0; i < Size - Padding; i++, (*Position)++)
        Data[i * Channels + Loud] = (float)(LEVEL * sin(6.283185307179586 * FREQUENCY * (double)(*Position % RATE) / RATE));
    return SUCCEEDED(IAudioRenderClient_ReleaseBuffer(Render, Size - Padding, 0));
}

static BOOL Measure(const WAVEFORMATEXTENSIBLE *Format, WORD Loud, double Gains[2], BOOL *Silent)
{
    IAudioClient *Client = NULL, *Loop = NULL;
    IAudioCaptureClient *Capture = NULL;
    IAudioRenderClient *Render = NULL;
    WAVEFORMATEX *Mix = NULL;
    UINT64 Position = 0;
    UINT32 Size = 0, Packet, Heard = 0, Recorded = 0, i;
    BOOL Good = FALSE;
    HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    HRESULT hr;

    Gains[0] = Gains[1] = 0.0;
    IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&Loop);
    IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&Client);
    IAudioClient_GetMixFormat(Loop, &Mix);
    hr = IAudioClient_Initialize(Loop, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 5000000, 0, Mix, NULL);
    ok(hr == S_OK, "loopback: %#lx\n", hr);
    hr = IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, CONVERT | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 1000000, 0, &Format->Format, NULL);
    ok(hr == S_OK, "%u channels, mask %#lx: %#lx\n", Format->Format.nChannels, Format->dwChannelMask, hr);
    if (hr != S_OK || Mix->nChannels != 2 || Mix->nSamplesPerSec != RATE)
        goto Done;
    IAudioClient_SetEventHandle(Client, Event);
    IAudioClient_GetBufferSize(Client, &Size);
    IAudioClient_GetService(Client, &IID_IAudioRenderClient, (void **)&Render);
    IAudioClient_GetService(Loop, &IID_IAudioCaptureClient, (void **)&Capture);
    IAudioClient_Start(Loop);
    Refill(Client, Render, Size, Format->Format.nChannels, Loud, &Position);
    IAudioClient_Start(Client);
    while (Recorded < WANTED && Position < RATE && WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0)
    {
        if (!Refill(Client, Render, Size, Format->Format.nChannels, Loud, &Position))
            break;
        while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(Capture, &Packet)) && Packet)
        {
            DWORD Flags;
            float *Data;

            if (IAudioCaptureClient_GetBuffer(Capture, (BYTE **)&Data, &Packet, &Flags, NULL, NULL) != S_OK)
                break;
            for (i = 0; i < Packet && !(Flags & AUDCLNT_BUFFERFLAGS_SILENT); i++)
            {
                if (!Heard && fabs(Data[2 * i]) < 1e-4 && fabs(Data[2 * i + 1]) < 1e-4)
                    continue;
                if (++Heard <= WANTED || Recorded >= WANTED)
                    continue;
                Gains[0] += Data[2 * i] * Data[2 * i];
                Gains[1] += Data[2 * i + 1] * Data[2 * i + 1];
                Recorded++;
            }
            IAudioCaptureClient_ReleaseBuffer(Capture, Packet);
        }
    }
    *Silent = !Heard;
    Good = Recorded == WANTED || !Heard;
    ok(Good, "only %u frames recorded\n", Recorded);
    for (i = 0; i < 2; i++)
        Gains[i] = Recorded ? sqrt(2.0 * Gains[i] / Recorded) / LEVEL : 0.0;
    IAudioClient_Stop(Client);
    IAudioClient_Stop(Loop);
Done:
    if (Render)
        IAudioRenderClient_Release(Render);
    if (Capture)
        IAudioCaptureClient_Release(Capture);
    IAudioClient_Release(Client);
    IAudioClient_Release(Loop);
    CoTaskMemFree(Mix);
    CloseHandle(Event);
    return Good;
}

START_TEST(downmix)
{
    static const struct
    {
        WORD Channels;
        DWORD Mask;
        double Gains[8][2];
    } Layouts[] =
    {
        { 1, 0x4, { { 1.0, 1.0 } } },
        { 3, 0x7, { { 0.586, 0.0 }, { 0.0, 0.586 }, { 0.414, 0.414 } } },
        { 3, 0xb, { { 1.0, 0.0 }, { 0.0, 1.0 }, { 0.0, 0.0 } } },
        { 4, 0x33, { { 0.421, 0.0 }, { 0.0, 0.421 }, { 0.359, 0.220 }, { 0.220, 0.359 } } },
        { 6, 0x3f, { { 0.2945, 0.0 }, { 0.0, 0.2945 }, { 0.2082, 0.2082 }, { 0.0909, 0.0909 }, { 0.2518, 0.1545 }, { 0.1545, 0.2518 } } },
        { 8, 0x63f, { { 0.2119, 0.0 }, { 0.0, 0.2119 }, { 0.1503, 0.1503 }, { 0.0667, 0.0667 }, { 0.1811, 0.1111 }, { 0.1111, 0.1811 },
                      { 0.1941, 0.0859 }, { 0.0859, 0.1941 } } },
    };
    IMMDeviceEnumerator *Enumerator = NULL;
    WAVEFORMATEXTENSIBLE Format;
    WAVEFORMATEX *Mix = NULL;
    IAudioClient *Client;
    double Gains[2];
    BOOL Silent;
    UINT i, j;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator, (void **)&Enumerator);
    if (!Enumerator || FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device)))
    {
        skip("No render endpoint\n");
        return;
    }
    IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&Client);
    IAudioClient_GetMixFormat(Client, &Mix);
    IAudioClient_Release(Client);
    if (Mix->nChannels != 2 || Mix->nSamplesPerSec != RATE)
        skip("The endpoint has %u channels at %lu Hz\n", Mix->nChannels, Mix->nSamplesPerSec);
    for (i = 0; i < ARRAYSIZE(Layouts) && Mix->nChannels == 2 && Mix->nSamplesPerSec == RATE; i++)
    {
        ZeroMemory(&Format, sizeof(Format));
        Format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        Format.Format.nChannels = Layouts[i].Channels;
        Format.Format.nSamplesPerSec = RATE;
        Format.Format.wBitsPerSample = 32;
        Format.Format.nBlockAlign = Layouts[i].Channels * sizeof(float);
        Format.Format.nAvgBytesPerSec = RATE * Format.Format.nBlockAlign;
        Format.Format.cbSize = sizeof(Format) - sizeof(Format.Format);
        Format.Samples.wValidBitsPerSample = 32;
        Format.dwChannelMask = Layouts[i].Mask;
        Format.SubFormat = FloatFormat;
        for (j = 0; j < Layouts[i].Channels; j++)
        {
            if (!Measure(&Format, j, Gains, &Silent))
                continue;
            ok(fabs(Gains[0] - Layouts[i].Gains[j][0]) < 0.004 && fabs(Gains[1] - Layouts[i].Gains[j][1]) < 0.004,
               "mask %#lx channel %u: %d %d, expected %d %d of 10000\n", Layouts[i].Mask, j, (int)(Gains[0] * 10000), (int)(Gains[1] * 10000),
               (int)(Layouts[i].Gains[j][0] * 10000), (int)(Layouts[i].Gains[j][1] * 10000));
        }
    }
    CoTaskMemFree(Mix);
    IMMDevice_Release(Device);
    IMMDeviceEnumerator_Release(Enumerator);
    CoUninitialize();
}
