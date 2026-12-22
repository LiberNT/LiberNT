/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     First-boot downloadable IME hint visibility rule
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOL
IsEastAsianImeLanguage(
    _In_ LANGID LangId)
{
    switch (PRIMARYLANGID(LangId))
    {
        case LANG_CHINESE:
        case LANG_JAPANESE:
        case LANG_KOREAN:
            return TRUE;
        default:
            return FALSE;
    }
}

static inline BOOL
ShouldShowOobeImeHint(
    _In_ BOOL HasOptionalApps,
    _In_ LANGID SelectedLang,
    _In_reads_opt_(ChoiceCount) const SETUP_CHOICE* Choices,
    _In_ ULONG ChoiceCount)
{
    ULONG Index;
    BOOL HasAnyTip = FALSE;

    if (!HasOptionalApps)
        return FALSE;

    if (Choices)
    {
        for (Index = 0; Index < ChoiceCount; Index++)
        {
            const WCHAR* Id = Choices[Index].Id;
            ULONG Value = 0, Pos;

            if (!Id[0])
                continue;
            for (Pos = 0; Pos < 4; Pos++)
            {
                WCHAR Ch = Id[Pos];
                if (Ch >= L'0' && Ch <= L'9')
                    Value = (Value << 4) | (ULONG)(Ch - L'0');
                else if (Ch >= L'a' && Ch <= L'f')
                    Value = (Value << 4) | (10 + (ULONG)(Ch - L'a'));
                else if (Ch >= L'A' && Ch <= L'F')
                    Value = (Value << 4) | (10 + (ULONG)(Ch - L'A'));
                else
                {
                    Value = 0;
                    break;
                }
            }
            if (Value != 0 && Id[4] == L':' && Id[5] == L'{')
            {
                HasAnyTip = TRUE;
                if ((LANGID)Value == SelectedLang)
                    return FALSE;
            }
        }
    }

    if (!HasAnyTip)
        return TRUE;
    if (!IsEastAsianImeLanguage(SelectedLang))
        return FALSE;
    return TRUE;
}

static inline BOOL
ShouldShowOobeSecondLayoutHint(
    _In_ ULONG SecondLayoutCount,
    _In_opt_ PCWSTR SecondChoiceId)
{
    return SecondLayoutCount > 0 && SecondChoiceId != NULL && SecondChoiceId[0] != L'\0';
}
