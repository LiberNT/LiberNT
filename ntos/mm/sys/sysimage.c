/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The address range that the images of loaded drivers share with the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/misys.h>

static
BOOLEAN
MiFindUnmappedBootRange(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD_NODE Boot,
    _In_ ULONG64 Lowest,
    _In_ ULONG64 PageCount,
    _Out_ PULONG64 Vpn)
{
    const MI_ARCH_DESCRIPTOR *Arch = Space->System->Arch;
    ULONG Level = (ULONG)Arch->LargePageLevel + 1;
    ULONG64 Unit = 1ULL << (Arch->Level[Level].Shift - PAGE_SHIFT);
    ULONG64 Start = (Lowest + Unit - 1) & ~(Unit - 1);
    ULONG64 Next;

    MI_ASSERT(Start >= Boot->StartingVpn);
    for (Next = Start; Next + Unit - 1 <= Boot->EndingVpn; Next += Unit)
    {
        PMI_PTE Slot = MiPtLookupLevel(Space, Next << PAGE_SHIFT, Level, NULL);

        if (Slot != NULL && MiArchPteRead(Slot) != 0)
            Start = Next + Unit;
        else if (Next + Unit - Start >= PageCount)
        {
            *Vpn = Start;
            return TRUE;
        }
    }
    return FALSE;
}

NTSTATUS
MiSystemImagesInitialize(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG64 PageCount)
{
    const MI_ARCH_DESCRIPTOR *Arch = System->Arch;
    PMI_ADDRESS_SPACE Space = &System->SystemSpace;
    ULONG64 First, Lowest, Highest, Vpn = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    PMI_SYSTEM_IMAGES Images;
    PMI_VAD_NODE Boot;

    MI_ASSERT(System->SystemImages == NULL);
    MI_ASSERT(PageCount != 0);

    if (Arch->SystemImageBase == 0)
        return STATUS_SUCCESS;

    First = Arch->SystemImageBase >> PAGE_SHIFT;
    Lowest = First + System->Pfn.FrameCount;
    Highest = First + (1ULL << (Arch->Level[Arch->PagingLevels - 1].Shift - PAGE_SHIFT)) - 1;

    Images = MI_ALLOCATE(sizeof(*Images));
    if (Images == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Images, sizeof(*Images));
    MI_SPIN_INIT(&Images->Lock);

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    Boot = MiVadFind(&Space->VadRoot, First);
    if (Boot != NULL && Boot->EndingVpn >= Highest)
    {
        if (!MiFindUnmappedBootRange(Space, Boot, Lowest, PageCount, &Vpn))
            Status = STATUS_NO_MEMORY;
    }
    else if (!MiVadFindEmptyRangeEx(&Space->VadRoot, PageCount, MI_ALLOCATION_GRANULARITY >> PAGE_SHIFT, Lowest,
                                    Highest, FALSE, &Vpn))
    {
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        Images->Vad = MI_ALLOCATE(sizeof(*Images->Vad));
        if (Images->Vad == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            RtlZeroMemory(Images->Vad, sizeof(*Images->Vad));
            Images->Vad->Type = MiVadSystem;
            Images->Vad->Protection = MI_PROT_EXECUTE_READWRITE;
            Images->Vad->Node.StartingVpn = Vpn;
            Images->Vad->Node.EndingVpn = Vpn + PageCount - 1;
            if (!MiVadInsert(&Space->VadRoot, &Images->Vad->Node))
            {
                MI_FREE(Images->Vad);
                Status = STATUS_CONFLICTING_ADDRESSES;
            }
        }
    }
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    if (!NT_SUCCESS(Status))
    {
        MI_FREE(Images);
        return Status;
    }

    MI_ASSERT(Vpn >= Lowest && Vpn + PageCount - 1 <= Highest);
    Images->StartingVpn = Vpn;
    Images->EndingVpn = Vpn + PageCount - 1;
    MiVadRootInitialize(&Images->Allocations, Images->StartingVpn, Images->EndingVpn);
    System->SystemImages = Images;
    return STATUS_SUCCESS;
}

VOID
MiSystemImagesUninitialize(
    _Inout_ PMI_SYSTEM System)
{
    PMI_ADDRESS_SPACE Space = &System->SystemSpace;
    PMI_SYSTEM_IMAGES Images = System->SystemImages;

    if (Images == NULL)
        return;

    MI_ASSERT(Images->Allocations.NodeCount == 0);
    if (Images->Vad != NULL)
    {
        MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
        MiVadRemove(&Space->VadRoot, &Images->Vad->Node);
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        MI_FREE(Images->Vad);
    }
    System->SystemImages = NULL;
    MI_FREE(Images);
}

NTSTATUS
MiReserveSystemImage(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG PageCount,
    _Out_ PULONG64 Base)
{
    PMI_SYSTEM_IMAGES Images = System->SystemImages;
    PMI_VAD_NODE Node;
    BOOLEAN Found;
    ULONG64 Vpn;
    KIRQL OldIrql;

    if (Images == NULL)
        return MiReserveSystemPtesEx(System, PageCount, Base);

    *Base = 0;
    if (PageCount == 0)
        return STATUS_INVALID_PARAMETER;

    Node = MI_ALLOCATE(sizeof(*Node));
    if (Node == NULL)
        return STATUS_NO_MEMORY;
    RtlZeroMemory(Node, sizeof(*Node));

    MI_SPIN_ACQUIRE(&Images->Lock, &OldIrql);
    Found = MiVadFindEmptyRange(&Images->Allocations, PageCount, MI_ALLOCATION_GRANULARITY >> PAGE_SHIFT, &Vpn);
    if (Found)
    {
        Node->StartingVpn = Vpn;
        Node->EndingVpn = Vpn + PageCount - 1;
        Found = MiVadInsert(&Images->Allocations, Node);
        MI_ASSERT(Found);
    }
    MI_SPIN_RELEASE(&Images->Lock, OldIrql);

    if (!Found)
    {
        MI_FREE(Node);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    *Base = Vpn << PAGE_SHIFT;
    MI_ASSERT((*Base & (MI_ALLOCATION_GRANULARITY - 1)) == 0);
    MI_ASSERT(MiSystemImagesContain(System, *Base, PageCount));
    return STATUS_SUCCESS;
}

VOID
MiReleaseSystemImage(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG64 Base,
    _In_ ULONG PageCount)
{
    PMI_SYSTEM_IMAGES Images = System->SystemImages;
    ULONG64 Vpn = Base >> PAGE_SHIFT;
    PMI_VAD_NODE Node;
    KIRQL OldIrql;

    MI_ASSERT(MiSystemImagesContain(System, Base, PageCount));
    if (Images == NULL)
    {
        MiReleaseSystemPtes(System, Base, PageCount);
        return;
    }

    MI_SPIN_ACQUIRE(&Images->Lock, &OldIrql);
    Node = MiVadFind(&Images->Allocations, Vpn);
    MI_ASSERT(Node != NULL);
    MI_ASSERT(Node->StartingVpn == Vpn);
    MI_ASSERT(Node->EndingVpn == Vpn + PageCount - 1);
    MiVadRemove(&Images->Allocations, Node);
    MI_SPIN_RELEASE(&Images->Lock, OldIrql);
    MI_FREE(Node);
}

BOOLEAN
MiSystemImagesContain(
    _In_ PMI_SYSTEM System,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG64 PageCount)
{
    PMI_SYSTEM_IMAGES Images = System->SystemImages;
    ULONG64 Vpn = VirtualAddress >> PAGE_SHIFT;

    if (Images == NULL)
        return MiSystemPtesContain(System, VirtualAddress, PageCount);

    return PageCount != 0 && Vpn >= Images->StartingVpn && Vpn <= Images->EndingVpn &&
           PageCount - 1 <= Images->EndingVpn - Vpn;
}
