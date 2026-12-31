/*
 * PROJECT:     ReactOS system libraries
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Japanese era support
 * COPYRIGHT:   Copyright 2019 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* A value of the Eras key: the first day is its name, the four texts are its data with '_' between them */
typedef struct _JAPANESE_ERA
{
    WORD wYear;
    WORD wMonth;
    WORD wDay;
    WCHAR szEraName[16];
    WCHAR szEraAbbrev[5];
    WCHAR szEnglishEraName[24];
    WCHAR szEnglishEraAbbrev[5];
} JAPANESE_ERA, *PJAPANESE_ERA;
typedef const JAPANESE_ERA *PCJAPANESE_ERA;

BOOL
JapaneseEra_IsFirstYearGannen(VOID);

/* The era of a day, today when there is none given, or NULL before the first era */
PCJAPANESE_ERA
JapaneseEra_Find(
    _In_opt_ const SYSTEMTIME *Time);

/* All eras, the oldest one first */
PCJAPANESE_ERA
JapaneseEra_GetTable(
    _Out_ PDWORD Count);
