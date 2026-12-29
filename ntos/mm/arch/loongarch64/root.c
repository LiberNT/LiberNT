/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Share the pinned kernel directories with a new process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mienv.h>
#include "archdef.h"

VOID
MiArchInitializeProcessRoot(ULONG64 SystemRootFrame, ULONG64 ProcessRootFrame)
{
    const ULONG First = (MI_LA_KERNEL_BASE >> MI_ARCH_L3_SHIFT) & MI_LA_INDEX_MASK;
    PMI_PTE System, Process;
    ULONG Index;

    MI_ASSERT(SystemRootFrame != 0);
    MI_ASSERT(ProcessRootFrame != 0);
    MI_ASSERT(SystemRootFrame != ProcessRootFrame);
    System = MiArchMapFrame(SystemRootFrame);
    Process = MiArchMapFrame(ProcessRootFrame);
    MI_ASSERT(System != NULL);
    MI_ASSERT(Process != NULL);
    for (Index = First; Index <= MI_LA_INDEX_MASK; ++Index)
    {
        MI_PTE Entry = MiArchPteRead(&System[Index]);

        MI_ASSERT(MiArchPteRead(&Process[Index]) == 0);
        MI_ASSERT(!Entry || MiArchPteIsValid(Entry));
        MI_ASSERT(!MiArchPteIsUser(Entry));
        MiArchPteWrite(&Process[Index], Entry);
    }

    MiArchUnmapFrame(Process);
    MiArchUnmapFrame(System);
}
