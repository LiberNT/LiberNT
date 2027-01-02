/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video decompressor takes a new type from the sample of the next filter while the type is copied
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/quartz/avidec.c"
#include <hostcheck.h>
#include <sanitizer/asan_interface.h>
#include <string.h>
#include "typecopy.h"

static struct avi_decompressor *Decompressor;
static AM_MEDIA_TYPE NextType;
static LONG Begun;
static LONG Ended;
static LONG Decompressed;
static LONG Delivered;
static BYTE Picture[256];

LRESULT WINAPI ICSendMessage(HIC Codec, UINT Message, DWORD_PTR First, DWORD_PTR Second)
{
    if (Message == ICM_DECOMPRESS_BEGIN)
        Begun++;
    else if (Message == ICM_DECOMPRESS_END)
        Ended++;
    return ICERR_OK;
}

DWORD VFWAPIV ICDecompress(HIC Codec, DWORD Flags, LPBITMAPINFOHEADER SourceFormat, LPVOID Source,
                           LPBITMAPINFOHEADER TargetFormat, LPVOID Target)
{
    Decompressed++;
    return ICERR_OK;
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

static HRESULT WINAPI Sample_GetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *End)
{
    return VFW_E_SAMPLE_TIME_NOT_SET;
}

static HRESULT WINAPI Sample_SetTime(IMediaSample *Sample, REFERENCE_TIME *Start, REFERENCE_TIME *End)
{
    return S_OK;
}

static HRESULT WINAPI Sample_IsSyncPoint(IMediaSample *Sample)
{
    return S_OK;
}

static HRESULT WINAPI Sample_IsFalse(IMediaSample *Sample)
{
    return S_FALSE;
}

static HRESULT WINAPI Sample_SetFlag(IMediaSample *Sample, BOOL Value)
{
    return S_OK;
}

static LONG WINAPI Sample_GetActualDataLength(IMediaSample *Sample)
{
    return 16;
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
    .GetTime = Sample_GetTime,
    .SetTime = Sample_SetTime,
    .IsSyncPoint = Sample_IsSyncPoint,
    .SetSyncPoint = Sample_SetFlag,
    .IsPreroll = Sample_IsFalse,
    .SetPreroll = Sample_SetFlag,
    .GetActualDataLength = Sample_GetActualDataLength,
    .SetActualDataLength = Sample_SetActualDataLength,
    .GetMediaType = Sample_GetMediaType,
    .IsDiscontinuity = Sample_IsFalse,
    .SetDiscontinuity = Sample_SetFlag,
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
Decompress(void)
{
    return avi_decompressor_sink_Receive(&Decompressor->sink, &MediaSample);
}

int main(void)
{
    static const VIDEOINFOHEADER Small =
        { .bmiHeader = { sizeof(BITMAPINFOHEADER), 4, 4, 1, 24, BI_RGB, 48 }, .AvgTimePerFrame = 400000 };
    static const VIDEOINFOHEADER Large =
        { .bmiHeader = { sizeof(BITMAPINFOHEADER), 8, 8, 1, 24, BI_RGB, 192 }, .AvgTimePerFrame = 400000 };
    struct avi_decompressor *Filter = calloc(1, sizeof(*Filter));
    BITMAPINFOHEADER Compressed = { sizeof(BITMAPINFOHEADER), 4, 4, 1, 24, 0x34363248, 48 };

    __asan_set_error_report_callback(OnBadRead);
    NextType.majortype = MEDIATYPE_Video;
    NextType.subtype = MEDIASUBTYPE_RGB24;
    NextType.formattype = FORMAT_VideoInfo;
    NextType.cbFormat = sizeof(Small);
    NextType.pbFormat = (BYTE *)&Small;
    strmbase_filter_init(&Filter->filter, NULL, &CLSID_AVIDec, &filter_ops);
    strmbase_sink_init(&Filter->sink, &Filter->filter, L"In", &sink_ops, NULL);
    strmbase_source_init(&Filter->source, &Filter->filter, L"Out", &source_ops);
    CopyMediaType(&Filter->source.pin.mt, &NextType);
    Filter->source.pin.peer = &Filter->sink.pin.IPin_iface;
    Filter->source.pMemInputPin = &Input;
    Filter->source.pAllocator = &Allocator;
    Filter->input_format = &Compressed;
    Filter->output_format = copy_bitmap_header(&NextType);
    Filter->filter.state = State_Running;
    Decompressor = Filter;
    Stream = Decompress;

    CheckChangeUnderFilterLock("video, the same type", &Filter->source.pin, &Small, sizeof(Small));
    HOST_CHECK(Begun == 0 && Ended == 0 && Decompressed == 1 && Delivered == 1);
    NextType.pbFormat = (BYTE *)&Large;
    CheckChangeUnderFilterLock("video, the filter is locked", &Filter->source.pin, &Large, sizeof(Large));
    HOST_CHECK(Begun == 1 && Ended == 1 && Decompressed == 2 && Delivered == 2);
    NextType.pbFormat = (BYTE *)&Small;
    CheckChangeDuringCopy("video, the type is copied", &Filter->source.pin, &Large, &Small, sizeof(Small));
    HOST_CHECK(Begun == 2 && Ended == 2 && Decompressed == 3 && Delivered == 3);
    HOST_CHECK(Filter->output_format->biWidth == 4);

    FreeMediaType(&Filter->source.pin.mt);
    HOST_CHECK_MSG(Allocations == 0, "%d allocations are left", (int)Allocations);
    free(Filter->output_format);
    free(Filter);
    return HOST_CHECK_DONE();
}
