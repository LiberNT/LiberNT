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
#include "audiosource.h"

#define SAMPLE_START 5000000

static void
CheckTimes(IMemAllocator *Allocator, const char *Name, DWORD ByteRate, LONG Length, DWORD Skipped, DWORD Wanted,
           STREAM_TIME Start, STREAM_TIME End)
{
    STREAM_TIME SampleStart = 0, SampleEnd = 0;
    IAudioStreamSample *Sample;
    AUDIO_SOURCE Source;
    IAudioData *Data;
    HRESULT Result;

    if (!OpenAudioSource(&Source, Allocator, Name, ByteRate))
        return;
    Sample = CreateAudioSample(&Source, Name, 0, NULL, &Data);
    SetAudioSourceState(&Source, Name, STREAMSTATE_RUN);
    if (Sample && SendAudio(&Source, Name, Length, SAMPLE_START))
    {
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
        Result = IAudioStreamSample_GetSampleTimes(Sample, &SampleStart, &SampleEnd, NULL);
        ok(Result == S_OK, "%s: the times returned %08lx\n", Name, Result);
        ok(SampleStart == SAMPLE_START + Start, "%s: the sample starts at %I64d, expected %I64d\n", Name,
           SampleStart - SAMPLE_START, Start);
        ok(SampleEnd == SAMPLE_START + End, "%s: the sample ends at %I64d, expected %I64d\n", Name,
           SampleEnd - SAMPLE_START, End);
    }
    if (Sample)
        IAudioStreamSample_Release(Sample);
    if (Data)
        IAudioData_Release(Data);
    CloseAudioSource(&Source);
}

START_TEST(AudioStreamTimes)
{
    IMemAllocator *Allocator;

    CoInitialize(NULL);
    Allocator = CreateAudioAllocator();
    if (Allocator)
    {
        CheckTimes(Allocator, "5 bytes", 22050, 5, 0, 5, 0, 2268);
        CheckTimes(Allocator, "429 bytes", 22050, 429, 0, 429, 0, 194558);
        CheckTimes(Allocator, "430 bytes", 22050, 430, 0, 430, 0, 195011);
        CheckTimes(Allocator, "the second part of 1000 bytes", 22050, 1000, 600, 400, 272109, 453515);
        CheckTimes(Allocator, "one second", 22050, 22050, 0, 22050, 0, 10000000);
        CheckTimes(Allocator, "no byte rate", 0, 1000, 600, 400, -1, -1);
        IMemAllocator_Decommit(Allocator);
        IMemAllocator_Release(Allocator);
    }
    CoUninitialize();
}
