/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Samples and times of a stream are converted exactly, and not at all without a rate or a scale
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <vfw.h>

typedef struct _TEST_CASE
{
    const char *Name;
    struct
    {
        DWORD Scale;
        DWORD Rate;
        DWORD Start;
        DWORD Length;
    } Stream;
    LONG Sample;
    LONG SampleTime;
    LONG Time;
    LONG TimeSample;
} TEST_CASE;

static const TEST_CASE *Current;
static HRESULT InfoResult;

static HRESULT WINAPI StreamInfo(IAVIStream *Iface, AVISTREAMINFOW *Info, LONG Size)
{
    ZeroMemory(Info, Size);
    Info->dwScale = Current->Stream.Scale;
    Info->dwRate = Current->Stream.Rate;
    Info->dwStart = Current->Stream.Start;
    Info->dwLength = Current->Stream.Length;
    return InfoResult;
}

static IAVIStreamVtbl StreamTable = { .Info = StreamInfo };
static IAVIStream Stream = { &StreamTable };

START_TEST(StreamTime)
{
    static const TEST_CASE Cases[] =
    {
        { "25 frames per second", { 1, 25, 0, 1000 }, 50, 2000, 2000, 50 },
        { "29.97 frames per second", { 1001, 30000, 0, 1000 }, 100, 3336, 3336, 99 },
        { "44100 samples per second", { 1, 44100, 0, 1000000 }, 44100, 1000, 500, 22050 },
        { "sample 100000001 of 1000 per second", { 1, 1000, 0, 200000000 }, 100000001, 100000001, 100000001, 100000001 },
        { "before the start", { 1, 25, 10, 100 }, 5, 400, 200, 10 },
        { "behind the end", { 1, 25, 10, 100 }, 200, 4400, 8000, 110 },
        { "no scale", { 0, 25, 0, 1000 }, 50, 50, 2000, 2000 },
        { "no rate", { 1, 0, 0, 1000 }, 50, 50, 2000, 2000 },
        { "neither", { 0, 0, 0, 1000 }, 50, 50, 2000, 2000 },
    };
    LONG Result;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Current = &Cases[Index];
        Result = AVIStreamSampleToTime(&Stream, Current->Sample);
        ok(Result == Current->SampleTime, "%s: sample %ld at %ld ms, expected %ld\n", Current->Name, Current->Sample,
           Result, Current->SampleTime);
        Result = AVIStreamTimeToSample(&Stream, Current->Time);
        ok(Result == Current->TimeSample, "%s: sample %ld at %ld ms, expected %ld\n", Current->Name, Result,
           Current->Time, Current->TimeSample);
        Result = AVIStreamTimeToSample(&Stream, -1);
        ok(Result == -1, "%s: sample %ld before the start of time\n", Current->Name, Result);
    }

    InfoResult = AVIERR_INTERNAL;
    Result = AVIStreamSampleToTime(&Stream, 7);
    ok(Result == 7, "Without information: %ld ms\n", Result);
    Result = AVIStreamTimeToSample(&Stream, 7);
    ok(Result == 7, "Without information: sample %ld\n", Result);
}
