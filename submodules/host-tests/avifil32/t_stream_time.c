/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Samples and times of a stream are converted exactly, and searches get a direction and a type
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include "dll/win32/avifil32/api.c"
#include <hostcheck.h>

#define DIVIDED_BY_ZERO 0x0BADD1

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
static sigjmp_buf DivideError;

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
}

static HRESULT WINAPI StreamInfo(IAVIStream *Iface, AVISTREAMINFOW *Info, LONG Size)
{
    ZeroMemory(Info, Size);
    Info->dwScale = Current->Stream.Scale;
    Info->dwRate = Current->Stream.Rate;
    Info->dwStart = Current->Stream.Start;
    Info->dwLength = Current->Stream.Length;
    return InfoResult;
}

static LONG WINAPI StreamFindSample(IAVIStream *Iface, LONG Position, LONG Flags)
{
    (void)Iface; (void)Position;
    return Flags;
}

static const IAVIStreamVtbl StreamTable = { .Info = StreamInfo, .FindSample = StreamFindSample };
static IAVIStream Stream = { &StreamTable };

static LONG Convert(LONG (WINAPI *Function)(PAVISTREAM, LONG), LONG Value)
{
    if (sigsetjmp(DivideError, 1))
        return DIVIDED_BY_ZERO;
    return Function(&Stream, Value);
}

static void CheckSearches(void)
{
    static const struct { LONG Given, Passed; } Searches[] =
    {
        { 0, FIND_PREV | FIND_KEY },
        { FIND_NEXT, FIND_NEXT | FIND_KEY },
        { 2, 2 | FIND_KEY },
        { FIND_FROM_START, FIND_FROM_START | FIND_KEY },
        { FIND_ANY, FIND_PREV | FIND_ANY },
        { FIND_FORMAT, FIND_PREV | FIND_FORMAT },
        { 0x80, FIND_PREV | 0x80 },
        { FIND_LENGTH, FIND_LENGTH | FIND_PREV | FIND_KEY },
        { FIND_NEXT | FIND_ANY, FIND_NEXT | FIND_ANY },
    };
    LONG Passed;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Searches); i++)
    {
        Passed = AVIStreamFindSample(&Stream, 3, Searches[i].Given);
        HOST_CHECK_MSG(Passed == Searches[i].Passed, "search flags %#x passed as %#x", (unsigned)Searches[i].Given, (unsigned)Passed);
    }
}

int main(void)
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

    signal(SIGFPE, OnDivideError);
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Current = &Cases[Index];
        Result = Convert(AVIStreamSampleToTime, Current->Sample);
        HOST_CHECK_MSG(Result == Current->SampleTime, "%s: sample %d at %d ms, expected %d", Current->Name,
                       (int)Current->Sample, (int)Result, (int)Current->SampleTime);
        Result = Convert(AVIStreamTimeToSample, Current->Time);
        HOST_CHECK_MSG(Result == Current->TimeSample, "%s: sample %d at %d ms, expected %d", Current->Name,
                       (int)Result, (int)Current->Time, (int)Current->TimeSample);
        Result = Convert(AVIStreamTimeToSample, -1);
        HOST_CHECK_MSG(Result == -1, "%s: sample %d before the start of time", Current->Name, (int)Result);
    }

    InfoResult = AVIERR_INTERNAL;
    HOST_CHECK(Convert(AVIStreamSampleToTime, 7) == 7);
    HOST_CHECK(Convert(AVIStreamTimeToSample, 7) == 7);
    CheckSearches();
    return HOST_CHECK_DONE();
}
