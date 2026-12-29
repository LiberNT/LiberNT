/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise user and session address space isolation on the LoongArch64 boot CPU
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/miproc.h>
#include <mm/pool/include/poolenv.h>
#include <mm/pool/include/poolheap.h>

typedef struct _KI_SESSION_PROBE
{
    MI_PROCESS Process;
    MI_ADDRESS_SPACE Session;
    ULONG64 UserFrame;
    ULONG64 SessionFrame;
    BOOLEAN Created;
    BOOLEAN Linked;
} KI_SESSION_PROBE;

static BOOLEAN
KiMapSessionProbePage(PMI_ADDRESS_SPACE Space, PULONG64 Physical)
{
    ULONG64 Address = Space->LowestVa, Size = PAGE_SIZE;
    BOOLEAN User = !Space->IsSystem;
    MI_PTE Pte;

    ASSERT(Space->IsSession == Space->IsSystem);
    if (!NT_SUCCESS(MiAllocateVirtualMemory(Space, &Address, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE)) ||
        Address != Space->LowestVa || Size != PAGE_SIZE ||
        !NT_SUCCESS(MiFault(Space, Address, MiFaultWrite, User)) ||
        !MiPtTranslate(Space, Address, Physical, &Pte))
    {
        return FALSE;
    }

    ASSERT(*Physical != 0);
    ASSERT(!(*Physical & (PAGE_SIZE - 1)));
    return MiArchPteIsUser(Pte) == User && MiArchPteIsHardwareWritable(Pte) && !MiArchPteIsExecutable(Pte, User);
}

static BOOLEAN
KiCreateSessionProbe(KI_SESSION_PROBE *Probe, PMI_SYSTEM System, ULONG64 Shared)
{
    PMI_ADDRESS_SPACE Space = &Probe->Process.Space;
    ULONG64 Physical;
    MI_PTE Pte;

    ASSERT(!Probe->Created);
    ASSERT(!Probe->Linked);
    if (!NT_SUCCESS(MiProcessCreate(System, MiLaBootProcessManager(), TRUE, &Probe->Process)))
        return FALSE;
    Probe->Created = TRUE;
    if (!NT_SUCCESS(MiSessionSpaceCreate(System, &Probe->Session)))
        return FALSE;

    if (!KiMapSessionProbePage(Space, &Probe->UserFrame) ||
        !KiMapSessionProbePage(&Probe->Session, &Probe->SessionFrame) ||
        !NT_SUCCESS(MiFault(Space, MI_SHARED_USER_DATA_VA, MiFaultRead, TRUE)) ||
        !MiPtTranslate(Space, MI_SHARED_USER_DATA_VA, &Physical, &Pte) || Physical != Shared ||
        MiArchPteIsWritable(Pte) || !MiArchPteIsUser(Pte) || MiArchPteIsExecutable(Pte, TRUE) ||
        MiPtTranslate(Space, System->SessionStart, &Physical, NULL))
    {
        return FALSE;
    }

    MiSessionSpaceLink(&Probe->Session, Space, TRUE);
    Probe->Linked = TRUE;
    return MiPtTranslate(Space, System->SessionStart, &Physical, &Pte) && Physical == Probe->SessionFrame &&
           !MiArchPteIsUser(Pte) && !MiPtCheck(Space) && !MiPtCheck(&Probe->Session);
}

static BOOLEAN
KiDeleteSessionProbe(KI_SESSION_PROBE *Probe)
{
    PMI_ADDRESS_SPACE Space = &Probe->Process.Space;
    ULONG64 Physical;
    BOOLEAN Released = TRUE;

    ASSERT(MiLaBootProcess() != &Probe->Process);
    if (Probe->Linked)
    {
        MiSessionSpaceLink(&Probe->Session, Space, FALSE);
        Probe->Linked = FALSE;
        Released = !MiPtTranslate(Space, Space->System->SessionStart, &Physical, NULL);
    }
    if (Probe->Session.RootFrame)
        MiSessionSpaceDestroy(&Probe->Session);
    if (Probe->Created)
    {
        MiProcessDelete(MiLaBootProcessManager(), &Probe->Process);
        Probe->Created = FALSE;
    }
    return Released && !Space->RootFrame && !Probe->Session.RootFrame;
}

BOOLEAN
KiTestSessionMappings(VOID)
{
    static KI_SESSION_PROBE Probes[2];
    PMI_PROCESS Original = MiLaBootProcess();
    PMI_SYSTEM System = Original->Space.System;
    PMI_PROCESS_MANAGER Manager = MiLaBootProcessManager();
    ULONG64 Available = MiPfnAvailablePages(&System->Pfn);
    LONG64 Committed = System->CommittedPages;
    volatile ULONG64 *User = (PVOID)Original->Space.LowestVa;
    volatile ULONG64 *Session = (PVOID)System->SessionStart;
    const volatile KUSER_SHARED_DATA *Data = (PVOID)MI_SHARED_USER_DATA_VA;
    ULONG64 Shared, Physical, Low, High;
    ULONG Index;
    BOOLEAN Passed = FALSE;
    POOL_HEAP_STATISTICS Before, After;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Manager->ProcessCount == 1);
    PoolHeapQueryStatistics(MiLaBootPool(), &Before);
    ASSERT(Before.BytesInUse > 0);
    ASSERT(!Before.Failures);
    if (!MiPtTranslate(&Original->Space, MI_SHARED_USER_DATA_VA, &Shared, NULL) ||
        MiPtTranslate(&Original->Space, System->SessionStart, &Physical, NULL))
    {
        return FALSE;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Probes); ++Index)
    {
        if (!KiCreateSessionProbe(&Probes[Index], System, Shared))
            goto Cleanup;
    }
    ASSERT(Manager->ProcessCount == 3);
    ASSERT(Probes[0].UserFrame != Probes[1].UserFrame);
    ASSERT(Probes[0].SessionFrame != Probes[1].SessionFrame);
    ASSERT(System->Pfn.Pfn[Shared >> PAGE_SHIFT].ShareCount == 4);
    for (Index = 0; Index < 4; ++Index)
    {
        KI_SESSION_PROBE *Probe = &Probes[Index % RTL_NUMBER_OF(Probes)];

        if (!MiLaSwitchBootProcess(&Probe->Process))
            goto Cleanup;
        ASSERT(MiLaBootProcess() == &Probe->Process);
        if (MiArchBootRootFrame() != Probe->Process.Space.RootFrame ||
            Data->NtBuildNumber != MiLaBootSharedData->NtBuildNumber)
        {
            goto Cleanup;
        }

        if (Index < RTL_NUMBER_OF(Probes))
        {
            if (*User || *Session)
                goto Cleanup;
            *User = Probe->UserFrame;
            *Session = Probe->SessionFrame;
        }
        if (*User != Probe->UserFrame || *Session != Probe->SessionFrame)
            goto Cleanup;
    }

    DbgPrint("LA64 session switch first=0x%016I64X second=0x%016I64X userva=0x%016I64X sessionva=0x%016I64X switches=0x%016I64X\r\n",
             (ULONG64)Probes[0].Process.Space.RootFrame << PAGE_SHIFT,
             (ULONG64)Probes[1].Process.Space.RootFrame << PAGE_SHIFT,
             (ULONG64)User,
             (ULONG64)Session,
             (ULONG64)Index);
    Passed = TRUE;

Cleanup:
    if (!MiLaSwitchBootProcess(Original))
        return FALSE;
    for (Index = 0; Index < RTL_NUMBER_OF(Probes); ++Index)
    {
        if (!KiDeleteSessionProbe(&Probes[Index]))
            Passed = FALSE;
    }
    __asm__ volatile ("csrrd %0, 0x19" : "=r"(Low));
    __asm__ volatile ("csrrd %0, 0x1A" : "=r"(High));
    PoolHeapQueryStatistics(MiLaBootPool(), &After);
    if (After.Allocations <= Before.Allocations || After.Frees <= Before.Frees ||
        After.Allocations - Before.Allocations != After.Frees - Before.Frees ||
        After.BytesInUse != Before.BytesInUse || After.Failures)
    {
        return FALSE;
    }
    if (!Passed || Manager->ProcessCount != 1 || System->CommittedPages != Committed ||
        System->Pfn.Pfn[Shared >> PAGE_SHIFT].ShareCount != 2 || MiPfnAvailablePages(&System->Pfn) != Available ||
        MiPtTranslate(&Original->Space, (ULONG64)User, &Physical, NULL) ||
        MiPtTranslate(&Original->Space, (ULONG64)Session, &Physical, NULL) ||
        MiPtCheck(&Original->Space) || MiPtCheck(&System->SystemSpace) || MiPfnDbCheck(&System->Pfn))
    {
        return FALSE;
    }
    DbgPrint("LA64 session teardown remaining=0x%016I64X recovered=0x%016I64X PGDH=0x%016I64X PGDL=0x%016I64X\r\n",
             (ULONG64)Manager->ProcessCount,
             MiPfnAvailablePages(&System->Pfn),
             High,
             Low);
    DbgPrint("LA64 pool allocations=0x%016I64X frees=0x%016I64X live=0x%016I64X failures=0x%016I64X\r\n",
             After.Allocations - Before.Allocations,
             After.Frees - Before.Frees,
             After.BytesInUse,
             After.Failures);
    return TRUE;
}
