/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An audio stream gives its samples the time of their first and last byte, also far into a buffer and
 *              for a format without a byte rate
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include <amstream.h>
#include "testpin.h"

#define SAMPLE_START 5000000

static void
CheckTimes(IMemAllocator *Allocator, const char *Name, DWORD ByteRate, LONG Length, DWORD Skipped, DWORD Wanted,
           STREAM_TIME Start, STREAM_TIME End)
{
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 11025, 0, 2, 16, 0 };
    STREAM_TIME SampleStart = SAMPLE_START, SampleEnd = SAMPLE_START + 1;
    IAMMultiMediaStream *Streams = NULL;
    IAudioMediaStream *AudioStream = NULL;
    IGraphBuilder *Graph = NULL;
    IAudioStreamSample *Sample = NULL;
    IMediaStream *Stream = NULL;
    IMemInputPin *Input = NULL;
    IAudioData *Data = NULL;
    IMediaSample *Buffer;
    IPin *Pin = NULL;
    AM_MEDIA_TYPE Type;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_AMMultiMediaStream, NULL, CLSCTX_INPROC_SERVER, &IID_IAMMultiMediaStream,
                              (void **)&Streams);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_Initialize(Streams, STREAMTYPE_READ, 0, NULL);
    if (Result == S_OK)
        Result = IAMMultiMediaStream_AddMediaStream(Streams, NULL, &MSPID_PrimaryAudio, 0, &Stream);
    if (Result == S_OK)
        Result = CoCreateInstance(&CLSID_AMAudioData, NULL, CLSCTX_INPROC_SERVER, &IID_IAudioData, (void **)&Data);
    if (Result != S_OK)
    {
        skip("%s: there is no audio stream, %08lx\n", Name, Result);
        if (Stream)
            IMediaStream_Release(Stream);
        if (Streams)
            IAMMultiMediaStream_Release(Streams);
        return;
    }
    IMediaStream_QueryInterface(Stream, &IID_IAudioMediaStream, (void **)&AudioStream);
    IMediaStream_QueryInterface(Stream, &IID_IMemInputPin, (void **)&Input);
    IMediaStream_QueryInterface(Stream, &IID_IPin, (void **)&Pin);
    ok(AudioStream && Input && Pin, "%s: an interface is missing\n", Name);

    Result = IAMMultiMediaStream_GetFilterGraph(Streams, &Graph);
    ok(Result == S_OK, "%s: the graph returned %08lx\n", Name, Result);
    Result = Graph ? IGraphBuilder_AddFilter(Graph, &TestFilter, L"source") : E_FAIL;
    ok(Result == S_OK, "%s: the source returned %08lx\n", Name, Result);
    Format.nAvgBytesPerSec = ByteRate;
    ZeroMemory(&Type, sizeof(Type));
    Type.majortype = MEDIATYPE_Audio;
    Type.subtype = MEDIASUBTYPE_PCM;
    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (BYTE *)&Format;
    Result = IPin_ReceiveConnection(Pin, &TestOutputPin, &Type);
    ok(Result == S_OK, "%s: the connection returned %08lx\n", Name, Result);
    TestOutputPeer = Pin;
    Result = IMemInputPin_NotifyAllocator(Input, Allocator, TRUE);
    ok(Result == S_OK, "%s: the allocator returned %08lx\n", Name, Result);
    Result = IAudioData_SetFormat(Data, &Format);
    ok(Result == S_OK, "%s: the format of the data returned %08lx\n", Name, Result);
    Result = IAudioMediaStream_CreateSample(AudioStream, Data, 0, &Sample);
    ok(Result == S_OK, "%s: the sample returned %08lx\n", Name, Result);
    Result = IAMMultiMediaStream_SetState(Streams, STREAMSTATE_RUN);
    ok(Result == S_OK, "%s: the start returned %08lx\n", Name, Result);
    Result = IMemAllocator_GetBuffer(Allocator, &Buffer, NULL, NULL, 0);
    ok(Result == S_OK, "%s: the buffer returned %08lx\n", Name, Result);
    if (Result == S_OK && Sample)
    {
        IMediaSample_SetActualDataLength(Buffer, Length);
        IMediaSample_SetTime(Buffer, &SampleStart, &SampleEnd);
        Result = IMemInputPin_Receive(Input, Buffer);
        ok(Result == S_OK, "%s: the receive returned %08lx\n", Name, Result);
        if (Skipped)
        {
            IAudioData_SetBuffer(Data, Skipped, NULL, 0);
            Result = IAudioStreamSample_Update(Sample, SSUPDATE_ASYNC, NULL, NULL, 0);
            ok(Result == S_OK || Result == MS_S_PENDING, "%s: the first update returned %08lx\n", Name, Result);
            Result = IAudioStreamSample_CompletionStatus(Sample, COMPSTAT_WAIT, 1000);
            ok(Result == S_OK, "%s: the first status is %08lx\n", Name, Result);
        }
        IAudioData_SetBuffer(Data, Wanted, NULL, 0);
        Result = IAudioStreamSample_Update(Sample, SSUPDATE_ASYNC, NULL, NULL, 0);
        ok(Result == S_OK || Result == MS_S_PENDING, "%s: the update returned %08lx\n", Name, Result);
        Result = IAudioStreamSample_CompletionStatus(Sample, COMPSTAT_WAIT, 1000);
        ok(Result == S_OK, "%s: the status is %08lx\n", Name, Result);
        SampleStart = SampleEnd = 0;
        Result = IAudioStreamSample_GetSampleTimes(Sample, &SampleStart, &SampleEnd, NULL);
        ok(Result == S_OK, "%s: the times returned %08lx\n", Name, Result);
        ok(SampleStart == SAMPLE_START + Start, "%s: the sample starts at %I64d, expected %I64d\n", Name,
           SampleStart - SAMPLE_START, Start);
        ok(SampleEnd == SAMPLE_START + End, "%s: the sample ends at %I64d, expected %I64d\n", Name,
           SampleEnd - SAMPLE_START, End);
        IMediaSample_Release(Buffer);
    }

    IAMMultiMediaStream_SetState(Streams, STREAMSTATE_STOP);
    IPin_Disconnect(Pin);
    TestOutputPeer = NULL;
    if (Graph)
    {
        IGraphBuilder_RemoveFilter(Graph, &TestFilter);
        IGraphBuilder_Release(Graph);
    }
    if (Sample)
        IAudioStreamSample_Release(Sample);
    IPin_Release(Pin);
    IMemInputPin_Release(Input);
    IAudioMediaStream_Release(AudioStream);
    IAudioData_Release(Data);
    IMediaStream_Release(Stream);
    IAMMultiMediaStream_Release(Streams);
}

START_TEST(AudioStreamTimes)
{
    ALLOCATOR_PROPERTIES Properties = { 4, 176400, 1, 0 }, Actual;
    IMemAllocator *Allocator = NULL;
    HRESULT Result;

    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_MemoryAllocator, NULL, CLSCTX_INPROC_SERVER, &IID_IMemAllocator, (void **)&Allocator);
    if (Result == S_OK)
        Result = IMemAllocator_SetProperties(Allocator, &Properties, &Actual);
    if (Result == S_OK)
        Result = IMemAllocator_Commit(Allocator);
    if (Result == S_OK)
    {
        CheckTimes(Allocator, "5 bytes", 22050, 5, 0, 5, 0, 2268);
        CheckTimes(Allocator, "429 bytes", 22050, 429, 0, 429, 0, 194558);
        CheckTimes(Allocator, "430 bytes", 22050, 430, 0, 430, 0, 195011);
        CheckTimes(Allocator, "the second part of 1000 bytes", 22050, 1000, 600, 400, 272109, 453515);
        CheckTimes(Allocator, "one second", 22050, 22050, 0, 22050, 0, 10000000);
        CheckTimes(Allocator, "no byte rate", 0, 1000, 600, 400, -1, -1);
    }
    else
        skip("There is no allocator, %08lx\n", Result);
    if (Allocator)
    {
        IMemAllocator_Decommit(Allocator);
        IMemAllocator_Release(Allocator);
    }
    CoUninitialize();
}
