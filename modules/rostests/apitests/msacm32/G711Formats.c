/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     G.711 streams are opened only for formats that do not contradict themselves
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

START_TEST(G711Formats)
{
    ULONG Index;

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
