/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Validate user address ranges and fault returns during bootstrap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOLEAN
MiLaCanRetryUserFault(ULONG Reason, MI_PTE Pte)
{
    if (!MiArchPteIsUser(Pte) || !MiArchPteIsAccessed(Pte))
        return FALSE;
    switch (Reason)
    {
        case 1:
            return TRUE;
        case 2:
        case 4:
            return MiArchPteIsHardwareWritable(Pte) || (Reason == 2 && MiArchPteIsCopyOnWrite(Pte));
        case 3:
            return MiArchPteIsExecutable(Pte, TRUE);
        default:
            return FALSE;
    }
}

static inline BOOLEAN
MiLaPlanBootRange(PMI_VAD_ROOT Tree, PMI_VAD_NODE Node, ULONG64 Base, ULONG64 Bytes)
{
    ULONG64 First = Base >> PAGE_SHIFT;
    ULONG64 Count = Bytes >> PAGE_SHIFT;

    ASSERT(Tree != NULL);
    ASSERT(Node != NULL);
    if (!Count || ((Base | Bytes) & (PAGE_SIZE - 1)) ||
        First < Tree->LowestVpn || First > Tree->HighestVpn || Count - 1 > Tree->HighestVpn - First)
    {
        return FALSE;
    }

    Node->StartingVpn = First;
    Node->EndingVpn = First + Count - 1;
    return MiVadFindOverlap(Tree, First, Node->EndingVpn) == NULL;
}

static inline BOOLEAN
MiLaPlanBootStack(PMI_VAD_ROOT Tree,
                  PMI_VAD_NODE Node,
                  ULONG64 Reserve,
                  ULONG64 Commit,
                  ULONG64 Granularity)
{
    ULONG64 Vpn;

    ASSERT(Tree != NULL);
    ASSERT(Node != NULL);
    if (!Commit || Commit > Reserve || ((Commit | Reserve) & (PAGE_SIZE - 1)) ||
        Granularity < PAGE_SIZE || (Granularity & (Granularity - 1)) ||
        !MiVadFindEmptyRangeTopDown(Tree, Reserve >> PAGE_SHIFT, Granularity >> PAGE_SHIFT, &Vpn))
    {
        return FALSE;
    }

    return MiLaPlanBootRange(Tree, Node, Vpn << PAGE_SHIFT, Reserve);
}
