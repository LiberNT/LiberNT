/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The G.711 codec takes and suggests only formats that do not contradict themselves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>
#include "g711cases.h"

static void
CheckOpen(const G711_CASE *Case, BOOL AsTarget, BOOL Other)
{
    WAVEFORMATEX Format = Case->Format, Partner = G711Partner(&Case->Format, Other);
    MMRESULT Expected = Case->Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    HACMSTREAM Stream = NULL;
    MMRESULT Result;

    /* The formats may have data behind them */
    struct { WAVEFORMATEX Format; BYTE Data[16]; } Buffer = { Format };

    Result = acmStreamOpen(&Stream, NULL, AsTarget ? &Partner : &Buffer.Format, AsTarget ? &Buffer.Format : &Partner, NULL,
                           0, 0, ACM_STREAMOPENF_NONREALTIME);
    ok(Result == Expected, "%s, target %d, tag %u: acmStreamOpen returned %u, expected %u\n", Case->Name, AsTarget,
       Partner.wFormatTag, Result, Expected);
    if (Result == MMSYSERR_NOERROR)
        acmStreamClose(Stream, 0);
}

static BOOL CALLBACK
FindDriver(HACMDRIVERID Id, DWORD_PTR Context, DWORD Support)
{
    ACMDRIVERDETAILSW Details = { sizeof(Details) };

    if (acmDriverDetailsW(Id, &Details, 0) != MMSYSERR_NOERROR || Details.wMid != MM_MICROSOFT ||
        Details.wPid != MM_MSFT_ACM_G711)
        return TRUE;
    *(HACMDRIVERID *)Context = Id;
    return FALSE;
}

static void
CheckDetails(HACMDRIVER Driver, const G711_CASE *Case)
{
    struct { WAVEFORMATEX Format; BYTE Data[16]; } Buffer = { Case->Format };
    MMRESULT Expected = Case->Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    ACMFORMATDETAILSW Details = { sizeof(Details) };
    MMRESULT Result;

    Details.dwFormatTag = Case->Format.wFormatTag;
    Details.pwfx = &Buffer.Format;
    Details.cbwfx = sizeof(Buffer);
    Result = acmFormatDetailsW(Driver, &Details, ACM_FORMATDETAILSF_FORMAT);
    ok(Result == Expected, "%s: acmFormatDetailsW returned %u, expected %u\n", Case->Name, Result, Expected);
}

static void
CheckList(HACMDRIVER Driver, WORD Tag)
{
    ACMFORMATTAGDETAILSW TagDetails = { sizeof(TagDetails) };
    MMRESULT Result;
    ULONG Index;

    TagDetails.dwFormatTag = Tag;
    Result = acmFormatTagDetailsW(Driver, &TagDetails, ACM_FORMATTAGDETAILSF_FORMATTAG);
    ok(Result == MMSYSERR_NOERROR, "tag %u: acmFormatTagDetailsW returned %u\n", Tag, Result);
    ok(TagDetails.cStandardFormats == 2 * _countof(G711Rates), "tag %u: %lu formats\n", Tag, TagDetails.cStandardFormats);
    for (Index = 0; Index < 2 * _countof(G711Rates); Index++)
    {
        WAVEFORMATEX Expected = { Tag, (WORD)(Index % 2 + 1), G711Rates[Index / 2] };
        ACMFORMATDETAILSW Details = { sizeof(Details) };
        WAVEFORMATEX Format;

        Expected.wBitsPerSample = Tag == WAVE_FORMAT_PCM ? 16 : 8;
        Expected.nBlockAlign = Expected.nChannels * Expected.wBitsPerSample / 8;
        Expected.nAvgBytesPerSec = Expected.nSamplesPerSec * Expected.nBlockAlign;
        memset(&Format, 0x55, sizeof(Format));
        Details.dwFormatIndex = Index;
        Details.dwFormatTag = Tag;
        Details.pwfx = &Format;
        Details.cbwfx = sizeof(Format);
        Result = acmFormatDetailsW(Driver, &Details, ACM_FORMATDETAILSF_INDEX);
        ok(Result == MMSYSERR_NOERROR, "tag %u: format %lu: acmFormatDetailsW returned %u\n", Tag, Index, Result);
        ok(G711SameFormat(&Format, &Expected), "tag %u: format %lu: %u channels, rate %lu, %lu bytes/s, block %u, %u bits\n",
           Tag, Index, Format.nChannels, Format.nSamplesPerSec, Format.nAvgBytesPerSec, Format.nBlockAlign, Format.wBitsPerSample);
    }
}

static void
CheckSuggestion(HACMDRIVER Driver, const G711_SUGGESTION *Case)
{
    WAVEFORMATEX Source = Case->Source, Target = G711Wanted(Case);
    MMRESULT Expected = Case->Possible ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    MMRESULT Result;

    Result = acmFormatSuggest(Driver, &Source, &Target, sizeof(Target), Case->Given);
    ok(Result == Expected, "%s: acmFormatSuggest returned %u, expected %u\n", Case->Name, Result, Expected);
    if (Case->Possible && Result == MMSYSERR_NOERROR)
        ok(G711SameFormat(&Target, &Case->Suggested),
           "%s: suggested tag %u, %u channels, rate %lu, %lu bytes/s, block %u, %u bits, %u more\n", Case->Name, Target.wFormatTag,
           Target.nChannels, Target.nSamplesPerSec, Target.nAvgBytesPerSec, Target.nBlockAlign, Target.wBitsPerSample,
           Target.cbSize);
}

static void
CheckSameTag(HACMDRIVER Driver, WAVEFORMATEX Format)
{
    HACMSTREAM Stream = NULL;
    MMRESULT Result;

    Result = acmStreamOpen(&Stream, Driver, &Format, &Format, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME);
    ok(Result == ACMERR_NOTPOSSIBLE, "tag %u to itself: acmStreamOpen returned %u\n", Format.wFormatTag, Result);
    if (Result == MMSYSERR_NOERROR)
        acmStreamClose(Stream, 0);
}

static void
CheckDriver(void)
{
    HACMDRIVERID Id = NULL;
    HACMDRIVER Driver;
    ULONG Index;

    acmDriverEnum(FindDriver, (DWORD_PTR)&Id, 0);
    if (!Id || acmDriverOpen(&Driver, Id, 0) != MMSYSERR_NOERROR)
    {
        skip("No G.711 codec\n");
        return;
    }
    CheckSameTag(Driver, (WAVEFORMATEX)PCM_MONO);
    CheckSameTag(Driver, (WAVEFORMATEX)ALAW_MONO);
    CheckSameTag(Driver, (WAVEFORMATEX)MULAW_STEREO);
    CheckList(Driver, WAVE_FORMAT_PCM);
    CheckList(Driver, WAVE_FORMAT_ALAW);
    CheckList(Driver, WAVE_FORMAT_MULAW);
    for (Index = 0; Index < _countof(G711Suggestions); Index++)
        CheckSuggestion(Driver, &G711Suggestions[Index]);
    for (Index = 0; Index < _countof(G711Cases); Index++)
        CheckDetails(Driver, &G711Cases[Index]);
    acmDriverClose(Driver, 0);
}

START_TEST(G711Formats)
{
    ULONG Index;

    CheckDriver();
    for (Index = 0; Index < _countof(G711Cases); Index++)
    {
        CheckOpen(&G711Cases[Index], FALSE, FALSE);
        CheckOpen(&G711Cases[Index], TRUE, FALSE);
        if (G711Cases[Index].Format.wFormatTag == WAVE_FORMAT_PCM)
            continue;
        CheckOpen(&G711Cases[Index], FALSE, TRUE);
        CheckOpen(&G711Cases[Index], TRUE, TRUE);
    }
}
