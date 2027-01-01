/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The sound renderer checks a media type that comes with a sample like the type of the connection, and
 *              does not take the old type away while its thread uses it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/directx/wine/quartz/dsoundrender.c"
#include <hostcheck.h>
#include <sanitizer/asan_interface.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>
#include "typecopy.h"

static sigjmp_buf Fault;
static DWORD Frequency;
static const AM_MEDIA_TYPE *SampleType;
static BOOL TypeRemoved;
static struct dsound_render *Rendering;
static BOOL ChangeType, OnlyLocked;
static HRESULT ChangeResult;
static BYTE Ring[16];
static DWORD PlayPosition;

static void
HideFormat(BOOL Hide)
{
    if (!OnlyLocked)
        return;
    if (Hide)
        ASAN_POISON_MEMORY_REGION(Rendering->sink.pin.mt.pbFormat, sizeof(WAVEFORMATEX));
    else
        ASAN_UNPOISON_MEMORY_REGION(Rendering->sink.pin.mt.pbFormat, sizeof(WAVEFORMATEX));
}

static void
OnRenderLock(LPCRITICAL_SECTION Section, BOOL Entered)
{
    if (Rendering != NULL && Section == &Rendering->render_cs)
        HideFormat(!Entered);
}

DWORD WINAPI WaitForSingleObject(HANDLE Object, DWORD Milliseconds)
{
    return WAIT_OBJECT_0;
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

static HRESULT WINAPI Buffer_GetCurrentPosition(IDirectSoundBuffer *Buffer, DWORD *Play, DWORD *Write);

static HRESULT WINAPI Buffer_Lock(IDirectSoundBuffer *Buffer, DWORD Offset, DWORD Length, void **First,
                                  DWORD *FirstLength, void **Second, DWORD *SecondLength, DWORD Flags)
{
    *First = Ring + Offset;
    *FirstLength = min(Length, sizeof(Ring) - Offset);
    *Second = Ring;
    *SecondLength = Length - *FirstLength;
    return DS_OK;
}

static HRESULT WINAPI Buffer_Unlock(IDirectSoundBuffer *Buffer, void *First, DWORD FirstLength, void *Second,
                                    DWORD SecondLength)
{
    return DS_OK;
}

static IDirectSoundBufferVtbl BufferVtbl =
{
    .Release = Buffer_Release,
    .GetCurrentPosition = Buffer_GetCurrentPosition,
    .Lock = Buffer_Lock,
    .SetFrequency = Buffer_SetFrequency,
    .Unlock = Buffer_Unlock,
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

static void *
ReceiveThread(void *Context)
{
    ChangeResult = configure_buffer(Rendering, &MediaSample);
    return NULL;
}

static HRESULT WINAPI Buffer_GetCurrentPosition(IDirectSoundBuffer *Buffer, DWORD *Play, DWORD *Write)
{
    pthread_t Thread;

    *Play = PlayPosition;
    *Write = PlayPosition + 4;
    if (ChangeType)
    {
        ChangeType = FALSE;
        pthread_create(&Thread, NULL, ReceiveThread, NULL);
        pthread_join(Thread, NULL);
    }
    return DS_OK;
}

static HRESULT WINAPI Clock_GetTime(IReferenceClock *Clock, REFERENCE_TIME *Time)
{
    *Time = 0;
    return S_OK;
}

static IReferenceClockVtbl ClockVtbl = { .GetTime = Clock_GetTime };
static IReferenceClock Clock = { &ClockVtbl };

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

static void
CheckRendering(const char *Name, BOOL Change, BOOL Locked, REFERENCE_TIME Start, DWORD Next)
{
    static WAVEFORMATEX Connected = { WAVE_FORMAT_PCM, 1, 16, 16, 1, 8, 0 };
    static WAVEFORMATEX Changed = { WAVE_FORMAT_PCM, 1, 8, 8, 1, 8, 0 };
    AM_MEDIA_TYPE Type = { MEDIATYPE_Audio, MEDIASUBTYPE_PCM }, New;
    struct dsound_render *Filter = calloc(1, sizeof(*Filter));
    HRESULT Result;
    DWORD Rate;
    UINT Index;

    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Connected);
    Type.pbFormat = (BYTE *)&Connected;
    New = Type;
    New.pbFormat = (BYTE *)&Changed;
    SampleType = &New;
    Allocations = 0;
    BadReads = 0;
    CopyMediaType(&Filter->sink.pin.mt, &Type);
    Filter->sink.pin.filter = &Filter->filter;
    Filter->filter.state = State_Running;
    Filter->filter.clock = &Clock;
    Filter->dsound = &Sound;
    Filter->dsbuffer = &SoundBuffer;
    Filter->buf_size = sizeof(Ring);
    Filter->writepos = Filter->buf_size;
    memset(Ring, 0x11, sizeof(Ring));
    PlayPosition = 8;
    Rendering = Filter;
    ChangeResult = E_FAIL;
    ChangeType = Change;
    OnlyLocked = Locked;
    HideFormat(TRUE);

    if (sigsetjmp(Fault, 1))
    {
        HOST_CHECK_MSG(FALSE, "%s: a fault", Name);
        return;
    }
    Result = send_sample_data(Filter, Start, NULL, 4);
    HOST_CHECK_MSG(Result == S_OK, "%s: the result is %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG(BadReads == 0, "%s: %d reads of a format that is not there", Name, (int)BadReads);
    for (Index = 0; Index < 8; Index++)
        HOST_CHECK_MSG(Ring[Index] == 0x80, "%s: byte %u is %02x", Name, Index, Ring[Index]);
    HOST_CHECK_MSG(Filter->writepos == Next, "%s: the next sample goes to %u, expected %u", Name,
                   (unsigned)Filter->writepos, (unsigned)Next);
    HOST_CHECK_MSG(ChangeResult == (Change ? S_OK : E_FAIL), "%s: the new type returned %08x", Name,
                   (unsigned)ChangeResult);
    HideFormat(FALSE);
    OnlyLocked = FALSE;
    Rate = ((WAVEFORMATEX *)Filter->sink.pin.mt.pbFormat)->nSamplesPerSec;
    HOST_CHECK_MSG(Rate == (Change ? 8 : 16), "%s: the rate is %u", Name, (unsigned)Rate);
    FreeMediaType(&Filter->sink.pin.mt);
    HOST_CHECK_MSG(Allocations == 0, "%s: %d allocations are left", Name, (int)Allocations);
    free(Filter);
}

static HRESULT
ChangeSound(void)
{
    return configure_buffer(Rendering, &MediaSample);
}

static void
CheckConnection(void)
{
    static WAVEFORMATEX Slow = { WAVE_FORMAT_PCM, 2, 22050, 88200, 4, 16, 0 };
    static WAVEFORMATEX Fast = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    AM_MEDIA_TYPE Type = { MEDIATYPE_Audio, MEDIASUBTYPE_PCM };
    struct dsound_render *Filter = calloc(1, sizeof(*Filter));

    Allocations = 0;
    Type.formattype = FORMAT_WaveFormatEx;
    Type.cbFormat = sizeof(Fast);
    Type.pbFormat = (BYTE *)&Fast;
    strmbase_filter_init(&Filter->filter, NULL, &CLSID_DSoundRender, &filter_ops);
    strmbase_sink_init(&Filter->sink, &Filter->filter, L"In", &sink_ops, NULL);
    CopyMediaType(&Filter->sink.pin.mt, &Type);
    Filter->sink.pin.peer = &Filter->sink.pin.IPin_iface;
    Filter->dsound = &Sound;
    Filter->dsbuffer = &SoundBuffer;
    Rendering = Filter;
    SampleType = &Type;
    Stream = ChangeSound;

    Type.pbFormat = (BYTE *)&Slow;
    CheckChangeUnderFilterLock("sound, the filter is locked", &Filter->sink.pin, &Slow, sizeof(Slow));
    Type.pbFormat = (BYTE *)&Fast;
    CheckChangeDuringCopy("sound, the type is copied", &Filter->sink.pin, &Slow, &Fast, sizeof(Fast));

    strmbase_sink_cleanup(&Filter->sink);
    strmbase_filter_cleanup(&Filter->filter);
    HOST_CHECK_MSG(Allocations == 0, "sound: %d allocations are left", (int)Allocations);
    free(Filter);
}

int main(void)
{
    OnLock = OnRenderLock;
    __asan_set_error_report_callback(OnBadRead);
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
    CheckRendering("a new type while the buffer is cleared", TRUE, FALSE, -1, 0);
    CheckRendering("a late sample", FALSE, TRUE, 0, 0);
    CheckRendering("an early sample", FALSE, TRUE, 5000000, 4);
    CheckRendering("a new type and an early sample", TRUE, FALSE, 7500000, 2);
    signal(SIGSEGV, SIG_DFL);
    CheckConnection();
    return HOST_CHECK_DONE();
}
