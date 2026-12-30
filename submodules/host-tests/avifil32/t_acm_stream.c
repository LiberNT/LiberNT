/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A converted sound stream refuses formats without a block size and is searched without a converter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include "dll/win32/avifil32/acmstream.c"
#include <hostcheck.h>

#define CONVERTER ((HACMSTREAM)(ULONG_PTR)0x7000)
#define SOURCE_LENGTH 100
#define FAULT ((HRESULT)0xC0000005)

typedef struct _TEST_SOURCE
{
    IAVIStream IAVIStream_iface;
    LONG References;
    const WAVEFORMATEX *Format;
    LONG FormatSize;
} TEST_SOURCE;

const IID IID_IUnknown = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IAVIStream = { 0x00020021, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static sigjmp_buf Fault;
static UINT Opened, Closed;

static void OnFault(int Signal)
{
    siglongjmp(Fault, Signal);
}

int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *Source,
                const char *Function, const int Line, const char *Format, ...)
{
    (void)Class; (void)Channel; (void)Source; (void)Function; (void)Line; (void)Format;
    return 0;
}

BOOL WINAPI SetRectEmpty(LPRECT Rect)
{
    memset(Rect, 0, sizeof(*Rect));
    return TRUE;
}

MMRESULT WINAPI acmFormatSuggest(HACMDRIVER Driver, PWAVEFORMATEX Source, PWAVEFORMATEX Target, DWORD Size, DWORD Flags)
{
    (void)Driver; (void)Flags;
    HOST_CHECK(Size >= sizeof(PCMWAVEFORMAT));
    HOST_CHECK(Source->wFormatTag == WAVE_FORMAT_PCM ? Source->wBitsPerSample <= 32 : Source->cbSize < 0x1000);
    *Target = (WAVEFORMATEX){ WAVE_FORMAT_PCM, Source->nChannels, Source->nSamplesPerSec,
                              Source->nSamplesPerSec * Source->nChannels * 2, Source->nChannels * 2, 16 };
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI acmStreamOpen(PHACMSTREAM Stream, HACMDRIVER Driver, PWAVEFORMATEX Source, PWAVEFORMATEX Target,
                              PWAVEFILTER Filter, DWORD_PTR Callback, DWORD_PTR Instance, DWORD Flags)
{
    (void)Driver; (void)Filter; (void)Callback; (void)Instance; (void)Flags;
    HOST_CHECK(Source->wBitsPerSample <= 32);
    HOST_CHECK(Target->wBitsPerSample <= 32);
    Opened++;
    *Stream = CONVERTER;
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI acmStreamSize(HACMSTREAM Stream, DWORD Input, LPDWORD Output, DWORD Flags)
{
    HOST_CHECK(Stream == CONVERTER);
    *Output = Flags == ACM_STREAMSIZEF_SOURCE ? Input * 2 : Input / 2;
    return MMSYSERR_NOERROR;
}

MMRESULT WINAPI acmStreamClose(HACMSTREAM Stream, DWORD Flags)
{
    (void)Flags;
    HOST_CHECK(Stream == CONVERTER);
    Closed++;
    return MMSYSERR_NOERROR;
}

LONG WINAPI AVIStreamReadFormat(PAVISTREAM Stream, LONG Position, LPVOID Format, LPLONG Size)
{
    return IAVIStream_ReadFormat(Stream, Position, Format, Size);
}

static ULONG WINAPI SourceAddRef(IAVIStream *Stream)
{
    return ++CONTAINING_RECORD(Stream, TEST_SOURCE, IAVIStream_iface)->References;
}

static ULONG WINAPI SourceRelease(IAVIStream *Stream)
{
    return --CONTAINING_RECORD(Stream, TEST_SOURCE, IAVIStream_iface)->References;
}

static HRESULT WINAPI SourceInfo(IAVIStream *Stream, AVISTREAMINFOW *Info, LONG Size)
{
    (void)Stream;
    HOST_CHECK(Size == sizeof(*Info));
    memset(Info, 0, sizeof(*Info));
    Info->fccType = streamtypeAUDIO;
    Info->dwScale = 1;
    Info->dwRate = 8000;
    Info->dwLength = SOURCE_LENGTH;
    Info->dwSampleSize = 1;
    return AVIERR_OK;
}

static LONG WINAPI SourceFindSample(IAVIStream *Stream, LONG Position, LONG Flags)
{
    (void)Stream; (void)Flags;
    return Position;
}

static HRESULT WINAPI SourceReadFormat(IAVIStream *Stream, LONG Position, void *Format, LONG *Size)
{
    const TEST_SOURCE *Source = CONTAINING_RECORD(Stream, TEST_SOURCE, IAVIStream_iface);

    (void)Position;
    if (Format)
        memcpy(Format, Source->Format, min(*Size, Source->FormatSize));
    *Size = Source->FormatSize;
    return AVIERR_OK;
}

static const IAVIStreamVtbl SourceTable =
{
    .AddRef = SourceAddRef,
    .Release = SourceRelease,
    .Info = SourceInfo,
    .FindSample = SourceFindSample,
    .ReadFormat = SourceReadFormat,
};

static IAVIStream *CreateStream(TEST_SOURCE *Source, const WAVEFORMATEX *Format, LONG FormatSize, AVICOMPRESSOPTIONS *Options)
{
    IAVIStream *Stream = NULL;
    HRESULT Result;

    *Source = (TEST_SOURCE){ { (IAVIStreamVtbl *)&SourceTable }, 1, Format, FormatSize };
    Opened = Closed = 0;
    HOST_CHECK(AVIFILE_CreateACMStream(&IID_IAVIStream, (LPVOID *)&Stream) == S_OK);
    Result = sigsetjmp(Fault, 1) ? FAULT : IAVIStream_Create(Stream, (LPARAM)&Source->IAVIStream_iface, (LPARAM)Options);
    HOST_CHECK_MSG(Result == AVIERR_OK, "create returned %#x", (unsigned)Result);
    if (SUCCEEDED(Result))
        return Stream;
    free(CONTAINING_RECORD(Stream, IAVIStreamImpl, IAVIStream_iface));
    return NULL;
}

static void CheckStream(const char *Name, const WAVEFORMATEX *Format, LONG FormatSize, const WAVEFORMATEX *Target,
                        HRESULT Expected, DWORD Length)
{
    AVICOMPRESSOPTIONS Options = { streamtypeAUDIO, .lpFormat = (LPVOID)Target, .cbFormat = Target ? sizeof(*Target) : 0 };
    static const struct { LONG Position, Flags, Found; } Searches[] =
    {
        { 5, FIND_NEXT | FIND_KEY, 5 },
        { 5, FIND_PREV | FIND_KEY, 5 },
        { 5, FIND_PREV | FIND_ANY, 5 },
        { 0, FIND_NEXT | FIND_FORMAT, 0 },
        { 5, FIND_NEXT | FIND_FORMAT, -1 },
        { 5, FIND_PREV | FIND_FORMAT, 0 },
    };
    AVISTREAMINFOW Info = { 0 };
    TEST_SOURCE Source;
    IAVIStream *Stream;
    HRESULT Result;
    LONG Found;
    UINT i, Try;

    Stream = CreateStream(&Source, Format, FormatSize, &Options);
    if (!Stream)
        return;
    for (Try = 0; Try < 2; Try++)
    {
        for (i = 0; i < ARRAYSIZE(Searches); i++)
        {
            Found = sigsetjmp(Fault, 1) ? FAULT : IAVIStream_FindSample(Stream, Searches[i].Position, Searches[i].Flags);
            HOST_CHECK_MSG(Found == Searches[i].Found, "%s: try %u, flags %#x at %d: found %d", Name, Try,
                           (unsigned)Searches[i].Flags, (int)Searches[i].Position, (int)Found);
        }
        Result = sigsetjmp(Fault, 1) ? FAULT : IAVIStream_Info(Stream, &Info, sizeof(Info));
        HOST_CHECK_MSG(Result == Expected, "%s: try %u, info returned %#x", Name, Try, (unsigned)Result);
        if (SUCCEEDED(Expected) && SUCCEEDED(Result))
            HOST_CHECK_MSG(Info.dwLength == Length, "%s: length %u", Name, (unsigned)Info.dwLength);
    }
    HOST_CHECK_MSG(Opened == SUCCEEDED(Expected), "%s: opened %u converters", Name, Opened);
    if (Result == Expected)
        IAVIStream_Release(Stream);
    HOST_CHECK_MSG(Closed == Opened, "%s: closed %u converters of %u", Name, Closed, Opened);
}

int main(void)
{
    static const WAVEFORMATEX Law = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 };
    static const WAVEFORMATEX LawWithoutBlock = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 0, 8 };
    static const WAVEFORMATEX LawWithExtra = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8, 0x4000 };
    static const WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, 1, 8000, 16000, 2, 16 };
    static const WAVEFORMATEX PcmWithoutBlock = { WAVE_FORMAT_PCM, 1, 8000, 16000, 0, 16 };

    signal(SIGFPE, OnFault);
    signal(SIGSEGV, OnFault);

    CheckStream("sound to the default format", &Law, sizeof(Law), NULL, AVIERR_OK, SOURCE_LENGTH);
    CheckStream("sound to a given format", &Law, sizeof(Law), &Pcm, AVIERR_OK, SOURCE_LENGTH);
    CheckStream("source without a block size", &LawWithoutBlock, sizeof(Law), NULL, AVIERR_ERROR, 0);
    CheckStream("target without a block size", &Law, sizeof(Law), &PcmWithoutBlock, AVIERR_ERROR, 0);
    CheckStream("compressed target without a block size", &Pcm, sizeof(Pcm), &LawWithoutBlock, AVIERR_ERROR, 0);
    CheckStream("source format of 13 bytes", &Pcm, 13, &Law, AVIERR_BADFORMAT, 0);
    CheckStream("source format of 14 bytes", &Pcm, 14, &Law, AVIERR_OK, SOURCE_LENGTH * 4);
    CheckStream("compressed source format of 14 bytes", &Law, 14, NULL, AVIERR_BADFORMAT, 0);
    CheckStream("source format with missing extra data", &LawWithExtra, sizeof(Law), NULL, AVIERR_BADFORMAT, 0);
    return HOST_CHECK_DONE();
}
