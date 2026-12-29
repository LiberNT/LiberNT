#pragma once

LANGID NlsGetCurrentUILangId(void);

BOOL NlsFormatLocalizedLocaleInfo(
    const NLS_LOCALE_DATA *Locale,
    const WCHAR *LocaleStrings,
    WORD LcType,
    WCHAR *OutBuffer,
    SIZE_T OutCch);
