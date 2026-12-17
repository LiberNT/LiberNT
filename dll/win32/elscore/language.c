/*
 * PROJECT:     LiberNT Extended Linguistic Services
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Language detection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "elscore_private.h"
#include <stdlib.h>
#include "wordtable.h"

#define LONGEST_WORD 16

typedef struct _ELS_HIT
{
    LPCWSTR Language;
    DWORD Count;
} ELS_HIT;

/* Languages that are the only common user of a script */
static const struct
{
    WCHAR Script[5];
    LPCWSTR Language;
} ScriptLanguages[] =
{
    { L"Arab", L"ar" }, { L"Armn", L"hy" }, { L"Beng", L"bn" }, { L"Deva", L"hi" }, { L"Ethi", L"am" },
    { L"Geor", L"ka" }, { L"Grek", L"el" }, { L"Gujr", L"gu" }, { L"Guru", L"pa" }, { L"Hang", L"ko" },
    { L"Hebr", L"he" }, { L"Khmr", L"km" }, { L"Knda", L"kn" }, { L"Laoo", L"lo" }, { L"Mlym", L"ml" },
    { L"Mong", L"mn" }, { L"Mymr", L"my" }, { L"Orya", L"or" }, { L"Sinh", L"si" }, { L"Taml", L"ta" },
    { L"Telu", L"te" }, { L"Thai", L"th" }, { L"Tibt", L"bo" }
};

#define HIT_JAPANESE    (ARRAYSIZE(WordLanguages) + ARRAYSIZE(ScriptLanguages))
#define HIT_SIMPLIFIED  (HIT_JAPANESE + 1)
#define HIT_TRADITIONAL (HIT_JAPANESE + 2)
#define HIT_CHINESE     (HIT_JAPANESE + 3)
#define HIT_COUNT       (HIT_JAPANESE + 4)

static ULONGLONG FindWord(LPCWSTR Word)
{
    SIZE_T Low = 0, High = ARRAYSIZE(CommonWords), Middle;
    int Order;

    while (Low < High)
    {
        Middle = (Low + High) / 2;
        Order = CompareStringOrdinal(CommonWords[Middle].Word, -1, Word, -1, FALSE);
        if (Order == CSTR_EQUAL)
            return CommonWords[Middle].Languages;
        if (Order == CSTR_LESS_THAN)
            Low = Middle + 1;
        else
            High = Middle;
    }
    return 0;
}

static void CountWord(LPCWSTR Text, DWORD Length, ELS_HIT *Hits)
{
    WCHAR Word[LONGEST_WORD + 1];
    ULONGLONG Languages;
    LPCWSTR Script;
    DWORD i, Used;

    Script = ElsGetScript(Text, Length, &Used);
    for (i = 0; i < ARRAYSIZE(ScriptLanguages); i++)
    {
        if (!lstrcmpW(Script, ScriptLanguages[i].Script))
        {
            Hits[ARRAYSIZE(WordLanguages) + i].Count++;
            return;
        }
    }

    if (Length < 2 || Length > LONGEST_WORD)
        return;
    if (!LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, Text, Length, Word, LONGEST_WORD, NULL, NULL, 0))
        return;
    Word[Length] = 0;

    Languages = FindWord(Word);
    for (i = 0; i < ARRAYSIZE(WordLanguages); i++)
    {
        if (Languages & (1ULL << i))
            Hits[i].Count++;
    }
}

static BOOL IsMapped(WCHAR Character, DWORD Flag)
{
    WCHAR Mapped = Character;

    return LCMapStringEx(L"zh-CN", Flag, &Character, 1, &Mapped, 1, NULL, NULL, 0) && Mapped != Character;
}

static int __cdecl CompareHits(const void *Left, const void *Right)
{
    const ELS_HIT *First = Left, *Second = Right;

    if (First->Count != Second->Count)
        return First->Count < Second->Count ? 1 : -1;
    return CompareStringOrdinal(First->Language, -1, Second->Language, -1, FALSE) - CSTR_EQUAL;
}

static void CountText(LPCWSTR Text, DWORD Length, DWORD Index, ELS_HIT *Hits)
{
    DWORD Position, Start = Index, Used, Han = 0, Kana = 0, Simplified = 0, Traditional = 0;
    LPCWSTR Script;
    BOOL Letter;

    for (Position = Index; Position <= Length; Position += Used)
    {
        Used = 1;
        Letter = FALSE;
        if (Position < Length)
        {
            Script = ElsGetScript(Text + Position, Length - Position, &Used);
            if (!lstrcmpW(Script, L"Hani"))
            {
                Han++;
                Simplified += IsMapped(Text[Position], LCMAP_TRADITIONAL_CHINESE);
                Traditional += IsMapped(Text[Position], LCMAP_SIMPLIFIED_CHINESE);
            }
            else if (!lstrcmpW(Script, L"Hira") || !lstrcmpW(Script, L"Kana"))
            {
                Kana++;
            }
            else
            {
                Letter = *Script != 0;
            }
        }
        if (!Letter)
        {
            if (Position > Start)
                CountWord(Text + Start, Position - Start, Hits);
            Start = Position + Used;
        }
    }

    if (Kana)
    {
        Hits[HIT_JAPANESE].Count = Kana;
    }
    else if (Han)
    {
        Hits[Traditional > Simplified ? HIT_TRADITIONAL : HIT_SIMPLIFIED].Count = Han;
        Hits[HIT_CHINESE].Count = Han;
    }
}

/* FIXME: the word lists are short, Windows reports more related languages */
HRESULT ElsDetectLanguage(LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag)
{
    ELS_HIT Hits[HIT_COUNT];
    DWORD Count = 0, Characters = 1, i;
    DWORD *Counts;
    WCHAR *Names, *Name;
    SIZE_T Offset;
    HRESULT Result;

    ZeroMemory(Hits, sizeof(Hits));
    for (i = 0; i < ARRAYSIZE(WordLanguages); i++)
        Hits[i].Language = WordLanguages[i];
    for (i = 0; i < ARRAYSIZE(ScriptLanguages); i++)
        Hits[ARRAYSIZE(WordLanguages) + i].Language = ScriptLanguages[i].Language;
    Hits[HIT_JAPANESE].Language = L"ja";
    Hits[HIT_SIMPLIFIED].Language = L"zh-Hans";
    Hits[HIT_TRADITIONAL].Language = L"zh-Hant";
    Hits[HIT_CHINESE].Language = L"zh";
    CountText(Text, Length, Index, Hits);

    for (i = 0; i < HIT_COUNT; i++)
    {
        if (Hits[i].Count)
        {
            Characters += lstrlenW(Hits[i].Language) + 1;
            Hits[Count++] = Hits[i];
        }
    }
    qsort(Hits, Count, sizeof(Hits[0]), CompareHits);
    if (Count == 2 && Hits[0].Count == Hits[1].Count && !lstrcmpW(Hits[0].Language, L"zh"))
    {
        Hits[0].Language = Hits[1].Language;
        Hits[1].Language = L"zh";
    }

    Offset = (Characters * sizeof(WCHAR) + sizeof(*Counts) - 1) & ~(sizeof(*Counts) - 1);
    Names = ElsAllocate(Offset + Count * sizeof(*Counts));
    if (!Names)
        return E_OUTOFMEMORY;
    Counts = (DWORD *)((BYTE *)Names + Offset);

    Name = Names;
    for (i = 0; i < Count; i++)
    {
        lstrcpyW(Name, Hits[i].Language);
        Name += lstrlenW(Name) + 1;
        Counts[i] = Hits[i].Count;
    }

    Result = ElsSetSingleRange(Bag, Index, Length - 1, Names, Characters * sizeof(WCHAR));
    if (SUCCEEDED(Result) && Count)
    {
        Bag->pServiceData = Counts;
        Bag->dwServiceDataSize = Count * sizeof(*Counts);
    }
    return Result;
}
