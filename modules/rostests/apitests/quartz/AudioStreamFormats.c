/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An audio stream refuses a format without a block size and does not judge the other sizes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include <amstream.h>
#include "testpin.h"

static void
CheckFormat(const char *Name, WORD Tag, WORD Channels, DWORD Rate, DWORD ByteRate, WORD BlockSize, WORD Bits,
            WORD Extra, HRESULT Expected)
{
    WAVEFORMATEX Format = { Tag, Channels, Rate, ByteRate, BlockSize, Bits, Extra };
    IAudioMediaStream *AudioStream = NULL;
    IAMMultiMediaStream *Streams = NULL;
    IGraphBuilder *Graph = NULL;
    IMediaStream *Stream = NULL;
    IPin *Pin = NULL;
    AM_MEDIA_TYPE Type;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_AMMultiMediaStream, NULL, CLSCTX_INPROC_SERVER, &IID_IAMMultiMediaStream,
                              (void **)&Streams);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_Initialize(Streams, STREAMTYPE_READ, 0, NULL);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_AddMediaStream(Streams, NULL, &MSPID_PrimaryAudio, 0, &Stream);
    if (Result != S_OK)
    {
        skip("%s: there is no audio stream, %08lx\n", Name, Result);
        if (Streams)
            IAMMultiMediaStream_Release(Streams);
        return;
    }
    IMediaStream_QueryInterface(Stream, &IID_IAudioMediaStream, (void **)&AudioStream);
    IMediaStream_QueryInterface(Stream, &IID_IPin, (void **)&Pin);
    ok(AudioStream && Pin, "%s: an interface is missing\n", Name);
    Result = IAMMultiMediaStream_GetFilterGraph(Streams, &Graph);
    ok(Result == S_OK, "%s: the graph returned %08lx\n", Name, Result);
    Result = Graph ? IGraphBuilder_AddFilter(Graph, &TestFilter, L"source") : E_FAIL;
    ok(Result == S_OK, "%s: the source returned %08lx\n", Name, Result);

    ZeroMemory(&Type, sizeof(Type));
    Type.majortype = MEDIATYPE_Audio;
    Type.subtype = MEDIASUBTYPE_PCM;
    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (BYTE *)&Format;
    if (Pin)
    {
        Result = IPin_ReceiveConnection(Pin, &TestOutputPin, &Type);
        ok(Result == Expected, "%s: the connection returned %08lx, expected %08lx\n", Name, Result, Expected);
        if (Result == S_OK)
            IPin_Disconnect(Pin);
        IPin_Release(Pin);
    }
    if (AudioStream)
    {
        Result = IAudioMediaStream_SetFormat(AudioStream, &Format);
        ok(Result == Expected, "%s: the format returned %08lx, expected %08lx\n", Name, Result, Expected);
        IAudioMediaStream_Release(AudioStream);
    }

    if (Graph)
    {
        IGraphBuilder_RemoveFilter(Graph, &TestFilter);
        IGraphBuilder_Release(Graph);
    }
    IMediaStream_Release(Stream);
    IAMMultiMediaStream_Release(Streams);
}

START_TEST(AudioStreamFormats)
{
    CoInitialize(NULL);
    CheckFormat("a good format", WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0, S_OK);
    CheckFormat("another tag", WAVE_FORMAT_PCM + 1, 2, 44100, 176400, 4, 16, 0, E_INVALIDARG);
    CheckFormat("no block size", WAVE_FORMAT_PCM, 2, 44100, 176400, 0, 16, 0, E_INVALIDARG);
    CheckFormat("a wrong block size", WAVE_FORMAT_PCM, 2, 44100, 176400, 3, 16, 0, S_OK);
    CheckFormat("no channels", WAVE_FORMAT_PCM, 0, 44100, 176400, 4, 16, 0, S_OK);
    CheckFormat("no rate", WAVE_FORMAT_PCM, 2, 0, 176400, 4, 16, 0, S_OK);
    CheckFormat("no byte rate", WAVE_FORMAT_PCM, 2, 44100, 0, 4, 16, 0, S_OK);
    CheckFormat("no bits", WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 0, 0, S_OK);
    CheckFormat("extra bytes", WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 22, S_OK);
    CoUninitialize();
}
