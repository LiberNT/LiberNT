/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/proc/process.c
 * PURPOSE:     Process address-space lifecycle management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/miproc.h>

#if DBG || defined(MM_HOST_TEST)
static
VOID
MiAssertProcessList(
    _In_ PMI_PROCESS_MANAGER Manager,
    _In_opt_ PMI_PROCESS Required,
    _In_opt_ PMI_PROCESS Excluded)
{
    PLIST_ENTRY Head = &Manager->ProcessList;
    PLIST_ENTRY Link = Head->Flink;
    ULONG Count = 0;
    BOOLEAN CursorFound = (BOOLEAN)(Manager->TrimCursor == Head);
    BOOLEAN RequiredFound = (BOOLEAN)(Required == NULL);

    MI_ASSERT(Head->Flink != NULL && Head->Blink != NULL && Manager->TrimCursor != NULL);
    while (Link != Head && Count < Manager->ProcessCount)
    {
        PMI_PROCESS Process;

        MI_ASSERT(Link != NULL && Link->Flink != NULL && Link->Blink != NULL);
        Process = CONTAINING_RECORD(Link, MI_PROCESS, SystemLink);
        MI_ASSERT(Link->Flink->Blink == Link && Link->Blink->Flink == Link);
        MI_ASSERT(Process != Excluded);
        CursorFound |= (BOOLEAN)(Link == Manager->TrimCursor);
        RequiredFound |= (BOOLEAN)(Process == Required);
        Link = Link->Flink;
        Count++;
    }
    MI_ASSERT(Link == Head && Count == Manager->ProcessCount);
    MI_ASSERT(Head->Flink->Blink == Head && Head->Blink->Flink == Head);
    MI_ASSERT(CursorFound && RequiredFound);
}
#else
#define MiAssertProcessList(Manager, Required, Excluded) ((VOID)0)
#endif

NTSTATUS
MiProcessManagerInitialize(
    _Inout_ PMI_SYSTEM System,
    _Out_ PMI_PROCESS_MANAGER Manager)
{
    return MiProcessManagerInitializeEx(System, Manager, MI_FRAME_INVALID, 0);
}

NTSTATUS
MiProcessManagerInitializeEx(
    _Inout_ PMI_SYSTEM System,
    _Out_ PMI_PROCESS_MANAGER Manager,
    _In_ ULONG AdoptedFrame,
    _In_ ULONG64 AdoptedSystemVa)
{
    ULONG64 ViewSize = PAGE_SIZE;
    ULONG64 PageableView = 0;
    NTSTATUS Status;

    RtlZeroMemory(Manager, sizeof(*Manager));
    MI_MUTEX_INIT(&Manager->Lock);
    InitializeListHead(&Manager->ProcessList);
    Manager->TrimCursor = &Manager->ProcessList;
    MI_ASSERT(System->ProcessManager == NULL);
    System->ProcessManager = Manager;
    Manager->AvailableLow = (System->Pfn.FrameCount - System->Pfn.FirstFrame) / 16;
    Manager->AvailableHigh = (System->Pfn.FrameCount - System->Pfn.FirstFrame) / 8;

    Status = MiSegmentCreate(System, MiSegmentPageFileBacked, PAGE_SIZE, MI_PROT_READWRITE, NULL, NULL, NULL, 0,
                             &Manager->UserSharedSegment);
    if (!NT_SUCCESS(Status))
        return Status;

    if (AdoptedFrame != MI_FRAME_INVALID)
    {
        Status = MiSegmentAdoptFrame(Manager->UserSharedSegment, 0, AdoptedFrame);
        if (NT_SUCCESS(Status))
        {
            Manager->UserSharedSystemVa = AdoptedSystemVa;
            Manager->UserSharedAdopted = TRUE;
        }
        else
            MiProcessManagerUninitialize(System, Manager);

        return Status;
    }

    Status = MiMapView(&System->SystemSpace, Manager->UserSharedSegment, &PageableView, 0, &ViewSize,
                       MI_PROT_READWRITE, 0);
    if (NT_SUCCESS(Status))
    {
        Manager->UserSharedMdl = MiMdlAllocate(&System->SystemSpace, PageableView, PAGE_SIZE);
        Status = (Manager->UserSharedMdl != NULL) ? MiProbeAndLockPages(Manager->UserSharedMdl, FALSE, TRUE)
                                                      : STATUS_INSUFFICIENT_RESOURCES;
        if (NT_SUCCESS(Status))
            Status = MiMapLockedPages(Manager->UserSharedMdl, MiCacheFull, &Manager->UserSharedSystemVa);

        MiUnmapView(&System->SystemSpace, PageableView);
    }

    if (!NT_SUCCESS(Status))
        MiProcessManagerUninitialize(System, Manager);

    return Status;
}

VOID
MiProcessManagerUninitialize(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager)
{
    MiAssertProcessList(Manager, NULL, NULL);
    MI_ASSERT(IsListEmpty(&Manager->ProcessList));
    MI_ASSERT(Manager->ProcessCount == 0);
    MI_ASSERT(Manager->TrimCursor == &Manager->ProcessList);
    MI_ASSERT(System->ProcessManager == Manager);
    System->ProcessManager = NULL;

    if (Manager->UserSharedMdl != NULL)
    {
        if (Manager->UserSharedMdl->Locked)
            MiUnlockPages(Manager->UserSharedMdl);

        MiMdlFree(Manager->UserSharedMdl);
        Manager->UserSharedMdl = NULL;
    }

    Manager->UserSharedSystemVa = 0;

    if (Manager->UserSharedSegment != NULL)
    {
        if (Manager->UserSharedAdopted)
            MiSegmentReleaseAdoptedFrame(Manager->UserSharedSegment, 0);

        MiSegmentDereference(Manager->UserSharedSegment);
        Manager->UserSharedSegment = NULL;
    }
}

NTSTATUS
MiProcessCreate(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _In_ BOOLEAN MapSharedData,
    _Out_ PMI_PROCESS Process)
{
    NTSTATUS Status;

    RtlZeroMemory(Process, sizeof(*Process));
    InitializeListHead(&Process->SecureRanges);
    Process->WorkingSetMinimum = MI_DEFAULT_WS_MINIMUM;
    Process->WorkingSetMaximum = MI_DEFAULT_WS_MAXIMUM;

    Status = MiAddressSpaceCreate(System, &Process->Space);
    if (!NT_SUCCESS(Status))
        return Status;

    if (MapSharedData)
    {
        ULONG64 Base = MI_SHARED_USER_DATA_VA;
        ULONG64 ViewSize = PAGE_SIZE;

        Status = MiMapView(&Process->Space, Manager->UserSharedSegment, &Base, 0, &ViewSize, MI_PROT_READONLY, 0);
        if (!NT_SUCCESS(Status))
        {
            MiAddressSpaceDestroy(&Process->Space);
            return Status;
        }
    }

    MI_MUTEX_ACQUIRE(&Manager->Lock);
    MiAssertProcessList(Manager, NULL, Process);
    InsertTailList(&Manager->ProcessList, &Process->SystemLink);
    Manager->ProcessCount++;
    MiAssertProcessList(Manager, Process, NULL);
    MI_MUTEX_RELEASE(&Manager->Lock);
    return STATUS_SUCCESS;
}

NTSTATUS
MiProcessAdopt(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _Out_ PMI_PROCESS Process,
    _In_ ULONG RootFrame)
{
    NTSTATUS Status;

    RtlZeroMemory(Process, sizeof(*Process));
    InitializeListHead(&Process->SecureRanges);
    Process->WorkingSetMinimum = MI_DEFAULT_WS_MINIMUM;
    Process->WorkingSetMaximum = MI_DEFAULT_WS_MAXIMUM;

    Status = MiAddressSpaceAdopt(System, &Process->Space, RootFrame, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;

    MI_MUTEX_ACQUIRE(&Manager->Lock);
    MiAssertProcessList(Manager, NULL, Process);
    InsertTailList(&Manager->ProcessList, &Process->SystemLink);
    Manager->ProcessCount++;
    MiAssertProcessList(Manager, Process, NULL);
    MI_MUTEX_RELEASE(&Manager->Lock);
    return STATUS_SUCCESS;
}

VOID
MiProcessDelete(
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _Inout_ PMI_PROCESS Process)
{
    MI_MUTEX_ACQUIRE(&Manager->Lock);
    MiAssertProcessList(Manager, Process, NULL);
    MI_ASSERT(Manager->ProcessCount != 0 && !IsListEmpty(&Manager->ProcessList));
    MI_ASSERT(Process->SystemLink.Flink->Blink == &Process->SystemLink);
    MI_ASSERT(Process->SystemLink.Blink->Flink == &Process->SystemLink);
    MI_ASSERT(Manager->TrimCursor != NULL);
    if (Manager->TrimCursor == &Process->SystemLink)
        Manager->TrimCursor = Process->SystemLink.Flink;
    RemoveEntryList(&Process->SystemLink);
    Manager->ProcessCount--;
    MI_ASSERT((Manager->ProcessCount == 0) == IsListEmpty(&Manager->ProcessList));
    MI_ASSERT(Manager->ProcessCount != 0 || Manager->TrimCursor == &Manager->ProcessList);
    MiAssertProcessList(Manager, NULL, Process);
    MI_MUTEX_RELEASE(&Manager->Lock);

    MiCleanAddressSpace(&Process->Space);
    MiAddressSpaceDestroy(&Process->Space);
}

static
NTSTATUS
MiProcessAllocateBlock(
    _Inout_ PMI_PROCESS Process,
    _In_ ULONG64 Size,
    _Out_ PULONG64 Base)
{
    ULONG64 RegionSize = Size;

    *Base = 0;
    return MiAllocateVirtualMemory(&Process->Space, Base, &RegionSize,
                                   MI_MEM_RESERVE | MI_MEM_COMMIT, MI_PROT_READWRITE);
}

NTSTATUS
MiProcessCreatePeb(
    _Inout_ PMI_PROCESS Process,
    _In_ ULONG64 Size,
    _Out_ PULONG64 Peb)
{
    NTSTATUS Status;

    if (Process->Peb != 0)
        return STATUS_INVALID_PARAMETER;

    Status = MiProcessAllocateBlock(Process, Size, Peb);
    if (NT_SUCCESS(Status))
        Process->Peb = *Peb;

    return Status;
}

NTSTATUS
MiProcessCreateTeb(
    _Inout_ PMI_PROCESS Process,
    _In_ ULONG64 Size,
    _Out_ PULONG64 Teb)
{
    return MiProcessAllocateBlock(Process, Size, Teb);
}

NTSTATUS
MiProcessDeleteTeb(
    _Inout_ PMI_PROCESS Process,
    _In_ ULONG64 Teb)
{
    ULONG64 Size = 0;

    if (!MiClearVadNoChangeIfPresent(&Process->Space, Teb))
        return STATUS_SUCCESS;
    return MiFreeVirtualMemory(&Process->Space, &Teb, &Size, MI_MEM_RELEASE);
}

NTSTATUS
MiProcessSetWorkingSetLimits(
    _Inout_ PMI_PROCESS Process,
    _In_ ULONG64 Minimum,
    _In_ ULONG64 Maximum,
    _In_ BOOLEAN HardMaximum)
{
    if (Minimum == ~0ULL && Maximum == ~0ULL)
    {
        MiProcessEmptyWorkingSet(Process);
        return STATUS_SUCCESS;
    }

    if (Minimum == 0 || Maximum < Minimum)
        return STATUS_INVALID_PARAMETER;

    Process->WorkingSetMinimum = Minimum;
    Process->WorkingSetMaximum = Maximum;
    Process->HardWorkingSetMaximum = HardMaximum;

    if (HardMaximum)
    {
        LONG64 Resident = MI_ATOMIC_READ64(&Process->Space.ResidentPages);

        if ((ULONG64)Resident > Maximum)
            MiTrimAddressSpace(&Process->Space, (ULONG)((ULONG64)Resident - Maximum), TRUE);
    }

    return STATUS_SUCCESS;
}

static
VOID
MiProcessUpdatePeaks(
    _Inout_ PMI_PROCESS Process)
{
    LONG64 Resident = MI_ATOMIC_READ64(&Process->Space.ResidentPages);
    LONG64 Commit = MI_ATOMIC_READ64(&Process->Space.CommittedPages);

    if (Resident > MI_ATOMIC_READ64(&Process->PeakWorkingSet))
        MI_ATOMIC_WRITE64(&Process->PeakWorkingSet, Resident);

    if (Commit > MI_ATOMIC_READ64(&Process->PeakCommit))
        MI_ATOMIC_WRITE64(&Process->PeakCommit, Commit);
}

VOID
MiProcessQueryCounters(
    _Inout_ PMI_PROCESS Process,
    _Out_ PMI_PROCESS_COUNTERS Counters)
{
    MiProcessUpdatePeaks(Process);

    Counters->PageFaultCount = (ULONG64)MI_ATOMIC_READ64(&Process->Space.Faults);
    Counters->HardFaultCount = (ULONG64)MI_ATOMIC_READ64(&Process->Space.HardFaults);
    Counters->WorkingSetSize = (ULONG64)MI_ATOMIC_READ64(&Process->Space.ResidentPages) << PAGE_SHIFT;
    Counters->PrivateWorkingSetSize = (ULONG64)MI_ATOMIC_READ64(&Process->Space.ResidentPrivatePages) << PAGE_SHIFT;
    Counters->PeakWorkingSetSize = (ULONG64)MI_ATOMIC_READ64(&Process->PeakWorkingSet) << PAGE_SHIFT;
    Counters->PagefileUsage = (ULONG64)MI_ATOMIC_READ64(&Process->Space.CommittedPages) << PAGE_SHIFT;
    Counters->PeakPagefileUsage = (ULONG64)MI_ATOMIC_READ64(&Process->PeakCommit) << PAGE_SHIFT;
    Counters->PageTablePages = (ULONG64)MI_ATOMIC_READ64(&Process->Space.PageTablePages);
}

VOID
MiProcessQueryVirtualSize(
    _Inout_ PMI_PROCESS Process,
    _Out_ PULONG64 Size,
    _Out_ PULONG64 Peak)
{
    MI_RW_ACQUIRE_SHARED(&Process->Space.Lock);
    *Size = Process->Space.VadRoot.PageCount << PAGE_SHIFT;
    *Peak = Process->Space.VadRoot.PeakPageCount << PAGE_SHIFT;
    MI_RW_RELEASE_SHARED(&Process->Space.Lock);
}

VOID
MiProcessSetLowEnd(
    _Inout_ PMI_PROCESS Process,
    _In_ ULONG64 LowEnd)
{
    MI_RW_ACQUIRE_EXCLUSIVE(&Process->Space.Lock);
    MiVadSetLowEnd(&Process->Space.VadRoot, LowEnd >> PAGE_SHIFT);
    MI_RW_RELEASE_EXCLUSIVE(&Process->Space.Lock);
}

VOID
MiProcessQueryLowVirtualSize(
    _Inout_ PMI_PROCESS Process,
    _Out_ PULONG64 Size,
    _Out_ PULONG64 Peak)
{
    MI_RW_ACQUIRE_SHARED(&Process->Space.Lock);
    *Size = Process->Space.VadRoot.LowPageCount << PAGE_SHIFT;
    *Peak = Process->Space.VadRoot.PeakLowPageCount << PAGE_SHIFT;
    MI_RW_RELEASE_SHARED(&Process->Space.Lock);
}

ULONG
MiProcessEmptyWorkingSet(
    _Inout_ PMI_PROCESS Process)
{
    MiProcessUpdatePeaks(Process);
    return MiTrimAddressSpace(&Process->Space, ~0u, TRUE);
}

VOID
MiProcessSetForeground(
    _Inout_ PMI_PROCESS Process,
    _In_ BOOLEAN Foreground)
{
    Process->Interactive = TRUE;
    Process->Foreground = Foreground;
}

VOID
MiProcessSetCritical(
    _Inout_ PMI_PROCESS Process,
    _In_ BOOLEAN Critical)
{
    Process->Critical = Critical;
}

MI_TRIM_CLASS
MiProcessTrimClass(
    _In_ PMI_PROCESS Process)
{
    if (Process->Critical)
        return MiTrimClassCritical;
    if (Process->Foreground)
        return MiTrimClassForeground;
    if (Process->Interactive)
        return MiTrimClassBackground;
    return MiTrimClassNonInteractive;
}

typedef struct _MI_TRIM_STEP
{
    MI_TRIM_CLASS Class;
    BOOLEAN Aggressive;
    BOOLEAN KeepMinimum;
} MI_TRIM_STEP;

static const MI_TRIM_STEP MiTrimSteps[] =
{
    { MiTrimClassSystem, FALSE, FALSE },
    { MiTrimClassNonInteractive, FALSE, TRUE },
    { MiTrimClassBackground, FALSE, TRUE },
    { MiTrimClassForeground, FALSE, TRUE },
    { MiTrimClassNonInteractive, TRUE, TRUE },
    { MiTrimClassNonInteractive, TRUE, FALSE },
    { MiTrimClassBackground, TRUE, TRUE },
    { MiTrimClassBackground, TRUE, FALSE },
    { MiTrimClassForeground, TRUE, TRUE },
    { MiTrimClassSystem, TRUE, FALSE },
    { MiTrimClassForeground, TRUE, FALSE },
    { MiTrimClassCritical, FALSE, TRUE },
    { MiTrimClassCritical, TRUE, TRUE },
    { MiTrimClassCritical, TRUE, FALSE },
};

VOID
MiVisitSegment(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ BOOLEAN Release)
{
    PMI_SYSTEM System = Segment->System;
    PMI_PROCESS_MANAGER Manager = System->ProcessManager;
    LONG Changes = MI_ATOMIC_READ32(&Segment->TruncationViewChanges);
    LONG Views = 0;

    if (MI_ATOMIC_READ32(Release ? &Segment->TruncationViews : &Segment->WritableViews) == 0)
        return;

    if (Manager != NULL)
    {
        PLIST_ENTRY Link;

        MI_MUTEX_ACQUIRE(&Manager->Lock);
        MiAssertProcessList(Manager, NULL, NULL);
        for (Link = Manager->ProcessList.Flink; Link != &Manager->ProcessList; Link = Link->Flink)
        {
            PMI_PROCESS Process = CONTAINING_RECORD(Link, MI_PROCESS, SystemLink);

            Views += MiVisitSegmentViews(&Process->Space, Segment, Offset, Length, Release);
            if (Views == MI_ATOMIC_READ32(&Segment->TruncationViews) &&
                Changes == MI_ATOMIC_READ32(&Segment->TruncationViewChanges))
            {
                MI_MUTEX_RELEASE(&Manager->Lock);
                return;
            }
        }
        MI_MUTEX_RELEASE(&Manager->Lock);
    }

    /* TODO: a file mapped into session space is not visited */
    MiVisitSegmentViews(&System->SystemSpace, Segment, Offset, Length, Release);
}

ULONG
MiWriteBackPages(
    _Inout_ PMI_SYSTEM System,
    _In_ PMI_PROCESS_MANAGER Manager,
    _In_ ULONG MaximumPages)
{
    MI_ASSERT(Manager->AvailableLow <= Manager->AvailableHigh);
    if (MiPfnAvailablePages(&System->Pfn) >= Manager->AvailableHigh)
        return MiWriteModifiedFilePages(System, MaximumPages);

    return MiWriteModifiedPages(System, MaximumPages);
}

ULONG
MiBalanceMemory(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager)
{
    ULONG64 Available = MiPfnAvailablePages(&System->Pfn);
    ULONG Trimmed = 0;
    ULONG Visited = 0;
    ULONG Step;

    MI_ATOMIC_ADD64(&Manager->BalancePasses, 1);

    if (Available >= Manager->AvailableLow)
    {
        MiWriteBackPages(System, Manager, 64);
        return 0;
    }

    MI_MUTEX_ACQUIRE(&Manager->Lock);
    MiAssertProcessList(Manager, NULL, NULL);

    for (Step = 0; Step < RTL_NUMBER_OF(MiTrimSteps) && Available + Trimmed < Manager->AvailableHigh; Step++)
    {
        const MI_TRIM_STEP *Policy = &MiTrimSteps[Step];

        MI_ASSERT(Policy->Class < MiTrimClassMaximum);
        if (Policy->Class == MiTrimClassSystem)
        {
            MI_ASSERT(!Policy->KeepMinimum);
            Trimmed += MiTrimAddressSpace(&System->SystemSpace,
                                          (ULONG)(Manager->AvailableHigh - (Available + Trimmed)),
                                          Policy->Aggressive);
            continue;
        }

        for (Visited = 0; Visited < Manager->ProcessCount && Available + Trimmed < Manager->AvailableHigh; Visited++)
        {
            PMI_PROCESS Process;
            LONG64 Resident;
            ULONG64 Floor;
            ULONG Want;

            if (Manager->TrimCursor == &Manager->ProcessList)
                Manager->TrimCursor = Manager->ProcessList.Flink;

            if (Manager->TrimCursor == &Manager->ProcessList)
                break;

            Process = CONTAINING_RECORD(Manager->TrimCursor, MI_PROCESS, SystemLink);
            Manager->TrimCursor = Manager->TrimCursor->Flink;

            if (MiProcessTrimClass(Process) != Policy->Class)
                continue;

            MiProcessUpdatePeaks(Process);
            Resident = MI_ATOMIC_READ64(&Process->Space.ResidentPages);
            Floor = Policy->KeepMinimum ? Process->WorkingSetMinimum : 0;

            if ((ULONG64)Resident <= Floor)
                continue;

            Want = (ULONG)((ULONG64)Resident - Floor);
            if (Want > Manager->AvailableHigh - (Available + Trimmed))
                Want = (ULONG)(Manager->AvailableHigh - (Available + Trimmed));

            Trimmed += MiTrimAddressSpace(&Process->Space, Want, Policy->Aggressive);
        }
    }

    MiAssertProcessList(Manager, NULL, NULL);
    MI_MUTEX_RELEASE(&Manager->Lock);

    MI_ATOMIC_ADD64(&Manager->PagesTrimmed, Trimmed);
    /* FIXME: the caller writes mapped-file pages itself, so a busy file system lock delays the next trim */
    MiWriteModifiedPages(System, Trimmed + 64);
    return Trimmed;
}

static
ULONG64
MiTrimProcessWorkingSets(
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _In_opt_ const BOOLEAN *Critical)
{
    PLIST_ENTRY Link;
    ULONG64 Trimmed = 0;

    MI_ASSERT(Manager != NULL);
    MI_ASSERT(MI_CAN_WAIT());

    MI_MUTEX_ACQUIRE(&Manager->Lock);
    MiAssertProcessList(Manager, NULL, NULL);
    for (Link = Manager->ProcessList.Flink; Link != &Manager->ProcessList; Link = Link->Flink)
    {
        PMI_PROCESS Process = CONTAINING_RECORD(Link, MI_PROCESS, SystemLink);

        if (!Critical || (MiProcessTrimClass(Process) == MiTrimClassCritical) == *Critical)
            Trimmed += MiProcessEmptyWorkingSet(Process);
    }
    MiAssertProcessList(Manager, NULL, NULL);
    MI_MUTEX_RELEASE(&Manager->Lock);
    return Trimmed;
}

VOID
MiEmptyWorkingSets(
    _Inout_ PMI_PROCESS_MANAGER Manager)
{
    ULONG64 Trimmed = MiTrimProcessWorkingSets(Manager, NULL);

    MI_ATOMIC_ADD64(&Manager->PagesTrimmed, Trimmed);
}

static
ULONG64
MiTrimForContiguousAllocation(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _In_ BOOLEAN Critical)
{
    ULONG64 Relieved = MiTrimProcessWorkingSets(Manager, &Critical);
    ULONG Round;

    if (!Critical)
        Relieved += MiTrimAddressSpace(&System->SystemSpace, ~0u, TRUE);
    MI_ATOMIC_ADD64(&Manager->PagesTrimmed, Relieved);

    for (Round = 0; Round < 64; Round++)
    {
        ULONG Written = MiWriteModifiedPages(System, 1024);

        if (Written == 0)
            break;
        Relieved += Written;
    }

    return Relieved;
}

BOOLEAN
MiRelieveFragmentation(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _Inout_ PULONG Pass)
{
    MI_ASSERT(*Pass <= 2);
    while (*Pass < 2)
    {
        BOOLEAN Critical = (BOOLEAN)(*Pass != 0);

        ++*Pass;
        if (MiTrimForContiguousAllocation(System, Manager, Critical) != 0)
            return TRUE;
    }
    return FALSE;
}

NTSTATUS
MiCopyVirtualMemory(
    _Inout_ PMI_ADDRESS_SPACE SourceSpace,
    _In_ ULONG64 SourceAddress,
    _Inout_ PMI_ADDRESS_SPACE TargetSpace,
    _In_ ULONG64 TargetAddress,
    _In_ ULONG64 Size,
    _In_ BOOLEAN UserMode,
    _Out_ PULONG64 BytesCopied)
{
    NTSTATUS Status = STATUS_SUCCESS;

    *BytesCopied = 0;

    while (*BytesCopied < Size && NT_SUCCESS(Status))
    {
        ULONG64 Source = SourceAddress + *BytesCopied;
        ULONG64 Target = TargetAddress + *BytesCopied;
        ULONG Chunk = PAGE_SIZE - (ULONG)(Source & (PAGE_SIZE - 1));
        PMI_MDL SourceMdl;
        PMI_MDL TargetMdl;

        if (Chunk > PAGE_SIZE - (ULONG)(Target & (PAGE_SIZE - 1)))
            Chunk = PAGE_SIZE - (ULONG)(Target & (PAGE_SIZE - 1));

        if (Chunk > Size - *BytesCopied)
            Chunk = (ULONG)(Size - *BytesCopied);

        SourceMdl = MiMdlAllocate(SourceSpace, Source, Chunk);
        TargetMdl = MiMdlAllocate(TargetSpace, Target, Chunk);

        if (SourceMdl == NULL || TargetMdl == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            Status = MiProbeAndLockPagesForCopy(SourceMdl, UserMode, FALSE);
            if (NT_SUCCESS(Status))
            {
                Status = MiProbeAndLockPages(TargetMdl, UserMode, TRUE);
                if (NT_SUCCESS(Status))
                {
                    PMI_PFN_DATABASE Db = &SourceSpace->System->Pfn;
                    PUCHAR From = MiPfnMapFrame(Db, SourceMdl->Frames[0]);
                    PUCHAR To = MiPfnMapFrame(Db, TargetMdl->Frames[0]);

                    RtlCopyMemory(To + TargetMdl->ByteOffset, From + SourceMdl->ByteOffset, Chunk);
                    MiPfnUnmapFrame(Db, To);
                    MiPfnUnmapFrame(Db, From);
                    MiUnlockPages(TargetMdl);
                    *BytesCopied += Chunk;
                }

                MiUnlockPages(SourceMdl);
            }
        }

        if (SourceMdl != NULL)
            MiMdlFree(SourceMdl);

        if (TargetMdl != NULL)
            MiMdlFree(TargetMdl);
    }

    if (!NT_SUCCESS(Status) && *BytesCopied != 0 && Status == STATUS_ACCESS_VIOLATION)
        Status = STATUS_PARTIAL_COPY;

    return Status;
}
