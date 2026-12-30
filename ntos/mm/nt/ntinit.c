/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntinit.c
 * PURPOSE:     NT memory manager initialization
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>
#include <mm/pool/include/poolenv.h>
#include <mm/pool/include/poolva.h>
#include <mm/pool/include/poolback.h>
#ifdef KERNEL_ASAN
#include <ksan/ksanmm.h>
#endif

#define MI_BOOT_RESIDENT_POOL_BYTES  (4 * _1MB)
#define MI_MINIMUM_PHYSICAL_PAGES    ((24 * _1MB) >> PAGE_SHIFT)

extern POOL_KM_LAYOUT MiPoolLayout;
extern BOOLEAN MiPoolReady;
extern KMUTANT MmSystemLoadLock;

VOID NTAPI InitializePool(IN POOL_TYPE PoolType, IN ULONG Threshold);

PKUSER_SHARED_DATA MmWriteableSharedUserData = (PKUSER_SHARED_DATA)KI_USER_SHARED_DATA;

static MI_PROCESS MiSystemProcess;
static ULONG64 MiBootRootFrame;
static BOOLEAN MiUserHalfCleared;

static
BOOLEAN
MiMemoryTypeIsFree(
    _In_ TYPE_OF_MEMORY MemoryType)
{
    return (BOOLEAN)(MemoryType == LoaderFree || MemoryType == LoaderLoadedProgram ||
                     MemoryType == LoaderFirmwareTemporary || MemoryType == LoaderOsloaderStack);
}

static
BOOLEAN
MiMemoryTypeIsInvisible(
    _In_ TYPE_OF_MEMORY MemoryType)
{
    return (BOOLEAN)(MemoryType == LoaderFirmwarePermanent || MemoryType == LoaderSpecialMemory ||
                     MemoryType == LoaderHALCachedMemory || MemoryType == LoaderBBTMemory ||
                     MemoryType == LoaderBad);
}

static
BOOLEAN
MiMemoryTypeIsLoaderData(
    _In_ TYPE_OF_MEMORY MemoryType)
{
    return (BOOLEAN)(MemoryType == LoaderOsloaderHeap || MemoryType == LoaderRegistryData ||
                     MemoryType == LoaderNlsData);
}

static
PMEMORY_ALLOCATION_DESCRIPTOR
MiScanMemoryDescriptors(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _Out_ PULONG64 LargestEnd)
{
    PMEMORY_ALLOCATION_DESCRIPTOR Largest = NULL;
    ULONG64 Direct = MiArchDescribe()->DirectFrameCount;
    ULONG64 LargestPages = 0;
    PLIST_ENTRY Entry;

    *LargestEnd = 0;

    MmNumberOfPhysicalPages = 0;
    MmLowestPhysicalPage = (PFN_NUMBER)-1;
    MmHighestPhysicalPage = 0;

    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead;
         Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR,
                                                                     ListEntry);

        if (Descriptor->PageCount == 0 || MiMemoryTypeIsInvisible(Descriptor->MemoryType))
            continue;

        MmNumberOfPhysicalPages += (PFN_COUNT)Descriptor->PageCount;

        if (Descriptor->BasePage < MmLowestPhysicalPage)
            MmLowestPhysicalPage = Descriptor->BasePage;

        if (Descriptor->BasePage + Descriptor->PageCount - 1 > MmHighestPhysicalPage)
            MmHighestPhysicalPage = Descriptor->BasePage + Descriptor->PageCount - 1;

        if (Descriptor->MemoryType == LoaderFree && (Direct == 0 || Descriptor->BasePage < Direct))
        {
            ULONG64 End = (ULONG64)Descriptor->BasePage + Descriptor->PageCount;

            if (Direct != 0 && End > Direct)
                End = Direct;
            if (End - Descriptor->BasePage > LargestPages)
            {
                LargestPages = End - Descriptor->BasePage;
                Largest = Descriptor;
                *LargestEnd = End;
            }
        }
    }

    return Largest;
}

static
VOID
MiClipMemoryDescriptors(
    _Inout_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    ULONG64 Limit = 1ULL << (MiArchDescribe()->PhysicalAddressBits - PAGE_SHIFT);
    ULONG64 Clipped = 0;
    PLIST_ENTRY Entry;

    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead;
         Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR,
                                                                     ListEntry);
        ULONG64 Kept;

        if ((ULONG64)Descriptor->BasePage >= Limit)
            Kept = 0;
        else if ((ULONG64)Descriptor->PageCount > Limit - Descriptor->BasePage)
            Kept = Limit - Descriptor->BasePage;
        else
            continue;

        if (!MiMemoryTypeIsInvisible(Descriptor->MemoryType))
            Clipped += Descriptor->PageCount - Kept;
        Descriptor->PageCount = (PFN_NUMBER)Kept;
    }

    if (Clipped != 0)
        DbgPrint("Physical memory: %I64u MB above the addressable limit ignored\n", Clipped >> (20 - PAGE_SHIFT));
}

static
VOID
MiBuildPhysicalMemoryBlock(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PPHYSICAL_MEMORY_DESCRIPTOR Block;
    PLIST_ENTRY Entry;
    ULONG Runs = 0;

    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead;
         Entry = Entry->Flink)
    {
        Runs++;
    }

    Block = ExAllocatePoolWithTag(NonPagedPool,
                                  sizeof(PHYSICAL_MEMORY_DESCRIPTOR) + Runs * sizeof(PHYSICAL_MEMORY_RUN), 'lMmM');
    if (Block == NULL)
        return;

    Block->NumberOfRuns = 0;
    Block->NumberOfPages = 0;

    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead;
         Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR,
                                                                     ListEntry);
        PPHYSICAL_MEMORY_RUN Run;
        ULONG Index;

        if (Descriptor->PageCount == 0 || MiMemoryTypeIsInvisible(Descriptor->MemoryType))
            continue;

        Block->NumberOfPages += Descriptor->PageCount;

        for (Index = 0; Index < Block->NumberOfRuns && Block->Run[Index].BasePage < Descriptor->BasePage; Index++)
            ;
        ASSERT(Index == 0 ||
               Block->Run[Index - 1].BasePage + Block->Run[Index - 1].PageCount <= Descriptor->BasePage);
        ASSERT(Index == Block->NumberOfRuns ||
               Descriptor->BasePage + Descriptor->PageCount <= Block->Run[Index].BasePage);

        if (Index != 0 && Block->Run[Index - 1].BasePage + Block->Run[Index - 1].PageCount == Descriptor->BasePage)
        {
            Index--;
            Block->Run[Index].PageCount += Descriptor->PageCount;
        }
        else
        {
            RtlMoveMemory(&Block->Run[Index + 1], &Block->Run[Index],
                          (Block->NumberOfRuns - Index) * sizeof(PHYSICAL_MEMORY_RUN));
            Block->Run[Index].BasePage = Descriptor->BasePage;
            Block->Run[Index].PageCount = Descriptor->PageCount;
            Block->NumberOfRuns++;
        }

        Run = &Block->Run[Index];
        if (Index + 1 < Block->NumberOfRuns && Run->BasePage + Run->PageCount == Run[1].BasePage)
        {
            Run->PageCount += Run[1].PageCount;
            RtlMoveMemory(&Run[1], &Run[2], (Block->NumberOfRuns - Index - 2) * sizeof(PHYSICAL_MEMORY_RUN));
            Block->NumberOfRuns--;
        }
    }

    MmPhysicalMemoryBlock = Block;
}

static
VOID
MiReportPhysicalRuns(VOID)
{
    PPHYSICAL_MEMORY_DESCRIPTOR Block = MmPhysicalMemoryBlock;
    ULONG64 Base, Bytes;
    ULONG Run;

    if (Block == NULL)
        return;

    DbgPrint("Physical memory: %I64u MB in %lu ranges\n", ((ULONG64)Block->NumberOfPages << PAGE_SHIFT) / _1MB,
             Block->NumberOfRuns);
    for (Run = 0; Run < Block->NumberOfRuns; Run++)
    {
        Base = (ULONG64)Block->Run[Run].BasePage << PAGE_SHIFT;
        Bytes = (ULONG64)Block->Run[Run].PageCount << PAGE_SHIFT;
        DbgPrint("    %012I64x-%012I64x (%I64u %s)\n", Base, Base + Bytes - 1,
                 Bytes >= _1MB ? Bytes / _1MB : Bytes / _1KB, Bytes >= _1MB ? "MB" : "KB");
    }
}

static
VOID
MiReportBootImages(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PLIST_ENTRY Head = &LoaderBlock->LoadOrderListHead;
    PKLDR_DATA_TABLE_ENTRY First, Second;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
        Count++;

    if (Count < 2)
        return;

    First = CONTAINING_RECORD(Head->Flink, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
    Second = CONTAINING_RECORD(Head->Flink->Flink, KLDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
    DbgPrint("Boot images: %wZ at %p-%p, %wZ at %p-%p, %lu loaded\n", &First->BaseDllName, First->DllBase,
             (PUCHAR)First->DllBase + First->SizeOfImage - 1, &Second->BaseDllName, Second->DllBase,
             (PUCHAR)Second->DllBase + Second->SizeOfImage - 1, Count);
}

static
NTSTATUS
MiCreatePoolRegion(
    _In_ ULONG64 Bytes,
    _Out_ PVOID *Base)
{
    PMI_VAD Vad;
    ULONG64 Address;
    NTSTATUS Status;

    Status = MiSystemRegionCreate(&MiSystem, Bytes >> PAGE_SHIFT, TRUE, &Vad, &Address);
    *Base = (PVOID)(ULONG_PTR)Address;
    return Status;
}

static
ULONG64
MiClampBytes(
    _In_ ULONG64 Value,
    _In_ ULONG64 Minimum,
    _In_ ULONG64 Maximum)
{
    Value &= ~((ULONG64)(2 * _1MB) - 1);
    return (Value < Minimum) ? Minimum : ((Value > Maximum) ? Maximum : Value);
}

#define MI_DIRECT_CACHE_RUN MI_FRAME_CACHE_BATCH

static NTSTATUS
MiSetDirectRunCache(ULONG Frame, ULONG Count, ULONG Flags, ULONG64 Pending[2][2])
{
    ULONG64 Bases[2];
    PMI_PTE Slots[2][MI_DIRECT_CACHE_RUN];
    MI_PTE Updated[2][MI_DIRECT_CACHE_RUN];
    BOOLEAN Changed[2] = { FALSE, FALSE };
    BOOLEAN Break = FALSE;
    ULONG Index, Page;

    ASSERT(Count != 0 && Count <= MI_DIRECT_CACHE_RUN);

    Bases[0] = (ULONG64)(ULONG_PTR)MiArchMapFrame(Frame);
    Bases[1] = MiArchBootFrameAlias(Frame);

    for (Page = 0; Page < Count; Page++)
    {
        ULONG64 Addresses[2];

        Addresses[0] = (ULONG64)(ULONG_PTR)MiArchMapFrame(Frame + Page);
        Addresses[1] = MiArchBootFrameAlias(Frame + Page);
        if (Addresses[0] != Bases[0] + ((ULONG64)Page << PAGE_SHIFT))
            return STATUS_NOT_SUPPORTED;
        if ((Addresses[1] == 0 || Addresses[1] == Addresses[0]) != (Bases[1] == 0 || Bases[1] == Bases[0]))
            return STATUS_NOT_SUPPORTED;
        if (Bases[1] != 0 && Bases[1] != Bases[0] && Addresses[1] != Bases[1] + ((ULONG64)Page << PAGE_SHIFT))
            return STATUS_NOT_SUPPORTED;

        for (Index = 0; Index < RTL_NUMBER_OF(Addresses); Index++)
        {
            ULONG64 Physical;
            MI_PTE Entry;

            Slots[Index][Page] = NULL;
            if (Index != 0 && (Addresses[Index] == 0 || Addresses[Index] == Addresses[0]))
                continue;
            Slots[Index][Page] = MiPtLookup(&MiSystem.SystemSpace, Addresses[Index], NULL);
            if (Slots[Index][Page] == NULL)
            {
                if (Index == 0 ||
                    (MiPtTranslate(&MiSystem.SystemSpace, Addresses[Index], &Physical, NULL) &&
                     (Physical >> PAGE_SHIFT) == Frame + Page))
                    return STATUS_NOT_SUPPORTED;
                continue;
            }
            Entry = MiArchPteRead(Slots[Index][Page]);
            if (!MiArchPteIsValid(Entry) || MiArchPteFrame(Entry) != Frame + Page)
            {
                if (Index == 0)
                    return STATUS_NOT_SUPPORTED;
                Slots[Index][Page] = NULL;
                continue;
            }
            Updated[Index][Page] = MiArchPteWithCache(Entry, Flags);
            if ((MiArchPteLeafFlags(Updated[Index][Page]) & MI_LEAF_CACHE_MASK) != Flags)
                return STATUS_NOT_SUPPORTED;
            if (Updated[Index][Page] == Entry)
                Slots[Index][Page] = NULL;
            else
                Changed[Index] = TRUE;
            if (Slots[Index][Page] != NULL && MiArchPteNeedsBreak(Entry, Updated[Index][Page]))
                Break = TRUE;
        }
    }
    if (Changed[0] || Changed[1])
        KeInvalidateRangeAllCaches((PVOID)(ULONG_PTR)Bases[0], Count << PAGE_SHIFT);
    for (Index = 0; Index < RTL_NUMBER_OF(Bases); Index++)
    {
        if (!Changed[Index])
            continue;
        if (Break)
        {
            for (Page = 0; Page < Count; Page++)
            {
                if (Slots[Index][Page] != NULL)
                    MiArchPteWrite(Slots[Index][Page], 0);
            }
            MiArchTlbInvalidate(Bases[Index], Count, TRUE);
        }
        for (Page = 0; Page < Count; Page++)
        {
            if (Slots[Index][Page] != NULL)
                MiArchPteWrite(Slots[Index][Page], Updated[Index][Page]);
        }
        if (Break)
            continue;
        ASSERT(Pending[Index][1] == 0 || Pending[Index][1] <= Bases[Index]);
        if (Pending[Index][1] == 0)
            Pending[Index][0] = Bases[Index];
        Pending[Index][1] = Bases[Index] + ((ULONG64)Count << PAGE_SHIFT);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MiSetDirectFrameCache(ULONG Frame, ULONG Count, ULONG Flags)
{
    ULONG64 Pending[2][2] = { { 0, 0 }, { 0, 0 } };
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    if (Frame >= MiSystem.Pfn.DirectFrames)
        return STATUS_SUCCESS;
    if (Count > MiSystem.Pfn.DirectFrames - Frame)
        Count = MiSystem.Pfn.DirectFrames - Frame;
    while (Count != 0 && NT_SUCCESS(Status))
    {
        ULONG Run = (Count < MI_DIRECT_CACHE_RUN) ? Count : MI_DIRECT_CACHE_RUN;

        Status = MiSetDirectRunCache(Frame, Run, Flags, Pending);
        Frame += Run;
        Count -= Run;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Pending); Index++)
    {
        if (Pending[Index][1] == 0)
            continue;
        ASSERT(Pending[Index][1] > Pending[Index][0]);
        MiArchTlbInvalidate(Pending[Index][0], (Pending[Index][1] - Pending[Index][0]) >> PAGE_SHIFT, TRUE);
    }
    return Status;
}

static NTSTATUS
MiPrepareDirectMap(VOID)
{
    PMI_ADDRESS_SPACE Space = &MiSystem.SystemSpace;
    ULONG64 Alias, Frame, Pages = MiSystem.Arch->Level[0].EntryCount;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!(MiArchPteLeafFlags(MiArchPteMakeLeaf(0, MI_PROT_READWRITE, MI_LEAF_NOCACHE)) & MI_LEAF_NOCACHE))
        return STATUS_SUCCESS;
    Alias = MiReserveSystemPtes(&MiSystem, 1);
    if (Alias == 0)
        return STATUS_NO_MEMORY;
    for (Frame = 0; Frame < MiSystem.Pfn.DirectFrames; Frame += Pages)
    {
        ULONG64 VirtualAddress = (ULONG64)(ULONG_PTR)MiArchMapFrame(Frame);
        ULONG ParentFrame;
        PMI_PTE Slot = MiPtLookupLevel(Space, VirtualAddress, 1, &ParentFrame);
        MI_FRAME_NUMBER Parent;

        if (Slot == NULL || !MiArchPteIsBlock(MiArchPteRead(Slot), 1))
            continue;
        Parent = ParentFrame;
        Status = MiSystemMapFrames(&MiSystem, Alias, &Parent, 1, MI_PROT_READWRITE, 0, FALSE);
        if (!NT_SUCCESS(Status))
            break;
        Status = MiPtSplitBootBlock(Space, VirtualAddress,
                                    (PMI_PTE)(ULONG_PTR)(Alias + ((ULONG_PTR)Slot & (PAGE_SIZE - 1))),
                                    ParentFrame);
        MiSystemUnmap(&MiSystem, Alias, 1, FALSE);
        if (!NT_SUCCESS(Status))
            break;
    }
    MiReleaseSystemPtes(&MiSystem, Alias, 1);
    return Status;
}

static
ULONG64
MiProcessTlbProcessors(
    _In_ PVOID Owner)
{
    PEPROCESS Process = Owner;

    KeMemoryBarrier();
    return (ULONG64)KiProcessActiveProcessors(&Process->Pcb)[0];
}

static
VOID
MiInitializePhase0(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PMEMORY_ALLOCATION_DESCRIPTOR Largest;
    ULONG64 LargestEnd;
    ULONG64 PhysicalBytes;
    ULONG64 NonPagedBytes, PagedBytes, SystemPteBytes, InitialPteBytes;
    ULONG64 SharedPhysical;
    PEPROCESS Process = PsGetCurrentProcess();
    ULONG FirstFrame, FrameCount, PfnPages, PfnFirst, ExecPages;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    PMI_PFN PfnArray;

    MmSystemRangeStart = (PVOID)(ULONG_PTR)MiArchDescribe()->SystemAddressStart;
    MmUserProbeAddress = (ULONG_PTR)MI_USER_PROBE_ADDRESS;
    MmHighestUserAddress = (PVOID)MI_HIGHEST_USER_ADDRESS;
    MmCriticalSectionTimeout.QuadPart = -(LONGLONG)MmCritsectTimeoutSeconds * 10000000LL;
    KeInitializeMutant(&MmSystemLoadLock, FALSE);
    MiPageFileCreationInitialize();

    DbgPrint("Memory manager: starting\n");
    MiClipMemoryDescriptors(LoaderBlock);
    Largest = MiScanMemoryDescriptors(LoaderBlock, &LargestEnd);
    if (Largest == NULL || MmNumberOfPhysicalPages < MI_MINIMUM_PHYSICAL_PAGES)
        KeBugCheckEx(INSTALL_MORE_MEMORY, MmNumberOfPhysicalPages, MmLowestPhysicalPage, MmHighestPhysicalPage, 0);

    FirstFrame = (ULONG)MmLowestPhysicalPage;
    FrameCount = (ULONG)(MmHighestPhysicalPage + 1);
    PfnPages = (ULONG)BYTES_TO_PAGES((ULONG64)(FrameCount - FirstFrame) * sizeof(MI_PFN));
    ExecPages = (ULONG)BYTES_TO_PAGES(((ULONG64)(FrameCount - FirstFrame) + 31) / 32 * sizeof(LONG));

    if (LargestEnd - Largest->BasePage < PfnPages + ExecPages + 1024)
        KeBugCheckEx(INSTALL_MORE_MEMORY, MmNumberOfPhysicalPages, PfnPages, (ULONG_PTR)(LargestEnd - Largest->BasePage), 1);

    PfnFirst = (ULONG)(LargestEnd - PfnPages - ExecPages);
    PfnArray = MiArchMapFrame(PfnFirst);

    Status = MiSystemInitialize(&MiSystem, PfnArray, FirstFrame, FrameCount, MI_PFN_CPU_CACHES,
                                (LONG64)MmNumberOfPhysicalPages);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x494E4954, (ULONG_PTR)Status, 0, 0);

    DbgPrint("Page frame database: %lu MB at %012I64x for %lu frames from %lx\n", PfnPages >> (20 - PAGE_SHIFT),
             (ULONG64)PfnFirst << PAGE_SHIFT, FrameCount - FirstFrame, FirstFrame);
    RtlZeroMemory(MiArchMapFrame(PfnFirst + PfnPages), (SIZE_T)ExecPages << PAGE_SHIFT);
    MiPfnDbSetExecClean(&MiSystem.Pfn, (volatile LONG *)MiArchMapFrame(PfnFirst + PfnPages));
    MiPfnMarkInUse(&MiSystem.Pfn, PfnFirst, PfnPages + ExecPages);

    MiBootRootFrame = MiArchBootRootFrame();
    Status = MiAddressSpaceAdopt(&MiSystem, &MiSystem.SystemSpace, (ULONG)MiBootRootFrame, TRUE);
    if (NT_SUCCESS(Status))
        Status = MiSystemAdoptBootMappings(&MiSystem);

    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x41444F50, (ULONG_PTR)Status, (ULONG_PTR)MiBootRootFrame, 0);

    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead;
         Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR,
                                                                     ListEntry);

        if (Descriptor->PageCount == 0 || MiMemoryTypeIsInvisible(Descriptor->MemoryType))
            continue;

        if (MiMemoryTypeIsFree(Descriptor->MemoryType))
            MiPfnDbAddRange(&MiSystem.Pfn, (ULONG)Descriptor->BasePage, (ULONG)Descriptor->PageCount);
        else
            MiPfnMarkInUse(&MiSystem.Pfn, (ULONG)Descriptor->BasePage, (ULONG)Descriptor->PageCount);
    }

    DbgPrint("Boot page tables adopted: root at %012I64x, %I64d tables, %lu regions, %I64u MB free\n",
             MiBootRootFrame << PAGE_SHIFT, MiSystem.SystemSpace.PageTablePages,
             (ULONG)MiSystem.SystemSpace.VadRoot.NodeCount, MiPfnAvailablePages(&MiSystem.Pfn) >> (20 - PAGE_SHIFT));
    Status = MiSystemReserveTopLevelHole(&MiSystem);
    if (NT_SUCCESS(Status))
        Status = MiSystemReserveSessionRange(&MiSystem);
    if (NT_SUCCESS(Status))
        Status = MiSystemPopulateTopLevel(&MiSystem);
    if (NT_SUCCESS(Status) && MiSystem.SessionEnd > MiSystem.SessionStart)
    {
        MmSessionBase = (PVOID)(ULONG_PTR)MiSystem.SessionStart;
        MmSessionSize = (SIZE_T)(MiSystem.SessionEnd - MiSystem.SessionStart + 1);
    }
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x544F504C, (ULONG_PTR)Status, 0, 0);

    PhysicalBytes = (ULONG64)MmNumberOfPhysicalPages << PAGE_SHIFT;
    if (MiSystem.Arch->VirtualAddressBits > 32)
    {
        /* The arena never takes more than an eighth of the system half. */
        ULONG64 SystemBytes = MiSystem.Arch->SystemAddressEnd - MiSystem.Arch->SystemAddressStart + 1;

        SystemPteBytes = MI_SYSPTE_64BIT_PAGES << PAGE_SHIFT;
        if (SystemPteBytes > SystemBytes / 8)
            SystemPteBytes = SystemBytes / 8;
        InitialPteBytes = SystemPteBytes;
        /* TODO: INFO_NEEDED: cap allocations like the MaximumNonPagedPoolThreshold derived from physical memory; this window only reserves address space */
        NonPagedBytes = MiClampBytes(PhysicalBytes * 2, 64 * _1MB, 128ULL * _1GB);
        PagedBytes = MiClampBytes(PhysicalBytes, 128 * _1MB, 4ULL * _1GB);
    }
    else
    {
        /* System PTE demand (kernel stacks, device and display mappings,
         * driver images) does not shrink with physical memory. */
        SystemPteBytes = 512 * _1MB;
        InitialPteBytes = MI_SYSPTE_32BIT_INITIAL_BYTES;
        NonPagedBytes = MiClampBytes(PhysicalBytes / 8, 64 * _1MB, 128 * _1MB);
        PagedBytes = MiClampBytes(PhysicalBytes / 8, 64 * _1MB, 128 * _1MB);
    }

    if (MiSystem.Arch->SystemPteBytes != 0)
        SystemPteBytes = InitialPteBytes = MiSystem.Arch->SystemPteBytes;

    Status = MiSystemPtesInitialize(&MiSystem, InitialPteBytes >> PAGE_SHIFT, MI_SYSPTE_CPU_CACHES);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x53505445, (ULONG_PTR)Status, 0, 0);
    if (SystemPteBytes > InitialPteBytes)
        MiSystemPtesAllowGrowth(&MiSystem, SystemPteBytes >> PAGE_SHIFT, MI_SYSPTE_32BIT_GROW_BYTES >> PAGE_SHIFT);

    Status = MiSystemImagesInitialize(&MiSystem, MI_SYSTEM_IMAGE_BYTES >> PAGE_SHIFT);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x53494D47, (ULONG_PTR)Status, 0, 0);

    Status = MiPrepareDirectMap();
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x53505445, (ULONG_PTR)Status, 0, 0);

    if (MiSystem.Pfn.DirectFrames < MiSystem.Pfn.FrameCount)
    {
        ULONG64 Window = MiReserveSystemPtes(&MiSystem, PAGE_SIZE / sizeof(PMI_PTE));

        if (Window != 0 && !NT_SUCCESS(MiSystemAttachFrameWindow(&MiSystem, Window)))
            MiReleaseSystemPtes(&MiSystem, Window, PAGE_SIZE / sizeof(PMI_PTE));
    }

    MiDbgInitializeMapping();
    MiSystem.SystemPtes->DefaultStackPages = KERNEL_STACK_SIZE >> PAGE_SHIFT;
    MmNumberOfSystemPtes = (ULONG)(SystemPteBytes >> PAGE_SHIFT);

    Status = MiCreatePoolRegion(NonPagedBytes, &MmNonPagedPoolStart);
    if (NT_SUCCESS(Status))
        Status = MiCreatePoolRegion(PagedBytes, &MmPagedPoolStart);

    if (NT_SUCCESS(Status))
    {
        Status = MiSystemCommitPinned(&MiSystem, (ULONG64)(ULONG_PTR)MmNonPagedPoolStart,
                                      (ULONG)(MI_BOOT_RESIDENT_POOL_BYTES >> PAGE_SHIFT), MI_PROT_READWRITE);
    }

    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x504F4F4C, (ULONG_PTR)Status, 0, 0);

    MmSizeOfNonPagedPoolInBytes = MI_BOOT_RESIDENT_POOL_BYTES;
    MmMaximumNonPagedPoolInBytes = (SIZE_T)NonPagedBytes;
    MmNonPagedPoolExpansionStart = (PVOID)((PUCHAR)MmNonPagedPoolStart + MI_BOOT_RESIDENT_POOL_BYTES);
    MmNonPagedPoolEnd = (PVOID)((PUCHAR)MmNonPagedPoolStart + NonPagedBytes);
    MmSizeOfPagedPoolInBytes = (SIZE_T)PagedBytes;
    MmPagedPoolEnd = (PVOID)((PUCHAR)MmPagedPoolStart + PagedBytes - 1);
    MmNonPagedSystemStart = MmNonPagedPoolStart;

    MiPoolLayout.NonPagedResidentBase = MmNonPagedPoolStart;
    MiPoolLayout.NonPagedResidentBytes = MI_BOOT_RESIDENT_POOL_BYTES;
    MiPoolLayout.NonPagedSharedBase = MmNonPagedPoolExpansionStart;
    MiPoolLayout.NonPagedSharedBytes = (SIZE_T)(NonPagedBytes - MI_BOOT_RESIDENT_POOL_BYTES);
    MiPoolLayout.PagedBase = MmPagedPoolStart;
    MiPoolLayout.PagedBytes = (SIZE_T)PagedBytes;

    DbgPrint("Kernel address space: system mappings at %p, nonpaged pool at %p (%I64u MB), "
             "paged pool at %p (%I64u MB)\n", (PVOID)(ULONG_PTR)MiSystem.SystemPtes->Chunk[0].Base, MmNonPagedPoolStart,
             NonPagedBytes / _1MB, MmPagedPoolStart, PagedBytes / _1MB);
#ifdef KERNEL_ASAN
    Status = KasanInitializePool(0, MmNonPagedPoolStart, (SIZE_T)NonPagedBytes);
    if (NT_SUCCESS(Status))
        Status = KasanInitializePool(1, MmPagedPoolStart, (SIZE_T)PagedBytes);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(PHASE0_INITIALIZATION_FAILED, Status, 0, 0, 0);
    DbgPrint("KASAN: pool shadow initialized\n");
#endif
    ASSERT(!MiPoolReady);
    InitializePool(NonPagedPool, 0);
    InitializePool(PagedPool, 0);
    MiPoolReady = TRUE;

    if (!MiPtTranslate(&MiSystem.SystemSpace, (ULONG64)KI_USER_SHARED_DATA, &SharedPhysical, NULL))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x4B555352, 0, 0, 0);

    Status = MiProcessManagerInitializeEx(&MiSystem, &MiProcessManager, (ULONG)(SharedPhysical >> PAGE_SHIFT),
                                          (ULONG64)KI_USER_SHARED_DATA);
    if (NT_SUCCESS(Status))
        Status = MiProcessAdopt(&MiSystem, &MiProcessManager, &MiSystemProcess, (ULONG)MiBootRootFrame);

    if (!NT_SUCCESS(Status))
        KeBugCheckEx(MEMORY_MANAGEMENT, 0x50524F43, (ULONG_PTR)Status, 0, 0);

    {
        MI_FRAME_NUMBER SharedFrame = (MI_FRAME_NUMBER)(SharedPhysical >> PAGE_SHIFT);
        ULONG64 SharedAlias = MiReserveSystemPtes(&MiSystem, 1);

        if (SharedAlias == 0 ||
            !NT_SUCCESS(MiSystemMapFrames(&MiSystem, SharedAlias, &SharedFrame, 1, MI_PROT_READWRITE, 0, FALSE)))
        {
            KeBugCheckEx(MEMORY_MANAGEMENT, 0x4B555341, SharedAlias, 0, 0);
        }

        MmWriteableSharedUserData = (PKUSER_SHARED_DATA)(ULONG_PTR)SharedAlias;

        if (MiSystem.Arch->SharedUserDataReadOnly)
        {
            Status = MiSystemProtect(&MiSystem, (ULONG64)KI_USER_SHARED_DATA, 1, MI_PROT_READONLY);
            if (!NT_SUCCESS(Status))
                KeBugCheckEx(MEMORY_MANAGEMENT, 0x4B555350, (ULONG_PTR)Status, 0, 0);
        }
    }

    MmWriteableSharedUserData->NtProductType =
        (MmProductType == (((ULONG)L'a' << 16) | L'L')) ? NtProductLanManNt :
        (MmProductType == (((ULONG)L'e' << 16) | L'S')) ? NtProductServer : NtProductWinNt;
    MmWriteableSharedUserData->ProductTypeIsValid = TRUE;
    /* Publish the installed-page count as well as the system-information
     * query. Graphics memory budgets and user drivers read this shared field;
     * leaving it zero makes them select minimum-memory limits. */
    MmWriteableSharedUserData->NumberOfPhysicalPages =
        (ULONG)min((ULONGLONG)MmNumberOfPhysicalPages, (ULONGLONG)MAXULONG);
    MmWriteableSharedUserData->FullNumberOfPhysicalPages = MmNumberOfPhysicalPages;

    MmWriteableSharedUserData->LargePageMinimum = MiSystem.Arch->SupportsLargePages
        ? (ULONG)MiSystem.Arch->LargePageSize : 0;

    Process->Vm.Instance.VmWorkingSetList = (PVOID)&MiSystemProcess;
    KPROCESS_DTB0(&Process->Pcb) = (ULONG_PTR)(MiBootRootFrame << PAGE_SHIFT);
    KPROCESS_DTB1(&Process->Pcb) = (ULONG_PTR)(MiBootRootFrame << PAGE_SHIFT);

    if (PsIdleProcess != NULL && PsIdleProcess != Process)
    {
        PsIdleProcess->Vm.Instance.VmWorkingSetList = (PVOID)&MiSystemProcess;
        KPROCESS_DTB0(&PsIdleProcess->Pcb) = KPROCESS_DTB0(&Process->Pcb);
        KPROCESS_DTB1(&PsIdleProcess->Pcb) = KPROCESS_DTB1(&Process->Pcb);
    }

    /* FIXME: the entries are laid out as MI_PFN, not as the Windows MMPFN. */
    MmPfnDatabase = (PMMPFN)MiSystem.Pfn.Pfn;
    MmAvailablePages = (PFN_NUMBER)MiPfnAvailablePages(&MiSystem.Pfn);
    MmResidentAvailablePages = MmAvailablePages;
    MiSystem.CommitLimit = (LONG64)MmAvailablePages + MI_ATOMIC_READ64(&MiSystem.CommittedPages);
    MiSystem.UnusedSegmentLimit = MI_NT_UNUSED_SEGMENT_LIMIT;
    {
        SIZE_T MetadataBudget = ((SIZE_T)MiSystem.Pfn.FrameCount * PAGE_SIZE) >> MI_NT_UNUSED_SEGMENT_METADATA_SHIFT;
        SIZE_T WorstCaseEntry = sizeof(MI_SEGMENT) + sizeof(MI_CHUNK_INDEX);
        ULONG HardLimit = (ULONG)(MetadataBudget / WorstCaseEntry);

        if (HardLimit < MI_NT_UNUSED_SEGMENT_METADATA_MIN)
            HardLimit = MI_NT_UNUSED_SEGMENT_METADATA_MIN;
        if (HardLimit > MI_NT_UNUSED_SEGMENT_METADATA_MAX)
            HardLimit = MI_NT_UNUSED_SEGMENT_METADATA_MAX;
        MiSystem.UnusedSegmentHardLimit = HardLimit;
    }
    MiSystem.ChargeOwnerCommit = MiChargeProcessCommit;
    MiSystem.ReturnOwnerCommit = MiReturnProcessCommit;
    MiSystem.OwnerProcessors = MiProcessTlbProcessors;
    MmTotalCommitLimit = (SIZE_T)MiSystem.CommitLimit;
    MmTotalCommitLimitMaximum = MmTotalCommitLimit;
    MmtotalCommitLimitMaximum = MmTotalCommitLimit;
    MmLowMemoryThreshold = MmNumberOfPhysicalPages / 32;
    MmHighMemoryThreshold = MmNumberOfPhysicalPages / 8;
    MmReadClusterSize = MI_MAX_FILE_IO_PAGES - 1;
    MmSecondaryColors = 1;
    MmAllocationFragment = 64 * _1KB;

    DbgPrint("Memory: %I64u MB available, commit limit %I64d MB\n", (ULONG64)MmAvailablePages >> (20 - PAGE_SHIFT),
             MiSystem.CommitLimit >> (20 - PAGE_SHIFT));
    MiBuildPhysicalMemoryBlock(LoaderBlock);
    MiReportPhysicalRuns();
    MiInitializeLoadedModuleList(LoaderBlock);
    MiReportBootImages(LoaderBlock);
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
MmArmInitSystem(
    _In_ ULONG Phase,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    if (Phase == 0)
        MiInitializePhase0(LoaderBlock);

    return TRUE;
}

CODE_SEG("INIT")
BOOLEAN
NTAPI
MmInitSystem(
    _In_ ULONG Phase,
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);

    if (Phase != 1)
        return TRUE;

    if (!MiUserHalfCleared)
    {
        MiUserHalfCleared = TRUE;
        MiArchBootClearUserHalf(MiBootRootFrame);
    }

    if (!NT_SUCCESS(MiSectionInitialize()))
        return FALSE;

    if (!NT_SUCCESS(MiWorkerThreadsInitialize()))
        return FALSE;

    return TRUE;
}

VOID
NTAPI
MiArm64UnmapEarlyDeviceAliases(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    UNREFERENCED_PARAMETER(LoaderBlock);

    if (MiUserHalfCleared)
        return;

    MiUserHalfCleared = TRUE;
    MiArchBootClearUserHalf(MiBootRootFrame);
}

static
BOOLEAN
MiIsLoaderDataFrame(
    _In_ ULONG Frame)
{
    PMI_PFN Entry;

    if (Frame >= MiSystem.Pfn.FrameCount)
        return FALSE;

    Entry = &MiSystem.Pfn.Pfn[Frame];
    return (BOOLEAN)(Entry->State == MiPageActive && Entry->ShareCount == 1 && Entry->ReferenceCount == 1 &&
                     Entry->PteAddress == 0 &&
                     !(MI_PFN_FLAGS(Entry) & (MI_PFN_FLAG_PAGE_TABLE | MI_PFN_FLAG_PINNED)));
}

static
PMI_PTE
MiLoaderAliasSlot(
    _In_ ULONG Frame,
    _Out_ PULONG TableFrame,
    _Out_ PBOOLEAN Mapped)
{
    PMI_ADDRESS_SPACE Space = &MiSystem.SystemSpace;
    ULONG64 Alias = MiArchBootFrameAlias(Frame);
    ULONG64 Physical;
    PMI_PTE Slot;
    MI_PTE Pte;

    *TableFrame = 0;
    *Mapped = FALSE;
    if (Alias == 0 || (Frame < MiSystem.Pfn.DirectFrames && Alias == (ULONG64)(ULONG_PTR)MiArchMapFrame(Frame)))
        return NULL;

    Slot = MiPtLookup(Space, Alias, TableFrame);
    if (Slot == NULL)
    {
        *Mapped = (BOOLEAN)(MiPtTranslate(Space, Alias, &Physical, NULL) && (Physical >> PAGE_SHIFT) == Frame);
        return NULL;
    }

    Pte = MiArchPteRead(Slot);
    *Mapped = (BOOLEAN)(MiArchPteIsValid(Pte) && MiArchPteFrame(Pte) == Frame);
    return *Mapped ? Slot : NULL;
}

VOID
NTAPI
MmFreeLoaderBlock(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PMI_ADDRESS_SPACE Space = &MiSystem.SystemSpace;
    PMI_PHYSICAL_RANGE Ranges;
    ULONG Count = 0, Index, Frame, TableFrame;
    ULONG64 Freed = 0, Cleared = 0;
    PLIST_ENTRY Entry;
    BOOLEAN Mapped;
    PMI_PTE Slot;

    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead;
         Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR,
                                                                     ListEntry);

        if (Descriptor->PageCount != 0 && MiMemoryTypeIsLoaderData(Descriptor->MemoryType))
            Count++;
    }

    if (Count == 0)
        return;

    Ranges = ExAllocatePoolWithTag(NonPagedPool, Count * sizeof(*Ranges), 'dLmM');
    if (Ranges == NULL)
        return;

    Index = 0;
    for (Entry = LoaderBlock->MemoryDescriptorListHead.Flink;
         Entry != &LoaderBlock->MemoryDescriptorListHead && Index < Count;
         Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR,
                                                                     ListEntry);

        if (Descriptor->PageCount == 0 || !MiMemoryTypeIsLoaderData(Descriptor->MemoryType))
            continue;

        Ranges[Index].BasePage = Descriptor->BasePage;
        Ranges[Index].PageCount = Descriptor->PageCount;
        Ranges[Index].Flags = 0;
        Index++;
    }
    Count = Index;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    for (Index = 0; Index < Count; Index++)
    {
        for (Frame = (ULONG)Ranges[Index].BasePage;
             Frame < Ranges[Index].BasePage + Ranges[Index].PageCount;
             Frame++)
        {
            if (!MiIsLoaderDataFrame(Frame))
                continue;

            Slot = MiLoaderAliasSlot(Frame, &TableFrame, &Mapped);
            if (Slot == NULL)
                continue;

            MiPtWrite(Space, MiArchBootFrameAlias(Frame), Slot, TableFrame, 0);
            Cleared++;
        }
    }
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    if (Cleared != 0)
        MiArchTlbInvalidateAll(TRUE);

    for (Index = 0; Index < Count; Index++)
    {
        for (Frame = (ULONG)Ranges[Index].BasePage;
             Frame < Ranges[Index].BasePage + Ranges[Index].PageCount;
             Frame++)
        {
            if (!MiIsLoaderDataFrame(Frame))
                continue;

            MiLoaderAliasSlot(Frame, &TableFrame, &Mapped);
            if (Mapped)
                continue;

            MiPfnShareDecrement(&MiSystem.Pfn, Frame, TRUE);
            Freed++;
        }
    }

    ExFreePoolWithTag(Ranges, 'dLmM');

    MmResidentAvailablePages += (PFN_NUMBER)Freed;
    MmAvailablePages = (PFN_NUMBER)MiPfnAvailablePages(&MiSystem.Pfn);
    MI_ATOMIC_ADD64(&MiSystem.CommitLimit, (LONG64)Freed);
    MmTotalCommitLimit = (SIZE_T)MI_ATOMIC_READ64(&MiSystem.CommitLimit);
    MmTotalCommitLimitMaximum += (SIZE_T)Freed;
    MmtotalCommitLimitMaximum = MmTotalCommitLimitMaximum;
}

VOID
NTAPI
MmDumpArmPfnDatabase(
    _In_ BOOLEAN StatusOnly)
{
    UNREFERENCED_PARAMETER(StatusOnly);

    DbgPrint("Memory: %lu pages, %lu available, %lu standby, %lu modified, %lu committed of %lu\n",
             (ULONG)MmNumberOfPhysicalPages, (ULONG)MiPfnAvailablePages(&MiSystem.Pfn),
             (ULONG)MiPfnListCount(&MiSystem.Pfn, MiPageStandby), (ULONG)MiPfnListCount(&MiSystem.Pfn, MiPageModified),
             (ULONG)MI_ATOMIC_READ64(&MiSystem.CommittedPages), (ULONG)MiSystem.CommitLimit);
}
