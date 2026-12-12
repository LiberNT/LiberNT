/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/pagefile/pagefile.c
 * PURPOSE:     Paging file allocation and management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mm.h>

#if DBG || defined(MM_HOST_TEST)
static
VOID
MiAssertPageFile(_In_ PMI_PAGEFILE PageFile)
{
    ULONG Tail;

    MI_ASSERT(PageFile->Bitmap != NULL && PageFile->SlotCount != 0);
    MI_ASSERT((PageFile->Bitmap[0] & 1) != 0);
    MI_ASSERT(PageFile->SlotsInUse < PageFile->SlotCount);
    MI_ASSERT(PageFile->SlotsInUse <= PageFile->PeakSlotsInUse);
    MI_ASSERT(PageFile->PeakSlotsInUse < PageFile->SlotCount);
    MI_ASSERT(PageFile->Hint <= PageFile->SlotCount);
    Tail = (ULONG)(PageFile->SlotCount & 63);
    if (Tail != 0)
        MI_ASSERT((PageFile->Bitmap[PageFile->SlotCount >> 6] >> Tail) == 0);
}
#else
#define MiAssertPageFile(PageFile) ((VOID)0)
#endif

NTSTATUS
MiPageFileInitialize(
    _Out_ PMI_PAGEFILE PageFile,
    _In_ PMI_PAGEFILE_OPS Ops,
    _In_opt_ PVOID Context,
    _In_ ULONG64 SlotCount)
{
    SIZE_T Words;

    MI_ASSERT(SlotCount != 0);
    if (SlotCount > MI_PAGEFILE_SLOT_LIMIT)
        SlotCount = MI_PAGEFILE_SLOT_LIMIT;
    Words = (SIZE_T)((SlotCount + 63) / 64);
    RtlZeroMemory(PageFile, sizeof(*PageFile));
    PageFile->Bitmap = MI_ALLOCATE(Words * sizeof(ULONG64));
    if (PageFile->Bitmap == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(PageFile->Bitmap, Words * sizeof(ULONG64));
    PageFile->Bitmap[0] = 1;
    PageFile->SlotsInUse = 0;
    PageFile->SlotCount = SlotCount;
    PageFile->Ops = *Ops;
    PageFile->Context = Context;
    MI_SPIN_INIT(&PageFile->Lock);
    MiAssertPageFile(PageFile);
    return STATUS_SUCCESS;
}

NTSTATUS
MiPageFileExtend(
    _Inout_ PMI_PAGEFILE PageFile,
    _In_ ULONG64 SlotCount)
{
    SIZE_T Words;
    PULONG64 Bitmap;
    PULONG64 Old;
    KIRQL OldIrql;

    if (SlotCount > MI_PAGEFILE_SLOT_LIMIT)
        SlotCount = MI_PAGEFILE_SLOT_LIMIT;
    Words = (SIZE_T)((SlotCount + 63) / 64);
    Bitmap = MI_ALLOCATE(Words * sizeof(ULONG64));
    if (Bitmap == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Bitmap, Words * sizeof(ULONG64));

    MI_SPIN_ACQUIRE(&PageFile->Lock, &OldIrql);
    MiAssertPageFile(PageFile);

    if (SlotCount <= PageFile->SlotCount)
    {
        MI_SPIN_RELEASE(&PageFile->Lock, OldIrql);
        MI_FREE(Bitmap);
        return STATUS_SUCCESS;
    }

    RtlCopyMemory(Bitmap, PageFile->Bitmap, (SIZE_T)((PageFile->SlotCount + 63) / 64) * sizeof(ULONG64));
    Old = PageFile->Bitmap;
    PageFile->Bitmap = Bitmap;
    MI_ATOMIC_WRITE64((volatile LONG64 *)&PageFile->SlotCount, (LONG64)SlotCount);
    MiAssertPageFile(PageFile);

    MI_SPIN_RELEASE(&PageFile->Lock, OldIrql);

    MI_FREE(Old);
    return STATUS_SUCCESS;
}

VOID
MiPageFileUninitialize(
    _Inout_ PMI_PAGEFILE PageFile)
{
    if (PageFile->Bitmap != NULL)
    {
        MiAssertPageFile(PageFile);
        MI_FREE(PageFile->Bitmap);
    }

    PageFile->Bitmap = NULL;
}

ULONG64
MiPageFileReserveSlot(
    _Inout_ PMI_PAGEFILE PageFile)
{
    ULONG64 Slot = 0;
    ULONG64 Scanned;
    KIRQL OldIrql;

    MI_SPIN_ACQUIRE(&PageFile->Lock, &OldIrql);
    MiAssertPageFile(PageFile);

    for (Scanned = 0; Scanned < PageFile->SlotCount; Scanned++)
    {
        ULONG64 Candidate = (PageFile->Hint + Scanned) % PageFile->SlotCount;

        if ((PageFile->Bitmap[Candidate >> 6] >> (Candidate & 63)) & 1)
            continue;

        PageFile->Bitmap[Candidate >> 6] |= (ULONG64)1 << (Candidate & 63);
        PageFile->SlotsInUse++;
        if (PageFile->SlotsInUse > PageFile->PeakSlotsInUse)
            PageFile->PeakSlotsInUse = PageFile->SlotsInUse;
        PageFile->Hint = Candidate + 1;
        Slot = Candidate;
        break;
    }

    MI_ASSERT(Slot != 0 || PageFile->SlotsInUse == PageFile->SlotCount - 1);
    MI_ASSERT(Slot < MI_PAGEFILE_SLOT_LIMIT);
    MiAssertPageFile(PageFile);
    MI_SPIN_RELEASE(&PageFile->Lock, OldIrql);
    return Slot;
}

VOID
MiPageFileReleaseSlot(
    _Inout_ PMI_PAGEFILE PageFile,
    _In_ ULONG64 Slot)
{
    KIRQL OldIrql;

    if (Slot == 0)
        return;

    MI_SPIN_ACQUIRE(&PageFile->Lock, &OldIrql);
    MiAssertPageFile(PageFile);
    if (Slot >= PageFile->SlotCount)
    {
        MI_SPIN_RELEASE(&PageFile->Lock, OldIrql);
        return;
    }
    MI_ASSERT(PageFile->SlotsInUse != 0);
    MI_ASSERT(PageFile->SlotsInUse <= PageFile->PeakSlotsInUse);
    MI_ASSERT((PageFile->Bitmap[Slot >> 6] >> (Slot & 63)) & 1);
    PageFile->Bitmap[Slot >> 6] &= ~((ULONG64)1 << (Slot & 63));
    PageFile->SlotsInUse--;
    if (Slot < PageFile->Hint)
        PageFile->Hint = Slot;
    MiAssertPageFile(PageFile);
    MI_SPIN_RELEASE(&PageFile->Lock, OldIrql);
}
