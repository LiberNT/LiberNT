/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The parser takes a new type from the sample of the next filter while the type is copied
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/winegstreamer/quartz_parser.c"
#include <hostcheck.h>
#include <sanitizer/asan_interface.h>
#include <string.h>
#include "typecopy.h"

static struct parser_source *Source;
static AM_MEDIA_TYPE NextType;
static LONG Enabled;
static LONG Sought;
static LONG Delivered;
static BYTE Picture[256];

AM_MEDIA_TYPE * WINAPI CreateMediaType(const AM_MEDIA_TYPE *Type)
{
    AM_MEDIA_TYPE *Copy = CoTaskMemAlloc(sizeof(*Copy));

    CopyMediaType(Copy, Type);
    return Copy;
}

bool wg_video_format_is_rgb(enum wg_video_format Format)
{
    return Format == WG_VIDEO_FORMAT_BGR;
}

BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    *Rect = (RECT){ Left, Top, Right, Bottom };
    return TRUE;
}

bool wg_parser_stream_copy_buffer(wg_parser_stream_t Stream, void *Data, uint32_t Offset, uint32_t Size)
{
    return true;
}

void wg_parser_stream_release_buffer(wg_parser_stream_t Stream)
{
}

void wg_parser_stream_enable(wg_parser_stream_t Stream, const struct wg_format *Format)
{
    Enabled++;
}

void wg_parser_stream_seek(wg_parser_stream_t Stream, double Rate, uint64_t Start, uint64_t Stop, DWORD StartFlags, DWORD StopFlags)
{
    Sought++;
}

static ULONG WINAPI Sample_Release(IMediaSample *Sample)
{
    return 0;
}

static HRESULT WINAPI Sample_GetPointer(IMediaSample *Sample, BYTE **Data)
{
    *Data = Picture;
    return S_OK;
}

static LONG WINAPI Sample_GetSize(IMediaSample *Sample)
{
    return sizeof(Picture);
}

static HRESULT WINAPI Sample_SetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *End)
{
    return S_OK;
}

static HRESULT WINAPI Sample_SetFlag(IMediaSample *Sample, BOOL Value)
{
    return S_OK;
}

static HRESULT WINAPI Sample_SetActualDataLength(IMediaSample *Sample, LONG Length)
{
    return S_OK;
}

static HRESULT WINAPI Sample_GetMediaType(IMediaSample *Sample, AM_MEDIA_TYPE **Type)
{
    *Type = CoTaskMemAlloc(sizeof(**Type));
    return CopyMediaType(*Type, &NextType);
}

static IMediaSampleVtbl SampleVtbl =
{
    .Release = Sample_Release,
    .GetPointer = Sample_GetPointer,
    .GetSize = Sample_GetSize,
    .SetTime = Sample_SetTime,
    .SetMediaTime = Sample_SetTime,
    .SetSyncPoint = Sample_SetFlag,
    .SetPreroll = Sample_SetFlag,
    .SetDiscontinuity = Sample_SetFlag,
    .SetActualDataLength = Sample_SetActualDataLength,
    .GetMediaType = Sample_GetMediaType,
};

static IMediaSample MediaSample = { &SampleVtbl };

static HRESULT WINAPI Allocator_GetBuffer(IMemAllocator *Allocator, IMediaSample **Sample, REFERENCE_TIME *Start,
                                          REFERENCE_TIME *End, DWORD Flags)
{
    *Sample = &MediaSample;
    return S_OK;
}

static IMemAllocatorVtbl AllocatorVtbl = { .GetBuffer = Allocator_GetBuffer };
static IMemAllocator Allocator = { &AllocatorVtbl };

static HRESULT WINAPI Input_Receive(IMemInputPin *Input, IMediaSample *Sample)
{
    Delivered++;
    return S_OK;
}

static IMemInputPinVtbl InputVtbl = { .Receive = Input_Receive };
static IMemInputPin Input = { &InputVtbl };

static HRESULT
Send(void)
{
    static const struct wg_parser_buffer Buffer = { .size = 48 };

    send_buffer(Source, impl_from_strmbase_filter(Source->pin.pin.filter), &Buffer);
    return S_OK;
}

static void
CheckChangeDuringInfo(struct parser *Filter, const void *OldFormat, const void *NewFormat, ULONG Length)
{
    AM_MEDIA_TYPE *Type = NULL;
    HRESULT Result;

    BadReads = 0;
    DuringCopy = StartStreamDuringCopy;
    Result = IAMStreamSelect_Info(&Filter->IAMStreamSelect_iface, 0, &Type, NULL, NULL, NULL, NULL, NULL, NULL);
    pthread_join(StreamThread, NULL);
    HOST_CHECK_MSG(Result == S_OK, "the stream information returned %08x", (unsigned)Result);
    HOST_CHECK(Type->cbFormat == Length && !memcmp(Type->pbFormat, OldFormat, Length));
    HOST_CHECK_MSG(!DoneDuringCopy, "the type changed in the middle of the stream information");
    HOST_CHECK_MSG(BadReads == 0, "%d reads of a format that is not there", (int)BadReads);
    DeleteMediaType(Type);
    CheckConnectionType("video, after the stream information", &Source->pin.pin, NewFormat, Length);
}

int main(void)
{
    static const VIDEOINFOHEADER Small =
        { .bmiHeader = { sizeof(BITMAPINFOHEADER), 4, 4, 1, 24, BI_RGB, 48 }, .AvgTimePerFrame = 400000 };
    static const VIDEOINFOHEADER Large =
        { .bmiHeader = { sizeof(BITMAPINFOHEADER), 8, 8, 1, 24, BI_RGB, 192 }, .AvgTimePerFrame = 400000 };
    struct parser *Filter = calloc(1, sizeof(*Filter));

    __asan_set_error_report_callback(OnBadRead);
    NextType.majortype = MEDIATYPE_Video;
    NextType.subtype = MEDIASUBTYPE_RGB24;
    NextType.formattype = FORMAT_VideoInfo;
    NextType.cbFormat = sizeof(Small);
    NextType.pbFormat = (BYTE *)&Small;

    Source = calloc(1, sizeof(*Source));
    strmbase_filter_init(&Filter->filter, NULL, &CLSID_decodebin_parser, &filter_ops);
    strmbase_sink_init(&Filter->sink, &Filter->filter, L"In", &sink_ops, NULL);
    strmbase_source_init(&Source->pin, &Filter->filter, L"Out", &source_ops);
    Filter->IAMStreamSelect_iface.lpVtbl = &stream_select_vtbl;
    Filter->sources = &Source;
    Filter->source_count = 1;
    Filter->sink.pin.peer = &Source->pin.pin.IPin_iface;
    CopyMediaType(&Source->pin.pin.mt, &NextType);
    HOST_CHECK(amt_to_wg_format(&NextType, &Source->current_format));
    Source->pin.pin.peer = &Filter->sink.pin.IPin_iface;
    Source->pin.pMemInputPin = &Input;
    Source->pin.pAllocator = &Allocator;
    Stream = Send;

    CheckChangeUnderFilterLock("video, the same type", &Source->pin.pin, &Small, sizeof(Small));
    HOST_CHECK(Enabled == 0 && Sought == 0 && Delivered == 1);
    NextType.pbFormat = (BYTE *)&Large;
    CheckChangeUnderFilterLock("video, the filter is locked", &Source->pin.pin, &Large, sizeof(Large));
    HOST_CHECK(Enabled == 1 && Sought == 1 && Delivered == 1);
    NextType.pbFormat = (BYTE *)&Small;
    CheckChangeDuringCopy("video, the type is copied", &Source->pin.pin, &Large, &Small, sizeof(Small));
    HOST_CHECK(Enabled == 2 && Sought == 2 && Delivered == 1);
    NextType.pbFormat = (BYTE *)&Large;
    CheckChangeDuringInfo(Filter, &Small, &Large, sizeof(Large));
    HOST_CHECK(Enabled == 3 && Sought == 3 && Delivered == 1);

    FreeMediaType(&Source->pin.pin.mt);
    HOST_CHECK_MSG(Allocations == 0, "%d allocations are left", (int)Allocations);
    free(Source);
    free(Filter);
    return HOST_CHECK_DONE();
}
