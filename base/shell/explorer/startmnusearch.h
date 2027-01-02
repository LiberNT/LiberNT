/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start menu search matching and usage ranking
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#pragma once

#include <windef.h>
#include <winreg.h>

#define SM2_SEARCH_MATCH_NONE     0
#define SM2_SEARCH_MATCH_KEYWORDS 1
#define SM2_SEARCH_MATCH_NAME     2

#define SM2_SEARCH_CATEGORY_PROGRAM 0
#define SM2_SEARCH_CATEGORY_SETTING 1

#define SM2_SEARCH_RANK_LIST_SIZE    256
#define SM2_SEARCH_RANK_LIST_VERSION 1
#define SM2_SEARCH_RANK_MAGIC        0x53544e4c
#define SM2_KEY                       L"Software\\ReactOS\\StartMenu2"

typedef struct _SM2SEARCHRANKENTRY
{
    ULONG Hash;
    LONG Rank;
    LONG LastTime;
} SM2SEARCHRANKENTRY;

typedef struct _SM2SEARCHRANKS
{
    SM2SEARCHRANKENTRY Entries[SM2_SEARCH_RANK_LIST_SIZE];
    SIZE_T Count;
} SM2SEARCHRANKS;

typedef struct _SM2SEARCHCORPUSITEM
{
    PCWSTR Name;
    PCWSTR Keywords;
    ULONG UsageRank;
    UINT Category;
} SM2SEARCHCORPUSITEM;

typedef struct _SM2SEARCHRESULT
{
    SIZE_T Index;
    ULONG Rank;
    UINT Category;
    PCWSTR Name;
} SM2SEARCHRESULT;

#ifdef __cplusplus
extern "C" {
#endif

UINT SM2SearchMatchText(PCWSTR Query, PCWSTR Text);
UINT SM2SearchMatchItem(PCWSTR Query, PCWSTR Name, PCWSTR Keywords);
ULONG SM2SearchHashName(PCWSTR Name);
SIZE_T SM2SearchBuildRankedResults(PCWSTR Query,
                                   const SM2SEARCHCORPUSITEM *Items,
                                   SIZE_T ItemCount,
                                   SM2SEARCHRESULT *Results,
                                   SIZE_T ResultCapacity);

VOID SM2SearchRankInitialize(SM2SEARCHRANKS *Ranks);
BOOL SM2SearchRankLoad(SM2SEARCHRANKS *Ranks, HKEY Root, PCWSTR KeyPath);
BOOL SM2SearchRankSave(const SM2SEARCHRANKS *Ranks, HKEY Root, PCWSTR KeyPath);
ULONG SM2SearchRankLookup(const SM2SEARCHRANKS *Ranks, ULONG Hash);
VOID SM2SearchRankAddTimed(SM2SEARCHRANKS *Ranks, ULONG Hash, ULONG LastTime);
VOID SM2SearchRankAdd(SM2SEARCHRANKS *Ranks, ULONG Hash);

#ifdef __cplusplus
}
#endif
