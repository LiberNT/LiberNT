/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot components offered by default for the setup and input languages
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
SelectOobeAppsForLanguages(
    _Inout_updates_(Count) POOBE_APP Apps,
    _In_ ULONG Count,
    _In_reads_(LangCount) const LANGID* LangIds,
    _In_ ULONG LangCount)
{
    ULONG Index, Lang;

    for (Index = 0; Index < Count; Index++)
    {
        if (Apps[Index].LanguageCount == 0)
            continue;
        Apps[Index].Selected = FALSE;
        for (Lang = 0; Lang < LangCount && !Apps[Index].Present && !Apps[Index].Selected; Lang++)
            Apps[Index].Selected = IsOobeAppLanguage(&Apps[Index], LangIds[Lang]);
    }
}
