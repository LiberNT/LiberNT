/*
 * PROJECT:     LiberNT user32.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Picks the source that shows a path of a supplied display layout
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define DISPLAY_SOURCE_NONE 0xFFFFFFFFU

/* One way to drive an output. Every source an idle output can take has an entry, a driven output has one. */
typedef struct _DISPLAY_SOURCE_PATH
{
    LUID AdapterId;
    ULONG SourceId;
    ULONG TargetId;
    BOOL Active;
    BOOL Usable;
} DISPLAY_SOURCE_PATH;

static __inline BOOL
DisplaySourceSame(const DISPLAY_SOURCE_PATH *a, const DISPLAY_SOURCE_PATH *b)
{
    return a->AdapterId.LowPart == b->AdapterId.LowPart && a->AdapterId.HighPart == b->AdapterId.HighPart &&
           a->SourceId == b->SourceId;
}

static __inline BOOL
DisplaySourceIsTaken(const DISPLAY_SOURCE_PATH *Paths, ULONG Count, ULONG Candidate, const ULONG *Chosen, ULONG ChosenCount)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Paths[i].Active && DisplaySourceSame(&Paths[i], &Paths[Candidate]))
            return TRUE;
    }
    for (i = 0; i < ChosenCount; i++)
    {
        if (Chosen[i] != DISPLAY_SOURCE_NONE && DisplaySourceSame(&Paths[Chosen[i]], &Paths[Candidate]))
            return TRUE;
    }
    return FALSE;
}

/*
 * A source stays with its output here. A path that takes the source to another
 * output, or shares it between outputs, gets the source of that output, which
 * then shows the same mode at the same place.
 */
static __inline LONG
DisplaySourceChoose(
    const DISPLAY_SOURCE_PATH *Paths,
    ULONG Count,
    const DISPLAY_SOURCE_PATH *Wanted,
    const ULONG *Chosen,
    ULONG ChosenCount,
    ULONG *Found)
{
    BOOL SourceKnown = FALSE, TargetKnown = FALSE;
    ULONG i;

    *Found = DISPLAY_SOURCE_NONE;
    for (i = 0; i < Count; i++)
    {
        if (!Paths[i].Usable || Paths[i].AdapterId.LowPart != Wanted->AdapterId.LowPart ||
            Paths[i].AdapterId.HighPart != Wanted->AdapterId.HighPart)
        {
            continue;
        }
        if (Paths[i].SourceId == Wanted->SourceId)
            SourceKnown = TRUE;
        if (Paths[i].TargetId != Wanted->TargetId)
            continue;
        TargetKnown = TRUE;
        if (Paths[i].Active || ((*Found == DISPLAY_SOURCE_NONE || Paths[i].SourceId == Wanted->SourceId) &&
                                !DisplaySourceIsTaken(Paths, Count, i, Chosen, ChosenCount)))
        {
            *Found = i;
        }
    }
    if (!SourceKnown || !TargetKnown)
        return ERROR_INVALID_PARAMETER;
    if (*Found == DISPLAY_SOURCE_NONE)
        return ERROR_BAD_CONFIGURATION;
    for (i = 0; i < ChosenCount; i++)
    {
        if (Chosen[i] != DISPLAY_SOURCE_NONE && Paths[Chosen[i]].TargetId == Wanted->TargetId &&
            Paths[Chosen[i]].AdapterId.LowPart == Wanted->AdapterId.LowPart &&
            Paths[Chosen[i]].AdapterId.HighPart == Wanted->AdapterId.HighPart)
        {
            return ERROR_INVALID_PARAMETER;
        }
    }
    return ERROR_SUCCESS;
}
