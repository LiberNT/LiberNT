/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What an audio sample answers when it is asked, waited for or given up while its data is on the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dshow.h>
#include <amstream.h>
#include "testpin.h"
#include "audiosource.h"

#define FIRST_LENGTH 1000
#define SECOND_LENGTH 400

static AUDIO_SOURCE Source;
static IAudioStreamSample *First, *Second;
static IAudioData *FirstData, *SecondData;

static void
CheckStatus(const char *Name, IAudioStreamSample *Sample, DWORD Flags, DWORD Milliseconds, HRESULT Expected)
{
    HRESULT Result = IAudioStreamSample_CompletionStatus(Sample, Flags, Milliseconds);

    ok(Result == Expected, "%s: the status for flags 0x%lx is %08lx, expected %08lx\n", Name, Flags, Result, Expected);
}

static void
StartUpdate(const char *Name, IAudioStreamSample *Sample)
{
    HRESULT Result = IAudioStreamSample_Update(Sample, SSUPDATE_ASYNC, NULL, NULL, 0);

    ok(Result == MS_S_PENDING, "%s: the update returned %08lx\n", Name, Result);
}

static void
CheckActual(const char *Name, IAudioData *Data, DWORD Expected)
{
    DWORD Actual = ~0UL;
    HRESULT Result = IAudioData_GetInfo(Data, NULL, NULL, &Actual);

    ok(Result == S_OK && Actual == Expected, "%s: %lu bytes (%08lx), expected %lu\n", Name, Actual, Result, Expected);
}

/* A pending sample is given up at once, with or without a part of its data, and the next one takes its place */
static void
CheckGivenUp(const char *Name, DWORD Flags)
{
    StartUpdate(Name, First);
    StartUpdate(Name, Second);
    CheckStatus(Name, First, 0, 0, MS_S_PENDING);
    CheckStatus(Name, First, Flags, 5000, MS_S_NOUPDATE);
    CheckStatus(Name, First, 0, 0, MS_S_NOUPDATE);
    CheckStatus(Name, First, COMPSTAT_WAIT, 5000, MS_S_NOUPDATE);
    CheckActual(Name, FirstData, 0);
    SendAudio(&Source, Name, SECOND_LENGTH, 0);
    CheckStatus(Name, First, 0, 0, MS_S_NOUPDATE);
    CheckStatus(Name, Second, 0, 0, S_OK);
    CheckActual(Name, SecondData, SECOND_LENGTH);

    StartUpdate(Name, First);
    SendAudio(&Source, Name, 200, 0);
    CheckStatus(Name, First, 0, 0, MS_S_PENDING);
    CheckStatus(Name, First, Flags, 5000, MS_S_NOUPDATE);
    CheckActual(Name, FirstData, 200);

    /* A complete sample keeps its result */
    StartUpdate(Name, Second);
    SendAudio(&Source, Name, SECOND_LENGTH, 0);
    CheckStatus(Name, Second, Flags, 0, S_OK);
    CheckStatus(Name, Second, 0, 0, S_OK);
}

/* A sample that is released while it waits is gone at once, and the data goes to the next one */
static void
CheckReleased(const char *Name, LONG Part)
{
    IAudioStreamSample *Sample;
    IAudioData *Data;
    ULONG References;

    Sample = CreateAudioSample(&Source, Name, FIRST_LENGTH, NULL, &Data);
    if (Sample)
    {
        StartUpdate(Name, Sample);
        StartUpdate(Name, Second);
        if (Part)
            SendAudio(&Source, Name, Part, 0);
        References = IAudioStreamSample_Release(Sample);
        ok(References == 0, "%s: %lu references are left\n", Name, References);
        SendAudio(&Source, Name, SECOND_LENGTH, 0);
        CheckStatus(Name, Second, 0, 0, S_OK);
        CheckActual(Name, SecondData, SECOND_LENGTH);
    }
    if (Data)
    {
        References = IAudioData_Release(Data);
        ok(References == 0, "%s: %lu references to the data are left\n", Name, References);
    }
}

typedef enum _EVENT { NoEvent, DataArrives, GivenUp, StreamEnds, StreamStops } EVENT;

static DWORD WINAPI
RaiseLater(void *Context)
{
    Sleep(100);
    switch ((EVENT)(ULONG_PTR)Context)
    {
        case NoEvent: break;
        case DataArrives: SendAudio(&Source, "wait", FIRST_LENGTH, 0); break;
        case GivenUp: IAudioStreamSample_CompletionStatus(First, COMPSTAT_ABORT, 0); break;
        case StreamEnds: IPin_EndOfStream(Source.Pin); break;
        case StreamStops: SetAudioSourceState(&Source, "wait", STREAMSTATE_STOP); break;
    }
    return 0;
}

static void
CheckWait(const char *Name, EVENT Event, DWORD Milliseconds, HRESULT Expected)
{
    HANDLE Thread;
    DWORD Start;

    StartUpdate(Name, First);
    Thread = CreateThread(NULL, 0, RaiseLater, (void *)(ULONG_PTR)Event, 0, NULL);
    ok(Thread != NULL, "%s: no thread, error %lu\n", Name, GetLastError());
    Start = GetTickCount();
    CheckStatus(Name, First, COMPSTAT_WAIT, Milliseconds, Expected);
    Start = GetTickCount() - Start;
    if (Expected == MS_S_PENDING)
        ok(Start + 50 >= Milliseconds, "%s: waited only %lu ms\n", Name, Start);
    else
        ok(Start < Milliseconds, "%s: waited %lu ms\n", Name, Start);
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CheckStatus(Name, First, 0, 0, Expected);
}

START_TEST(AudioStreamStatus)
{
    IMemAllocator *Allocator;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Allocator = CreateAudioAllocator();
    if (Allocator && OpenAudioSource(&Source, Allocator, "status", 22050))
    {
        First = CreateAudioSample(&Source, "first", FIRST_LENGTH, NULL, &FirstData);
        Second = CreateAudioSample(&Source, "second", SECOND_LENGTH, NULL, &SecondData);
        if (First && Second)
        {
            CheckStatus("never updated", First, 0, 0, S_OK);
            CheckStatus("never updated", First, COMPSTAT_WAIT, 5000, S_OK);
            CheckStatus("never updated", First, COMPSTAT_NOUPDATEOK, 0, S_OK);
            CheckStatus("never updated", First, COMPSTAT_ABORT, 0, S_OK);
            SetAudioSourceState(&Source, "status", STREAMSTATE_RUN);

            CheckGivenUp("no update", COMPSTAT_NOUPDATEOK);
            CheckGivenUp("abort", COMPSTAT_ABORT);
            CheckGivenUp("no update and wait", COMPSTAT_NOUPDATEOK | COMPSTAT_WAIT);
            CheckGivenUp("abort and wait", COMPSTAT_ABORT | COMPSTAT_WAIT);

            CheckReleased("released", 0);
            CheckReleased("released with a part", 200);

            CheckWait("wait in vain", NoEvent, 200, MS_S_PENDING);
            CheckStatus("wait in vain", First, COMPSTAT_WAIT, 0, MS_S_PENDING);
            CheckStatus("wait in vain", First, COMPSTAT_ABORT, 0, MS_S_NOUPDATE);
            CheckWait("wait for data", DataArrives, 5000, S_OK);
            CheckWait("wait and give up", GivenUp, 5000, MS_S_NOUPDATE);
            CheckWait("wait over a stop", StreamStops, 500, MS_S_PENDING);
            CheckStatus("wait over a stop", First, COMPSTAT_ABORT, 0, MS_S_NOUPDATE);
            SetAudioSourceState(&Source, "status", STREAMSTATE_RUN);
            CheckWait("wait for the end", StreamEnds, 5000, MS_S_ENDOFSTREAM);
            CheckStatus("wait for the end", First, COMPSTAT_ABORT, 0, MS_S_ENDOFSTREAM);
        }
        if (First)
            IAudioStreamSample_Release(First);
        if (Second)
            IAudioStreamSample_Release(Second);
        if (FirstData)
            IAudioData_Release(FirstData);
        if (SecondData)
            IAudioData_Release(SecondData);
        CloseAudioSource(&Source);
    }
    if (Allocator)
    {
        IMemAllocator_Decommit(Allocator);
        IMemAllocator_Release(Allocator);
    }
    CoUninitialize();
}
