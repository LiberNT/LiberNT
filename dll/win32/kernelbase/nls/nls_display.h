/*
 * PROJECT:     LiberNT Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Single source of truth for localized region and locale display names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

LANGID NlsGetCurrentUILangId(void);

BOOL NlsFormatLocalizedLocaleInfo(
    const NLS_LOCALE_DATA *Locale,
    const WCHAR *LocaleStrings,
    WORD LcType,
    WCHAR *OutBuffer,
    SIZE_T OutCch);

BOOL NlsFormatGeoFriendlyName(
    GEOID GeoId,
    GEOCLASS GeoClass,
    PCWSTR Iso2,
    USHORT UnCode,
    LANGID LangId,
    PCWSTR EnglishFallback,
    WCHAR *OutBuffer,
    SIZE_T OutCch);
