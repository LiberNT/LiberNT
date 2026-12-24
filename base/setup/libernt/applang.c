/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rules that choose between the first-boot components
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef OOBE_APPLANG_HOST
#include "libernt.h"
#include "oobe.h"

#define NDEBUG
#include <debug.h>
#endif

static BOOL
IsOobeAppLanguage(
    _In_ const OOBE_APP* App,
    _In_ LANGID LangId)
{
    ULONG Index;

    ASSERT(App->LanguageCount <= ARRAYSIZE(App->Languages));
    for (Index = 0; Index < App->LanguageCount; Index++)
    {
        if (App->Languages[Index] == LangId)
            return TRUE;
    }
    return FALSE;
}

VOID
SelectOobeAppsForLanguage(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ LANGID LangId)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Apps[Index].LanguageCount == 0)
            continue;
        Apps[Index].Selected = !Apps[Index].Present && IsOobeAppLanguage(&Apps[Index], LangId);
    }
}

BOOL
IsSoftwareGraphicsCleared(
    _In_reads_(Count) const OOBE_APP* Apps,
    _In_ ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Apps[Index].SoftwareGraphics && !Apps[Index].Present && !Apps[Index].Selected)
            return TRUE;
    }
    return FALSE;
}

BOOL
AreOobeAppsRivals(
    _In_ const OOBE_APP* First,
    _In_ const OOBE_APP* Second)
{
    ASSERT(First->Section[0] && Second->Section[0]);
    return wcscmp(First->ReplacedBy, Second->Section) == 0 || wcscmp(Second->ReplacedBy, First->Section) == 0;
}

POOBE_APP
FindOobeAppSubstitute(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App)
{
    ULONG Index;

    ASSERT(App->Section[0]);
    for (Index = 0; Index < Count; Index++)
    {
        if (wcscmp(Apps[Index].ReplacedBy, App->Section) == 0)
            return Apps[Index].Present && !App->ProductsRemoved ? NULL : &Apps[Index];
    }
    return NULL;
}

POOBE_APP
FindOobeAppRequirement(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App)
{
    ULONG Index;

    if (!App->Requires[0])
        return NULL;
    for (Index = 0; Index < Count; Index++)
    {
        if (&Apps[Index] != App && _wcsicmp(Apps[Index].Section, App->Requires) == 0)
            return &Apps[Index];
    }
    return NULL;
}

static BOOL
IsOobeAppRequirementListed(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App)
{
    const OOBE_APP* Step = App;
    ULONG Hops;

    for (Hops = 0; Step->Requires[0]; Hops++)
    {
        if (Hops == Count)
            return FALSE;
        Step = FindOobeAppRequirement(Apps, Count, Step);
        if (!Step)
            return FALSE;
    }
    return TRUE;
}

ULONG
DropOobeAppsWithoutRequirement(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count)
{
    ULONG Index = 0;

    while (Index < Count)
    {
        if (IsOobeAppRequirementListed(Apps, Count, &Apps[Index]))
        {
            Index++;
            continue;
        }
        DPRINT1("Component %S requires %S, which is not offered\n", Apps[Index].Name, Apps[Index].Requires);
        MoveMemory(&Apps[Index], &Apps[Index + 1], (Count - Index - 1) * sizeof(*Apps));
        Count--;
        Index = 0;
    }
    return Count;
}

VOID
SelectOobeAppRequirements(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count)
{
    POOBE_APP Required;
    ULONG Index;
    BOOL Changed;

    do
    {
        Changed = FALSE;
        for (Index = 0; Index < Count; Index++)
        {
            if (!Apps[Index].Selected)
                continue;
            Required = FindOobeAppRequirement(Apps, Count, &Apps[Index]);
            if (Required && !Required->Present && !Required->Selected)
            {
                Required->Selected = TRUE;
                Changed = TRUE;
            }
        }
    } while (Changed);
}

static BOOL
IsOobeAppPicked(
    _In_ const OOBE_APP* App,
    _In_ BOOL UnattendedOnly)
{
    return UnattendedOnly ? App->Unattended : App->Selected;
}

BOOL
IsOobeAppChosen(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ ULONG Index,
    _In_ BOOL UnattendedOnly)
{
    const OOBE_APP* Step;
    ULONG Other, Hops;

    ASSERT(Index < Count);
    if (IsOobeAppPicked(&Apps[Index], UnattendedOnly))
        return TRUE;
    if (Apps[Index].Present)
        return FALSE;
    for (Other = 0; Other < Count; Other++)
    {
        if (!IsOobeAppPicked(&Apps[Other], UnattendedOnly))
            continue;
        for (Step = &Apps[Other], Hops = 0; Hops < Count; Hops++)
        {
            Step = FindOobeAppRequirement(Apps, Count, Step);
            if (!Step || Step->Present)
                break;
            if (Step == &Apps[Index])
                return TRUE;
        }
    }
    return FALSE;
}

BOOL
IsOobeAppRequirementMet(
    _In_reads_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_ const OOBE_APP* App)
{
    const OOBE_APP* Required;

    if (!App->Requires[0])
        return TRUE;
    Required = FindOobeAppRequirement(Apps, Count, App);
    if (!Required)
        return FALSE;
    return Required->Present || Required->Result == ERROR_SUCCESS;
}
