/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare PCI requirements and assignments in descriptor order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef struct _EXPECTED_RESOURCE
{
    UCHAR Type;
    UCHAR Option;
    USHORT Flags;
    ULONG Length;
    ULONG Alignment;
    ULONGLONG Maximum;
} EXPECTED_RESOURCE;

#define PCI_TAG(Number) {CmResourceTypeDevicePrivate, 0, 0, Number, 0, 0}
#define PCI_FIXED(Type, Flags, Length) {Type, IO_RESOURCE_PREFERRED, Flags, Length, 1, 0}
#define PCI_ALT(Type, Flags, Length, Alignment, Max) {Type, IO_RESOURCE_ALTERNATIVE, Flags, Length, Alignment, Max}

typedef union _PCI_CAPTURE
{
    IO_RESOURCE_REQUIREMENTS_LIST Requirements;
    CM_RESOURCE_LIST Resources;
    UCHAR Bytes[1024];
} PCI_CAPTURE;

static VOID
CheckDescriptor(ULONG Index, const EXPECTED_RESOURCE *Expected, UCHAR Type, UCHAR Share, USHORT Flags, ULONG *Data, BOOLEAN Assigned)
{
    UCHAR ExpectedType = Expected->Type;
    UCHAR ExpectedShare = ExpectedType == CmResourceTypeNull || ExpectedType == CmResourceTypeInterrupt ?
                          CmResourceShareShared : CmResourceShareDeviceExclusive;

    if (Assigned && !Expected->Length && (ExpectedType == CmResourceTypeMemory || ExpectedType == CmResourceTypePort))
        ExpectedType = CmResourceTypeNull;
    ok(Type == ExpectedType && Share == ExpectedShare && Flags == Expected->Flags,
       "#%lu type/share/flags %u/%u/%x expected %u/%u/%x\n", Index, Type, Share, Flags, ExpectedType, ExpectedShare, Expected->Flags);
    if (ExpectedType == CmResourceTypeDevicePrivate)
        ok(Data[0] == 1 && Data[1] == Expected->Length && Data[2] == 0, "#%lu tag %lx %lx %lx\n", Index, Data[0], Data[1], Data[2]);
    else if (ExpectedType == CmResourceTypeNull)
        ok(!Data[0] && Data[1] == (ExpectedShare == CmResourceShareShared ? MAXULONG : 0) && !Data[2],
           "#%lu null %lx %lx %lx\n", Index, Data[0], Data[1], Data[2]);
}

static BOOLEAN
CheckRequirements(PCI_CAPTURE *Buffer, ULONG Size, ULONG Bus, ULONG Slot, const EXPECTED_RESOURCE *Expected, ULONG Count, BOOLEAN Cached)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List = &Buffer->Requirements;
    ULONG Required = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors[Count]);

    ok(Size == Required, "Requirements size %lu expected %lu\n", Size, Required);
    if (Size < Required || Size > sizeof(*Buffer))
        return FALSE;
    ok_eq_ulong(List->ListSize, Required);
    ok_eq_uint(List->InterfaceType, PCIBus);
    ok_eq_ulong(List->BusNumber, Bus);
    ok_eq_ulong(List->SlotNumber, Slot);
    ok_eq_ulong(List->AlternativeLists, 1);
    ok_eq_uint(List->List->Version, 1);
    ok_eq_uint(List->List->Revision, 1);
    ok_eq_ulong(List->List->Count, Count);
    if (List->ListSize != Required || List->AlternativeLists != 1 || List->List->Count != Count)
        return FALSE;
    for (ULONG I = 0; I < Count; ++I)
    {
        const EXPECTED_RESOURCE *E = &Expected[I];
        PIO_RESOURCE_DESCRIPTOR D = &List->List->Descriptors[I];
        UCHAR Option = Cached && E->Type == CmResourceTypeNull ? IO_RESOURCE_PREFERRED : E->Option;

        CheckDescriptor(I, E, D->Type, D->ShareDisposition, D->Flags, D->u.DevicePrivate.Data, FALSE);
        ok(D->Option == Option, "#%lu option %x expected %x\n", I, D->Option, Option);
        if (E->Type == CmResourceTypeMemory || E->Type == CmResourceTypeMemoryLarge || E->Type == CmResourceTypePort)
        {
            ULONGLONG Base = D->u.Memory.MinimumAddress.QuadPart;
            ULONGLONG End = D->u.Memory.MaximumAddress.QuadPart;
            ULONGLONG Length = (ULONGLONG)E->Length << (E->Type == CmResourceTypeMemoryLarge ? 8 : 0);

            ok(D->u.Memory.Length == E->Length && D->u.Memory.Alignment == E->Alignment,
               "#%lu length/alignment %lx/%lx\n", I, D->u.Memory.Length, D->u.Memory.Alignment);
            if (E->Maximum)
                ok(!Base && End == E->Maximum, "#%lu variable range %I64x..%I64x\n", I, Base, End);
            else
                ok(Base && End >= Base && End - Base + 1 == Length, "#%lu fixed range %I64x..%I64x\n", I, Base, End);
        }
    }
    return TRUE;
}

static VOID
CheckAssignment(PCM_RESOURCE_LIST List, ULONG Size, ULONG Bus, const EXPECTED_RESOURCE *Expected, ULONG Count,
                PIO_RESOURCE_REQUIREMENTS_LIST Requirements, BOOLEAN Translated)
{
    PCM_PARTIAL_RESOURCE_LIST Partial = &List->List->PartialResourceList;
    ULONG N = 0, Required;

    for (ULONG I = 0; I < Count; ++I)
        if (Expected[I].Option != IO_RESOURCE_ALTERNATIVE)
            ++N;
    Required = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors[N]);
    ok(Size >= Required, "Assignment size %lu needs at least %lu\n", Size, Required);
    if (Size < FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors))
        return;
    ok_eq_ulong(List->Count, 1);
    ok_eq_uint(List->List->InterfaceType, PCIBus);
    ok_eq_ulong(List->List->BusNumber, Bus);
    ok_eq_uint(Partial->Version, 1);
    ok_eq_uint(Partial->Revision, 1);
    ok_eq_ulong(Partial->Count, N);
    if (Size < Required || List->Count != 1 || Partial->Count != N)
        return;
    N = 0;
    for (ULONG I = 0; I < Count; ++I)
    {
        const EXPECTED_RESOURCE *E = &Expected[I];
        PCM_PARTIAL_RESOURCE_DESCRIPTOR D = &Partial->PartialDescriptors[N];

        if (E->Option == IO_RESOURCE_ALTERNATIVE)
            continue;
        CheckDescriptor(N, E, D->Type, D->ShareDisposition, D->Flags, D->u.DevicePrivate.Data, TRUE);
        if (E->Type == CmResourceTypeInterrupt)
        {
            if (Translated)
                ok(D->u.Interrupt.Level && D->u.Interrupt.Vector && D->u.Interrupt.Affinity, "Empty translated interrupt\n");
            else
                ok(D->u.Interrupt.Level == 0x16 && D->u.Interrupt.Vector == 0x16 && D->u.Interrupt.Affinity == MAXULONG,
                   "Raw interrupt %lx/%lx/%Ix\n", D->u.Interrupt.Level, D->u.Interrupt.Vector, D->u.Interrupt.Affinity);
        }
        else if (E->Length && E->Type != CmResourceTypeDevicePrivate)
        {
            ULONGLONG Base = D->u.Memory.Start.QuadPart;
            ok(Base && D->u.Memory.Length == E->Length, "#%lu start/length %I64x/%lx\n", N, Base, D->u.Memory.Length);
            if (!E->Maximum && Requirements)
                ok_eq_ulonglong(Base, (ULONGLONG)Requirements->List->Descriptors[I].u.Memory.MinimumAddress.QuadPart);
        }
        ++N;
    }
}
