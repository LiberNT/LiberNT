/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCM converter refuses contradicting formats, and its buffer sizes hold all converted samples
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msacm32/pcmconverter.c"
#include "modules/rostests/apitests/msacm32/pcmcases.h"
#include <hostcheck.h>

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap; (void)Flags;
    return malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    free(Block);
    return TRUE;
}

static LRESULT Send(PACMDRVSTREAMINSTANCE Stream, UINT Message, void *Parameter)
{
    return PCM_DriverProc(1, NULL, Message, (LPARAM)Stream, (LPARAM)Parameter);
}

static LRESULT Size(PACMDRVSTREAMINSTANCE Stream, DWORD Length, BOOL FromTarget, DWORD *Other)
{
    ACMDRVSTREAMSIZE Request = { sizeof(Request), FromTarget ? ACM_STREAMSIZEF_DESTINATION : ACM_STREAMSIZEF_SOURCE };
    LRESULT Result;

    if (FromTarget)
        Request.cbDstLength = Length;
    else
        Request.cbSrcLength = Length;
    Result = Send(Stream, ACMDM_STREAM_SIZE, &Request);
    *Other = Result ? 0 : FromTarget ? Request.cbSrcLength : Request.cbDstLength;
    return Result;
}

/* Convert blocks in buffers of exactly the sizes the converter asks for */
static void Convert(PACMDRVSTREAMINSTANCE Stream, DWORD SourceLength, const char *Name, unsigned Index)
{
    ACMDRVSTREAMHEADER Header = { .cbStruct = sizeof(Header), .fdwConvert = ACM_STREAMCONVERTF_BLOCKALIGN };
    DWORD TargetLength;

    if (Size(Stream, SourceLength, FALSE, &TargetLength) || TargetLength > 0x100000)
        return;
    Header.cbSrcLength = SourceLength;
    Header.pbSrc = malloc(SourceLength);
    memset(Header.pbSrc, 0x55, SourceLength);
    Header.cbDstLength = TargetLength;
    Header.pbDst = malloc(TargetLength);
    HOST_CHECK(Send(Stream, ACMDM_STREAM_CONVERT, &Header) == MMSYSERR_NOERROR);
    HOST_CHECK_MSG(Header.cbSrcLengthUsed == SourceLength, "%s %u: %u of %u bytes used", Name, Index, Header.cbSrcLengthUsed,
                   SourceLength);
    HOST_CHECK_MSG(Header.cbDstLengthUsed <= TargetLength, "%s %u: %u of %u bytes written", Name, Index,
                   Header.cbDstLengthUsed, TargetLength);
    free(Header.pbSrc);
    free(Header.pbDst);
}

static void CheckOpen(unsigned Index, BOOL AsTarget)
{
    WAVEFORMATEX Format = PcmOpenCases[Index].Format, Other = PCM(1, 22050, 8);
    ACMDRVSTREAMINSTANCE Stream = { .cbStruct = sizeof(Stream) };
    LRESULT Result;

    Stream.pwfxSrc = AsTarget ? &Other : &Format;
    Stream.pwfxDst = AsTarget ? &Format : &Other;
    Result = Send(&Stream, ACMDM_STREAM_OPEN, NULL);
    HOST_CHECK_MSG(Result == (PcmOpenCases[Index].Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE),
                   "format %u, target %d: result %d", Index, AsTarget, (int)Result);
    if (Result)
        return;
    Convert(&Stream, 480, "format", Index);
    HOST_CHECK(Send(&Stream, ACMDM_STREAM_CLOSE, NULL) == MMSYSERR_NOERROR);
}

static void CheckSize(unsigned Index)
{
    const PCM_SIZE_CASE *Case = &PcmSizeCases[Index];
    WAVEFORMATEX Source = Case->Source, Target = Case->Target;
    ACMDRVSTREAMINSTANCE Stream = { .cbStruct = sizeof(Stream), .pwfxSrc = &Source, .pwfxDst = &Target };
    LRESULT Result;
    DWORD Length;

    HOST_CHECK(Send(&Stream, ACMDM_STREAM_OPEN, NULL) == MMSYSERR_NOERROR);
    Result = Size(&Stream, Case->Length, FALSE, &Length);
    HOST_CHECK_MSG(Result == (Case->TargetLength ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "size %u, source: result %d", Index,
                   (int)Result);
    HOST_CHECK_MSG(Length == Case->TargetLength, "size %u, source: 0x%x, expected 0x%x", Index, Length, Case->TargetLength);
    Result = Size(&Stream, Case->Length, TRUE, &Length);
    HOST_CHECK_MSG(Result == (Case->SourceLength ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "size %u, target: result %d", Index,
                   (int)Result);
    HOST_CHECK_MSG(Length == Case->SourceLength, "size %u, target: 0x%x, expected 0x%x", Index, Length, Case->SourceLength);
    Convert(&Stream, 1200, "size", Index);
    HOST_CHECK(Send(&Stream, ACMDM_STREAM_CLOSE, NULL) == MMSYSERR_NOERROR);
}

static void CheckSuggest(unsigned Index)
{
    const PCM_SUGGEST_CASE *Case = &PcmSuggestCases[Index];
    WAVEFORMATEX Source = Case->Source, Target = { .wFormatTag = Case->Tag };
    ACMDRVFORMATSUGGEST Request = { sizeof(Request), ACM_FORMATSUGGESTF_WFORMATTAG, &Source, sizeof(Source), &Target, sizeof(Target) };
    LRESULT Result = PCM_DriverProc(1, NULL, ACMDM_FORMAT_SUGGEST, (LPARAM)&Request, 0);

    HOST_CHECK_MSG(Result == (Case->Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "suggestion %u: result %d", Index,
                   (int)Result);
    if (Case->Accepted)
        HOST_CHECK_MSG(!memcmp(&Target, &Source, sizeof(PCMWAVEFORMAT)), "suggestion %u: another format", Index);
}

static void CheckPackedSamples(void)
{
    WAVEFORMATEX Source = PCM(2, 44100, 24), Target = PCM(2, 22050, 24);
    ACMDRVSTREAMINSTANCE Stream = { .cbStruct = sizeof(Stream), .pwfxSrc = &Source, .pwfxDst = &Target };
    DWORD Length;

    HOST_CHECK(Send(&Stream, ACMDM_STREAM_OPEN, NULL) == MMSYSERR_NOERROR);
    HOST_CHECK(Size(&Stream, 12, FALSE, &Length) == MMSYSERR_NOERROR);
    HOST_CHECK_MSG(Length == 6, "%u bytes for 2 blocks", Length);
    HOST_CHECK(Size(&Stream, 607, FALSE, &Length) == MMSYSERR_NOERROR);
    HOST_CHECK_MSG(Length == 306, "%u bytes for 101 blocks", Length);
    HOST_CHECK(Size(&Stream, 18, TRUE, &Length) == MMSYSERR_NOERROR);
    HOST_CHECK_MSG(Length == 36, "%u bytes from 3 blocks", Length);
    Convert(&Stream, 600, "packed", 0);
    HOST_CHECK(Send(&Stream, ACMDM_STREAM_CLOSE, NULL) == MMSYSERR_NOERROR);
}

int main(void)
{
    unsigned Index;

    for (Index = 0; Index < ARRAY_SIZE(PcmSizeCases); Index++)
        CheckSize(Index);
    CheckPackedSamples();
    for (Index = 0; Index < ARRAY_SIZE(PcmSuggestCases); Index++)
        CheckSuggest(Index);
    for (Index = 0; Index < ARRAY_SIZE(PcmOpenCases); Index++)
    {
        CheckOpen(Index, FALSE);
        CheckOpen(Index, TRUE);
    }
    return HOST_CHECK_DONE();
}
