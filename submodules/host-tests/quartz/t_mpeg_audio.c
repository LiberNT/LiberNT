/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The MPEG audio decoder delivers whole samples with their times and does not start for a stream that
 *              names no channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

#include "dll/directx/wine/quartz/mpegaudio.c"
#include <hostcheck.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>

static sigjmp_buf DivideError;
static BYTE Decoded[9216];
static size_t DecodedLength;
static BYTE Buffer[0x10000];
static ALLOCATOR_PROPERTIES Properties;
static LONG ActualLength;
static REFERENCE_TIME SampleStart, SampleStop;
static UINT DeliveredSamples;
static LONG DeliveredLength;
static REFERENCE_TIME FirstStart, LastStop;

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    return malloc(Size);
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

int mpg123_init(void)
{
    return MPG123_OK;
}

mpg123_handle *mpg123_new(const char *Decoder, int *Error)
{
    return (mpg123_handle *)Buffer;
}

void mpg123_delete(mpg123_handle *Handle)
{
}

int mpg123_param(mpg123_handle *Handle, enum mpg123_parms Type, long Value, double Real)
{
    return MPG123_OK;
}

int mpg123_format_none(mpg123_handle *Handle)
{
    return MPG123_OK;
}

int mpg123_format(mpg123_handle *Handle, long Rate, int Channels, int Encodings)
{
    return Rate == 44100 ? MPG123_OK : MPG123_ERR;
}

int mpg123_open_feed(mpg123_handle *Handle)
{
    return MPG123_OK;
}

int mpg123_feed(mpg123_handle *Handle, const unsigned char *Data, size_t Size)
{
    return MPG123_OK;
}

int mpg123_decode_frame(mpg123_handle *Handle, off_t *Number, unsigned char **Audio, size_t *Bytes)
{
    if (DecodedLength == 0)
        return MPG123_NEED_MORE;
    *Audio = Decoded;
    *Bytes = DecodedLength;
    DecodedLength = 0;
    return MPG123_OK;
}

static ULONG WINAPI Sample_Release(IMediaSample *Sample)
{
    return 1;
}

static HRESULT WINAPI Sample_GetPointer(IMediaSample *Sample, BYTE **Pointer)
{
    *Pointer = Buffer;
    return S_OK;
}

static LONG WINAPI Sample_GetSize(IMediaSample *Sample)
{
    return Properties.cbBuffer;
}

static HRESULT WINAPI Sample_GetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *Stop)
{
    *Start = 1000;
    *Stop = 2000;
    return S_OK;
}

static HRESULT WINAPI Sample_SetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *Stop)
{
    SampleStart = *Start;
    SampleStop = *Stop;
    return S_OK;
}

static HRESULT WINAPI Sample_SetMediaTime(IMediaSample *Sample, LONGLONG *Start, LONGLONG *Stop)
{
    return S_OK;
}

static HRESULT WINAPI Sample_IsDiscontinuity(IMediaSample *Sample)
{
    return S_FALSE;
}

static HRESULT WINAPI Sample_SetFlag(IMediaSample *Sample, BOOL Value)
{
    return S_OK;
}

static LONG WINAPI Sample_GetActualDataLength(IMediaSample *Sample)
{
    return 1;
}

static HRESULT WINAPI Sample_SetActualDataLength(IMediaSample *Sample, LONG Length)
{
    ActualLength = Length;
    return S_OK;
}

static IMediaSampleVtbl SampleVtbl =
{
    .Release = Sample_Release,
    .GetPointer = Sample_GetPointer,
    .GetSize = Sample_GetSize,
    .GetTime = Sample_GetTime,
    .SetTime = Sample_SetTime,
    .SetSyncPoint = Sample_SetFlag,
    .GetActualDataLength = Sample_GetActualDataLength,
    .SetActualDataLength = Sample_SetActualDataLength,
    .IsDiscontinuity = Sample_IsDiscontinuity,
    .SetDiscontinuity = Sample_SetFlag,
    .SetMediaTime = Sample_SetMediaTime,
};

static IMediaSample MediaSample = { &SampleVtbl };

static HRESULT WINAPI Allocator_SetProperties(IMemAllocator *Allocator, ALLOCATOR_PROPERTIES *Request,
                                              ALLOCATOR_PROPERTIES *Actual)
{
    Properties = *Request;
    *Actual = *Request;
    return S_OK;
}

static HRESULT WINAPI Allocator_Commit(IMemAllocator *Allocator)
{
    return Properties.cbBuffer > 0 ? S_OK : VFW_E_SIZENOTSET;
}

static HRESULT WINAPI Allocator_GetBuffer(IMemAllocator *Allocator, IMediaSample **Sample, REFERENCE_TIME *Start,
                                          REFERENCE_TIME *Stop, DWORD Flags)
{
    if (Properties.cbBuffer <= 0)
        return VFW_E_NOT_COMMITTED;
    *Sample = &MediaSample;
    return S_OK;
}

static IMemAllocatorVtbl AllocatorVtbl =
{
    .SetProperties = Allocator_SetProperties,
    .Commit = Allocator_Commit,
    .GetBuffer = Allocator_GetBuffer,
};

static IMemAllocator Allocator = { &AllocatorVtbl };

static HRESULT WINAPI Input_Receive(IMemInputPin *Pin, IMediaSample *Sample)
{
    if (DeliveredSamples++ == 0)
        FirstStart = SampleStart;
    LastStop = SampleStop;
    DeliveredLength += ActualLength;
    return S_OK;
}

static IMemInputPinVtbl InputVtbl = { .Receive = Input_Receive };
static IMemInputPin Input = { &InputVtbl };
static IPin Peer;

static void
OnDivideError(int Signal)
{
    siglongjmp(DivideError, 1);
}

static void
CheckStream(const char *Name, WORD Channels, UINT Offer, LONG Requested, HRESULT Started, UINT Samples, LONG Length,
            REFERENCE_TIME Duration)
{
    ALLOCATOR_PROPERTIES Request = { 1, Requested, 1, 0 };
    AM_MEDIA_TYPE Type = { MEDIATYPE_Audio, MEDIASUBTYPE_MPEG1AudioPayload };
    struct mpeg_audio_codec Filter;
    MPEG1WAVEFORMAT Format;
    HRESULT Result;

    memset(&Filter, 0, sizeof(Filter));
    memset(&Format, 0, sizeof(Format));
    Format.wfx.wFormatTag = WAVE_FORMAT_MPEG;
    Format.wfx.nChannels = Channels;
    Format.wfx.nSamplesPerSec = 44100;
    Format.wfx.nAvgBytesPerSec = 16000;
    Format.wfx.nBlockAlign = 417;
    Format.wfx.cbSize = sizeof(Format) - sizeof(Format.wfx);
    Format.fwHeadLayer = ACM_MPEG_LAYER2;
    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Format);
    Type.pbFormat = (BYTE *)&Format;
    Filter.sink.pin.filter = &Filter.filter;
    Filter.sink.pin.mt = Type;
    Filter.sink.pin.peer = &Peer;
    Filter.source.pin.filter = &Filter.filter;
    Filter.source.pin.peer = &Peer;
    Filter.source.pMemInputPin = &Input;
    Filter.source.pAllocator = &Allocator;
    DeliveredSamples = 0;
    DeliveredLength = 0;
    FirstStart = LastStop = 0;
    DecodedLength = Offer == 0 ? 4608 : 1152;

    Result = mpeg_audio_codec_sink_query_accept(&Filter.sink.pin, &Type);
    HOST_CHECK_MSG(Result == S_OK, "%s: the input was refused with %08x", Name, (unsigned)Result);
    Result = mpeg_audio_codec_source_get_media_type(&Filter.source.pin, Offer, &Filter.source.pin.mt);
    HOST_CHECK_MSG(Result == S_OK, "%s: no output type, %08x", Name, (unsigned)Result);
    Result = mpeg_audio_codec_source_query_accept(&Filter.source.pin, &Filter.source.pin.mt);
    HOST_CHECK_MSG(Result == S_OK, "%s: the output was refused with %08x", Name, (unsigned)Result);
    Result = mpeg_audio_codec_source_DecideBufferSize(&Filter.source, &Allocator, &Request);
    HOST_CHECK_MSG(Result == S_OK, "%s: no buffers, %08x", Name, (unsigned)Result);
    Result = mpeg_audio_codec_init_stream(&Filter.filter);
    HOST_CHECK_MSG(Result == Started, "%s: the start returned %08x, expected %08x", Name, (unsigned)Result, (unsigned)Started);
    if (SUCCEEDED(Result))
    {
        Filter.filter.state = State_Running;
        if (sigsetjmp(DivideError, 1))
            HOST_CHECK_MSG(FALSE, "%s: a division by zero", Name);
        else
        {
            Result = mpeg_audio_codec_sink_receive(&Filter.sink, &MediaSample);
            HOST_CHECK_MSG(Result == S_OK, "%s: the sample was refused with %08x", Name, (unsigned)Result);
        }
    }
    HOST_CHECK_MSG(DeliveredSamples == Samples && DeliveredLength == Length, "%s: %u samples with %d bytes, expected %u with %d",
                   Name, DeliveredSamples, (int)DeliveredLength, Samples, (int)Length);
    if (Samples != 0)
        HOST_CHECK_MSG(FirstStart == 1000 && LastStop == 1000 + Duration, "%s: %lld to %lld", Name, (long long)FirstStart,
                       (long long)LastStop);
    free(Filter.source.pin.mt.pbFormat);
}

int main(void)
{
    signal(SIGFPE, OnDivideError);
    CheckStream("stereo, 16 bits", 2, 0, 0, S_OK, 1, 4608, 261224);
    CheckStream("mono, 8 bits", 1, 1, 0, S_OK, 1, 1152, 261224);
    CheckStream("no channels, 16 bits", 0, 0, 0, VFW_E_SIZENOTSET, 0, 0, 0);
    CheckStream("no channels, 8 bits", 0, 1, 0, VFW_E_SIZENOTSET, 0, 0, 0);
    CheckStream("no channels, a buffer size was asked for", 0, 0, 1024, VFW_E_SIZENOTSET, 0, 0, 0);
    return HOST_CHECK_DONE();
}
