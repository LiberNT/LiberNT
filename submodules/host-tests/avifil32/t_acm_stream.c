/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A converted sound stream is read only, and without a codec it hands out its source as it is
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
#define UNTOUCHED (-7)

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
static UINT Opened, Closed, SourceWrites;
static MMRESULT Suggestion;
static struct { LONG Start, Samples, Size; void *Buffer; } LastRead;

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
    if (Suggestion != MMSYSERR_NOERROR)
        return Suggestion;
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
    Info->dwCaps = AVIFILECAPS_CANREAD | AVIFILECAPS_CANWRITE;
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

static HRESULT WINAPI SourceRead(IAVIStream *Stream, LONG Start, LONG Samples, void *Buffer, LONG Size, LONG *Bytes, LONG *Read)
{
    (void)Stream;
    LastRead.Start = Start;
    LastRead.Samples = Samples;
    LastRead.Size = Size;
    LastRead.Buffer = Buffer;
    *Bytes = 6;
    *Read = 3;
    return AVIERR_OK;
}

static HRESULT WINAPI SourceSetFormat(IAVIStream *Stream, LONG Position, void *Format, LONG Size)
{
    (void)Stream; (void)Position; (void)Format; (void)Size;
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI SourceWrite(IAVIStream *Stream, LONG Start, LONG Samples, void *Buffer, LONG Size, DWORD Flags,
                                  LONG *Written, LONG *Bytes)
{
    (void)Stream; (void)Start; (void)Samples; (void)Buffer; (void)Size; (void)Flags; (void)Written; (void)Bytes;
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI SourceDelete(IAVIStream *Stream, LONG Start, LONG Samples)
{
    (void)Stream; (void)Start; (void)Samples;
    SourceWrites++;
    return AVIERR_OK;
}

static HRESULT WINAPI SourceWriteData(IAVIStream *Stream, DWORD Id, void *Data, LONG Size)
{
    (void)Stream; (void)Id; (void)Data; (void)Size;
    SourceWrites++;
    return AVIERR_OK;
}

static const IAVIStreamVtbl SourceTable =
{
    .AddRef = SourceAddRef,
    .Release = SourceRelease,
    .Info = SourceInfo,
    .FindSample = SourceFindSample,
    .ReadFormat = SourceReadFormat,
    .SetFormat = SourceSetFormat,
    .Read = SourceRead,
    .Write = SourceWrite,
    .Delete = SourceDelete,
    .WriteData = SourceWriteData,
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

static void CheckReadOnly(const char *Name, IAVIStream *Stream, const WAVEFORMATEX *Format)
{
    LONG Written = UNTOUCHED, Bytes = UNTOUCHED;
    BYTE Data[16] = { 0 };
    AVISTREAMINFOW Info = { .fccType = streamtypeAUDIO };
    const struct { const char *Call; HRESULT Result; } Calls[] =
    {
        { "write", IAVIStream_Write(Stream, 0, 8, Data, sizeof(Data), 0, &Written, &Bytes) },
        { "write without a buffer", IAVIStream_Write(Stream, 0, 0, NULL, 16, 0, &Written, &Bytes) },
        { "write of nothing", IAVIStream_Write(Stream, -1, 0, NULL, 0, 0, NULL, NULL) },
        { "delete", IAVIStream_Delete(Stream, 0, 10) },
        { "delete before the start", IAVIStream_Delete(Stream, -1, 10) },
        { "delete behind the end", IAVIStream_Delete(Stream, 500, 10) },
        { "set format", IAVIStream_SetFormat(Stream, 0, (void *)Format, sizeof(*Format)) },
        { "set no format", IAVIStream_SetFormat(Stream, 0, NULL, 0) },
        { "write data", IAVIStream_WriteData(Stream, 0x41414141, Data, 4) },
        { "set information", Stream->lpVtbl->SetInfo(Stream, &Info, sizeof(Info)) },
        { "set no information", Stream->lpVtbl->SetInfo(Stream, NULL, 0) },
    };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Calls); i++)
        HOST_CHECK_MSG(Calls[i].Result == AVIERR_UNSUPPORTED, "%s: %s returned %#x", Name, Calls[i].Call, (unsigned)Calls[i].Result);
    HOST_CHECK_MSG(Written == UNTOUCHED && Bytes == UNTOUCHED, "%s: wrote %d samples, %d bytes", Name, (int)Written, (int)Bytes);
    HOST_CHECK_MSG(SourceWrites == 0, "%s: %u calls that change the source", Name, SourceWrites);
    SourceWrites = 0;
}

static void CheckPassed(const char *Name, const WAVEFORMATEX *Format, MMRESULT Suggested)
{
    AVICOMPRESSOPTIONS Options = { streamtypeAUDIO };
    LONG Size = 36, Bytes = 0, Samples = 0;
    AVISTREAMINFOW Info = { 0 };
    BYTE Data[64], Found[36];
    TEST_SOURCE Source;
    IAVIStream *Stream;
    HRESULT Result;

    Suggestion = Suggested;
    Stream = CreateStream(&Source, Format, sizeof(*Format), &Options);
    if (!Stream)
        return;
    CheckReadOnly(Name, Stream, Format);
    Result = IAVIStream_Info(Stream, &Info, sizeof(Info));
    HOST_CHECK_MSG(Result == AVIERR_OK, "%s: info returned %#x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Info.dwScale == 1 && Info.dwRate == 8000 && Info.dwLength == SOURCE_LENGTH && Info.dwSampleSize == 1,
                   "%s: scale %u, rate %u, length %u, sample size %u", Name, (unsigned)Info.dwScale, (unsigned)Info.dwRate,
                   (unsigned)Info.dwLength, (unsigned)Info.dwSampleSize);
    Result = IAVIStream_ReadFormat(Stream, 0, Found, &Size);
    HOST_CHECK_MSG(Result == AVIERR_OK && Size == sizeof(*Format), "%s: format returned %#x, %d bytes", Name, (unsigned)Result, (int)Size);
    HOST_CHECK_MSG(!memcmp(Found, Format, sizeof(*Format)), "%s: other format", Name);
    memset(&LastRead, 0, sizeof(LastRead));
    Result = sigsetjmp(Fault, 1) ? FAULT : IAVIStream_Read(Stream, 3, 10, Data, sizeof(Data), &Bytes, &Samples);
    HOST_CHECK_MSG(Result == AVIERR_OK && Bytes == 6 && Samples == 3, "%s: read returned %#x, %d bytes, %d samples", Name,
                   (unsigned)Result, (int)Bytes, (int)Samples);
    HOST_CHECK_MSG(LastRead.Start == 3 && LastRead.Samples == 10 && LastRead.Size == sizeof(Data) && LastRead.Buffer == Data,
                   "%s: source read at %d, %d samples, %d bytes", Name, (int)LastRead.Start, (int)LastRead.Samples, (int)LastRead.Size);
    CheckReadOnly(Name, Stream, Format);
    HOST_CHECK_MSG(Opened == 0, "%s: opened %u converters", Name, Opened);
    IAVIStream_Release(Stream);
    HOST_CHECK_MSG(Closed == 0, "%s: closed %u converters", Name, Closed);
    HOST_CHECK_MSG(Source.References == 1, "%s: %d references left", Name, (int)Source.References);
    Suggestion = MMSYSERR_NOERROR;
}

static void CheckShortTarget(const WAVEFORMATEX *Law, const WAVEFORMATEX *Pcm)
{
    AVICOMPRESSOPTIONS Options = { streamtypeAUDIO, .cbFormat = sizeof(PCMWAVEFORMAT) };
    AVISTREAMINFOW Info = { 0 };
    TEST_SOURCE Source;
    IAVIStream *Stream;

    Options.lpFormat = malloc(sizeof(PCMWAVEFORMAT));
    memcpy(Options.lpFormat, Pcm, sizeof(PCMWAVEFORMAT));
    Stream = CreateStream(&Source, Law, sizeof(*Law), &Options);
    free(Options.lpFormat);
    if (!Stream)
        return;
    CheckReadOnly("target of 16 bytes", Stream, Law);
    HOST_CHECK(IAVIStream_Info(Stream, &Info, sizeof(Info)) == AVIERR_OK);
    HOST_CHECK_MSG(Info.dwSampleSize == 2 && Info.dwRate == 16000, "target of 16 bytes: sample size %u, rate %u",
                   (unsigned)Info.dwSampleSize, (unsigned)Info.dwRate);
    CheckReadOnly("open target of 16 bytes", Stream, Law);
    IAVIStream_Release(Stream);
}

int main(void)
{
    static const WAVEFORMATEX Unknown = { 0x5555, 1, 8000, 8000, 1, 8 };
    static const WAVEFORMATEX UnknownWithoutBlock = { 0x5555, 1, 8000, 8000, 0, 8 };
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
    CheckPassed("PCM to the default format", &Pcm, MMSYSERR_NOERROR);
    CheckPassed("PCM without a block size to the default format", &PcmWithoutBlock, MMSYSERR_NOERROR);
    CheckPassed("sound without a codec", &Unknown, ACMERR_NOTPOSSIBLE);
    CheckPassed("sound without a codec and a block size", &UnknownWithoutBlock, ACMERR_NOTPOSSIBLE);
    CheckShortTarget(&Law, &Pcm);
    return HOST_CHECK_DONE();
}
