/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCM formats that contradict themselves are refused and buffer sizes hold all converted samples
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <msacm.h>
#include "pcmcases.h"

static void CheckOpen(ULONG Index, BOOL AsTarget)
{
    WAVEFORMATEX Format = PcmOpenCases[Index].Format, Other = PCM(1, 22050, 8);
    LPWAVEFORMATEX Source = AsTarget ? &Other : &Format, Target = AsTarget ? &Format : &Other;
    MMRESULT Expected = PcmOpenCases[Index].Accepted ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE;
    HACMSTREAM Stream = NULL;
    MMRESULT Result;

    Result = acmStreamOpen(NULL, NULL, Source, Target, NULL, 0, 0, ACM_STREAMOPENF_QUERY);
    ok(Result == Expected, "Format %lu, target %d: query returned %u\n", Index, AsTarget, Result);
    Result = acmStreamOpen(&Stream, NULL, Source, Target, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME);
    ok(Result == Expected, "Format %lu, target %d: acmStreamOpen returned %u\n", Index, AsTarget, Result);
    if (Result == MMSYSERR_NOERROR)
        acmStreamClose(Stream, 0);
}

static void CheckSize(ULONG Index)
{
    const PCM_SIZE_CASE *Case = &PcmSizeCases[Index];
    WAVEFORMATEX Source = Case->Source, Target = Case->Target;
    HACMSTREAM Stream = NULL;
    MMRESULT Result;
    DWORD Length;

    Result = acmStreamOpen(&Stream, NULL, &Source, &Target, NULL, 0, 0, ACM_STREAMOPENF_NONREALTIME);
    ok(Result == MMSYSERR_NOERROR, "Size %lu: acmStreamOpen returned %u\n", Index, Result);
    if (Result != MMSYSERR_NOERROR)
        return;

    Length = 0x55555555;
    Result = acmStreamSize(Stream, Case->Length, &Length, ACM_STREAMSIZEF_SOURCE);
    ok(Result == (Case->TargetLength ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "Size %lu, source: returned %u\n", Index, Result);
    ok(Length == Case->TargetLength, "Size %lu, source: 0x%lx, expected 0x%lx\n", Index, Length, Case->TargetLength);

    Length = 0x55555555;
    Result = acmStreamSize(Stream, Case->Length, &Length, ACM_STREAMSIZEF_DESTINATION);
    ok(Result == (Case->SourceLength ? MMSYSERR_NOERROR : ACMERR_NOTPOSSIBLE), "Size %lu, target: returned %u\n", Index, Result);
    ok(Length == Case->SourceLength, "Size %lu, target: 0x%lx, expected 0x%lx\n", Index, Length, Case->SourceLength);

    Length = 0x55555555;
    Result = acmStreamSize(Stream, 0, &Length, ACM_STREAMSIZEF_SOURCE);
    ok(Result == MMSYSERR_INVALPARAM, "Size %lu, no source: returned %u\n", Index, Result);
    ok(Length == 0, "Size %lu, no source: 0x%lx\n", Index, Length);
    acmStreamClose(Stream, 0);
}

static void CheckSuggest(ULONG Index)
{
    const PCM_SUGGEST_CASE *Case = &PcmSuggestCases[Index];
    WAVEFORMATEX Source = Case->Source, Target = { Case->Tag };
    MMRESULT Result;

    Result = acmFormatSuggest(NULL, &Source, &Target, sizeof(Target), ACM_FORMATSUGGESTF_WFORMATTAG);
    if (!Case->Accepted)
    {
        ok(Result != MMSYSERR_NOERROR, "Suggestion %lu: a format was suggested\n", Index);
        return;
    }
    ok(Result == MMSYSERR_NOERROR, "Suggestion %lu: returned %u\n", Index, Result);
    ok(!memcmp(&Target, &Source, sizeof(PCMWAVEFORMAT)), "Suggestion %lu: got another format\n", Index);
}

START_TEST(PcmFormats)
{
    ULONG Index;

    for (Index = 0; Index < _countof(PcmOpenCases); Index++)
    {
        CheckOpen(Index, FALSE);
        CheckOpen(Index, TRUE);
    }
    for (Index = 0; Index < _countof(PcmSizeCases); Index++)
        CheckSize(Index);
    for (Index = 0; Index < _countof(PcmSuggestCases); Index++)
        CheckSuggest(Index);
}
