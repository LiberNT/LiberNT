/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Publish a reserved bootstrap shared-page mapping
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "shared.h"

static int BuffersValid(const AlphaSharedDataPlan *Plan)
{
    uint64_t *Pages[4];
    unsigned Index, Other;
    if (!Plan || !Plan->MiddleEntry || !Plan->LeafEntry || !Plan->DataEntry)
        return 0;
    Pages[0] = Plan->Root;
    Pages[1] = Plan->Middle;
    Pages[2] = Plan->Leaf;
    Pages[3] = Plan->Data;
    for (Index = 0; Index < 4; ++Index)
    {
        if (!Pages[Index] || ((uintptr_t)Pages[Index] & 8191)) return 0;
        for (Other = 0; Other < Index; ++Other)
            if (Pages[Index] == Pages[Other]) return 0;
    }
    Index = (unsigned)((ALPHA_SHARED_DATA_VA >> 33) & 1023);
    if (__atomic_load_n(Plan->Root + Index, __ATOMIC_SEQ_CST)) return 0;
    return 1;
}

int AlphaSharedDataPublish(const AlphaSharedDataPlan *Plan)
{
    uint64_t *Pages[3];
    unsigned Other, Word;
    if (!BuffersValid(Plan)) return 0;
    Pages[0] = Plan->Middle;
    Pages[1] = Plan->Leaf;
    Pages[2] = Plan->Data;
    for (Other = 0; Other < 3; ++Other)
        for (Word = 0; Word < 1024; ++Word)
            if (Pages[Other][Word]) return 0;
    __atomic_store_n(Plan->Leaf, Plan->DataEntry, __ATOMIC_SEQ_CST);
    __atomic_store_n(Plan->Middle, Plan->LeafEntry, __ATOMIC_SEQ_CST);
    __atomic_store_n(Plan->Root + ((ALPHA_SHARED_DATA_VA >> 33) & 1023), Plan->MiddleEntry, __ATOMIC_SEQ_CST);
    return 1;
}

int AlphaSharedDataInitialize(const AlphaSharedDataPlan *Plan)
{
    AlphaSharedDataPlan Copy;
    uint64_t *Pages[3];
    unsigned Page, Word;
    if (!Plan) return 0;
    Copy = *Plan;
    if (!BuffersValid(&Copy)) return 0;
    Pages[0] = Copy.Middle; Pages[1] = Copy.Leaf; Pages[2] = Copy.Data;
    for (Page = 0; Page < 3; ++Page)
        for (Word = 0; Word < 1024; ++Word)
            Pages[Page][Word] = 0;
    return AlphaSharedDataPublish(&Copy);
}
