/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components offered by default for the setup language, and the components they require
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

VOID
SelectOobeAppRequirements(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count)
{
    ULONG Index, Required;

    for (Index = 0; Index < Count; Index++)
    {
        if (!Apps[Index].Selected || !Apps[Index].Requires[0])
            continue;
        for (Required = 0; Required < Count; Required++)
        {
            if (Required != Index && _wcsicmp(Apps[Required].Section, Apps[Index].Requires) == 0)
            {
                ASSERT(!Apps[Required].Requires[0]);
                if (!Apps[Required].Present)
                    Apps[Required].Selected = TRUE;
                break;
            }
        }
    }
}
