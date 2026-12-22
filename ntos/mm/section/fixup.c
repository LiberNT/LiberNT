/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Image base relocations applied to one page at a time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>

#define MI_FIXUP_BLOCK_HEADER  (2 * sizeof(ULONG))

typedef struct _MI_FIXUP
{
    USHORT Type;
    USHORT Offset;
    SHORT Adjustment;
    ULONG Bytes;
} MI_FIXUP, *PMI_FIXUP;

static
NTSTATUS
MiNextFixup(
    _In_reads_bytes_(BlockBytes) const UCHAR *Block,
    _In_ ULONG BlockBytes,
    _In_ ULONG Types,
    _Inout_ PULONG Position,
    _Out_ PMI_FIXUP Fixup)
{
    USHORT Entry;

    MI_ASSERT(*Position >= MI_FIXUP_BLOCK_HEADER);
    MI_ASSERT(*Position < BlockBytes);
    MI_ASSERT(((BlockBytes - *Position) & (sizeof(Entry) - 1)) == 0);
    RtlCopyMemory(&Entry, Block + *Position, sizeof(Entry));
    *Position += sizeof(Entry);
    Fixup->Type = Entry >> 12;
    Fixup->Offset = Entry & 0xFFF;
    Fixup->Adjustment = 0;
    if (!(Types & (1U << Fixup->Type)))
        return STATUS_NOT_SUPPORTED;
    switch (Fixup->Type)
    {
        case MI_FIXUP_ABSOLUTE:
            Fixup->Bytes = 0;
            return STATUS_SUCCESS;
        case MI_FIXUP_HIGH:
        case MI_FIXUP_LOW:
            Fixup->Bytes = sizeof(USHORT);
            return STATUS_SUCCESS;
        case MI_FIXUP_HIGHADJ:
            if (BlockBytes - *Position < sizeof(Fixup->Adjustment))
                return STATUS_INVALID_IMAGE_FORMAT;
            RtlCopyMemory(&Fixup->Adjustment, Block + *Position, sizeof(Fixup->Adjustment));
            *Position += sizeof(Fixup->Adjustment);
            Fixup->Bytes = sizeof(USHORT);
            return STATUS_SUCCESS;
        case MI_FIXUP_HIGHLOW:
            Fixup->Bytes = sizeof(ULONG);
            return STATUS_SUCCESS;
        case MI_FIXUP_DIR64:
        case MI_FIXUP_THUMB_MOV32:
            Fixup->Bytes = sizeof(ULONG64);
            return STATUS_SUCCESS;
        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static
ULONG64
MiRelocateThumbMov32(
    _In_ ULONG64 Pair,
    _In_ ULONG Delta)
{
    ULONG Movw = (ULONG)Pair;
    ULONG Movt = (ULONG)(Pair >> 32);
    ULONG Low, High, Value;

    Low = ((Movw & 0xF) << 12) | (((Movw >> 10) & 1) << 11) | (((Movw >> 28) & 7) << 8) | ((Movw >> 16) & 0xFF);
    High = ((Movt & 0xF) << 12) | (((Movt >> 10) & 1) << 11) | (((Movt >> 28) & 7) << 8) | ((Movt >> 16) & 0xFF);
    Value = ((High << 16) | Low) + Delta;
    Low = Value & 0xFFFF;
    High = Value >> 16;
    Movw = (Movw & ~0x70FF040FU) | ((Low >> 12) & 0xF) | (((Low >> 11) & 1) << 10) |
           (((Low >> 8) & 7) << 28) | ((Low & 0xFF) << 16);
    Movt = (Movt & ~0x70FF040FU) | ((High >> 12) & 0xF) | (((High >> 11) & 1) << 10) |
           (((High >> 8) & 7) << 28) | ((High & 0xFF) << 16);
    return ((ULONG64)Movt << 32) | Movw;
}

static
ULONG64
MiFixupValue(
    _In_ const MI_FIXUP *Fixup,
    _In_ ULONG64 Delta,
    _In_ ULONG64 Value)
{
    switch (Fixup->Type)
    {
        case MI_FIXUP_HIGH:
            return ((Value << 16) + Delta) >> 16;
        case MI_FIXUP_LOW:
            return Value + (USHORT)Delta;
        case MI_FIXUP_HIGHADJ:
            return ((Value << 16) + (ULONG64)(LONG64)Fixup->Adjustment + Delta + 0x8000) >> 16;
        case MI_FIXUP_THUMB_MOV32:
            return MiRelocateThumbMov32(Value, (ULONG)Delta);
        default:
            MI_ASSERT(Fixup->Type == MI_FIXUP_HIGHLOW || Fixup->Type == MI_FIXUP_DIR64);
            return Value + Delta;
    }
}

VOID
MiDeleteImageFixups(
    _In_ PMI_IMAGE_FIXUPS Fixups)
{
    while (Fixups->Originals != NULL)
    {
        PMI_FIXUP_ORIGINAL Original = Fixups->Originals;

        Fixups->Originals = Original->Next;
        MI_FREE(Original);
    }
    if (Fixups->Block != NULL)
        MI_FREE(Fixups->Block);
    if (Fixups->Edges != NULL)
        MI_FREE(Fixups->Edges);
    if (Fixups->Table != NULL)
        MI_FREE(Fixups->Table);
    MI_FREE(Fixups);
}

static
NTSTATUS
MiScanFixupBlock(
    _Inout_ PMI_IMAGE_FIXUPS Fixups,
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_reads_bytes_(BlockBytes) const UCHAR *Block,
    _In_ ULONG BlockBytes)
{
    ULONG Covered = Fixups->Edges[Page] & MI_FIXUP_CARRIED_MASK;
    ULONG Position = MI_FIXUP_BLOCK_HEADER;
    BOOLEAN Crossing = FALSE;

    while (Position < BlockBytes)
    {
        MI_FIXUP Fixup;
        NTSTATUS Status = MiNextFixup(Block, BlockBytes, Fixups->Types, &Position, &Fixup);

        if (!NT_SUCCESS(Status))
            return Status;
        if (Fixup.Bytes == 0)
            continue;
        if (Page == 0)
            return STATUS_NOT_SUPPORTED;
        if (Fixup.Offset < Covered)
            return STATUS_INVALID_IMAGE_FORMAT;
        if (Fixup.Offset + Fixup.Bytes <= PAGE_SIZE)
            continue;
        if (Page + 1 == Fixups->PageCount)
            return STATUS_ACCESS_VIOLATION;
        if (Crossing || !MiImagePageExists(Segment, Page + 1))
            return STATUS_INVALID_IMAGE_FORMAT;
        Crossing = TRUE;
        Fixups->Edges[Page + 1] |= (UCHAR)(Fixup.Offset + Fixup.Bytes - PAGE_SIZE);
        if (Fixup.Type == MI_FIXUP_THUMB_MOV32)
            Fixups->Edges[Page] |= MI_FIXUP_NEEDS_AFTER;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiIndexImageFixups(
    _Inout_ PMI_IMAGE_FIXUPS Fixups,
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG Length)
{
    ULONG64 NextPage = 0;
    ULONG Position = 0;

    while (Length - Position != 0 && Length - Position != MI_FIXUP_BLOCK_HEADER)
    {
        ULONG Header[2];
        ULONG64 Page;
        NTSTATUS Status;

        if (Length - Position < sizeof(Header))
            return STATUS_INVALID_IMAGE_FORMAT;
        RtlCopyMemory(Header, Fixups->Table + Position, sizeof(Header));
        Page = Header[0] >> PAGE_SHIFT;
        if (Header[1] <= sizeof(Header) || Header[1] > Length - Position ||
            (Header[1] & (sizeof(USHORT) - 1)) || (Header[0] & (PAGE_SIZE - 1)) ||
            Page < NextPage || Page >= Fixups->PageCount || !MiImagePageExists(Segment, Page))
            return STATUS_INVALID_IMAGE_FORMAT;
        Status = MiScanFixupBlock(Fixups, Segment, Page, Fixups->Table + Position, Header[1]);
        if (!NT_SUCCESS(Status))
            return Status;
        MI_ASSERT(Fixups->Block[Page] == 0);
        Fixups->Block[Page] = Position + 1;
        NextPage = Page + 1;
        Position += Header[1];
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MiCreateImageFixups(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_ ULONG Types,
    _Out_ PMI_IMAGE_FIXUPS *FixupsOut)
{
    ULONG64 PageCount = (ULONG64)MI_ATOMIC_READ64(&Segment->PageCount);
    PMI_IMAGE_FIXUPS Fixups;
    NTSTATUS Status = STATUS_SUCCESS;

    MI_ASSERT(Segment->Kind == MiSegmentImage);
    MI_ASSERT(Segment->Fixups == NULL);
    *FixupsOut = NULL;
    if (Length != 0 && (Offset > PageCount << PAGE_SHIFT || Length > (PageCount << PAGE_SHIFT) - Offset))
        return STATUS_INVALID_IMAGE_FORMAT;
    Fixups = MI_ALLOCATE(sizeof(*Fixups));
    if (Fixups == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Fixups, sizeof(*Fixups));
    Fixups->PageCount = PageCount;
    Fixups->Types = Types;

    if (Length != 0)
    {
        Fixups->Table = MI_ALLOCATE_PAGED(Length);
        Fixups->Block = MI_ALLOCATE_PAGED((SIZE_T)PageCount * sizeof(ULONG));
        Fixups->Edges = MI_ALLOCATE_PAGED((SIZE_T)PageCount);
        if (Fixups->Table == NULL || Fixups->Block == NULL || Fixups->Edges == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            RtlZeroMemory(Fixups->Block, (SIZE_T)PageCount * sizeof(ULONG));
            RtlZeroMemory(Fixups->Edges, (SIZE_T)PageCount);
            (VOID)MiSegmentMakeResident(Segment, Offset, Length);
            Status = MiReadImageSegment(Segment, Offset, Fixups->Table, Length);
            MI_ASSERT(Status != STATUS_INVALID_PARAMETER);
            if (Status == STATUS_ACCESS_VIOLATION)
                Status = STATUS_INVALID_IMAGE_FORMAT;
        }
        if (NT_SUCCESS(Status))
            Status = MiIndexImageFixups(Fixups, Segment, Length);
    }

    if (!NT_SUCCESS(Status))
    {
        MiDeleteImageFixups(Fixups);
        return Status;
    }
    *FixupsOut = Fixups;
    return STATUS_SUCCESS;
}

static
BOOLEAN
MiPageHoldsImageBase(
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 Page)
{
    return (BOOLEAN)(Fixups->BaseBytes != 0 && Page >= Fixups->BaseOffset >> PAGE_SHIFT &&
                     Page <= (Fixups->BaseOffset + Fixups->BaseBytes - 1) >> PAGE_SHIFT);
}

BOOLEAN
MiPageHasFixups(
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 Page)
{
    MI_ASSERT(Page < Fixups->PageCount);
    return (BOOLEAN)((Fixups->Block != NULL &&
                      (Fixups->Block[Page] != 0 || (Fixups->Edges[Page] & MI_FIXUP_CARRIED_MASK) != 0)) ||
                     MiPageHoldsImageBase(Fixups, Page));
}

BOOLEAN
MiSavePageEdges(
    _Inout_ PMI_IMAGE_FIXUPS Fixups,
    _In_ ULONG64 PageNumber,
    _In_reads_bytes_(PAGE_SIZE) const UCHAR *Page)
{
    PMI_FIXUP_ORIGINAL Original = MI_ALLOCATE_PAGED(sizeof(*Original));

    if (Original == NULL)
        return FALSE;
    MI_ASSERT(PageNumber < Fixups->PageCount);
    MI_ASSERT(MiFindPageEdges(Fixups, PageNumber) == NULL);
    Original->Page = PageNumber;
    RtlCopyMemory(Original->Head, Page, sizeof(Original->Head));
    RtlCopyMemory(Original->Tail, Page + PAGE_SIZE - sizeof(Original->Tail), sizeof(Original->Tail));
    Original->Next = Fixups->Originals;
    Fixups->Originals = Original;
    return TRUE;
}

const MI_FIXUP_ORIGINAL *
MiFindPageEdges(
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 PageNumber)
{
    const MI_FIXUP_ORIGINAL *Original = Fixups->Originals;

    while (Original != NULL && Original->Page != PageNumber)
        Original = Original->Next;
    return Original;
}

UCHAR
MiPageFixupEdges(
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 Page)
{
    MI_ASSERT(Page < Fixups->PageCount);
    return (Fixups->Edges != NULL) ? Fixups->Edges[Page] : 0;
}

static
VOID
MiApplyFixup(
    _In_ const MI_FIXUP *Fixup,
    _In_ ULONG64 Delta,
    _In_ LONG Start,
    _Inout_updates_bytes_(PAGE_SIZE) PUCHAR Page,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *Before,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *After)
{
    ULONG64 Value = 0;
    ULONG Index;

    MI_ASSERT(Fixup->Bytes <= MI_FIXUP_EDGE_BYTES);
    MI_ASSERT(Start > -(LONG)Fixup->Bytes);
    MI_ASSERT(Start < (LONG)PAGE_SIZE);
    if (Start >= 0 && Start + Fixup->Bytes <= PAGE_SIZE)
    {
        RtlCopyMemory(&Value, Page + Start, Fixup->Bytes);
        Value = MiFixupValue(Fixup, Delta, Value);
        RtlCopyMemory(Page + Start, &Value, Fixup->Bytes);
        return;
    }

    for (Index = 0; Index < Fixup->Bytes; Index++)
    {
        LONG At = Start + (LONG)Index;
        UCHAR Byte = (At < 0) ? Before[MI_FIXUP_EDGE_BYTES + At] :
                     (At < (LONG)PAGE_SIZE) ? Page[At] : After[At - PAGE_SIZE];

        Value |= (ULONG64)Byte << (8 * Index);
    }
    Value = MiFixupValue(Fixup, Delta, Value);
    for (Index = 0; Index < Fixup->Bytes; Index++)
    {
        LONG At = Start + (LONG)Index;

        if (At >= 0 && At < (LONG)PAGE_SIZE)
            Page[At] = (UCHAR)(Value >> (8 * Index));
    }
}

static
VOID
MiApplyBlockFixups(
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG BlockPosition,
    _In_ BOOLEAN Carried,
    _Inout_updates_bytes_(PAGE_SIZE) PUCHAR Page,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *Before,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *After)
{
    const UCHAR *Block = Fixups->Table + BlockPosition;
    UCHAR Tail[MI_FIXUP_EDGE_BYTES];
    ULONG Position = MI_FIXUP_BLOCK_HEADER;
    MI_FIXUP Crossing = { 0 };
    ULONG Header[2];

    RtlCopyMemory(Header, Block, sizeof(Header));
    RtlCopyMemory(Tail, Page + PAGE_SIZE - sizeof(Tail), sizeof(Tail));
    while (Position < Header[1])
    {
        MI_FIXUP Fixup;
        NTSTATUS Status = MiNextFixup(Block, Header[1], Fixups->Types, &Position, &Fixup);

        MI_ASSERT(NT_SUCCESS(Status));
        if (!NT_SUCCESS(Status))
            return;
        if (Fixup.Offset + Fixup.Bytes > PAGE_SIZE)
        {
            MI_ASSERT(Crossing.Bytes == 0);
            Crossing = Fixup;
        }
        else if (Fixup.Bytes != 0 && !Carried)
        {
            MiApplyFixup(&Fixup, Fixups->Delta, Fixup.Offset, Page, Before, After);
        }
    }

    MI_ASSERT(Crossing.Bytes != 0 || !Carried);
    if (Crossing.Bytes == 0)
        return;
    if (!Carried)
        RtlCopyMemory(Page + Crossing.Offset, Tail + sizeof(Tail) - (PAGE_SIZE - Crossing.Offset),
                      PAGE_SIZE - Crossing.Offset);
    MiApplyFixup(&Crossing, Fixups->Delta, (LONG)Crossing.Offset - (Carried ? (LONG)PAGE_SIZE : 0), Page, Before,
                 After);
}

VOID
MiApplyPageFixups(
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 PageNumber,
    _Inout_updates_bytes_(PAGE_SIZE) PUCHAR Page,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *Before,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *After)
{
    ULONG Index;

    MI_ASSERT(PageNumber < Fixups->PageCount);
    if (Fixups->Block != NULL)
    {
        if (Fixups->Edges[PageNumber] & MI_FIXUP_CARRIED_MASK)
        {
            MI_ASSERT(PageNumber != 0);
            MI_ASSERT(Fixups->Block[PageNumber - 1] != 0);
            MiApplyBlockFixups(Fixups, Fixups->Block[PageNumber - 1] - 1, TRUE, Page, Before, After);
        }
        if (Fixups->Block[PageNumber] != 0)
            MiApplyBlockFixups(Fixups, Fixups->Block[PageNumber] - 1, FALSE, Page, Before, After);
    }

    if (MiPageHoldsImageBase(Fixups, PageNumber))
    {
        for (Index = 0; Index < Fixups->BaseBytes; Index++)
        {
            ULONG64 At = Fixups->BaseOffset + Index;

            if (At >> PAGE_SHIFT == PageNumber)
                Page[At & (PAGE_SIZE - 1)] = (UCHAR)(Fixups->NewBase >> (8 * Index));
        }
    }
}
