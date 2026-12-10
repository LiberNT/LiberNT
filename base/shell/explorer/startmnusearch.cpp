/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start menu search matching and usage ranking
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "startmnusearch.h"

#include <winbase.h>
#include <winnls.h>
#include <shlwapi.h>
#include <stdlib.h>
#include <wctype.h>

#define SM2_SEARCH_RANK_MAX_USE ((LONG_MAX - 1) / 2)

static BOOL
SM2SearchIsWordSeparator(WCHAR ch)
{
    return wcschr(L" \t.,$&[]{}();|", ch) != NULL;
}

static BOOL
SM2SearchIsQuerySpace(WCHAR ch)
{
    return iswspace(ch) != 0;
}

UINT
SM2SearchMatchText(PCWSTR Query, PCWSTR Text)
{
    BOOL HaveToken = FALSE;

    if (!Query || !Text || !*Text)
        return SM2_SEARCH_MATCH_NONE;

    while (*Query)
    {
        PCWSTR Token;
        SIZE_T TokenLength;
        PCWSTR Word;
        BOOL Found = FALSE;

        while (*Query && SM2SearchIsQuerySpace(*Query))
            Query++;
        if (!*Query)
            break;

        Token = Query;
        while (*Query && !SM2SearchIsQuerySpace(*Query))
            Query++;
        TokenLength = Query - Token;
        if (!TokenLength || TokenLength > INT_MAX)
            return SM2_SEARCH_MATCH_NONE;
        HaveToken = TRUE;

        for (Word = Text; *Word;)
        {
            while (*Word && SM2SearchIsWordSeparator(*Word))
                Word++;
            if (!*Word)
                break;

            if (FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,
                                FIND_STARTSWITH | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC,
                                Word, -1, Token, (INT)TokenLength,
                                NULL, NULL, NULL, 0) >= 0)
            {
                Found = TRUE;
                break;
            }

            while (*Word && !SM2SearchIsWordSeparator(*Word))
                Word++;
        }

        if (!Found)
            return SM2_SEARCH_MATCH_NONE;
    }

    return HaveToken ? SM2_SEARCH_MATCH_NAME : SM2_SEARCH_MATCH_NONE;
}

UINT
SM2SearchMatchItem(PCWSTR Query, PCWSTR Name, PCWSTR Keywords)
{
    if (SM2SearchMatchText(Query, Name))
        return SM2_SEARCH_MATCH_NAME;
    if (SM2SearchMatchText(Query, Keywords))
        return SM2_SEARCH_MATCH_KEYWORDS;
    return SM2_SEARCH_MATCH_NONE;
}

ULONG
SM2SearchHashName(PCWSTR Name)
{
    ULONG Hash = 2166136261U;
    SIZE_T Length;
    SIZE_T Bytes;
    PWSTR Upper;
    const UCHAR *Data;
    SIZE_T i;

    if (!Name)
        return 0;

    Length = lstrlenW(Name);
    Upper = (PWSTR)HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
    if (!Upper)
        return 0;
    CopyMemory(Upper, Name, (Length + 1) * sizeof(WCHAR));
    CharUpperW(Upper);

    Bytes = Length * sizeof(WCHAR);
    Data = (const UCHAR *)Upper;
    for (i = 0; i < Bytes; i++)
        Hash = (Hash ^ Data[i]) * 16777619U;

    HeapFree(GetProcessHeap(), 0, Upper);
    return Hash;
}

static int
SM2SearchCompareCandidate(const SM2SEARCHRESULT *Left, const SM2SEARCHRESULT *Right)
{
    int NameCompare;

    if (Left->Category != Right->Category)
        return Left->Category < Right->Category ? -1 : 1;
    if (Left->Rank != Right->Rank)
        return Left->Rank > Right->Rank ? -1 : 1;
    NameCompare = lstrcmpiW(Left->Name, Right->Name);
    if (NameCompare)
        return NameCompare;
    if (Left->Index != Right->Index)
        return Left->Index < Right->Index ? -1 : 1;
    return 0;
}

static ULONG
SM2SearchPackRank(ULONG UsageRank, UINT Match)
{
    ULONG Packed = UsageRank > SM2_SEARCH_RANK_MAX_USE ? SM2_SEARCH_RANK_MAX_USE : UsageRank;

    Packed *= 2;
    if (Match == SM2_SEARCH_MATCH_NAME)
        Packed++;
    return Packed;
}

SIZE_T
SM2SearchBuildRankedResults(PCWSTR Query,
                            const SM2SEARCHCORPUSITEM *Items,
                            SIZE_T ItemCount,
                            SM2SEARCHRESULT *Results,
                            SIZE_T ResultCapacity)
{
    SIZE_T Count = 0;
    SIZE_T i;

    if (!Items || !Results || !ResultCapacity)
        return 0;

    for (i = 0; i < ItemCount; i++)
    {
        SM2SEARCHRESULT Candidate;
        SIZE_T Pos;

        UINT Match = SM2SearchMatchItem(Query, Items[i].Name, Items[i].Keywords);
        if (Match == SM2_SEARCH_MATCH_NONE)
            continue;

        Candidate.Index = i;
        Candidate.Rank = SM2SearchPackRank(Items[i].UsageRank, Match);
        Candidate.Category = Items[i].Category;
        Candidate.Name = Items[i].Name;

        for (Pos = 0; Pos < Count; Pos++)
        {
            if (SM2SearchCompareCandidate(&Candidate, &Results[Pos]) < 0)
                break;
        }
        if (Pos == ResultCapacity)
            continue;
        if (Count < ResultCapacity)
            Count++;
        if (Pos + 1 < Count)
            MoveMemory(&Results[Pos + 1], &Results[Pos], (Count - Pos - 1) * sizeof(Results[0]));
        Results[Pos] = Candidate;
    }

    return Count;
}

static int __cdecl
SM2SearchCompareRankEntries(const void *Left, const void *Right)
{
    const SM2SEARCHRANKENTRY *LeftEntry = (const SM2SEARCHRANKENTRY *)Left;
    const SM2SEARCHRANKENTRY *RightEntry = (const SM2SEARCHRANKENTRY *)Right;

    if (LeftEntry->Hash == RightEntry->Hash)
        return 0;
    return LeftEntry->Hash < RightEntry->Hash ? -1 : 1;
}

VOID
SM2SearchRankInitialize(SM2SEARCHRANKS *Ranks)
{
    if (!Ranks)
        return;
    ZeroMemory(Ranks, sizeof(*Ranks));
    Ranks->Entries[0].Hash = SM2_SEARCH_RANK_MAGIC;
    Ranks->Entries[0].Rank = SM2_SEARCH_RANK_LIST_VERSION;
    Ranks->Count = 1;
}

BOOL
SM2SearchRankLoad(SM2SEARCHRANKS *Ranks, HKEY Root, PCWSTR KeyPath)
{
    HKEY Key;
    DWORD Type = 0;
    DWORD Size = sizeof(Ranks->Entries);
    LONG Error;
    SIZE_T Count;
    BOOL Valid = FALSE;

    if (!Ranks || !KeyPath)
        return FALSE;
    SM2SearchRankInitialize(Ranks);

    Error = RegOpenKeyExW(Root, KeyPath, 0, KEY_READ, &Key);
    if (Error != ERROR_SUCCESS)
        return FALSE;

    Error = RegQueryValueExW(Key, L"ItemRanks", NULL, &Type,
                             (LPBYTE)Ranks->Entries, &Size);
    RegCloseKey(Key);
    if (Error != ERROR_SUCCESS || Type != REG_BINARY ||
        !Size || Size > sizeof(Ranks->Entries) ||
        Size % sizeof(SM2SEARCHRANKENTRY))
    {
        SM2SearchRankInitialize(Ranks);
        return FALSE;
    }

    Count = Size / sizeof(SM2SEARCHRANKENTRY);
    if (!Count || Ranks->Entries[0].Hash != SM2_SEARCH_RANK_MAGIC ||
        Ranks->Entries[0].Rank != SM2_SEARCH_RANK_LIST_VERSION)
    {
        SM2SearchRankInitialize(Ranks);
        return FALSE;
    }

    Ranks->Count = Count;
    if (Count > 1)
    {
        qsort(Ranks->Entries + 1, Count - 1, sizeof(SM2SEARCHRANKENTRY),
              SM2SearchCompareRankEntries);
        Valid = TRUE;
    }
    return Valid;
}

BOOL
SM2SearchRankSave(const SM2SEARCHRANKS *Ranks, HKEY Root, PCWSTR KeyPath)
{
    HKEY Key;
    LONG Error;
    DWORD Size;

    if (!Ranks || !KeyPath || !Ranks->Count || Ranks->Count > SM2_SEARCH_RANK_LIST_SIZE)
        return FALSE;

    Error = RegCreateKeyExW(Root, KeyPath, 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Size = (DWORD)(Ranks->Count * sizeof(SM2SEARCHRANKENTRY));
    Error = RegSetValueExW(Key, L"ItemRanks", 0, REG_BINARY,
                           (const BYTE *)Ranks->Entries, Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

static SIZE_T
SM2SearchRankFind(const SM2SEARCHRANKS *Ranks, ULONG Hash, BOOL *Found)
{
    SIZE_T First = 1;
    SIZE_T Last = Ranks->Count;

    while (First < Last)
    {
        SIZE_T Middle = First + (Last - First) / 2;
        if (Ranks->Entries[Middle].Hash < Hash)
            First = Middle + 1;
        else
            Last = Middle;
    }

    *Found = First < Ranks->Count && Ranks->Entries[First].Hash == Hash;
    return First;
}

ULONG
SM2SearchRankLookup(const SM2SEARCHRANKS *Ranks, ULONG Hash)
{
    SIZE_T Pos;
    BOOL Found;

    if (!Ranks || !Hash || Ranks->Count <= 1)
        return 0;
    Pos = SM2SearchRankFind(Ranks, Hash, &Found);
    return Found ? (ULONG)Ranks->Entries[Pos].Rank : 0;
}

VOID
SM2SearchRankAddTimed(SM2SEARCHRANKS *Ranks, ULONG Hash, ULONG LastTime)
{
    SIZE_T Pos;
    BOOL Found;

    if (!Ranks || !Hash)
        return;
    if (!Ranks->Count)
        SM2SearchRankInitialize(Ranks);

    Pos = SM2SearchRankFind(Ranks, Hash, &Found);
    if (Found)
    {
        if (Ranks->Entries[Pos].Rank < SM2_SEARCH_RANK_MAX_USE)
            Ranks->Entries[Pos].Rank++;
        Ranks->Entries[Pos].LastTime = (LONG)LastTime;
        return;
    }

    if (Ranks->Count == SM2_SEARCH_RANK_LIST_SIZE)
    {
        SIZE_T Oldest = 1;
        SIZE_T i;

        for (i = 2; i < Ranks->Count; i++)
        {
            if (Ranks->Entries[i].LastTime < Ranks->Entries[Oldest].LastTime)
                Oldest = i;
        }
        if (Oldest + 1 < Ranks->Count)
        {
            MoveMemory(&Ranks->Entries[Oldest], &Ranks->Entries[Oldest + 1],
                       (Ranks->Count - Oldest - 1) * sizeof(SM2SEARCHRANKENTRY));
        }
        Ranks->Count--;
        Pos = SM2SearchRankFind(Ranks, Hash, &Found);
    }

    if (Ranks->Count >= SM2_SEARCH_RANK_LIST_SIZE)
        return;
    if (Pos < Ranks->Count)
    {
        MoveMemory(&Ranks->Entries[Pos + 1], &Ranks->Entries[Pos],
                   (Ranks->Count - Pos) * sizeof(SM2SEARCHRANKENTRY));
    }
    Ranks->Entries[Pos].Hash = Hash;
    Ranks->Entries[Pos].Rank = 1;
    Ranks->Entries[Pos].LastTime = (LONG)LastTime;
    Ranks->Count++;
}

VOID
SM2SearchRankAdd(SM2SEARCHRANKS *Ranks, ULONG Hash)
{
    FILETIME Time;

    GetSystemTimeAsFileTime(&Time);
    SM2SearchRankAddTimed(Ranks, Hash, Time.dwHighDateTime);
}
