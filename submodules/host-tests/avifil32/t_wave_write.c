/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A new sound file holds its format and its samples, whatever codecs and block size there are
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include "dll/win32/avifil32/wavfile.c"
#include <hostcheck.h>
#include "memmio.h"

#define DATA_SIZE 32

const IID IID_IUnknown = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
const IID IID_IAVIFile = { 0x00020020, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

static BYTE Expected[512];
static LONG ExpectedSize;
static MMRESULT Suggestion;
static sigjmp_buf DivideError;

static void OnDivideError(int Signal)
{
    siglongjmp(DivideError, Signal);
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

HRESULT WriteExtraChunk(LPEXTRACHUNKS Extra, FOURCC Id, LPCVOID Data, LONG Size)
{
    (void)Extra; (void)Id; (void)Data; (void)Size;
    return AVIERR_OK;
}

MMRESULT WINAPI acmFormatSuggest(HACMDRIVER Driver, PWAVEFORMATEX Source, PWAVEFORMATEX Target, DWORD Size, DWORD Flags)
{
    (void)Driver; (void)Source; (void)Flags;
    memset(Target, 0, Size);
    return Suggestion;
}

MMRESULT WINAPI acmStreamOpen(PHACMSTREAM Stream, HACMDRIVER Driver, PWAVEFORMATEX Source, PWAVEFORMATEX Target,
                              PWAVEFILTER Filter, DWORD_PTR Callback, DWORD_PTR Instance, DWORD Flags)
{
    (void)Driver; (void)Source; (void)Target; (void)Filter; (void)Callback; (void)Instance; (void)Flags;
    *Stream = NULL;
    return ACMERR_NOTPOSSIBLE;
}

MMRESULT WINAPI acmStreamSize(HACMSTREAM Stream, DWORD Input, LPDWORD Output, DWORD Flags)
{
    (void)Stream; (void)Input; (void)Output; (void)Flags;
    return MMSYSERR_INVALHANDLE;
}

MMRESULT WINAPI acmStreamClose(HACMSTREAM Stream, DWORD Flags)
{
    (void)Stream; (void)Flags;
    return MMSYSERR_INVALHANDLE;
}

static void Expect(const void *Data, DWORD Size)
{
    memcpy(Expected + ExpectedSize, Data, Size);
    ExpectedSize += Size;
}

static void ExpectDword(DWORD Value)
{
    Expect(&Value, sizeof(Value));
}

static void CheckFile(const char *Name, const WAVEFORMATEX *Format, LONG FormatSize, MMRESULT Suggested)
{
    const LONG Samples = DATA_SIZE / Format->nBlockAlign;
    AVISTREAMINFOW Info = { .fccType = streamtypeAUDIO, .dwScale = 1, .dwRate = 8000, .dwSampleSize = 1 };
    IAVIFileImpl *This = calloc(1, sizeof(*This));
    LONG Bytes = -1, Written = -1;
    BYTE Data[DATA_SIZE];
    PAVISTREAM Stream;
    HRESULT Result;
    UINT i;

    This->IUnknown_inner.lpVtbl = &unk_vtbl;
    This->IAVIFile_iface.lpVtbl = &iwavft;
    This->IAVIStream_iface.lpVtbl = &iwavst;
    This->outer_unk = &This->IUnknown_inner;
    This->ref = 1;
    This->hmmio = TEST_FILE;
    This->uMode = OF_READWRITE | OF_CREATE;
    FileSize = Position = ExpectedSize = 0;
    Suggestion = Suggested;
    for (i = 0; i < DATA_SIZE; i++)
        Data[i] = i + 1;

    Expect("RIFF", 4);
    ExpectDword(4 + 8 + FormatSize + 8 + DATA_SIZE);
    Expect("WAVEfmt ", 8);
    ExpectDword(FormatSize);
    Expect(Format, FormatSize);
    Expect("data", 4);
    ExpectDword(DATA_SIZE);
    Expect(Data, DATA_SIZE);

    Result = IAVIFile_CreateStream(&This->IAVIFile_iface, &Stream, &Info);
    HOST_CHECK_MSG(Result == AVIERR_OK, "%s: create returned %#x", Name, (unsigned)Result);
    Result = IAVIStream_SetFormat(Stream, 0, (void *)Format, FormatSize);
    HOST_CHECK_MSG(Result == AVIERR_OK, "%s: set format returned %#x", Name, (unsigned)Result);
    Result = IAVIStream_Write(Stream, 0, Samples, Data, DATA_SIZE, 0, &Written, &Bytes);
    HOST_CHECK_MSG(Result == AVIERR_OK, "%s: write returned %#x", Name, (unsigned)Result);
    HOST_CHECK_MSG(Written == Samples && Bytes == DATA_SIZE, "%s: wrote %d samples, %d bytes", Name, (int)Written, (int)Bytes);
    Result = IAVIStream_Info(Stream, &Info, sizeof(Info));
    HOST_CHECK_MSG(Result == AVIERR_OK && Info.dwLength == (DWORD)Samples, "%s: length %u", Name, (unsigned)Info.dwLength);
    IAVIStream_Release(Stream);

    This->fDirty = TRUE;
    if (sigsetjmp(DivideError, 1))
    {
        HOST_CHECK_MSG(FALSE, "%s: divided by zero", Name);
        return;
    }
    IAVIFile_Release(&This->IAVIFile_iface);
    HOST_CHECK_MSG(FileSize == ExpectedSize, "%s: file of %d bytes, not %d", Name, (int)FileSize, (int)ExpectedSize);
    for (i = 0; i < (UINT)ExpectedSize && FileData[i] == Expected[i]; i++)
        continue;
    HOST_CHECK_MSG(i == (UINT)ExpectedSize, "%s: file differs at %u", Name, i);
}

static void CheckNoBlockSize(void)
{
    static const WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 8000, 16000, 0, 16 };
    AVISTREAMINFOW Info = { .fccType = streamtypeAUDIO, .dwScale = 1, .dwRate = 8000, .dwSampleSize = 1 };
    IAVIFileImpl *This = calloc(1, sizeof(*This));
    AVIFILEINFOW FileInfo = { 0 };
    PAVISTREAM Stream;
    HRESULT Result;

    This->IUnknown_inner.lpVtbl = &unk_vtbl;
    This->IAVIFile_iface.lpVtbl = &iwavft;
    This->IAVIStream_iface.lpVtbl = &iwavst;
    This->outer_unk = &This->IUnknown_inner;
    This->ref = 1;
    This->hmmio = TEST_FILE;
    This->uMode = OF_READWRITE | OF_CREATE;
    FileSize = Position = 0;
    HOST_CHECK(IAVIFile_CreateStream(&This->IAVIFile_iface, &Stream, &Info) == AVIERR_OK);
    Result = IAVIStream_SetFormat(Stream, 0, (void *)&Format, sizeof(Format));
    HOST_CHECK_MSG(Result == AVIERR_OK, "no block size: set format returned %#x", (unsigned)Result);
    Result = sigsetjmp(DivideError, 1) ? E_UNEXPECTED : IAVIFile_Info(&This->IAVIFile_iface, &FileInfo, sizeof(FileInfo));
    HOST_CHECK_MSG(Result == AVIERR_OK, "no block size: file information returned %#x", (unsigned)Result);
    HOST_CHECK_MSG(FileInfo.dwMaxBytesPerSec == 0 && FileInfo.dwStreams == 1, "no block size: %u bytes per second, %u streams",
                   (unsigned)FileInfo.dwMaxBytesPerSec, (unsigned)FileInfo.dwStreams);
    IAVIStream_Release(Stream);
    IAVIFile_Release(&This->IAVIFile_iface);
}

int main(void)
{
    static const WAVEFORMATEX Pcm = { WAVE_FORMAT_PCM, 2, 8000, 32000, 4, 16 };
    static const WAVEFORMATEX Law = { WAVE_FORMAT_MULAW, 1, 8000, 8000, 1, 8 };
    static const WAVEFORMATEX Unknown = { 0x7777, 1, 8000, 1000, 8, 1 };

    signal(SIGFPE, OnDivideError);
    signal(SIGABRT, OnDivideError);
    CheckFile("PCM", &Pcm, sizeof(Pcm), MMSYSERR_NOERROR);
    CheckFile("PCM with a short format", &Pcm, sizeof(PCMWAVEFORMAT), MMSYSERR_NOERROR);
    CheckFile("sound with a codec", &Law, sizeof(Law), MMSYSERR_NOERROR);
    CheckFile("sound without a codec", &Unknown, sizeof(Unknown), ACMERR_NOTPOSSIBLE);
    CheckNoBlockSize();
    return HOST_CHECK_DONE();
}
