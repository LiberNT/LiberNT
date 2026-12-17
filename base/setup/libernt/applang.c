/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rules that choose between the first-boot components
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef OOBE_APPLANG_HOST
#include "libernt.h"
#include "oobe.h"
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
