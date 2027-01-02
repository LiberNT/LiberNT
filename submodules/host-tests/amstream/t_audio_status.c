/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An audio sample can be waited for and given up while its data is on the way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

#include "dll/directx/wine/amstream/audiostream.c"
#include <hostcheck.h>
#include <string.h>

#define FIRST_LENGTH 1000

typedef enum _EVENT { Nothing, Spurious, DataArrives, GivenUp, StreamEnds } EVENT;

static BYTE Received[FIRST_LENGTH], Copied[2][FIRST_LENGTH];
static struct audio_stream Stream;
static struct audio_sample First, Second;
static LONG Locks, ReceivedLength, DataReferences;
static DWORD Actual[2], Now, Waits, Wakes;
static EVENT Events[4];

static void SendData(LONG Length);

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    Locks++;
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
    Locks--;
}

HANDLE WINAPI CreateEventW(LPSECURITY_ATTRIBUTES Security, BOOL Manual, BOOL State, LPCWSTR Name)
{
    return (HANDLE)0x100;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HOST_CHECK(Handle == (HANDLE)0x100);
    return TRUE;
}

void WINAPI InitializeConditionVariable(PCONDITION_VARIABLE Variable)
{
}

BOOL WINAPI SetEvent(HANDLE Event)
{
    return TRUE;
}

BOOL WINAPI ResetEvent(HANDLE Event)
{
    return TRUE;
}

DWORD WINAPI GetTickCount(void)
{
    return Now;
}

void WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable)
{
    HOST_CHECK(Locks > 0);
    Wakes += Variable == &First.update_cv;
}

/* The next event happens 10 ms after the wait began, without one the time runs out */
BOOL WINAPI SleepConditionVariableCS(PCONDITION_VARIABLE Variable, PCRITICAL_SECTION Section, DWORD Milliseconds)
{
    const EVENT Event = Waits < ARRAYSIZE(Events) ? Events[Waits] : Nothing;

    HOST_CHECK(Locks == 1 && Variable == &First.update_cv && Section == &Stream.cs && Milliseconds > 0);
    Waits++;
    if (Event == Nothing)
    {
        Now += Milliseconds;
        return FALSE;
    }
    Now += 10;
    Locks--;
    if (Event == DataArrives)
        SendData(FIRST_LENGTH);
    else if (Event == GivenUp)
        IAudioStreamSample_CompletionStatus(&First.IAudioStreamSample_iface, COMPSTAT_ABORT, 0);
    else if (Event == StreamEnds)
    {
        Stream.eos = TRUE;
        EnterCriticalSection(&Stream.cs);
        process_updates(&Stream);
        LeaveCriticalSection(&Stream.cs);
    }
    Locks++;
    return TRUE;
}

INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator)
{
    return Denominator ? (INT)((LONGLONG)Number * Numerator / Denominator) : -1;
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...)
{
    return 0;
}

const char *wine_dbg_sprintf(const char *Format, ...)
{
    return "";
}

static ULONG WINAPI Sample_AddRef(IMediaSample *Sample) { return 2; }
static ULONG WINAPI Sample_Release(IMediaSample *Sample) { return 1; }
static LONG WINAPI Sample_GetActualDataLength(IMediaSample *Sample) { return ReceivedLength; }

static HRESULT WINAPI Sample_GetPointer(IMediaSample *Sample, BYTE **Pointer)
{
    *Pointer = Received;
    return S_OK;
}

static HRESULT WINAPI Sample_GetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *Stop)
{
    *Start = *Stop = 0;
    return S_OK;
}

static IMediaSampleVtbl SampleVtbl =
{
    .AddRef = Sample_AddRef,
    .Release = Sample_Release,
    .GetPointer = Sample_GetPointer,
    .GetTime = Sample_GetTime,
    .GetActualDataLength = Sample_GetActualDataLength,
};
static IMediaSample MediaSample = { &SampleVtbl };
static IAudioData Data[2];

static HRESULT WINAPI Data_GetInfo(IAudioData *This, DWORD *Length, BYTE **Pointer, DWORD *Filled)
{
    *Length = This == Data ? FIRST_LENGTH : 400;
    *Pointer = Copied[This - Data];
    return S_OK;
}

static HRESULT WINAPI Data_SetActual(IAudioData *This, DWORD Length)
{
    Actual[This - Data] = Length;
    return S_OK;
}

static ULONG WINAPI Data_AddRef(IAudioData *This) { return ++DataReferences; }
static ULONG WINAPI Data_Release(IAudioData *This) { return --DataReferences; }

static IAudioDataVtbl DataVtbl =
{
    .AddRef = Data_AddRef,
    .Release = Data_Release,
    .GetInfo = Data_GetInfo,
    .SetActual = Data_SetActual,
};
static IPin Peer;

static void SendData(LONG Length)
{
    ReceivedLength = Length;
    HOST_CHECK(audio_meminput_Receive(&Stream.IMemInputPin_iface, &MediaSample) == S_OK);
}

static HRESULT Status(struct audio_sample *Sample, DWORD Flags, DWORD Milliseconds)
{
    const HRESULT Result = IAudioStreamSample_CompletionStatus(&Sample->IAudioStreamSample_iface, Flags, Milliseconds);

    HOST_CHECK(!Locks);
    return Result;
}

static HRESULT Update(struct audio_sample *Sample)
{
    return IAudioStreamSample_Update(&Sample->IAudioStreamSample_iface, SSUPDATE_ASYNC, NULL, NULL, 0);
}

static void CheckGivenUp(DWORD Flags)
{
    Waits = 0;
    HOST_CHECK(Update(&First) == MS_S_PENDING && Update(&Second) == MS_S_PENDING);
    HOST_CHECK_MSG(Status(&First, Flags, 1000) == MS_S_NOUPDATE, "flags %#x: the sample is not given up", (unsigned)Flags);
    HOST_CHECK(Status(&First, 0, 0) == MS_S_NOUPDATE && Actual[0] == 0);
    SendData(400);
    HOST_CHECK(Status(&First, 0, 0) == MS_S_NOUPDATE);
    HOST_CHECK(Status(&Second, 0, 0) == S_OK && Actual[1] == 400);

    HOST_CHECK(Update(&First) == MS_S_PENDING);
    SendData(200);
    HOST_CHECK(Status(&First, 0, 0) == MS_S_PENDING);
    HOST_CHECK_MSG(Status(&First, Flags, 1000) == MS_S_NOUPDATE, "flags %#x: the part is not given up", (unsigned)Flags);
    HOST_CHECK(Actual[0] == 200 && list_empty(&Stream.update_queue));

    HOST_CHECK(Update(&Second) == MS_S_PENDING);
    SendData(400);
    HOST_CHECK(Status(&Second, Flags, 1000) == S_OK && Status(&Second, 0, 0) == S_OK);
    HOST_CHECK_MSG(!Waits, "flags %#x: waited", (unsigned)Flags);
}

static void CheckWait(EVENT One, EVENT Two, DWORD Milliseconds, HRESULT Expected, DWORD Passed)
{
    const DWORD Start = Now;

    HOST_CHECK(Update(&First) == MS_S_PENDING);
    Waits = Wakes = 0;
    memset(Events, 0, sizeof(Events));
    Events[0] = One;
    Events[1] = Two;
    HOST_CHECK_MSG(Status(&First, COMPSTAT_WAIT, Milliseconds) == Expected, "events %d %d: another status", One, Two);
    HOST_CHECK_MSG(Now - Start == Passed, "events %d %d: %u ms", One, Two, (unsigned)(Now - Start));
    HOST_CHECK_MSG(Wakes == (Expected != MS_S_PENDING), "events %d %d: woken %u times", One, Two, (unsigned)Wakes);
    if (Expected == MS_S_PENDING)
        HOST_CHECK(Status(&First, COMPSTAT_ABORT, 0) == MS_S_NOUPDATE);
}

/* A sample that goes while it waits is out of the queue, and the next one gets the data */
static void CheckReleased(LONG Part, BOOL End)
{
    IAudioStreamSample *Gone = NULL;

    Stream.ref = 1;
    DataReferences = 1;
    HOST_CHECK(audiostreamsample_create(&Stream, &Data[0], &Gone) == S_OK);
    HOST_CHECK(Stream.ref == 2 && DataReferences == 2);
    HOST_CHECK(IAudioStreamSample_Update(Gone, SSUPDATE_ASYNC, NULL, NULL, 0) == MS_S_PENDING);
    HOST_CHECK(Update(&Second) == MS_S_PENDING);
    if (Part)
        SendData(Part);
    HOST_CHECK(IAudioStreamSample_Release(Gone) == 0);
    HOST_CHECK(Stream.ref == 1 && DataReferences == 1 && !Locks);
    if (End)
    {
        Stream.eos = TRUE;
        EnterCriticalSection(&Stream.cs);
        process_updates(&Stream);
        LeaveCriticalSection(&Stream.cs);
        Stream.eos = FALSE;
        HOST_CHECK(Status(&Second, 0, 0) == MS_S_ENDOFSTREAM);
        return;
    }
    SendData(400);
    HOST_CHECK(Status(&Second, 0, 0) == S_OK && Actual[1] == 400);
}

int main(void)
{
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 11025, 22050, 2, 16, 0 };

    list_init(&Stream.receive_queue);
    list_init(&Stream.update_queue);
    Stream.IMemInputPin_iface.lpVtbl = &audio_meminput_vtbl;
    Stream.IAMMediaStream_iface.lpVtbl = &audio_IAMMediaStream_vtbl;
    Stream.state = State_Running;
    Stream.peer = &Peer;
    Stream.mt.pbFormat = (BYTE *)&Format;
    Stream.mt.cbFormat = sizeof(Format);
    First.IAudioStreamSample_iface.lpVtbl = Second.IAudioStreamSample_iface.lpVtbl = &AudioStreamSample_Vtbl;
    First.parent = Second.parent = &Stream;
    Data[0].lpVtbl = Data[1].lpVtbl = &DataVtbl;
    First.audio_data = &Data[0];
    Second.audio_data = &Data[1];

    HOST_CHECK(Status(&First, COMPSTAT_WAIT, 1000) == S_OK && !Waits);
    HOST_CHECK(Status(&First, COMPSTAT_NOUPDATEOK, 0) == S_OK && Status(&First, COMPSTAT_ABORT, 0) == S_OK);

    CheckGivenUp(COMPSTAT_NOUPDATEOK);
    CheckGivenUp(COMPSTAT_ABORT);
    CheckGivenUp(COMPSTAT_NOUPDATEOK | COMPSTAT_WAIT);
    CheckGivenUp(COMPSTAT_ABORT | COMPSTAT_WAIT);

    CheckWait(Nothing, Nothing, 0, MS_S_PENDING, 0);
    CheckWait(Nothing, Nothing, 1000, MS_S_PENDING, 1000);
    CheckWait(Spurious, Nothing, 1000, MS_S_PENDING, 1000);
    CheckWait(DataArrives, Nothing, 1000, S_OK, 10);
    CheckWait(Spurious, DataArrives, 1000, S_OK, 20);
    CheckWait(DataArrives, Nothing, INFINITE, S_OK, 10);
    CheckWait(GivenUp, Nothing, 1000, MS_S_NOUPDATE, 10);
    CheckReleased(0, FALSE);
    CheckReleased(200, FALSE);
    CheckReleased(0, TRUE);
    Now = 0xFFFFFFFB;
    CheckWait(Spurious, DataArrives, 1000, S_OK, 20);
    CheckWait(StreamEnds, Nothing, 1000, MS_S_ENDOFSTREAM, 10);
    HOST_CHECK(Status(&First, COMPSTAT_ABORT, 0) == MS_S_ENDOFSTREAM);
    return HOST_CHECK_DONE();
}
