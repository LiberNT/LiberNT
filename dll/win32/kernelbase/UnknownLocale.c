/*
 * PROJECT:     LiberNT Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locale names that are well formed but have no data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <wchar.h>
#include "UnknownLocale.h"

#define NDEBUG
#include <libernt/debug.h>

#define MAX_SUBTAG_LENGTH 8
#define GEOID_UNKNOWN     39070
#define GEOID_WORLD       244

/* Vertical lines that follow one another from left to right */
#define READING_LAYOUT_VERTICAL 3

C_ASSERT(UNKNOWN_LOCALE_CANDIDATE_LENGTH == RTL_NUMBER_OF_FIELD(UNKNOWN_LOCALE, Language) +
                                            RTL_NUMBER_OF_FIELD(UNKNOWN_LOCALE, Script) +
                                            RTL_NUMBER_OF_FIELD(UNKNOWN_LOCALE, Region));

static BOOL
IsLetter(WCHAR Char)
{
    return (Char >= L'a' && Char <= L'z') || (Char >= L'A' && Char <= L'Z');
}

static BOOL
IsDigit(WCHAR Char)
{
    return Char >= L'0' && Char <= L'9';
}

static VOID
LowerCase(PWSTR Text, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        if (Text[i] >= L'A' && Text[i] <= L'Z')
            Text[i] += L'a' - L'A';
    }
}

static VOID
UpperCase(PWSTR Text, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        if (Text[i] >= L'a' && Text[i] <= L'z')
            Text[i] -= L'a' - L'A';
    }
}

static ULONG
MeasureSubtag(PCWSTR Text, PULONG Letters, PULONG Digits)
{
    ULONG Length;

    *Letters = 0;
    *Digits = 0;
    for (Length = 0; Text[Length] != UNICODE_NULL && Text[Length] != L'-' && Text[Length] != L'_'; Length++)
    {
        if (Length == MAX_SUBTAG_LENGTH)
            return 0;
        if (IsLetter(Text[Length]))
            (*Letters)++;
        else if (IsDigit(Text[Length]))
            (*Digits)++;
        else
            return 0;
    }
    ASSERT(Length <= MAX_SUBTAG_LENGTH);
    ASSERT(*Letters + *Digits == Length);
    return Length;
}

BOOL
ParseUnknownLocaleName(
    _In_ PCWSTR Name,
    _Out_ PUNKNOWN_LOCALE Locale)
{
    BOOL Private = FALSE, Singleton = FALSE, Last;
    ULONG Length, Letters, Digits, Index, Total = 0;
    PWSTR Out;

    ASSERT(Name != NULL);

    ZeroMemory(Locale, sizeof(*Locale));
    for (Index = 0; ; Index++)
    {
        Length = MeasureSubtag(Name, &Letters, &Digits);
        if (Length == 0 || Total + Length >= LOCALE_NAME_MAX_LENGTH)
            return FALSE;
        Last = Name[Length] == UNICODE_NULL;
        Out = Locale->Name + Total;
        CopyMemory(Out, Name, Length * sizeof(WCHAR));

        if (Index == 0)
        {
            if (Letters != Length || Length > 3 || (Length == 1 && Last))
                return FALSE;
            if (Length == 1)
            {
                Private = TRUE;
                wcscpy(Locale->Language, L"und");
            }
            else
            {
                LowerCase(Out, Length);
                CopyMemory(Locale->Language, Out, Length * sizeof(WCHAR));
            }
        }
        else if (!Private)
        {
            if (Index == 1 && Length == 4 && Letters == 4)
            {
                UpperCase(Out, 1);
                LowerCase(Out + 1, Length - 1);
                CopyMemory(Locale->Script, Out, Length * sizeof(WCHAR));
            }
            else if (Locale->Region[0] == UNICODE_NULL &&
                     Index == (Locale->Script[0] != UNICODE_NULL ? 2 : 1) &&
                     ((Length == 2 && Letters == 2) || (Length == 3 && Digits == 3)))
            {
                UpperCase(Out, Length);
                CopyMemory(Locale->Region, Out, Length * sizeof(WCHAR));
            }
            else
            {
                if ((Locale->Region[0] == UNICODE_NULL && !Singleton && (Length != 1 || Last)) ||
                    (Length == 1 && Letters != 1))
                    return FALSE;
                LowerCase(Out, Length);
            }

            if (!Singleton)
            {
                ASSERT(Total > 1);
                ASSERT(Out[-1] == L'-');
                CopyMemory(Locale->Parent, Locale->Name, (Total - 1) * sizeof(WCHAR));
                Locale->Parent[Total - 1] = UNICODE_NULL;
                Singleton = Length == 1;
            }
        }

        Total += Length;
        ASSERT(Total < LOCALE_NAME_MAX_LENGTH);
        if (Last)
            break;
        if (Total + 1 >= LOCALE_NAME_MAX_LENGTH || (Name[Length] == L'_' && !Private && !Singleton))
            return FALSE;
        Locale->Name[Total++] = L'-';
        Name += Length + 1;
    }

    ASSERT(Locale->Name[Total] == UNICODE_NULL);
    ASSERT(Locale->Language[0] != UNICODE_NULL);
    return _wcsicmp(Locale->Name, L"x-none") != 0;
}

BOOL
GetUnknownLocaleCandidate(
    _In_ const UNKNOWN_LOCALE *Locale,
    _In_ ULONG Index,
    _Out_writes_z_(UNKNOWN_LOCALE_CANDIDATE_LENGTH) PWSTR Name)
{
    const BOOL Script = (Index & 1) == 0, Region = Index < 2;

    ASSERT(Index < UNKNOWN_LOCALE_CANDIDATES);
    ASSERT(Locale->Language[0] != UNICODE_NULL);

    if ((Script && Locale->Script[0] == UNICODE_NULL) || (Region && Locale->Region[0] == UNICODE_NULL))
        return FALSE;
    wcscpy(Name, Locale->Language);
    if (Script)
    {
        wcscat(Name, L"-");
        wcscat(Name, Locale->Script);
    }
    if (Region)
    {
        wcscat(Name, L"-");
        wcscat(Name, Locale->Region);
    }
    return TRUE;
}

static BOOL
IsRightToLeftScript(PCWSTR Script)
{
    static const WCHAR Scripts[][5] =
    {
        L"Adlm", L"Arab", L"Armi", L"Avst", L"Cprt", L"Hebr", L"Khar", L"Lydi", L"Mand",
        L"Nkoo", L"Orkh", L"Phli", L"Phnx", L"Prti", L"Samr", L"Sarb", L"Syrc", L"Thaa"
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Scripts); i++)
    {
        if (wcscmp(Script, Scripts[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOL
IsRightToLeftLanguage(PCWSTR Language)
{
    static const WCHAR Languages[][4] = { L"ar", L"dv", L"fa", L"he", L"nqo", L"ps", L"ur", L"yi" };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Languages); i++)
    {
        if (wcscmp(Language, Languages[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static UNKNOWN_LOCALE_VALUE
ReturnText(PWSTR Text, PCWSTR Prefix, PCWSTR Value, PCWSTR Suffix)
{
    ASSERT(wcslen(Prefix) + wcslen(Value) + wcslen(Suffix) < UNKNOWN_LOCALE_TEXT_LENGTH);
    wcscpy(Text, Prefix);
    wcscat(Text, Value);
    wcscat(Text, Suffix);
    return UnknownLocaleString;
}

static UNKNOWN_LOCALE_VALUE
ReturnNumber(PULONG Number, ULONG Value)
{
    *Number = Value;
    return UnknownLocaleNumber;
}

UNKNOWN_LOCALE_VALUE
GetUnknownLocaleValue(
    _In_ const UNKNOWN_LOCALE *Locale,
    _In_ const UNKNOWN_LOCALE_REGION *Region,
    _In_ LCTYPE Type,
    _Out_writes_z_(UNKNOWN_LOCALE_TEXT_LENGTH) PWSTR Text,
    _Out_ PULONG Number)
{
    const BOOL HasRegion = Locale->Region[0] != UNICODE_NULL;
    const BOOL HasScript = Locale->Script[0] != UNICODE_NULL;

    ASSERT(HasRegion || !Region->HasRegionData);
    ASSERT(HasRegion || Region->GeoId == 0);

    Text[0] = UNICODE_NULL;
    *Number = 0;

    switch (LOWORD(Type))
    {
        case LOCALE_SNAME:
        case LOCALE_SSORTLOCALE:
            return ReturnText(Text, L"", Locale->Name, L"");

        case LOCALE_SPARENT:
            return ReturnText(Text, L"", Locale->Parent, L"");

        case LOCALE_SENGLISHDISPLAYNAME:
        case LOCALE_SNATIVEDISPLAYNAME:
        case LOCALE_SLOCALIZEDDISPLAYNAME:
            return ReturnText(Text, L"Unknown Locale (", Locale->Name, L")");

        case LOCALE_SENGLISHLANGUAGENAME:
        case LOCALE_SNATIVELANGNAME:
        case LOCALE_SLOCALIZEDLANGUAGENAME:
            return ReturnText(Text, L"Unknown Language (", HasRegion ? Locale->Parent : Locale->Name, L")");

        case LOCALE_SENGLISHCOUNTRYNAME:
        case LOCALE_SNATIVECTRYNAME:
        case LOCALE_SLOCALIZEDCOUNTRYNAME:
            return ReturnText(Text, L"Unknown Region (", Locale->Region, HasRegion ? L")" : L"");

        case LOCALE_SISO639LANGNAME:
        case LOCALE_SISO639LANGNAME2:
            if (!Region->HasLanguageData)
                return ReturnText(Text, L"", Locale->Language, L"");
            break;

        case LOCALE_SISO3166CTRYNAME:
            return ReturnText(Text, L"", HasRegion ? Locale->Region : L"ZZ", L"");

        case LOCALE_SISO3166CTRYNAME2:
        case LOCALE_SABBREVCTRYNAME:
            if (!Region->HasRegionData)
                return ReturnText(Text, L"", L"ZZZ", L"");
            break;

        case LOCALE_SABBREVLANGNAME:
            if (!Region->HasLanguageData)
                return ReturnText(Text, L"", L"ZZZ", L"");
            break;

        case LOCALE_SSCRIPTS:
            if (HasScript)
                return ReturnText(Text, L"", Locale->Script, L";");
            break;

        case LOCALE_ILANGUAGE:
            return ReturnNumber(Number, LOCALE_CUSTOM_UNSPECIFIED);

        case LOCALE_IDEFAULTLANGUAGE:
            if (!Region->HasLanguageData)
                return ReturnNumber(Number, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US));
            break;

        case LOCALE_INEUTRAL:
            return ReturnNumber(Number, !HasRegion);

        case LOCALE_IREADINGLAYOUT:
            if (!HasScript)
                return ReturnNumber(Number, IsRightToLeftLanguage(Locale->Language));
            if (wcscmp(Locale->Script, L"Mong") == 0)
                return ReturnNumber(Number, READING_LAYOUT_VERTICAL);
            return ReturnNumber(Number, IsRightToLeftScript(Locale->Script));

        case LOCALE_IGEOID:
            if (!HasRegion)
                return ReturnNumber(Number, GEOID_WORLD);
            return ReturnNumber(Number, Region->GeoId != 0 ? Region->GeoId : GEOID_UNKNOWN);

        case LOCALE_SCURRENCY:
            if (!Region->HasRegionData)
                return ReturnText(Text, L"", Region->CurrencySymbol != NULL ? Region->CurrencySymbol : L"\x00A4", L"");
            break;

        case LOCALE_SINTLSYMBOL:
            if (!Region->HasRegionData)
                return ReturnText(Text, L"", Region->CurrencyCode != NULL ? Region->CurrencyCode : L"XDR", L"");
            break;

        case LOCALE_ICOUNTRY:
            if (!Region->HasRegionData)
            {
                if (Region->GeoId == 0 || Region->GeoId == GEOID_UNKNOWN || Region->DialCode == 0)
                    return ReturnNumber(Number, 1);
                return ReturnNumber(Number, Region->DialCode);
            }
            break;

        default:
            break;
    }
    return UnknownLocaleInherited;
}
