/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Initialize the physical page database and replace the firmware user root
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include <mm/include/miarchcheck.h>
#include <mm/include/miproc.h>
#include "bootva.h"
#include <mm/nt/bootarena.h>
#include <mm/nt/ntphys.h>
#include <mm/pool/include/poolenv.h>
#include <mm/pool/include/poolheap.h>
#include <mm/pool/include/poolback.h>
#include <internal/arch/mm.h>

PVOID MmHighestUserAddress;
PFN_COUNT MmNumberOfPhysicalPages;
PFN_NUMBER MmLowestPhysicalPage = (PFN_NUMBER)-1;
PFN_NUMBER MmHighestPhysicalPage;
PVOID MmSystemRangeStart;
ULONG_PTR MmUserProbeAddress;
PKUSER_SHARED_DATA MmWriteableSharedUserData;
MI_BOOT_COUNTERS MiBootCounters;
static MI_SYSTEM MiBootSystem;
static MI_PROCESS_MANAGER MiBootManager;
static MI_PROCESS MiBootProcess;
static PMI_PROCESS MiActiveProcess;
static POOL_VA_REGION MiBootRegion;
static PPOOL_HEAP MiBootHeap;

PVOID
MiKmAllocate(SIZE_T Bytes)
{
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (MiBootHeap)
        return PoolHeapAllocate(MiBootHeap, Bytes, MI_CORE_TAG, 0);
    return MiBootArenaAllocate(Bytes);
}

PVOID
MiKmAllocatePaged(SIZE_T Bytes)
{
    ASSERT(MiBootHeap != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!MiBootHeap)
        return NULL;
    return PoolHeapAllocate(MiBootHeap, Bytes, MI_CORE_TAG, 0);
}

VOID
MiKmFree(PVOID Block)
{
    POOL_BLOCK_INFO Info;
    BOOLEAN Freed;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Block != NULL);
    if (MiBootArenaContains(Block))
        return;

    ASSERT(MiBootHeap != NULL);
    ASSERT(PoolHeapContains(MiBootHeap, Block));
    Freed = PoolHeapFree(MiBootHeap, Block, &Info);
    ASSERT(Freed);
    ASSERT(!Freed || Info.Tag == MI_CORE_TAG);
    UNREFERENCED_PARAMETER(Freed);
}

PVOID
MiArchMapFrame(ULONG64 Frame)
{
    ASSERT(Frame < MI_LA_PAGE_LIMIT);
    return (PVOID)(MI_LA_KERNEL_BASE | (Frame << PAGE_SHIFT));
}

ULONG64
MiArchBootRootFrame(VOID)
{
    ULONG64 Root;

    __asm__ volatile ("csrrd %0, 0x1A" : "=r"(Root));
    ASSERT(!(Root & (PAGE_SIZE - 1)));
    return Root >> PAGE_SHIFT;
}

NTSTATUS
MiArchSetFrameCache(ULONG Frame, ULONG Count, ULONG Flags)
{
    if (!Count || Frame >= MiBootSystem.Pfn.FrameCount || Count > MiBootSystem.Pfn.FrameCount - Frame)
        return STATUS_INVALID_PARAMETER;

    /* TODO: Change direct-map cache attributes with synchronized TLB invalidation. */
    return Flags ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS;
}

BOOLEAN
MiLaSwitchBootProcess(PMI_PROCESS Process)
{
    ULONG Frame, KernelFrame, Index;
    ULONG64 Lower, Upper, LowReadback, HighReadback, Mode;
    PMI_PFN Entry;
    PMI_PTE Directory;

    ASSERT(Process != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeGetCurrentProcessorNumber() == 0);
    ASSERT(Process->Space.System == &MiBootSystem);
    ASSERT(!Process->Space.IsSystem);
    __asm__ volatile ("csrrd %0, 0x0" : "=r"(Mode));
    if (Mode & 4)
        return FALSE;

    Frame = Process->Space.RootFrame;
    KernelFrame = MiBootSystem.SystemSpace.RootFrame;
    ASSERT(Frame != KernelFrame);
    ASSERT(Frame != 0);
    ASSERT(MiPfnTracked(&MiBootSystem.Pfn, Frame));
    Entry = &MiBootSystem.Pfn.Pfn[Frame];
    if (Entry->PageTableOwner != &Process->Space || Entry->State != MiPageActive ||
        !(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PAGE_TABLE))
    {
        return FALSE;
    }

    ASSERT(Entry->PageTableOwner == &Process->Space);
    ASSERT(Entry->State == MiPageActive);
    ASSERT(Entry->ReferenceCount == 1);
    ASSERT(Entry->ShareCount == 1);
    ASSERT(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PAGE_TABLE);
    ASSERT(!(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_LOCK));
    ASSERT(MiBootSystem.Arch->SessionTopLevelEntries == 1);
    Index = (MiBootSystem.SessionStart >> MI_ARCH_L3_SHIFT) & MI_LA_INDEX_MASK;
    Directory = MiArchMapFrame(Frame);
    if (MiArchPteRead(&Directory[Index]))
        KernelFrame = Frame;
    MiArchUnmapFrame(Directory);

    Lower = (ULONG64)Frame << PAGE_SHIFT;
    Upper = (ULONG64)KernelFrame << PAGE_SHIFT;
    __asm__ volatile ("dbar 0\n\t"
                      "csrwr %0, 0x19\n\t"
                      "csrwr %1, 0x1A\n\t"
                      "invtlb 0, $zero, $zero\n\t"
                      "ibar 0\n\t"
                      "csrrd %2, 0x19\n\t"
                      "csrrd %3, 0x1A"
                      : "+&r"(Lower), "+&r"(Upper), "=r"(LowReadback), "=r"(HighReadback) : : "memory");
    if (LowReadback != (ULONG64)Frame << PAGE_SHIFT || HighReadback != (ULONG64)KernelFrame << PAGE_SHIFT)
        return FALSE;

    MiActiveProcess = Process;
    return TRUE;
}

static BOOLEAN
MiLaInitializeBootPool(VOID)
{
    const ULONG Pages = MI_BOOT_RESIDENT_POOL_BYTES >> PAGE_SHIFT;
    POOL_BACKING Backing;
    PMI_VAD Vad;
    ULONG64 Base, Key;
    NTSTATUS Status;
    PPOOL_HEAP Heap;
    ULONG Options = 0;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MiBootHeap == NULL);
    C_ASSERT((MI_BOOT_RESIDENT_POOL_BYTES & POOL_UNIT_MASK) == 0);
    if (!NT_SUCCESS(MiSystemRegionCreate(&MiBootSystem, Pages, TRUE, &Vad, &Base)))
        return FALSE;

    ASSERT(!(Base & POOL_UNIT_MASK));
    if (!NT_SUCCESS(MiSystemCommitPinned(&MiBootSystem, Base, Pages, MI_PROT_READWRITE)))
        goto DeleteRegion;

    MiArchTlbInvalidate(Base, Pages, FALSE);
    PoolBackResidentBacking(&Backing);
    Status = PoolVaRegionInitialize(&MiBootRegion, (PVOID)Base, MI_BOOT_RESIDENT_POOL_BYTES, FALSE, &Backing);
    if (!NT_SUCCESS(Status))
        goto Decommit;

    Key = (ULONG64)KeQueryPerformanceCounter(NULL).QuadPart ^ (ULONG_PTR)&MiBootRegion;
#if DBG
    Options = POOL_HEAP_POISON_ON_FREE;
#endif
    Status = PoolHeapCreate(&Heap, &MiBootRegion, 0, 1, Key, Options);
    if (!NT_SUCCESS(Status))
        goto Decommit;

    ASSERT(Heap != NULL);
    ASSERT(!Heap->Paged);
    ASSERT((ULONG_PTR)Heap >= MiBootRegion.Base);
    ASSERT((ULONG_PTR)Heap < MiBootRegion.End);
    MiBootHeap = Heap;
    return TRUE;

Decommit:
    MiSystemDecommitPinned(&MiBootSystem, Base, Pages);
DeleteRegion:
    MiSystemRegionDelete(&MiBootSystem, Vad, TRUE);
    return FALSE;
}

PPOOL_HEAP
MiLaBootPool(VOID)
{
    ASSERT(MiBootHeap != NULL);
    return MiBootHeap;
}

static BOOLEAN
MiLaMapSharedData(ULONG PhysicalPages, PULONG SharedFrame)
{
    PMI_ADDRESS_SPACE Space = &MiBootProcess.Space;
    PMI_PFN_DATABASE Db = &MiBootSystem.Pfn;
    ULONG64 Root = MiArchBootRootFrame(), Physical, Direct, User, Alias;
    MI_FRAME_NUMBER Shared;
    ULONG Frame;
    MI_PTE Pte;
    PKUSER_SHARED_DATA Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MmWriteableSharedUserData == NULL);
    ASSERT(Space->PageTablePages == 0);
    C_ASSERT(sizeof(KUSER_SHARED_DATA) <= PAGE_SIZE);
    C_ASSERT(FIELD_OFFSET(KUSER_SHARED_DATA, NumberOfPhysicalPages) == 0x2e8);
    if (!MiPtTranslateRoot(MiBootSystem.Arch, Root, MI_LA_BOOT_SHARED_DATA, &Physical, &Pte) ||
        !Physical || !MiPfnTracked(Db, Physical >> PAGE_SHIFT) || MiArchPteIsUser(Pte) ||
        !MiArchPteIsHardwareWritable(Pte) || MiArchPteIsExecutable(Pte, FALSE))
    {
        return FALSE;
    }

    Frame = (ULONG)(Physical >> PAGE_SHIFT);
    Data = MiArchMapFrame(Frame);
    if (Db->Pfn[Frame].State != MiPageActive || Db->Pfn[Frame].ShareCount != 1 ||
        !MiPtTranslateRoot(MiBootSystem.Arch, Root, (ULONG_PTR)Data, &Direct, &Pte) ||
        Direct != Physical || !MiArchPteIsHardwareWritable(Pte) ||
        MiArchPteIsUser(Pte) || MiArchPteIsExecutable(Pte, FALSE))
    {
        return FALSE;
    }

    Alias = MiReserveSystemPtes(&MiBootSystem, 1);
    if (!Alias)
        return FALSE;

    Shared = Frame;
    if (!NT_SUCCESS(MiSystemMapFrames(&MiBootSystem, Alias, &Shared, 1, MI_PROT_READWRITE, 0, FALSE)))
    {
        MiReleaseSystemPtes(&MiBootSystem, Alias, 1);
        return FALSE;
    }

    if (!NT_SUCCESS(MiProcessManagerInitializeEx(&MiBootSystem, &MiBootManager, Frame, MI_LA_BOOT_SHARED_DATA)))
        goto UnmapAlias;

    if (!NT_SUCCESS(MiProcessCreate(&MiBootSystem, &MiBootManager, TRUE, &MiBootProcess)))
        goto Uninitialize;

    ASSERT(MiBootManager.UserSharedAdopted);
    ASSERT(MiBootManager.ProcessCount == 1);
    ASSERT(Space->VadRoot.NodeCount == 1);
    ASSERT(Space->ResidentPages == 0);
    if (!MiPtTranslate(Space, Alias, &Direct, &Pte) || Direct != Physical ||
        !MiArchPteIsHardwareWritable(Pte) || MiArchPteIsUser(Pte) || MiArchPteIsExecutable(Pte, FALSE))
    {
        goto DeleteProcess;
    }
    Data = (PKUSER_SHARED_DATA)Alias;
    Data->NumberOfPhysicalPages = PhysicalPages;
    Data->FullNumberOfPhysicalPages = PhysicalPages;
    if (!NT_SUCCESS(MiFault(Space, MI_SHARED_USER_DATA_VA, MiFaultRead, TRUE)) ||
        !MiPtTranslate(Space, MI_SHARED_USER_DATA_VA, &User, &Pte) || User != Physical ||
        !MiArchPteIsUser(Pte) || MiArchPteIsWritable(Pte) || MiArchPteIsExecutable(Pte, TRUE) ||
        MiVadCheck(&Space->VadRoot) || MiPtCheck(Space) || MiLaBootSharedData->NumberOfPhysicalPages != PhysicalPages)
    {
        goto DeleteProcess;
    }

    ASSERT(MI_PFN_FLAGS(&Db->Pfn[Frame]) & MI_PFN_FLAG_PROTOTYPE);
    ASSERT(Db->Pfn[Frame].ShareCount == 2);
    ASSERT(Space->ResidentPages == 1);
    ASSERT(Space->PrototypeFaults == 1);
    *SharedFrame = Frame;
    MmWriteableSharedUserData = Data;
    return TRUE;

DeleteProcess:
    MiProcessDelete(&MiBootManager, &MiBootProcess);
Uninitialize:
    MiProcessManagerUninitialize(&MiBootSystem, &MiBootManager);
UnmapAlias:
    MiSystemUnmap(&MiBootSystem, Alias, 1, FALSE);
    MiReleaseSystemPtes(&MiBootSystem, Alias, 1);
    return FALSE;
}

static BOOLEAN
MiLaCheckKernelStack(ULONG64 Top, ULONG Pages)
{
    PMI_ADDRESS_SPACE Kernel = &MiBootSystem.SystemSpace;
    ULONG64 Address, Physical, ProcessPhysical;
    MI_PTE Pte;

    ASSERT(Pages != 0);
    ASSERT(!(Top & (PAGE_SIZE - 1)));
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Address = Top - ((ULONG64)Pages + 1) * PAGE_SIZE;
    if (!MiSystemPtesContain(&MiBootSystem, Address, Pages + 1) ||
        MiPtTranslate(Kernel, Address, &Physical, NULL) ||
        MiPtTranslate(&MiBootProcess.Space, Address, &Physical, NULL))
    {
        return FALSE;
    }

    for (Address += PAGE_SIZE; Address < Top; Address += PAGE_SIZE)
    {
        if (!MiPtTranslate(Kernel, Address, &Physical, &Pte) ||
            !MiPtTranslate(&MiBootProcess.Space, Address, &ProcessPhysical, NULL) ||
            Physical != ProcessPhysical || !MiArchPteIsHardwareWritable(Pte) ||
            MiArchPteIsUser(Pte) || MiArchPteIsExecutable(Pte, FALSE))
        {
            return FALSE;
        }
    }
    return TRUE;
}

BOOLEAN
MiLaInitializeMemory(PLOADER_PARAMETER_BLOCK Block, PULONG64 StackTop)
{
    PLIST_ENTRY Head = &Block->MemoryDescriptorListHead, Link;
    PMEMORY_ALLOCATION_DESCRIPTOR Region;
    MI_LA_MEMORY_PLAN Plan = {0};
    ULONG Start, Pages, BitmapPages, StackPages, SharedFrame;
    ULONG64 KernelFrame, Available, Adopted, Populated, Paths, Top, PageSizes;
    PMI_ADDRESS_SPACE Kernel = &MiBootSystem.SystemSpace;
    PVOID Bitmap;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MiBootSystem.Pfn.Pfn == NULL);
    ASSERT(StackTop != NULL);
    *StackTop = 0;
    if (!Block->KernelStackSize || (Block->KernelStackSize & (PAGE_SIZE - 1)))
        return FALSE;
    __asm__ volatile ("csrrd %0, 0x22" : "=r"(PageSizes));
    if (!(PageSizes & PAGE_SIZE))
        return FALSE;
    MiLaConfigurePageSizes(PageSizes);
    StackPages = Block->KernelStackSize >> PAGE_SHIFT;
    KernelFrame = MiArchBootRootFrame();
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Region = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        if (!MiLaIncludeRun(&Plan, Region->BasePage, Region->PageCount, Region->MemoryType == LoaderFree))
            return FALSE;
    }

    if (!MiLaPlanStorage(&Plan, sizeof(MI_PFN), &Start, &Pages, &BitmapPages))
        return FALSE;

    if (KernelFrame < Plan.First || KernelFrame >= Plan.End ||
        !NT_SUCCESS(MiSystemInitialize(&MiBootSystem,
                                       MiArchMapFrame(Start),
                                       Plan.First,
                                       Plan.End,
                                       1,
                                       Plan.FreePages)))
    {
        return FALSE;
    }

    ASSERT(MiBootSystem.Pfn.Owner == &MiBootSystem);
    MmHighestUserAddress = (PVOID)MiBootSystem.Arch->UserAddressEnd;
    MmSystemRangeStart = (PVOID)MiBootSystem.Arch->SystemAddressStart;
    MmUserProbeAddress = (ULONG_PTR)MI_USER_PROBE_ADDRESS;
    ASSERT(MmHighestUserAddress == MI_HIGHEST_USER_ADDRESS);
    ASSERT(MmUserProbeAddress == (ULONG_PTR)MmHighestUserAddress + 1);
    Bitmap = MiArchMapFrame(Start + Pages);
    KeZeroPages(Bitmap, BitmapPages << PAGE_SHIFT);
    MiPfnDbSetExecClean(&MiBootSystem.Pfn, Bitmap);
    MiPfnMarkInUse(&MiBootSystem.Pfn, Start, Pages + BitmapPages);
    if (!NT_SUCCESS(MiAddressSpaceAdopt(&MiBootSystem, Kernel, (ULONG)KernelFrame, TRUE)) ||
        !NT_SUCCESS(MiSystemAdoptBootMappings(&MiBootSystem)))
    {
        return FALSE;
    }

    Adopted = Kernel->PageTablePages;
    ASSERT(Kernel->IsSystem);
    ASSERT(Kernel->RootFrame == KernelFrame);
    ASSERT(MiBootSystem.Pfn.Pfn[KernelFrame].PageTableOwner == Kernel);
    ASSERT(Adopted != 0);
    ASSERT(!MmNumberOfPhysicalPages);
    ASSERT(MmLowestPhysicalPage == (PFN_NUMBER)-1);
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Region = CONTAINING_RECORD(Link, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        if (MiMemoryTypeIsInvisible(Region->MemoryType))
            continue;
        MiCountPhysicalRun(Region);
        if (Region->MemoryType == LoaderFree)
        {
            MiPfnDbAddRange(&MiBootSystem.Pfn, (ULONG)Region->BasePage, (ULONG)Region->PageCount);
        }
        else
        {
            MiPfnMarkInUse(&MiBootSystem.Pfn, (ULONG)Region->BasePage, (ULONG)Region->PageCount);
        }
    }

    if (!MiPfnTracked(&MiBootSystem.Pfn, KernelFrame) || MiBootSystem.Pfn.Pfn[KernelFrame].State != MiPageActive)
        return FALSE;

    Available = MiPfnAvailablePages(&MiBootSystem.Pfn);
    if (!Available || Available + Pages + BitmapPages != Plan.FreePages)
        return FALSE;

    if (!NT_SUCCESS(MiSystemReserveTopLevelHole(&MiBootSystem)) ||
        !NT_SUCCESS(MiSystemReserveSessionRange(&MiBootSystem)) ||
        !NT_SUCCESS(MiSystemPopulateTopLevel(&MiBootSystem)) ||
        MiVadCheck(&Kernel->VadRoot) || MiPtCheck(Kernel))
    {
        return FALSE;
    }

    ASSERT((ULONG64)Kernel->PageTablePages >= Adopted);
    Populated = Kernel->PageTablePages - Adopted;
    if (Populated >= Available || MiPfnAvailablePages(&MiBootSystem.Pfn) != Available - Populated ||
        !NT_SUCCESS(MiSystemPtesInitialize(&MiBootSystem, MI_SYSPTE_64BIT_PAGES, 1)))
    {
        return FALSE;
    }

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MiArchBootRootFrame() == KernelFrame);
    Available -= Populated + 1;
    if (!NT_SUCCESS(MiCreateKernelStack(&MiBootSystem, StackPages, StackPages, &Top)))
        return FALSE;

    ASSERT(MmLowestPhysicalPage >= Plan.First);
    ASSERT(MmHighestPhysicalPage < Plan.End);
    ASSERT(MmLowestPhysicalPage <= MmHighestPhysicalPage);
    ASSERT(MmNumberOfPhysicalPages <= MmHighestPhysicalPage - MmLowestPhysicalPage + 1);
    ASSERT(MiBootSystem.CommittedPages == StackPages);
    ASSERT(Kernel->CommittedPages == StackPages);
    if (!MiLaInitializeBootPool() || !MiLaMapSharedData(MmNumberOfPhysicalPages, &SharedFrame))
    {
        MiDeleteKernelStack(&MiBootSystem, Top, StackPages);
        return FALSE;
    }

    ASSERT(Kernel->CommittedPages == StackPages + (MI_BOOT_RESIDENT_POOL_BYTES >> PAGE_SHIFT));
    if (Available < (MI_BOOT_RESIDENT_POOL_BYTES >> PAGE_SHIFT))
        return FALSE;
    Available -= MI_BOOT_RESIDENT_POOL_BYTES >> PAGE_SHIFT;
    Paths = Kernel->PageTablePages - Adopted - Populated;
    if (!MiLaCheckKernelStack(Top, StackPages) || Paths + StackPages + MiBootProcess.Space.PageTablePages > Available ||
        MiVadCheck(&Kernel->VadRoot) || MiPtCheck(Kernel) ||
        MiPfnDbCheck(&MiBootSystem.Pfn))
    {
        return FALSE;
    }
    Available -= Paths + StackPages + MiBootProcess.Space.PageTablePages;
    if (MiPfnAvailablePages(&MiBootSystem.Pfn) != Available || !MiLaSwitchBootProcess(&MiBootProcess))
        return FALSE;

    MiBootSystem.CommitLimit = (LONG64)MiPfnAvailablePages(&MiBootSystem.Pfn) + MiBootSystem.CommittedPages;
    DbgPrint("LA64 NVS frames=0x%016I64X storage=0x%016I64X available=0x%016I64X PGDH=0x%016I64X PGDL=0x%016I64X\r\n",
             (ULONG64)Plan.End,
             (ULONG64)Pages + BitmapPages,
             Available,
             KernelFrame << PAGE_SHIFT,
             (ULONG64)MiBootProcess.Space.RootFrame << PAGE_SHIFT);
    DbgPrint("LA64 NVS adopted=0x%016I64X regions=0x%016I64X populated=0x%016I64X session=0x%016I64X limit=0x%016I64X\r\n",
             Adopted,
             (ULONG64)Kernel->VadRoot.NodeCount,
             Populated,
             MiBootSystem.SessionStart,
             MiBootSystem.SessionEnd);
    DbgPrint("LA64 system PTEs=0x%016I64X pages=0x%016I64X paths=0x%016I64X alias=0x%016I64X\r\n",
             MiBootSystem.SystemPtes->Chunk[0].Base,
             MiBootSystem.SystemPtes->PageCount,
             Paths,
             (ULONG64)MmWriteableSharedUserData);
    DbgPrint("LA64 resident pool base=0x%016I64X bytes=0x%016I64X heap=0x%016I64X\r\n",
             MiBootRegion.Base,
             MiBootRegion.End - MiBootRegion.Base,
             (ULONG64)MiBootHeap);
    DbgPrint("LA64 process count=0x%016I64X prototype=0x%016I64X resident=0x%016I64X shares=0x%016I64X directories=0x%016I64X\r\n",
             (ULONG64)MiBootManager.ProcessCount,
             MiBootProcess.Space.PrototypeFaults,
             MiBootProcess.Space.ResidentPages,
             (ULONG64)MiBootSystem.Pfn.Pfn[SharedFrame].ShareCount,
             MiBootProcess.Space.PageTablePages);
    *StackTop = Top;
    return TRUE;
}

PMI_PROCESS
MiLaBootProcess(VOID)
{
    ASSERT(MiActiveProcess != NULL);
    ASSERT(MiActiveProcess->Space.RootFrame != 0);
    return MiActiveProcess;
}

PMI_PROCESS_MANAGER
MiLaBootProcessManager(VOID)
{
    ASSERT(MiActiveProcess != NULL);
    return &MiBootManager;
}

NTSTATUS
MiLaResolveUserFault(ULONG Reason, ULONG64 Address)
{
    PMI_ADDRESS_SPACE Space = &MiLaBootProcess()->Space;
    MI_FAULT_ACCESS Access;
    ULONG64 Physical;
    MI_PTE Pte;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MiBootManager.ProcessCount > 0);
    switch (Reason)
    {
        case 1:
            Access = MiFaultRead;
            break;
        case 2:
        case 4:
            Access = MiFaultWrite;
            break;
        case 3:
            Access = MiFaultExecute;
            break;
        default:
            return STATUS_ACCESS_VIOLATION;
    }

    Status = MiFault(Space, Address, Access, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!MiPtTranslate(Space, Address, &Physical, &Pte) || !MiLaCanRetryUserFault(Reason, Pte))
    {
        return STATUS_ACCESS_VIOLATION;
    }

    MiArchTlbInvalidate(Address & ~(PAGE_SIZE - 1ULL), 1, FALSE);
    return STATUS_SUCCESS;
}
