/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A running audio stream whose data comes from the test itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _AUDIO_SOURCE
{
    IAMMultiMediaStream *Streams;
    IAudioMediaStream *AudioStream;
    IGraphBuilder *Graph;
    IMediaStream *Stream;
    IMemInputPin *Input;
    IMemAllocator *Allocator;
    IPin *Pin;
    WAVEFORMATEX Format;
} AUDIO_SOURCE;

static BOOL
OpenAudioSource(AUDIO_SOURCE *Source, IMemAllocator *Allocator, const char *Name, DWORD ByteRate)
{
    const WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 11025, ByteRate, 2, 16, 0 };
    AM_MEDIA_TYPE Type;
    HRESULT Result;

    ZeroMemory(Source, sizeof(*Source));
    Source->Format = Format;
    Source->Allocator = Allocator;
    Result = CoCreateInstance(&CLSID_AMMultiMediaStream, NULL, CLSCTX_INPROC_SERVER, &IID_IAMMultiMediaStream,
                              (void **)&Source->Streams);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_Initialize(Source->Streams, STREAMTYPE_READ, 0, NULL);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_AddMediaStream(Source->Streams, NULL, &MSPID_PrimaryAudio, 0, &Source->Stream);
    if (Result != S_OK)
    {
        skip("%s: there is no audio stream, %08lx\n", Name, Result);
        if (Source->Streams)
            IAMMultiMediaStream_Release(Source->Streams);
        return FALSE;
    }
    IMediaStream_QueryInterface(Source->Stream, &IID_IAudioMediaStream, (void **)&Source->AudioStream);
    IMediaStream_QueryInterface(Source->Stream, &IID_IMemInputPin, (void **)&Source->Input);
    IMediaStream_QueryInterface(Source->Stream, &IID_IPin, (void **)&Source->Pin);
    ok(Source->AudioStream && Source->Input && Source->Pin, "%s: an interface is missing\n", Name);

    Result = IAMMultiMediaStream_GetFilterGraph(Source->Streams, &Source->Graph);
    ok(Result == S_OK, "%s: the graph returned %08lx\n", Name, Result);
    Result = Source->Graph ? IGraphBuilder_AddFilter(Source->Graph, &TestFilter, L"source") : E_FAIL;
    ok(Result == S_OK, "%s: the source returned %08lx\n", Name, Result);
    ZeroMemory(&Type, sizeof(Type));
    Type.majortype = MEDIATYPE_Audio;
    Type.subtype = MEDIASUBTYPE_PCM;
    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Source->Format);
    Type.pbFormat = (BYTE *)&Source->Format;
    Result = IPin_ReceiveConnection(Source->Pin, &TestOutputPin, &Type);
    ok(Result == S_OK, "%s: the connection returned %08lx\n", Name, Result);
    TestOutputPeer = Source->Pin;
    Result = IMemInputPin_NotifyAllocator(Source->Input, Allocator, TRUE);
    ok(Result == S_OK, "%s: the allocator returned %08lx\n", Name, Result);
    return TRUE;
}

static void
SetAudioSourceState(AUDIO_SOURCE *Source, const char *Name, STREAM_STATE State)
{
    HRESULT Result = IAMMultiMediaStream_SetState(Source->Streams, State);

    ok(Result == S_OK, "%s: the state %d returned %08lx\n", Name, State, Result);
}

/* Makes a sample that takes Length bytes, into its own memory when Buffer is NULL */
static IAudioStreamSample *
CreateAudioSample(AUDIO_SOURCE *Source, const char *Name, DWORD Length, BYTE *Buffer, IAudioData **Data)
{
    IAudioStreamSample *Sample = NULL;
    HRESULT Result;

    *Data = NULL;
    Result = CoCreateInstance(&CLSID_AMAudioData, NULL, CLSCTX_INPROC_SERVER, &IID_IAudioData, (void **)Data);
    if (Result == S_OK)
        Result = IAudioData_SetFormat(*Data, &Source->Format);
    ok(Result == S_OK, "%s: the format of the data returned %08lx\n", Name, Result);
    if (Result == S_OK && Length)
        IAudioData_SetBuffer(*Data, Length, Buffer, 0);
    if (Result == S_OK)
        Result = IAudioMediaStream_CreateSample(Source->AudioStream, *Data, 0, &Sample);
    ok(Result == S_OK, "%s: the sample returned %08lx\n", Name, Result);
    return Sample;
}

static BOOL
SendAudio(AUDIO_SOURCE *Source, const char *Name, LONG Length, STREAM_TIME Start)
{
    STREAM_TIME End = Start + 1;
    IMediaSample *Buffer = NULL;
    HRESULT Result;

    Result = IMemAllocator_GetBuffer(Source->Allocator, &Buffer, NULL, NULL, 0);
    ok(Result == S_OK, "%s: the buffer returned %08lx\n", Name, Result);
    if (Result != S_OK)
        return FALSE;
    IMediaSample_SetActualDataLength(Buffer, Length);
    IMediaSample_SetTime(Buffer, &Start, &End);
    Result = IMemInputPin_Receive(Source->Input, Buffer);
    ok(Result == S_OK, "%s: the receive returned %08lx\n", Name, Result);
    IMediaSample_Release(Buffer);
    return Result == S_OK;
}

static void
CloseAudioSource(AUDIO_SOURCE *Source)
{
    IAMMultiMediaStream_SetState(Source->Streams, STREAMSTATE_STOP);
    IPin_Disconnect(Source->Pin);
    TestOutputPeer = NULL;
    if (Source->Graph)
    {
        IGraphBuilder_RemoveFilter(Source->Graph, &TestFilter);
        IGraphBuilder_Release(Source->Graph);
    }
    IPin_Release(Source->Pin);
    IMemInputPin_Release(Source->Input);
    IAudioMediaStream_Release(Source->AudioStream);
    IMediaStream_Release(Source->Stream);
    IAMMultiMediaStream_Release(Source->Streams);
}

static IMemAllocator *
CreateAudioAllocator(void)
{
    ALLOCATOR_PROPERTIES Properties = { 4, 176400, 1, 0 }, Actual;
    IMemAllocator *Allocator = NULL;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_MemoryAllocator, NULL, CLSCTX_INPROC_SERVER, &IID_IMemAllocator, (void **)&Allocator);
    if (Result == S_OK)
        Result = IMemAllocator_SetProperties(Allocator, &Properties, &Actual);
    if (Result == S_OK)
        Result = IMemAllocator_Commit(Allocator);
    if (Result == S_OK)
        return Allocator;
    skip("There is no allocator, %08lx\n", Result);
    if (Allocator)
        IMemAllocator_Release(Allocator);
    return NULL;
}
