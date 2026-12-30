/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot input method planning and component selection rules
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 *              Copyright 2026 LiberNT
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
        if (Apps[Index].LanguageCount == 0 || Apps[Index].SelectionChanged)
            continue;
        Apps[Index].Selected = !Apps[Index].Present && IsOobeAppLanguage(&Apps[Index], LangId);
    }
}

LANGID
ParseOobeTipLanguage(
    _In_opt_ PCWSTR ChoiceId)
{
    ULONG Value = 0;
    ULONG Index;

    if (!ChoiceId || !ChoiceId[0])
        return 0;
    for (Index = 0; Index < 4; Index++)
    {
        WCHAR Ch = ChoiceId[Index];
        ULONG Digit;

        if (Ch >= L'0' && Ch <= L'9')
            Digit = (ULONG)(Ch - L'0');
        else if (Ch >= L'a' && Ch <= L'f')
            Digit = 10 + (ULONG)(Ch - L'a');
        else if (Ch >= L'A' && Ch <= L'F')
            Digit = 10 + (ULONG)(Ch - L'A');
        else
            return 0;
        Value = (Value << 4) | Digit;
    }
    if (ChoiceId[4] != L':' || ChoiceId[5] != L'{')
        return 0;
    return (LANGID)Value;
}

static DWORD
ParseHexKlid(
    _In_ PCWSTR Text)
{
    PCWSTR Colon = wcschr(Text, L':');
    PCWSTR Cursor = Colon ? (Colon + 1) : Text;
    DWORD Value = 0;
    ULONG Count = 0;

    while (*Cursor)
    {
        WCHAR Ch = *Cursor++;
        DWORD Digit;

        if (Ch >= L'0' && Ch <= L'9')
            Digit = (DWORD)(Ch - L'0');
        else if (Ch >= L'a' && Ch <= L'f')
            Digit = 10 + (DWORD)(Ch - L'a');
        else if (Ch >= L'A' && Ch <= L'F')
            Digit = 10 + (DWORD)(Ch - L'A');
        else
            return 0;
        if (++Count > 8)
            return 0;
        Value = (Value << 4) | Digit;
    }
    return Count ? Value : 0;
}

static BOOL
AsciiEqualIgnoreCase(
    _In_ PCWSTR Left,
    _In_ PCWSTR Right)
{
    while (*Left && *Right)
    {
        WCHAR A = *Left++;
        WCHAR B = *Right++;

        if (A >= L'a' && A <= L'z')
            A = (WCHAR)(A - L'a' + L'A');
        if (B >= L'a' && B <= L'z')
            B = (WCHAR)(B - L'a' + L'A');
        if (A != B)
            return FALSE;
    }
    return *Left == L'\0' && *Right == L'\0';
}

static VOID
FormatLangLayout(
    _Out_writes_(cchBuffer) PWSTR Buffer,
    _In_ SIZE_T cchBuffer,
    _In_ LANGID LangId,
    _In_ DWORD Klid)
{
#ifdef OOBE_APPLANG_HOST
    swprintf(Buffer, cchBuffer, L"%04X:%08X", (unsigned)LangId, (unsigned)Klid);
#else
    StringCchPrintfW(Buffer, cchBuffer, L"%04X:%08lX", (UINT)LangId, Klid);
#endif
}

static VOID
CopyProfileText(
    _Out_writes_(cchBuffer) PWSTR Buffer,
    _In_ SIZE_T cchBuffer,
    _In_ PCWSTR Source)
{
#ifdef OOBE_APPLANG_HOST
    wcsncpy(Buffer, Source, cchBuffer - 1);
    Buffer[cchBuffer - 1] = L'\0';
#else
    StringCchCopyW(Buffer, cchBuffer, Source);
#endif
}

VOID
NormalizeOobeLayoutOrTip(
    _In_ LANGID UiLang,
    _In_opt_ PCWSTR ChoiceId,
    _Out_writes_(cchProfile) PWSTR Profile,
    _In_ SIZE_T cchProfile)
{
    DWORD Klid;
    LANGID LayoutLang, ProfileLang;

    ASSERT(Profile != NULL);
    ASSERT(cchProfile > 0);
    Profile[0] = L'\0';

    if (!ChoiceId || !ChoiceId[0])
        return;

    if (ParseOobeTipLanguage(ChoiceId) != 0)
    {
        CopyProfileText(Profile, cchProfile, ChoiceId);
        return;
    }

    Klid = ParseHexKlid(ChoiceId);
    if (Klid == 0)
        Klid = 0x00000409;

    LayoutLang = (LANGID)(Klid & 0xFFFF);
    if (UiLang != 0 && LayoutLang != 0 && PRIMARYLANGID(UiLang) == PRIMARYLANGID(LayoutLang))
        ProfileLang = UiLang;
    else
        ProfileLang = LayoutLang ? LayoutLang : 0x0409;

    FormatLangLayout(Profile, cchProfile, ProfileLang, Klid);
}

VOID
BuildOobeInputPlan(
    _In_ LANGID UiLang,
    _In_opt_ PCWSTR PrimaryChoice,
    _In_opt_ PCWSTR SecondaryChoice,
    _Out_ POOBE_INPUT_PLAN Plan)
{
    ASSERT(Plan != NULL);
    ASSERT(UiLang != 0);

    memset(Plan, 0, sizeof(*Plan));
    NormalizeOobeLayoutOrTip(UiLang,
                             (PrimaryChoice && PrimaryChoice[0]) ? PrimaryChoice : L"00000409",
                             Plan->PrimaryProfile,
                             ARRAYSIZE(Plan->PrimaryProfile));
    NormalizeOobeLayoutOrTip(UiLang,
                             SecondaryChoice,
                             Plan->SecondaryProfile,
                             ARRAYSIZE(Plan->SecondaryProfile));
    if (Plan->SecondaryProfile[0] && AsciiEqualIgnoreCase(Plan->PrimaryProfile, Plan->SecondaryProfile))
        Plan->SecondaryProfile[0] = L'\0';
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
