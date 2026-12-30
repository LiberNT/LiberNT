/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sound renderer checks a media type that comes with a sample like the type of the connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/quartz/dsoundrender.c"
#include <hostcheck.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>

static sigjmp_buf Fault;
static LONG Allocations;
static DWORD Frequency;
static const AM_MEDIA_TYPE *SampleType;
static BOOL TypeRemoved;

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    Allocations++;
    return malloc(Size);
}

void WINAPI CoTaskMemFree(LPVOID Memory)
{
    if (Memory != NULL)
        Allocations--;
    free(Memory);
}

HRESULT WINAPI CopyMediaType(AM_MEDIA_TYPE *Target, const AM_MEDIA_TYPE *Source)
{
    *Target = *Source;
    if (Source->pbFormat == NULL)
        return S_OK;
    Target->pbFormat = CoTaskMemAlloc(Source->cbFormat);
    memcpy(Target->pbFormat, Source->pbFormat, Source->cbFormat);
    return S_OK;
}

void WINAPI FreeMediaType(AM_MEDIA_TYPE *Type)
{
    CoTaskMemFree(Type->pbFormat);
    Type->pbFormat = NULL;
}

void WINAPI DeleteMediaType(AM_MEDIA_TYPE *Type)
{
    FreeMediaType(Type);
    CoTaskMemFree(Type);
}

void strmbase_dump_media_type(const AM_MEDIA_TYPE *Type)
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

static ULONG WINAPI Buffer_Release(IDirectSoundBuffer *Buffer)
{
    return 0;
}

static HRESULT WINAPI Buffer_SetFrequency(IDirectSoundBuffer *Buffer, DWORD Value)
{
    Frequency = Value;
    return DS_OK;
}

static IDirectSoundBufferVtbl BufferVtbl =
{
    .Release = Buffer_Release,
    .SetFrequency = Buffer_SetFrequency,
};

static IDirectSoundBuffer SoundBuffer = { &BufferVtbl };

static HRESULT WINAPI Sound_CreateSoundBuffer(IDirectSound8 *Sound, const DSBUFFERDESC *Description,
                                              IDirectSoundBuffer **Buffer, IUnknown *Outer)
{
    const WAVEFORMATEX *Format = Description->lpwfxFormat;

    if (Format->nChannels == 0 || Format->nSamplesPerSec == 0 || Format->nAvgBytesPerSec == 0
        || Format->nBlockAlign != Format->nChannels * Format->wBitsPerSample / 8)
        return DSERR_INVALIDPARAM;
    *Buffer = &SoundBuffer;
    return DS_OK;
}

static IDirectSound8Vtbl SoundVtbl = { .CreateSoundBuffer = Sound_CreateSoundBuffer };
static IDirectSound8 Sound = { &SoundVtbl };

static HRESULT WINAPI Sample_GetMediaType(IMediaSample *Sample, AM_MEDIA_TYPE **Type)
{
    *Type = CoTaskMemAlloc(sizeof(**Type));
    return CopyMediaType(*Type, SampleType);
}

static HRESULT WINAPI Sample_SetMediaType(IMediaSample *Sample, AM_MEDIA_TYPE *Type)
{
    TypeRemoved = Type == NULL;
    return S_OK;
}

static IMediaSampleVtbl SampleVtbl =
{
    .GetMediaType = Sample_GetMediaType,
    .SetMediaType = Sample_SetMediaType,
};

static IMediaSample MediaSample = { &SampleVtbl };

static void
OnFault(int Signal)
{
    siglongjmp(Fault, 1);
}

static void
CheckChange(const char *Name, const GUID *FormatType, ULONG Length, WORD Channels, DWORD Rate, DWORD ByteRate,
            HRESULT Expected, DWORD ExpectedRate, REFERENCE_TIME ExpectedTime)
{
    static WAVEFORMATEX Connected = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    WAVEFORMATEX Format = { WAVE_FORMAT_PCM, Channels, Rate, ByteRate, Channels * 2, 16, 0 };
    AM_MEDIA_TYPE Type = { MEDIATYPE_Audio, MEDIASUBTYPE_PCM }, New;
    struct dsound_render *Filter = calloc(1, sizeof(*Filter));
    REFERENCE_TIME Time;
    HRESULT Result;

    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Connected);
    Type.pbFormat = (BYTE *)&Connected;
    New = Type;
    New.formattype = *FormatType;
    New.cbFormat = Length;
    New.pbFormat = Length != 0 ? (BYTE *)&Format : NULL;
    Allocations = 0;
    Frequency = 0;
    CopyMediaType(&Filter->sink.pin.mt, &Type);
    Filter->sink.pin.filter = &Filter->filter;
    Filter->dsound = &Sound;
    Filter->dsbuffer = &SoundBuffer;
    SampleType = &New;
    TypeRemoved = FALSE;

    if (sigsetjmp(Fault, 1))
        HOST_CHECK_MSG(FALSE, "%s: a fault", Name);
    else
    {
        Result = configure_buffer(Filter, &MediaSample);
        HOST_CHECK_MSG(Result == Expected, "%s: the result is %08x, expected %08x", Name, (unsigned)Result,
                       (unsigned)Expected);
        HOST_CHECK_MSG(Frequency == ExpectedRate, "%s: the frequency was set to %u, expected %u", Name,
                       (unsigned)Frequency, (unsigned)ExpectedRate);
        HOST_CHECK_MSG(TypeRemoved == (ExpectedRate != 0), "%s: the type was %sremoved from the sample", Name,
                       TypeRemoved ? "" : "not ");
        Time = time_from_pos(Filter, 176400);
        HOST_CHECK_MSG(Time == ExpectedTime, "%s: 176400 bytes last %lld", Name, (long long)Time);
        HOST_CHECK_MSG(pos_from_time(Filter, ExpectedTime) == 176400, "%s: %lld is at %u", Name, (long long)ExpectedTime,
                       (unsigned)pos_from_time(Filter, ExpectedTime));
        FreeMediaType(&Filter->sink.pin.mt);
        HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations are left", Name, (int)Allocations);
    }
    free(Filter);
}

int main(void)
{
    signal(SIGFPE, OnFault);
    signal(SIGSEGV, OnFault);
    CheckChange("the same type", &FORMAT_WaveFormatEx, sizeof(WAVEFORMATEX), 2, 44100, 176400, S_OK, 0, 10000000);
    CheckChange("half the rate", &FORMAT_WaveFormatEx, sizeof(WAVEFORMATEX), 2, 22050, 88200, S_OK, 22050, 20000000);
    CheckChange("a type without the extra size", &FORMAT_WaveFormatEx, sizeof(PCMWAVEFORMAT), 2, 22050, 88200, S_OK,
                22050, 20000000);
    CheckChange("one channel", &FORMAT_WaveFormatEx, sizeof(WAVEFORMATEX), 1, 44100, 88200, VFW_E_TYPE_NOT_ACCEPTED, 0,
                10000000);
    CheckChange("no byte rate", &FORMAT_WaveFormatEx, sizeof(WAVEFORMATEX), 2, 22050, 0, VFW_E_INVALIDMEDIATYPE, 0,
                10000000);
    CheckChange("no rate", &FORMAT_WaveFormatEx, sizeof(WAVEFORMATEX), 2, 0, 176400, VFW_E_INVALIDMEDIATYPE, 0, 10000000);
    CheckChange("a short format", &FORMAT_WaveFormatEx, 8, 2, 22050, 88200, VFW_E_INVALIDMEDIATYPE, 0, 10000000);
    CheckChange("another kind of format", &FORMAT_VideoInfo, sizeof(WAVEFORMATEX), 2, 22050, 88200,
                VFW_E_INVALIDMEDIATYPE, 0, 10000000);
    CheckChange("no format", &GUID_NULL, 0, 2, 22050, 88200, VFW_E_INVALIDMEDIATYPE, 0, 10000000);
    return HOST_CHECK_DONE();
}
