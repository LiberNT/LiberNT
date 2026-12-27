/*
 * PROJECT:     LiberNT input profiles
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     User profile language tags that differ from the locale name
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 *              Copyright 2026 LiberNT
 */

#pragma once

static inline PCWSTR
InputLanguageTag(LANGID Language)
{
    static const struct
    {
        LANGID langid;
        LPCWSTR pszTag;
    } s_LanguageTags[] =
    {
        { 0x0402, L"bg" },
        { 0x0404, L"zh-Hant-TW" },
        { 0x0405, L"cs" },
        { 0x0406, L"da" },
        { 0x0408, L"el" },
        { 0x040B, L"fi" },
        { 0x040D, L"he" },
        { 0x040E, L"hu" },
        { 0x040F, L"is" },
        { 0x0411, L"ja" },
        { 0x0412, L"ko" },
        { 0x0414, L"nb" },
        { 0x0415, L"pl" },
        { 0x0419, L"ru" },
        { 0x041B, L"sk" },
        { 0x041E, L"th" },
        { 0x041F, L"tr" },
        { 0x0422, L"uk" },
        { 0x0423, L"be" },
        { 0x0424, L"sl" },
        { 0x0425, L"et" },
        { 0x0426, L"lv" },
        { 0x0427, L"lt" },
        { 0x0429, L"fa" },
        { 0x042A, L"vi" },
        { 0x0439, L"hi" },
        { 0x043F, L"kk" },
        { 0x0444, L"tt-Cyrl" },
        { 0x0456, L"gl" },
        { 0x0804, L"zh-Hans-CN" },
        { 0x0C04, L"zh-Hant-HK" },
        { 0x1404, L"zh-Hant-MO" },
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(s_LanguageTags); ++Index)
    {
        if (s_LanguageTags[Index].langid == Language)
            return s_LanguageTags[Index].pszTag;
    }
    return NULL;
}
