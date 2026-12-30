/*
 * PROJECT:     LiberNT Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Single source of truth for localized region and locale display names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#define WINNORMALIZEAPI
#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winternl.h"
#include "nls_display.h"
#include "nls_display_data.h"

#if DBG
NTSYSAPI VOID NTAPI RtlAssert(PVOID FailedAssertion, PVOID FileName, ULONG LineNumber, PCHAR Message);
#define ASSERT(x) if (!(x)) { RtlAssert((PVOID)#x, (PVOID)__FILE__, __LINE__, (PCHAR)""); }
#else
#define ASSERT(x) ((VOID)0)
#endif

C_ASSERT(ARRAY_SIZE(NlsLangKeys) == NLS_LANG_KEY_COUNT);
C_ASSERT(ARRAY_SIZE(NlsScriptKeys) == NLS_SCRIPT_KEY_COUNT);
C_ASSERT(ARRAY_SIZE(NlsTerrKeys) == NLS_TERR_KEY_COUNT);
C_ASSERT(ARRAY_SIZE(NlsUiDisplayTables) == NLS_UI_TABLE_COUNT);

LANGID
NlsGetCurrentUILangId(void)
{
    static const DWORD Flags = MUI_MERGE_SYSTEM_FALLBACK | MUI_MERGE_USER_FALLBACK | MUI_LANGUAGE_ID;
    WCHAR StackBuf[128] = { 0 };
    PWSTR Buffer = StackBuf;
    ULONG Count = 0, Size = ARRAY_SIZE(StackBuf), Value = 0;
    LANGID LangId = 0;
    NTSTATUS Status;

    Status = RtlGetThreadPreferredUILanguages(Flags, &Count, StackBuf, &Size);
    if (Status == STATUS_BUFFER_TOO_SMALL && Size > ARRAY_SIZE(StackBuf))
    {
        Buffer = RtlAllocateHeap(GetProcessHeap(), 0, Size * sizeof(WCHAR));
        if (Buffer)
            Status = RtlGetThreadPreferredUILanguages(Flags, &Count, Buffer, &Size);
    }

    if (NT_SUCCESS(Status) && Buffer && Buffer[0])
    {
        UNICODE_STRING Str;

        RtlInitUnicodeString(&Str, Buffer);
        if (NT_SUCCESS(RtlUnicodeStringToInteger(&Str, 16, &Value)))
            LangId = (LANGID)Value;
    }

    if (Buffer && Buffer != StackBuf)
        RtlFreeHeap(GetProcessHeap(), 0, Buffer);

    if (!LangId)
    {
        if (!NT_SUCCESS(NtQueryDefaultUILanguage(&LangId)))
            LangId = 0;
    }

    return LangId;
}

static const NLS_UI_DISPLAY_TABLE *
NlsSelectUiTable(LANGID UiLang)
{
    if (!UiLang || PRIMARYLANGID(UiLang) == LANG_ENGLISH)
        return NULL;

    switch (PRIMARYLANGID(UiLang))
    {
        case LANG_ARABIC:
            return &NlsUiDisplayTables[NLS_UI_AR];
        case LANG_BULGARIAN:
            return &NlsUiDisplayTables[NLS_UI_BG];
        case LANG_CZECH:
            return &NlsUiDisplayTables[NLS_UI_CS];
        case LANG_DANISH:
            return &NlsUiDisplayTables[NLS_UI_DA];
        case LANG_GERMAN:
            return &NlsUiDisplayTables[NLS_UI_DE];
        case LANG_GREEK:
            return &NlsUiDisplayTables[NLS_UI_EL];
        case LANG_SPANISH:
            return &NlsUiDisplayTables[NLS_UI_ES];
        case LANG_ESTONIAN:
            return &NlsUiDisplayTables[NLS_UI_ET];
        case LANG_BASQUE:
            return &NlsUiDisplayTables[NLS_UI_EU];
        case LANG_FINNISH:
            return &NlsUiDisplayTables[NLS_UI_FI];
        case LANG_FRENCH:
            return &NlsUiDisplayTables[NLS_UI_FR];
        case LANG_HEBREW:
            return &NlsUiDisplayTables[NLS_UI_HE];
        case LANG_HINDI:
            return &NlsUiDisplayTables[NLS_UI_HI];
        case LANG_HUNGARIAN:
            return &NlsUiDisplayTables[NLS_UI_HU];
        case LANG_INDONESIAN:
            return &NlsUiDisplayTables[NLS_UI_ID];
        case LANG_ITALIAN:
            return &NlsUiDisplayTables[NLS_UI_IT];
        case LANG_JAPANESE:
            return &NlsUiDisplayTables[NLS_UI_JA];
        case LANG_KOREAN:
            return &NlsUiDisplayTables[NLS_UI_KO];
        case LANG_MALAY:
            return &NlsUiDisplayTables[NLS_UI_MS];
        case LANG_NORWEGIAN:
            return SUBLANGID(UiLang) == SUBLANG_NORWEGIAN_NYNORSK
                       ? &NlsUiDisplayTables[NLS_UI_NN]
                       : &NlsUiDisplayTables[NLS_UI_NB];
        case LANG_DUTCH:
            return &NlsUiDisplayTables[NLS_UI_NL];
        case LANG_POLISH:
            return &NlsUiDisplayTables[NLS_UI_PL];
        case LANG_PORTUGUESE:
            return SUBLANGID(UiLang) == SUBLANG_PORTUGUESE
                       ? &NlsUiDisplayTables[NLS_UI_PT_PT]
                       : &NlsUiDisplayTables[NLS_UI_PT_BR];
        case LANG_ROMANIAN:
            return &NlsUiDisplayTables[NLS_UI_RO];
        case LANG_RUSSIAN:
            return &NlsUiDisplayTables[NLS_UI_RU];
        case LANG_SLOVAK:
            return &NlsUiDisplayTables[NLS_UI_SK];
        case LANG_ALBANIAN:
            return &NlsUiDisplayTables[NLS_UI_SQ];
        case LANG_SWEDISH:
            return &NlsUiDisplayTables[NLS_UI_SV];
        case LANG_THAI:
            return &NlsUiDisplayTables[NLS_UI_TH];
        case LANG_TURKISH:
            return &NlsUiDisplayTables[NLS_UI_TR];
        case LANG_UKRAINIAN:
            return &NlsUiDisplayTables[NLS_UI_UK];
        case LANG_VIETNAMESE:
            return &NlsUiDisplayTables[NLS_UI_VI];
        case LANG_CHINESE:
            switch (SUBLANGID(UiLang))
            {
                case SUBLANG_CHINESE_TRADITIONAL:
                case SUBLANG_CHINESE_HONGKONG:
                case SUBLANG_CHINESE_MACAU:
                case 0x1f:
                    return &NlsUiDisplayTables[NLS_UI_ZH_HANT];
                default:
                    return &NlsUiDisplayTables[NLS_UI_ZH_HANS];
            }
        default:
            return NULL;
    }
}

static INT
NlsFindKey(const void *Keys, SIZE_T Count, SIZE_T ElemSize, const char *Target)
{
    SIZE_T Low = 0, High = Count;

    ASSERT(Keys != NULL);
    ASSERT(Target != NULL);

    while (Low < High)
    {
        SIZE_T Mid = Low + (High - Low) / 2;
        const char *Entry = (const char *)Keys + Mid * ElemSize;
        int Cmp = strcmp(Target, Entry);

        if (Cmp == 0)
            return (INT)Mid;
        if (Cmp < 0)
            High = Mid;
        else
            Low = Mid + 1;
    }

    return -1;
}

static const WCHAR *
NlsPoolLookup(const UINT *Offsets, INT Index)
{
    UINT Offset;

    if (Index < 0)
        return NULL;

    Offset = Offsets[Index];
    if (Offset == 0)
        return NULL;

    ASSERT(Offset < ARRAY_SIZE(NlsDisplayPool));
    return NlsDisplayPool + Offset;
}

static BOOL
NlsIsAsciiAlpha(WCHAR Ch)
{
    return (Ch >= L'A' && Ch <= L'Z') || (Ch >= L'a' && Ch <= L'z');
}

static BOOL
NlsIsAsciiDigit(WCHAR Ch)
{
    return Ch >= L'0' && Ch <= L'9';
}

static char
NlsAsciiLower(WCHAR Ch)
{
    if (Ch >= L'A' && Ch <= L'Z')
        return (char)(Ch - L'A' + 'a');
    return (char)Ch;
}

static char
NlsAsciiUpper(WCHAR Ch)
{
    if (Ch >= L'a' && Ch <= L'z')
        return (char)(Ch - L'a' + 'A');
    return (char)Ch;
}

static BOOL
NlsCopyTerritoryToken(const WCHAR *Start, SIZE_T Len, char OutTerr[4])
{
    SIZE_T Index;

    if (Len < 2 || Len > 3)
        return FALSE;

    for (Index = 0; Index < Len; Index++)
    {
        if (!NlsIsAsciiAlpha(Start[Index]) && !NlsIsAsciiDigit(Start[Index]))
            return FALSE;
        OutTerr[Index] = NlsAsciiUpper(Start[Index]);
    }
    OutTerr[Len] = '\0';
    return TRUE;
}

static BOOL
NlsParseLocaleSubtags(
    const WCHAR *Name,
    WORD NameLen,
    char OutLang[4],
    char OutScript[5],
    char OutTerr[4])
{
    const WCHAR *Parts[3] = { NULL, NULL, NULL };
    SIZE_T Lens[3] = { 0, 0, 0 };
    SIZE_T PartCount = 0;
    WORD End = 0, Pos, SegStart;
    SIZE_T Index;

    OutLang[0] = '\0';
    OutScript[0] = '\0';
    OutTerr[0] = '\0';

    while (End < NameLen && Name[End] && Name[End] != L'_')
        End++;
    if (End == 0)
        return FALSE;

    SegStart = 0;
    for (Pos = 0; Pos <= End && PartCount < ARRAY_SIZE(Parts); Pos++)
    {
        if (Pos == End || Name[Pos] == L'-')
        {
            Parts[PartCount] = Name + SegStart;
            Lens[PartCount] = Pos - SegStart;
            PartCount++;
            SegStart = Pos + 1;
        }
    }

    if (Lens[0] < 2 || Lens[0] > 3)
        return FALSE;
    for (Index = 0; Index < Lens[0]; Index++)
    {
        if (!NlsIsAsciiAlpha(Parts[0][Index]))
            return FALSE;
        OutLang[Index] = NlsAsciiLower(Parts[0][Index]);
    }
    OutLang[Lens[0]] = '\0';

    if (PartCount >= 2)
    {
        BOOL IsScript = (Lens[1] == 4);

        for (Index = 0; IsScript && Index < 4; Index++)
        {
            if (!NlsIsAsciiAlpha(Parts[1][Index]))
                IsScript = FALSE;
        }

        if (IsScript)
        {
            OutScript[0] = NlsAsciiUpper(Parts[1][0]);
            OutScript[1] = NlsAsciiLower(Parts[1][1]);
            OutScript[2] = NlsAsciiLower(Parts[1][2]);
            OutScript[3] = NlsAsciiLower(Parts[1][3]);
            OutScript[4] = '\0';

            if (PartCount >= 3)
                NlsCopyTerritoryToken(Parts[2], Lens[2], OutTerr);
        }
        else
        {
            NlsCopyTerritoryToken(Parts[1], Lens[1], OutTerr);
        }
    }

    return TRUE;
}

static BOOL
NlsStringContainsChar(const WCHAR *Str, WORD Len, WCHAR Target)
{
    WORD Index;

    for (Index = 0; Index < Len && Str[Index]; Index++)
    {
        if (Str[Index] == Target)
            return TRUE;
    }
    return FALSE;
}

static BOOL
NlsCopyString(WCHAR *OutBuffer, SIZE_T OutCch, const WCHAR *Source)
{
    SIZE_T Len;

    ASSERT(OutBuffer != NULL);
    ASSERT(OutCch > 0);
    ASSERT(Source != NULL);

    Len = wcslen(Source);
    if (Len >= OutCch)
        return FALSE;

    memcpy(OutBuffer, Source, (Len + 1) * sizeof(WCHAR));
    return TRUE;
}

static BOOL
NlsCopyFormatted(WCHAR *OutBuffer, SIZE_T OutCch, const WCHAR *Format, ...)
{
    va_list Args;
    int Written;

    ASSERT(OutBuffer != NULL);
    ASSERT(OutCch > 0);
    ASSERT(Format != NULL);

    va_start(Args, Format);
    Written = vswprintf(OutBuffer, OutCch, Format, Args);
    va_end(Args);
    return Written > 0 && (SIZE_T)Written < OutCch;
}

static const WCHAR *
NlsLookupEnglishTerritoryOverride(const char *Terr)
{
    ASSERT(Terr != NULL);

    if (strcmp(Terr, "HK") == 0)
        return L"Hong Kong SAR";
    if (strcmp(Terr, "MO") == 0)
        return L"Macao SAR";
    if (strcmp(Terr, "TW") == 0)
        return L"Taiwan";
    if (strcmp(Terr, "CN") == 0)
        return L"China";
    return NULL;
}

static const WCHAR *
NlsLookupTerritoryName(const NLS_UI_DISPLAY_TABLE *Table, const char *Terr)
{
    ASSERT(Table != NULL);
    ASSERT(Terr != NULL);

    if (Table == &NlsUiDisplayTables[NLS_UI_ZH_HANS])
    {
        if (strcmp(Terr, "TW") == 0)
        {
            static const WCHAR ZhHansTw[] = { 0x4E2D, 0x56FD, 0x53F0, 0x6E7E, 0 };
            return ZhHansTw;
        }
    }
    else if (Table == &NlsUiDisplayTables[NLS_UI_ZH_HANT])
    {
        if (strcmp(Terr, "HK") == 0)
        {
            static const WCHAR ZhHantHk[] = { 0x9999, 0x6E2F, 0x7279, 0x5225, 0x884C, 0x653F, 0x5340, 0 };
            return ZhHantHk;
        }
        if (strcmp(Terr, "MO") == 0)
        {
            static const WCHAR ZhHantMo[] = { 0x6FB3, 0x9580, 0x7279, 0x5225, 0x884C, 0x653F, 0x5340, 0 };
            return ZhHantMo;
        }
    }

    return NlsPoolLookup(Table->TerrOffsets,
                         NlsFindKey(NlsTerrKeys, NLS_TERR_KEY_COUNT, sizeof(NlsTerrKeys[0]), Terr));
}

static BOOL
NlsStripEnglishSarChinaSuffix(
    const WCHAR *Source,
    WORD SourceLen,
    WCHAR *OutBuffer,
    SIZE_T OutCch)
{
    static const WCHAR SarChinaSuffix[] = L" SAR China)";
    static const WCHAR SarSuffix[] = L" SAR)";
    SIZE_T SuffixLen = ARRAY_SIZE(SarChinaSuffix) - 1;
    SIZE_T NewSuffixLen = ARRAY_SIZE(SarSuffix) - 1;
    SIZE_T PrefixLen;

    ASSERT(Source != NULL);
    ASSERT(OutBuffer != NULL);
    ASSERT(OutCch > 0);

    if (SourceLen < SuffixLen ||
        wcsncmp(Source + SourceLen - SuffixLen, SarChinaSuffix, SuffixLen) != 0)
    {
        return FALSE;
    }

    PrefixLen = SourceLen - SuffixLen;
    if (PrefixLen + NewSuffixLen >= OutCch)
        return FALSE;

    memcpy(OutBuffer, Source, PrefixLen * sizeof(WCHAR));
    memcpy(OutBuffer + PrefixLen, SarSuffix, (NewSuffixLen + 1) * sizeof(WCHAR));
    return TRUE;
}

static const WCHAR *
NlsJapaneseName(const WCHAR *Name, WORD Length, WORD LcType)
{
    SIZE_T Low = 0, High = ARRAY_SIZE(NlsJapaneseNames);

    ASSERT(Name != NULL);
    while (Low < High)
    {
        SIZE_T Mid = Low + (High - Low) / 2;
        const WCHAR *Key = NlsJapaneseNames[Mid].Name;
        INT Result = wcsncmp(Name, Key, Length);

        if (Result < 0 || (Result == 0 && Key[Length]))
            High = Mid;
        else if (Result > 0)
            Low = Mid + 1;
        else
        {
            switch (LcType)
            {
                case LOCALE_SLOCALIZEDDISPLAYNAME:
                    return NlsJapaneseNames[Mid].Display;
                case LOCALE_SLOCALIZEDLANGUAGENAME:
                    return NlsJapaneseNames[Mid].Language;
                case LOCALE_SLOCALIZEDCOUNTRYNAME:
                    return NlsJapaneseNames[Mid].Country;
                default:
                    return NULL;
            }
        }
    }
    return NULL;
}

BOOL
NlsFormatLocalizedLocaleInfo(
    const NLS_LOCALE_DATA *Locale,
    const WCHAR *LocaleStrings,
    WORD LcType,
    WCHAR *OutBuffer,
    SIZE_T OutCch)
{
    const NLS_UI_DISPLAY_TABLE *Table;
    const WCHAR *LangStr, *ScriptStr = NULL, *TerrStr = NULL;
    char Lang[4], Script[5], Terr[4];
    LANGID UiLang;
    BOOL bZhHans;
    WORD NameLen;

    ASSERT(Locale != NULL);
    ASSERT(LocaleStrings != NULL);
    ASSERT(OutBuffer != NULL);
    ASSERT(OutCch > 0);

    UiLang = NlsGetCurrentUILangId();
    Table = NlsSelectUiTable(UiLang);
    bZhHans = (Table == &NlsUiDisplayTables[NLS_UI_ZH_HANS]);

    /* Windows 11 exact parity overrides for English UI. */
    if (!Table)
    {
        if (!UiLang || PRIMARYLANGID(UiLang) == LANG_ENGLISH)
        {
            if (LcType == LOCALE_SLOCALIZEDDISPLAYNAME)
            {
                if (Locale->ilanguage == 0x0804)
                    return NlsCopyString(OutBuffer, OutCch, L"Chinese (Simplified, Mainland China)");
                if (Locale->sengdisplayname)
                {
                    WORD DispLen = LocaleStrings[Locale->sengdisplayname];

                    if (NlsStripEnglishSarChinaSuffix(LocaleStrings + Locale->sengdisplayname + 1,
                                                      DispLen,
                                                      OutBuffer,
                                                      OutCch))
                    {
                        return TRUE;
                    }
                }
            }
            else if (LcType == LOCALE_SLOCALIZEDCOUNTRYNAME)
            {
                WORD CtryLen = LocaleStrings[Locale->siso3166ctryname];
                const WCHAR *Ctry = LocaleStrings + Locale->siso3166ctryname + 1;

                if (NlsCopyTerritoryToken(Ctry, CtryLen, Terr))
                {
                    TerrStr = NlsLookupEnglishTerritoryOverride(Terr);
                    if (TerrStr)
                        return NlsCopyString(OutBuffer, OutCch, TerrStr);
                }
            }
        }
        return FALSE;
    }

    if (bZhHans)
    {
        static const WCHAR ZhInvDisplay[] = { 0x56FA, 0x5B9A, 0x8BED, 0x8A00, 0x0028, 0x56FA, 0x5B9A, 0x56FD, 0x5BB6, 0x002F, 0x5730, 0x533A, 0x0029, 0 };
        static const WCHAR ZhInvLang[]    = { 0x56FA, 0x5B9A, 0x8BED, 0x8A00, 0 };
        static const WCHAR ZhInvCountry[] = { 0x56FA, 0x5B9A, 0x56FD, 0x5BB6, 0x002F, 0x5730, 0x533A, 0 };
        static const WCHAR ZhCnDisplay[]  = { 0x7B80, 0x4F53, 0x4E2D, 0x6587, 0x0028, 0x4E2D, 0x56FD, 0x5927, 0x9646, 0x0029, 0 };
        static const WCHAR ZhTwDisplay[]  = { 0x7E41, 0x4F53, 0x4E2D, 0x6587, 0x0028, 0x4E2D, 0x56FD, 0x53F0, 0x6E7E, 0x0029, 0 };

        if (Locale->ilanguage == LOCALE_INVARIANT)
        {
            if (LcType == LOCALE_SLOCALIZEDDISPLAYNAME)
                return NlsCopyFormatted(OutBuffer, OutCch, L"%s", ZhInvDisplay);
            if (LcType == LOCALE_SLOCALIZEDLANGUAGENAME)
                return NlsCopyFormatted(OutBuffer, OutCch, L"%s", ZhInvLang);
            if (LcType == LOCALE_SLOCALIZEDCOUNTRYNAME)
                return NlsCopyFormatted(OutBuffer, OutCch, L"%s", ZhInvCountry);
        }
        else if (LcType == LOCALE_SLOCALIZEDDISPLAYNAME && Locale->ilanguage == 0x0804)
        {
            return NlsCopyFormatted(OutBuffer, OutCch, L"%s", ZhCnDisplay);
        }
        else if (LcType == LOCALE_SLOCALIZEDDISPLAYNAME && Locale->ilanguage == 0x0404)
        {
            return NlsCopyFormatted(OutBuffer, OutCch, L"%s", ZhTwDisplay);
        }
    }

    NameLen = LocaleStrings[Locale->sname];
    if (Table == &NlsUiDisplayTables[NLS_UI_JA])
    {
        const WCHAR *Value = NlsJapaneseName(LocaleStrings + Locale->sname + 1, NameLen, LcType);

        if (Value)
            return NlsCopyFormatted(OutBuffer, OutCch, L"%s", Value);
    }
    if (NameLen == 0)
        return FALSE;

    if (LcType == LOCALE_SLOCALIZEDCOUNTRYNAME)
    {
        WORD CtryLen = LocaleStrings[Locale->siso3166ctryname];
        const WCHAR *Ctry = LocaleStrings + Locale->siso3166ctryname + 1;

        if (!NlsCopyTerritoryToken(Ctry, CtryLen, Terr))
            return FALSE;
        TerrStr = NlsLookupTerritoryName(Table, Terr);
        if (!TerrStr)
            return FALSE;
        return NlsCopyString(OutBuffer, OutCch, TerrStr);
    }

    if (!NlsParseLocaleSubtags(LocaleStrings + Locale->sname + 1, NameLen, Lang, Script, Terr))
        return FALSE;

    if (!Script[0] &&
        NlsStringContainsChar(LocaleStrings + Locale->senglanguage + 1,
                              LocaleStrings[Locale->senglanguage],
                              L'('))
    {
        char ParentLang[4], ParentScript[5], ParentTerr[4];
        WORD ParentLen = LocaleStrings[Locale->sparent];

        if (ParentLen > 0 &&
            NlsParseLocaleSubtags(LocaleStrings + Locale->sparent + 1, ParentLen, ParentLang, ParentScript, ParentTerr) &&
            ParentScript[0])
        {
            memcpy(Script, ParentScript, sizeof(Script));
        }
        else if (strcmp(Lang, "mni") == 0 && strcmp(Terr, "IN") == 0)
        {
            memcpy(Script, "Beng", 5);
        }
    }

    LangStr = NlsPoolLookup(Table->LangOffsets,
                            NlsFindKey(NlsLangKeys, NLS_LANG_KEY_COUNT, sizeof(NlsLangKeys[0]), Lang));
    if (!LangStr)
        return FALSE;

    if (Script[0])
    {
        if (bZhHans && strcmp(Script, "Latn") == 0)
        {
            static const WCHAR ZhLatn[] = { 0x62C9, 0x4E01, 0x8BED, 0 };
            ScriptStr = ZhLatn;
        }
        else
        {
            ScriptStr = NlsPoolLookup(Table->ScriptOffsets,
                                      NlsFindKey(NlsScriptKeys, NLS_SCRIPT_KEY_COUNT, sizeof(NlsScriptKeys[0]), Script));
        }
        if (!ScriptStr)
            return FALSE;
    }

    if (LcType == LOCALE_SLOCALIZEDLANGUAGENAME)
    {
        if (ScriptStr)
            return NlsCopyFormatted(OutBuffer, OutCch, bZhHans ? L"%s(%s)" : L"%s (%s)", LangStr, ScriptStr);
        return NlsCopyFormatted(OutBuffer, OutCch, L"%s", LangStr);
    }

    if (LcType != LOCALE_SLOCALIZEDDISPLAYNAME)
        return FALSE;

    if (Terr[0])
    {
        TerrStr = NlsLookupTerritoryName(Table, Terr);
        if (!TerrStr)
            return FALSE;
    }

    if (ScriptStr && TerrStr && Table == &NlsUiDisplayTables[NLS_UI_JA])
        return NlsCopyFormatted(OutBuffer, OutCch, L"%s (%s\x3001%s)", LangStr, ScriptStr, TerrStr);
    if (ScriptStr && TerrStr)
        return NlsCopyFormatted(OutBuffer, OutCch, bZhHans ? L"%s(%s\xFF0C%s)" : L"%s (%s, %s)", LangStr, ScriptStr, TerrStr);
    if (ScriptStr)
        return NlsCopyFormatted(OutBuffer, OutCch, bZhHans ? L"%s(%s)" : L"%s (%s)", LangStr, ScriptStr);
    if (TerrStr)
        return NlsCopyFormatted(OutBuffer, OutCch, bZhHans ? L"%s(%s)" : L"%s (%s)", LangStr, TerrStr);
    return NlsCopyString(OutBuffer, OutCch, LangStr);
}

BOOL
NlsFormatGeoFriendlyName(
    GEOID GeoId,
    GEOCLASS GeoClass,
    PCWSTR Iso2,
    USHORT UnCode,
    LANGID LangId,
    PCWSTR EnglishFallback,
    WCHAR *OutBuffer,
    SIZE_T OutCch)
{
    const NLS_UI_DISPLAY_TABLE *Table;
    const WCHAR *TerrStr = NULL;
    char Terr[4] = { 0 };
    BOOL HasTerr = FALSE;
    LANGID UiLang;

    ASSERT(OutBuffer != NULL);
    ASSERT(OutCch > 0);
    (void)GeoId;

    if (GeoClass == GEOCLASS_NATION && Iso2 && Iso2[0])
    {
        HasTerr = NlsCopyTerritoryToken(Iso2, wcslen(Iso2), Terr);
    }
    else if (GeoClass == GEOCLASS_REGION && UnCode > 0 && UnCode < 1000)
    {
        sprintf(Terr, "%03u", (unsigned)UnCode);
        HasTerr = TRUE;
    }

    UiLang = LangId ? LangId : NlsGetCurrentUILangId();
    Table = NlsSelectUiTable(UiLang);

    if (HasTerr)
    {
        TerrStr = Table ? NlsLookupTerritoryName(Table, Terr)
                        : NlsLookupEnglishTerritoryOverride(Terr);
        if (TerrStr)
            return NlsCopyString(OutBuffer, OutCch, TerrStr);
    }

    if (EnglishFallback && EnglishFallback[0])
        return NlsCopyString(OutBuffer, OutCch, EnglishFallback);

    return FALSE;
}
