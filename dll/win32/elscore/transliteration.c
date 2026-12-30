/*
 * PROJECT:     LiberNT Extended Linguistic Services
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Transliteration services
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "elscore_private.h"
#include "transtable.h"

#define HANGUL_FIRST    0xAC00
#define HANGUL_LAST     0xD7A3
#define HANGUL_VOWELS   21
#define HANGUL_TAILS    28

#define DEVANAGARI_NUKTA 0x093C
#define BENGALI_NUKTA    0x09BC

#define LONGEST_MAPPING 5

static const WCHAR HangulLeads[] =
{
    0x3131, 0x3132, 0x3134, 0x3137, 0x3138, 0x3139, 0x3141, 0x3142, 0x3143, 0x3145,
    0x3146, 0x3147, 0x3148, 0x3149, 0x314A, 0x314B, 0x314C, 0x314D, 0x314E
};

static const WCHAR HangulTails[HANGUL_TAILS] =
{
    0, 0x3131, 0x3132, 0x3133, 0x3134, 0x3135, 0x3136, 0x3137, 0x3139, 0x313A,
    0x313B, 0x313C, 0x313D, 0x313E, 0x313F, 0x3140, 0x3141, 0x3142, 0x3144, 0x3145,
    0x3146, 0x3147, 0x3148, 0x314A, 0x314B, 0x314C, 0x314D, 0x314E
};

static const ELS_MAP *FindMap(const ELS_MAP *Maps, SIZE_T Count, WCHAR Character)
{
    SIZE_T Low = 0, High = Count, Middle;

    while (Low < High)
    {
        Middle = (Low + High) / 2;
        if (Maps[Middle].From == Character)
            return &Maps[Middle];
        if (Maps[Middle].From < Character)
            Low = Middle + 1;
        else
            High = Middle;
    }
    return NULL;
}

static DWORD CopyMap(const ELS_MAP *Map, WCHAR Character, WCHAR *Output)
{
    DWORD Count = 0;

    if (!Map)
    {
        Output[0] = Character;
        return 1;
    }
    while (Count < ARRAYSIZE(Map->To) && Map->To[Count])
    {
        Output[Count] = Map->To[Count];
        Count++;
    }
    return Count;
}

static DWORD MapJamo(WCHAR Jamo, WCHAR *Output)
{
    return CopyMap(FindMap(HangulJamoMap, ARRAYSIZE(HangulJamoMap), Jamo), Jamo, Output);
}

static DWORD DecomposeHangul(WCHAR Character, WCHAR *Output)
{
    DWORD Syllable, Count;

    if (Character < HANGUL_FIRST || Character > HANGUL_LAST)
        return MapJamo(Character, Output);

    Syllable = Character - HANGUL_FIRST;
    Output[0] = HangulLeads[Syllable / (HANGUL_VOWELS * HANGUL_TAILS)];
    Count = 1 + MapJamo((WCHAR)(0x314F + Syllable / HANGUL_TAILS % HANGUL_VOWELS), Output + 1);
    if (Syllable % HANGUL_TAILS)
        Count += MapJamo(HangulTails[Syllable % HANGUL_TAILS], Output + Count);
    return Count;
}

static WCHAR MapChinese(WCHAR Character, DWORD Flag, const WCHAR (*Exceptions)[2], SIZE_T Count)
{
    SIZE_T Low = 0, High = Count, Middle;
    WCHAR Mapped = Character;

    while (Low < High)
    {
        Middle = (Low + High) / 2;
        if (Exceptions[Middle][0] == Character)
            return Exceptions[Middle][1];
        if (Exceptions[Middle][0] < Character)
            Low = Middle + 1;
        else
            High = Middle;
    }
    if (!LCMapStringEx(L"zh-CN", Flag, &Character, 1, &Mapped, 1, NULL, NULL, 0))
        return Character;
    return Mapped;
}

static DWORD MapIndic(
    const ELS_MAP *Maps,
    SIZE_T Count,
    const ELS_MAP *NuktaMaps,
    SIZE_T NuktaCount,
    WCHAR Nukta,
    LPCWSTR Text,
    DWORD Length,
    WCHAR *Output,
    DWORD *Used)
{
    const ELS_MAP *Map;

    if (Nukta && Length > 1 && Text[1] == Nukta)
    {
        Map = FindMap(NuktaMaps, NuktaCount, Text[0]);
        if (Map)
        {
            *Used = 2;
            return CopyMap(Map, Text[0], Output);
        }
    }
    return CopyMap(FindMap(Maps, Count, Text[0]), Text[0], Output);
}

HRESULT ElsTransliterate(ELS_SERVICE Service, LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag)
{
    const DWORD Last = Length - 1;
    WCHAR *Output;
    DWORD Count = 0, Position, Used;

    if (Length - Index > MAXDWORD / (LONGEST_MAPPING * sizeof(WCHAR)))
        return E_OUTOFMEMORY;
    Output = ElsAllocate((SIZE_T)(Length - Index) * LONGEST_MAPPING * sizeof(WCHAR));
    if (!Output)
        return E_OUTOFMEMORY;

    for (Position = Index; Position < Length; Position += Used)
    {
        const WCHAR Character = Text[Position];

        Used = 1;
        switch (Service)
        {
            case ElsSimplifiedToTraditional:
                Output[Count++] = MapChinese(Character, LCMAP_TRADITIONAL_CHINESE,
                                             TraditionalExceptions, ARRAYSIZE(TraditionalExceptions));
                break;
            case ElsTraditionalToSimplified:
                Output[Count++] = MapChinese(Character, LCMAP_SIMPLIFIED_CHINESE,
                                             SimplifiedExceptions, ARRAYSIZE(SimplifiedExceptions));
                break;
            case ElsCyrillicToLatin:
                Count += CopyMap(FindMap(CyrillicMap, ARRAYSIZE(CyrillicMap), Character), Character, Output + Count);
                break;
            case ElsHangulDecomposition:
                Count += DecomposeHangul(Character, Output + Count);
                break;
            case ElsDevanagariToLatin:
                Count += MapIndic(DevanagariMap, ARRAYSIZE(DevanagariMap),
                                  DevanagariNuktaMap, ARRAYSIZE(DevanagariNuktaMap), DEVANAGARI_NUKTA,
                                  Text + Position, Length - Position, Output + Count, &Used);
                break;
            case ElsBengaliToLatin:
                Count += MapIndic(BengaliMap, ARRAYSIZE(BengaliMap),
                                  BengaliNuktaMap, ARRAYSIZE(BengaliNuktaMap), BENGALI_NUKTA,
                                  Text + Position, Length - Position, Output + Count, &Used);
                break;
            default:
                Count += MapIndic(MalayalamMap, ARRAYSIZE(MalayalamMap), NULL, 0, 0,
                                  Text + Position, Length - Position, Output + Count, &Used);
                break;
        }
    }

    return ElsSetSingleRange(Bag, Index, Last, Output, Count * sizeof(WCHAR));
}
