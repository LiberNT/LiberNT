/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An audio stream gives its samples the time of their first and last byte, also far into a buffer and
 *              for a format without a byte rate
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
#include <setjmp.h>
#include <signal.h>
#include <string.h>

#define SAMPLE_START 5000000
#define SEGMENT_START 1000

static BYTE Received[0x40000];
static BYTE Copied[0x40000];
static sigjmp_buf DivideError;
static LONG ReceivedLength;
static DWORD WantedLength;

INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator)
{
    LONGLONG Product = (LONGLONG)Number * Numerator, Result;

    if (Denominator == 0)
        return -1;
    if (Denominator < 0)
    {
        Product = -Product;
        Denominator = -Denominator;
    }
    Result = (Product + (Product < 0 ? -(Denominator / 2) : Denominator / 2)) / Denominator;
    return Result > MAXLONG || Result < -MAXLONG ? -1 : (INT)Result;
}

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
}

void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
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

void WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable)
{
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

static ULONG WINAPI Sample_AddRef(IMediaSample *Sample)
{
    return 2;
}

static ULONG WINAPI Sample_Release(IMediaSample *Sample)
{
    return 1;
}

static HRESULT WINAPI Sample_GetPointer(IMediaSample *Sample, BYTE **Pointer)
{
    *Pointer = Received;
    return S_OK;
}

static HRESULT WINAPI Sample_GetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *Stop)
{
    *Start = SAMPLE_START;
    *Stop = SAMPLE_START + 1;
    return S_OK;
}

static LONG WINAPI Sample_GetActualDataLength(IMediaSample *Sample)
{
    return ReceivedLength;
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

static HRESULT WINAPI Data_GetInfo(IAudioData *Data, DWORD *Length, BYTE **Pointer, DWORD *Actual)
{
    *Length = WantedLength;
    *Pointer = Copied;
    return S_OK;
}

static HRESULT WINAPI Data_SetActual(IAudioData *Data, DWORD Length)
{
    return S_OK;
}

static IAudioDataVtbl DataVtbl =
{
    .GetInfo = Data_GetInfo,
    .SetActual = Data_SetActual,
};

static IAudioData AudioData = { &DataVtbl };
static IPin Peer;

static void
CheckTimes(const char *Name, DWORD ByteRate, LONG Length, DWORD Skipped, DWORD Wanted, STREAM_TIME Start, STREAM_TIME End)
{
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 11025, ByteRate, 2, 16, 0 };
    struct audio_sample Sample;
    struct audio_stream Stream;
    volatile HRESULT Result = E_UNEXPECTED;
    volatile BOOL Faulted = FALSE;

    memset(&Sample, 0, sizeof(Sample));
    memset(&Stream, 0, sizeof(Stream));
    list_init(&Stream.receive_queue);
    list_init(&Stream.update_queue);
    Stream.IMemInputPin_iface.lpVtbl = &audio_meminput_vtbl;
    Stream.state = State_Running;
    Stream.peer = &Peer;
    Stream.segment_start = SEGMENT_START;
    Stream.mt.pbFormat = (BYTE *)&Format;
    Stream.mt.cbFormat = sizeof(Format);
    Sample.IAudioStreamSample_iface.lpVtbl = &AudioStreamSample_Vtbl;
    Sample.parent = &Stream;
    Sample.audio_data = &AudioData;

    if (sigsetjmp(DivideError, 1))
        Faulted = TRUE;
    else
    {
        ReceivedLength = Length;
        Result = audio_meminput_Receive(&Stream.IMemInputPin_iface, &MediaSample);
        if (SUCCEEDED(Result) && Skipped != 0)
        {
            WantedLength = Skipped;
            Result = audio_sample_Update(&Sample.IAudioStreamSample_iface, SSUPDATE_ASYNC, NULL, NULL, 0);
        }
        if (SUCCEEDED(Result))
        {
            WantedLength = Wanted;
            Result = audio_sample_Update(&Sample.IAudioStreamSample_iface, SSUPDATE_ASYNC, NULL, NULL, 0);
        }
    }

    HOST_CHECK_MSG(!Faulted, "%s: the update faulted", Name);
    if (!Faulted)
    {
        HOST_CHECK_MSG(Result == S_OK, "%s: the update returned %08x", Name, (unsigned)Result);
        HOST_CHECK_MSG(Sample.start_time == SEGMENT_START + SAMPLE_START + Start, "%s: the sample starts at %lld, expected %lld",
                       Name, (long long)Sample.start_time - SEGMENT_START - SAMPLE_START, (long long)Start);
        HOST_CHECK_MSG(Sample.end_time == SEGMENT_START + SAMPLE_START + End, "%s: the sample ends at %lld, expected %lld",
                       Name, (long long)Sample.end_time - SEGMENT_START - SAMPLE_START, (long long)End);
    }
    flush_receive_queue(&Stream);
}

static void
OnDivideError(int Signal)
{
    siglongjmp(DivideError, 1);
}

int main(void)
{
    signal(SIGFPE, OnDivideError);
    CheckTimes("5 bytes", 22050, 5, 0, 5, 0, 2268);
    CheckTimes("the last length that fits 32 bits", 22050, 429, 0, 429, 0, 194558);
    CheckTimes("430 bytes", 22050, 430, 0, 430, 0, 195011);
    CheckTimes("the second part of 1000 bytes", 22050, 1000, 600, 400, 272109, 453515);
    CheckTimes("one second", 22050, 22050, 0, 22050, 0, 10000000);
    CheckTimes("a second of CD audio", 176400, 176400, 88200, 88200, 5000000, 10000000);
    CheckTimes("no byte rate", 0, 5, 0, 5, -1, -1);
    CheckTimes("no byte rate, second part", 0, 1000, 600, 400, -1, -1);
    return HOST_CHECK_DONE();
}
