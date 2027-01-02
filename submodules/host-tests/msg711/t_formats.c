/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The G.711 codec opens a stream only for formats that do not contradict themselves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/msg711.acm/msg711.c"
#include "modules/rostests/apitests/msacm32/g711cases.h"
#include <hostcheck.h>

HANDLE WINAPI GetProcessHeap(VOID) { return NULL; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size) { return malloc(Size); }
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { free(Memory); return TRUE; }

LPWSTR WINAPI lstrcpyW(LPWSTR Target, LPCWSTR Source)
{
    LPWSTR Next = Target;

    while ((*Next++ = *Source++))
        continue;
    return Target;
}

static LRESULT Send(ACMDRVSTREAMINSTANCE *Stream, UINT Message, void *Parameter)
{
    return G711_DriverProc(1, NULL, Message, (LPARAM)Stream, (LPARAM)Parameter);
}

static void CheckConvert(ACMDRVSTREAMINSTANCE *Stream, const char *Name)
{
    ACMDRVSTREAMSIZE Size = { sizeof(Size), ACM_STREAMSIZEF_SOURCE, 480 };
    ACMDRVSTREAMHEADER Header = { sizeof(Header) };

    HOST_CHECK(Send(Stream, ACMDM_STREAM_SIZE, &Size) == MMSYSERR_NOERROR);
    Header.cbSrcLength = Size.cbSrcLength;
    Header.pbSrc = calloc(1, Size.cbSrcLength);
    Header.cbDstLength = Size.cbDstLength;
    Header.pbDst = calloc(1, Size.cbDstLength);
    HOST_CHECK(Send(Stream, ACMDM_STREAM_CONVERT, &Header) == MMSYSERR_NOERROR);
    HOST_CHECK_MSG(Header.cbSrcLengthUsed == Size.cbSrcLength && Header.cbDstLengthUsed == Size.cbDstLength,
                   "%s: %u of %u bytes read, %u of %u written", Name, Header.cbSrcLengthUsed, Size.cbSrcLength,
                   Header.cbDstLengthUsed, Size.cbDstLength);
    free(Header.pbSrc);
    free(Header.pbDst);
}

static void CheckOpen(const G711_CASE *Case, BOOL AsTarget, BOOL Other)
{
    WAVEFORMATEX Format = Case->Format, Partner = G711Partner(&Case->Format, Other);
    PCMWAVEFORMAT *Short = malloc(sizeof(*Short));
    WAVEFORMATEX *Tested = &Format;
    ACMDRVSTREAMINSTANCE Stream = { sizeof(Stream) };
    LRESULT Expected = Case->Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    LRESULT Result;

    /* A PCM format may end before cbSize */
    if (Format.wFormatTag == WAVE_FORMAT_PCM)
        Tested = memcpy(Short, &Format, sizeof(*Short));
    Stream.pwfxSrc = AsTarget ? &Partner : Tested;
    Stream.pwfxDst = AsTarget ? Tested : &Partner;
    Result = Send(&Stream, ACMDM_STREAM_OPEN, NULL);
    HOST_CHECK_MSG(Result == Expected, "%s, target %d, tag %u: returned %u, expected %u", Case->Name, AsTarget,
                   Partner.wFormatTag, (unsigned)Result, (unsigned)Expected);
    if (Result == MMSYSERR_NOERROR)
    {
        CheckConvert(&Stream, Case->Name);
        HOST_CHECK(Send(&Stream, ACMDM_STREAM_CLOSE, NULL) == MMSYSERR_NOERROR);
    }
    free(Short);
}

static void CheckDetails(const G711_CASE *Case)
{
    ACMFORMATDETAILSW Details = { sizeof(Details), 0, Case->Format.wFormatTag, 0, NULL, sizeof(WAVEFORMATEX) };
    LRESULT Expected = Case->Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    WAVEFORMATEX Format = Case->Format;
    LRESULT Result;

    Details.pwfx = &Format;
    Result = G711_DriverProc(1, NULL, ACMDM_FORMAT_DETAILS, (LPARAM)&Details, ACM_FORMATDETAILSF_FORMAT);
    HOST_CHECK_MSG(Result == Expected, "%s: details returned %u, expected %u", Case->Name, (unsigned)Result, (unsigned)Expected);
}

static void CheckList(WORD Tag)
{
    ACMFORMATTAGDETAILSW TagDetails = { sizeof(TagDetails), 0, Tag };
    WAVEFORMATEX Format, Expected;
    ACMFORMATDETAILSW Details;
    LRESULT Result;
    ULONG Index;

    Result = G711_DriverProc(1, NULL, ACMDM_FORMATTAG_DETAILS, (LPARAM)&TagDetails, ACM_FORMATTAGDETAILSF_FORMATTAG);
    HOST_CHECK_MSG(Result == MMSYSERR_NOERROR && TagDetails.cStandardFormats == 2 * ARRAY_SIZE(G711Rates),
                   "tag %u: %u formats", Tag, (unsigned)TagDetails.cStandardFormats);
    for (Index = 0; Index < 2 * ARRAY_SIZE(G711Rates); Index++)
    {
        Expected = (WAVEFORMATEX){ Tag, Index % 2 + 1, G711Rates[Index / 2], 0, 0, Tag == WAVE_FORMAT_PCM ? 16 : 8 };
        Expected.nBlockAlign = Expected.nChannels * Expected.wBitsPerSample / 8;
        Expected.nAvgBytesPerSec = Expected.nSamplesPerSec * Expected.nBlockAlign;
        Details = (ACMFORMATDETAILSW){ sizeof(Details), Index, Tag, 0, &Format, sizeof(Format) };
        memset(&Format, 0x55, sizeof(Format));
        Result = G711_DriverProc(1, NULL, ACMDM_FORMAT_DETAILS, (LPARAM)&Details, ACM_FORMATDETAILSF_INDEX);
        HOST_CHECK_MSG(Result == MMSYSERR_NOERROR && G711SameFormat(&Format, &Expected), "tag %u: format %u: returned %u, rate %u",
                       Tag, (unsigned)Index, (unsigned)Result, (unsigned)Format.nSamplesPerSec);
    }
}

static void CheckSuggestion(const G711_SUGGESTION *Case)
{
    WAVEFORMATEX Source = Case->Source, Target = G711Wanted(Case);
    ACMDRVFORMATSUGGEST Suggest = { sizeof(Suggest), Case->Given, &Source, sizeof(Source), &Target, sizeof(Target) };
    LRESULT Expected = Case->Possible ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    LRESULT Result;

    Result = G711_DriverProc(1, NULL, ACMDM_FORMAT_SUGGEST, (LPARAM)&Suggest, 0);
    HOST_CHECK_MSG(Result == Expected, "%s: suggest returned %u, expected %u", Case->Name, (unsigned)Result, (unsigned)Expected);
    if (Case->Possible && Result == MMSYSERR_NOERROR)
        HOST_CHECK_MSG(G711SameFormat(&Target, &Case->Suggested), "%s: suggested %u, %u channels, %u bytes/s, block %u, %u bits, %u",
                       Case->Name, Target.wFormatTag, Target.nChannels, (unsigned)Target.nAvgBytesPerSec, Target.nBlockAlign,
                       Target.wBitsPerSample, Target.cbSize);
}

static void CheckSameTag(WAVEFORMATEX Format)
{
    ACMDRVSTREAMINSTANCE Stream = { sizeof(Stream), &Format, &Format };
    LRESULT Result = Send(&Stream, ACMDM_STREAM_OPEN, NULL);

    HOST_CHECK_MSG(Result == ACMERR_NOTPOSSIBLE, "tag %u to itself: returned %u", Format.wFormatTag, (unsigned)Result);
}

int main(void)
{
    ULONG Index;

    CheckSameTag((WAVEFORMATEX)PCM_MONO);
    CheckSameTag((WAVEFORMATEX)ALAW_MONO);
    CheckSameTag((WAVEFORMATEX)MULAW_STEREO);
    CheckList(WAVE_FORMAT_PCM);
    CheckList(WAVE_FORMAT_ALAW);
    CheckList(WAVE_FORMAT_MULAW);
    for (Index = 0; Index < ARRAY_SIZE(G711Suggestions); Index++)
        CheckSuggestion(&G711Suggestions[Index]);

    for (Index = 0; Index < ARRAY_SIZE(G711Cases); Index++)
    {
        CheckDetails(&G711Cases[Index]);
        CheckOpen(&G711Cases[Index], FALSE, FALSE);
        CheckOpen(&G711Cases[Index], TRUE, FALSE);
        if (G711Cases[Index].Format.wFormatTag == WAVE_FORMAT_PCM)
            continue;
        CheckOpen(&G711Cases[Index], FALSE, TRUE);
        CheckOpen(&G711Cases[Index], TRUE, TRUE);
    }
    return HOST_CHECK_DONE();
}
