/*
 * PROJECT:     LiberNT Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locale names that are well formed but have no data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _UNKNOWN_LOCALE
{
    WCHAR Name[LOCALE_NAME_MAX_LENGTH];
    WCHAR Parent[LOCALE_NAME_MAX_LENGTH];
    WCHAR Language[4];
    WCHAR Script[5];
    WCHAR Region[4];
} UNKNOWN_LOCALE, *PUNKNOWN_LOCALE;

typedef struct _UNKNOWN_LOCALE_REGION
{
    BOOL HasLanguageData;
    BOOL HasRegionData;
    ULONG GeoId;
    ULONG DialCode;
    PCWSTR CurrencySymbol;
    PCWSTR CurrencyCode;
} UNKNOWN_LOCALE_REGION, *PUNKNOWN_LOCALE_REGION;

typedef enum _UNKNOWN_LOCALE_VALUE
{
    UnknownLocaleInherited,
    UnknownLocaleString,
    UnknownLocaleNumber
} UNKNOWN_LOCALE_VALUE;

#define UNKNOWN_LOCALE_CANDIDATES       4
#define UNKNOWN_LOCALE_CANDIDATE_LENGTH 13
#define UNKNOWN_LOCALE_TEXT_LENGTH      (LOCALE_NAME_MAX_LENGTH + 32)

BOOL
HasLocaleData(
    _In_ PCWSTR Name);

BOOL
ParseUnknownLocaleName(
    _In_ PCWSTR Name,
    _Out_ PUNKNOWN_LOCALE Locale);

BOOL
GetUnknownLocaleCandidate(
    _In_ const UNKNOWN_LOCALE *Locale,
    _In_ ULONG Index,
    _Out_writes_z_(UNKNOWN_LOCALE_CANDIDATE_LENGTH) PWSTR Name);

UNKNOWN_LOCALE_VALUE
GetUnknownLocaleValue(
    _In_ const UNKNOWN_LOCALE *Locale,
    _In_ const UNKNOWN_LOCALE_REGION *Region,
    _In_ LCTYPE Type,
    _Out_writes_z_(UNKNOWN_LOCALE_TEXT_LENGTH) PWSTR Text,
    _Out_ PULONG Number);
