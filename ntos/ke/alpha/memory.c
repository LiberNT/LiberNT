/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Reserve and publish shared data from the validated Alpha loader ownership plan
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "objects.h"
#include <mm/arch/alpha/hardware.h>
#include <mm/arch/alpha/reserve.h>

static MEMORY_ALLOCATION_DESCRIPTOR SharedReservation;
static BOOLEAN Prepared;

enum AlphaStartupError KiAlphaPrepareKernelMemory(uint64_t LoaderVa, uint64_t InfoVa,
    const AlphaStartupOps *Ops, const MI_ALPHA_PLATFORM *Platform,
    AlphaValidatedBoot *Boot, AlphaStartupReport *Report)
{
    const AlphaBootObjectLayout Layout = {sizeof(KPCR), FIELD_OFFSET(KPCR, Prcb), sizeof(KPROCESS), sizeof(KTHREAD)};
    AlphaMemoryRange Ranges[ALPHA_MAX_MEMORY_RANGES] = {{0}};
    PLOADER_PARAMETER_BLOCK Loader;
    PMEMORY_ALLOCATION_DESCRIPTOR Free = NULL;
    AlphaBootInfo Info;
    PLIST_ENTRY Entry;
    uint64_t First;
    uint32_t Count, Index;
    NTSTATUS Status;
    enum AlphaStartupError Error = KiAlphaValidateBoot(LoaderVa, InfoVa, Ops, &Layout, Boot, Report);
    if (Error) return Error;
    if (Prepared || !Platform)
        goto Reject;
    Loader = (PLOADER_PARAMETER_BLOCK)(ULONG_PTR)Boot->LoaderVa;
    for (Entry = Loader->MemoryDescriptorListHead.Flink;
         Entry != &Loader->MemoryDescriptorListHead; Entry = Entry->Flink)
    {
        PMEMORY_ALLOCATION_DESCRIPTOR Descriptor = CONTAINING_RECORD(Entry, MEMORY_ALLOCATION_DESCRIPTOR, ListEntry);
        if (Descriptor->MemoryType == LoaderFree && Descriptor->PageCount >= 3 &&
            (Free == NULL || Descriptor->PageCount > Free->PageCount))
            Free = Descriptor;
    }
    if (!Free) goto Reject;
    First = Free->BasePage + Free->PageCount - 3;
    Info = Boot->Info;
    Count = Info.MemoryRangeCount;
    for (Index = 0; Index < Count; ++Index)
        Ranges[Index] = ((const AlphaMemoryRange *)(ULONG_PTR)Info.MemoryRangesVa)[Index];
    if (!AlphaReserveBootPages(Ranges, &Count, ALPHA_MAX_MEMORY_RANGES, First, 3))
        goto Reject;
    Info.MemoryRangesVa = (ULONG_PTR)Ranges;
    Info.MemoryRangeCount = Count;
    Status = MiAlphaInitialize(&Info, (UCHAR)Loader->u.Alpha.PhysicalAddressBits, 1, Platform);
    if (!NT_SUCCESS(Status)) goto Reject;
    Report->Phase = 3;
    Status = MiAlphaAdoptBoot();
    if (NT_SUCCESS(Status))
        Status = MiAlphaInitializeSharedData(First, First + 1, First + 2);
    if (!NT_SUCCESS(Status)) goto Reject;
    if (Free->PageCount == 3)
        Free->MemoryType = LoaderMemoryData;
    else
    {
        SharedReservation.MemoryType = LoaderMemoryData;
        SharedReservation.BasePage = First;
        SharedReservation.PageCount = 3;
        Free->PageCount -= 3;
        SharedReservation.ListEntry.Flink = Free->ListEntry.Flink;
        SharedReservation.ListEntry.Blink = &Free->ListEntry;
        Free->ListEntry.Flink->Blink = &SharedReservation.ListEntry;
        Free->ListEntry.Flink = &SharedReservation.ListEntry;
        ++Report->DescriptorCount;
    }
    Report->FreePages -= 3;
    Report->ReservedPages += 3;
    Prepared = TRUE;
    return AlphaStartupOk;
Reject:
    Report->Error = AlphaStartupMemory;
    return AlphaStartupMemory;
}
