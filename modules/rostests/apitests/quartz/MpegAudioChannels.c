/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MPEG audio decoder does not start for a stream that names no channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <mmreg.h>
#include <dshow.h>
#include "testpin.h"

static void
CheckChannels(const char *Name, WORD Channels, LONG BufferSize, HRESULT Expected)
{
    IBaseFilter *Filter = NULL;
    IPin *Input, *Output;
    MPEG1WAVEFORMAT Format;
    AM_MEDIA_TYPE Type;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_CMpegAudioCodec, NULL, CLSCTX_INPROC_SERVER, &IID_IBaseFilter, (void **)&Filter);
    if (Result != S_OK)
    {
        skip("%s: there is no decoder, %08lx\n", Name, Result);
        return;
    }
    Input = FindPin(Filter, PINDIR_INPUT);
    Output = FindPin(Filter, PINDIR_OUTPUT);
    ok(Input != NULL && Output != NULL, "%s: a pin is missing\n", Name);

    ZeroMemory(&Format, sizeof(Format));
    Format.wfx.wFormatTag = WAVE_FORMAT_MPEG;
    Format.wfx.nChannels = Channels;
    Format.wfx.nSamplesPerSec = 44100;
    Format.wfx.nAvgBytesPerSec = 16000;
    Format.wfx.nBlockAlign = 1;
    Format.wfx.cbSize = sizeof(Format) - sizeof(Format.wfx);
    Format.fwHeadLayer = ACM_MPEG_LAYER2;
    Format.dwHeadBitrate = 128000;
    Format.fwHeadMode = ACM_MPEG_STEREO;
    ZeroMemory(&Type, sizeof(Type));
    Type.majortype = MEDIATYPE_Audio;
    Type.subtype = MEDIASUBTYPE_MPEG1AudioPayload;
    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (BYTE *)&Format;
    AskedBufferSize = BufferSize;
    if (Input && Output)
    {
        Result = IPin_ReceiveConnection(Input, &TestOutputPin, &Type);
        ok(Result == S_OK, "%s: the input returned %08lx\n", Name, Result);
        Result = IPin_Connect(Output, &TestInputPin, NULL);
        ok(Result == S_OK, "%s: the output returned %08lx\n", Name, Result);
        Result = IBaseFilter_Pause(Filter);
        ok(Result == Expected, "%s: the start returned %08lx, expected %08lx\n", Name, Result, Expected);
        IBaseFilter_Stop(Filter);
        IPin_Disconnect(Output);
        IPin_Disconnect(Input);
    }
    if (Input)
        IPin_Release(Input);
    if (Output)
        IPin_Release(Output);
    IBaseFilter_Release(Filter);
}

START_TEST(MpegAudioChannels)
{
    CoInitialize(NULL);
    CheckChannels("stereo", 2, 0, S_OK);
    CheckChannels("mono", 1, 0, S_OK);
    CheckChannels("no channels", 0, 0, VFW_E_SIZENOTSET);
    CheckChannels("no channels, a buffer size was asked for", 0, 1024, VFW_E_SIZENOTSET);
    CoUninitialize();
}
