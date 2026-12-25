/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI boot and requested resources from IoAcpiResources.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

typedef struct
{
    UCHAR Type, Share;
    USHORT Flags;
    ULONGLONG Base, Maximum;
    ULONG Length, Alignment;
    UCHAR Option;
} EXPECTED;

#define MEM(Flags, Base, Size, Align, Max) {CmResourceTypeMemory, 1, Flags, Base, Max, Size, Align}
#define PORT(Flags, Base, Size, Align) {CmResourceTypePort, 1, Flags, Base, (Base) + (Size) - 1, Size, Align}
#define IRQ(Share, Flags, Vector, Policy, Option) {CmResourceTypeInterrupt, Share, Flags, Vector, 0, 0, Policy, Option}
#define DMA(Flags, Channel) {CmResourceTypeDma, 1, Flags, Channel}
#define FIXED_DMA(Channel, Line, Width) {CmResourceTypeDma, 1, CM_RESOURCE_DMA_V3, Channel, Line, Width}
#define TRANSLATED(Type, Base) {CmResourceTypeDevicePrivate, 0, 0x6000, Base, Type}
#define PRODUCER {CmResourceTypeDevicePrivate, 0, 1}

static const struct
{
    PCWSTR Id;
    ULONG Count;
    EXPECTED Items[9];
} Devices[] =
{
    {L"ACPI\\LBR0200", 1, {MEM(0x11, 0xd00000, 0x2000, 0x10, 0xd03eff)}},
    {L"ACPI\\LBR0201", 1, {MEM(0, 0xcf010000, 0x2000, 1, 0xcf013ffe)}},
    {L"ACPI\\LBR0202", 1, {MEM(1, 0xcf020000, 0x1000, 1, 0xcf020fff)}},
    {L"ACPI\\LBR0203", 1, {DMA(0x29, 5)}},
    {L"ACPI\\LBR0204", 1, {FIXED_DMA(6, 0x1234, 2)}},
    {L"ACPI\\LBR0205", 2, {IRQ(3, 0, 18, 2, 0), IRQ(3, 0, 19, 2, IO_RESOURCE_ALTERNATIVE)}},
    {L"ACPI\\LBR0206", 2, {MEM(5, 0xcf060000, 0x1000, 1, 0xcf060fff), TRANSLATED(3, 0xcf060000)}},
    {L"ACPI\\LBR0207", 3, {{CmResourceTypeMemory, 3, 0x20, 0x100000000, 0x100000fff, 0x1000, 1},
                           TRANSLATED(3, 0x110000000), PRODUCER}},
    {L"ACPI\\LBR0208", 3, {PORT(0x11, 0x760, 8, 8), PORT(5, 0x290, 4, 1), PORT(5, 0x2a0, 4, 4)}},
    {L"ACPI\\LBR0209", 1, {IRQ(1, 1, 5, 0, 0)}},
    {L"ACPI\\LBR020A", 6, {MEM(1, 0xcf0a0000, 0x1000, 1, 0xcf0a1ffe), PORT(0x11, 0x780, 8, 8), IRQ(3, 0, 20, 2, 0),
                           MEM(0x10, 0xd10000, 0x400, 1, 0xd106ff), DMA(0, 3), MEM(0, 0xcf0a2000, 0x2000, 1, 0xcf0a3fff)}},
    {L"ACPI\\LBR020C", 2, {MEM(0, 0xcf0c0000, 0x1000, 1, 0xcf0c1ffe), PORT(0x11, 0x7c0, 8, 8)}},
    {L"ACPI\\LBR0211", 4, {IRQ(1, 1, 16, 0, 0), IRQ(1, 1, 17, 0, IO_RESOURCE_ALTERNATIVE), IRQ(3, 0, 21, 0, 0), IRQ(1, 1, 7, 0, 0)}},
    {L"ACPI\\LBR0212", 9, {PORT(0x20, 0x810, 8, 1), TRANSLATED(1, 0x810),
                           {CmResourceTypePort, 3, 0x20, 0x820, 0x827, 8, 1}, TRANSLATED(1, 0x1820), PRODUCER,
                           MEM(8, 0xcf120000, 0x1000, 1, 0xcf120fff), TRANSLATED(3, 0xcf120000),
                           MEM(0, 0x110000000, 0x1000, 1, 0x110000fff), TRANSLATED(3, 0x110000000)}},
    {L"ACPI\\LBR0214", 9, {{CmResourceTypeMemory, 3, 0, 0xcf140000, 0xcf140fff, 0x1000, 1}, TRANSLATED(3, 0xcf140000), PRODUCER,
                           {CmResourceTypeMemory, 3, 4, 0xcf142000, 0xcf142fff, 0x1000, 1}, TRANSLATED(3, 0xcf143000), PRODUCER,
                           MEM(0x21, 0xcf144000, 0x1000, 1, 0xcf144fff), TRANSLATED(3, 0xcf144000), PORT(0x11, 0x844, 4, 0)}},
    {L"ACPI\\LBR0215", 4, {IRQ(3, 0x20, 22, 2, 0), IRQ(3, 0, 9, 2, 0), DMA(0x4c, 6), FIXED_DMA(7, 0x123, 3)}}
};

static BOOLEAN
PrivateMatches(const ULONG *Data, const EXPECTED *Item)
{
    return Data[0] == Item->Maximum && Data[1] == (ULONG)Item->Base && Data[2] == (ULONG)(Item->Base >> 32);
}

static BOOLEAN
BootMatches(PCM_PARTIAL_RESOURCE_DESCRIPTOR D, const EXPECTED *Item)
{
    if (D->Type != Item->Type || D->ShareDisposition != Item->Share || D->Flags != Item->Flags)
        return FALSE;
    switch (D->Type)
    {
        case CmResourceTypeInterrupt:
            return D->u.Interrupt.Level == Item->Base && D->u.Interrupt.Vector == Item->Base && D->u.Interrupt.Affinity == MAXULONG;
        case CmResourceTypeDma:
            if (D->Flags & CM_RESOURCE_DMA_V3)
                return D->u.DmaV3.Channel == Item->Base && D->u.DmaV3.RequestLine == Item->Maximum && D->u.DmaV3.TransferWidth == Item->Length;
            return D->u.Dma.Channel == Item->Base && D->u.Dma.Port == 0;
        case CmResourceTypeDevicePrivate:
            return PrivateMatches(D->u.DevicePrivate.Data, Item);
        default:
            return (ULONGLONG)D->u.Generic.Start.QuadPart == Item->Base && D->u.Generic.Length == Item->Length;
    }
}

static BOOLEAN
RequestMatches(PIO_RESOURCE_DESCRIPTOR D, const EXPECTED *Item)
{
    if (D->Type != Item->Type || D->ShareDisposition != Item->Share || D->Flags != Item->Flags || D->Option != Item->Option)
        return FALSE;
    switch (D->Type)
    {
        case CmResourceTypeInterrupt:
            return D->u.Interrupt.MinimumVector == Item->Base && D->u.Interrupt.MaximumVector == Item->Base &&
                   D->u.Interrupt.AffinityPolicy == Item->Alignment && !D->u.Interrupt.TargetedProcessors;
        case CmResourceTypeDma:
            if (D->Flags & CM_RESOURCE_DMA_V3)
                return D->u.DmaV3.Channel == Item->Base && D->u.DmaV3.RequestLine == Item->Maximum &&
                       D->u.DmaV3.Reserved == Item->Maximum && D->u.DmaV3.TransferWidth == Item->Length;
            return D->u.Dma.MinimumChannel == Item->Base && D->u.Dma.MaximumChannel == Item->Base;
        case CmResourceTypeDevicePrivate:
            return PrivateMatches(D->u.DevicePrivate.Data, Item);
        default:
            return (ULONGLONG)D->u.Generic.MinimumAddress.QuadPart == Item->Base && (ULONGLONG)D->u.Generic.MaximumAddress.QuadPart == Item->Maximum &&
                   D->u.Generic.Length == Item->Length && D->u.Generic.Alignment == Item->Alignment;
    }
}

static VOID
CheckResources(PDEVICE_OBJECT Device, ULONG Index)
{
    ULONGLONG Buffer[64];
    PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_LIST Partial = &Boot->List[0].PartialResourceList;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = (PVOID)Buffer;
    ULONG Count = Devices[Index].Count, I, Length = 0, Bytes;
    PCWSTR Id = Devices[Index].Id;
    NTSTATUS Status;

    Bytes = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes, "%ls boot %lx, %lu bytes expected %lu\n", Id, Status, Length, Bytes);
    if (Status == STATUS_SUCCESS && Length == Bytes)
    {
        ok(Boot->Count == 1 && Boot->List->InterfaceType == PNPBus && !Boot->List->BusNumber &&
           Partial->Version == 1 && Partial->Revision == 1 && Partial->Count == Count, "%ls boot header\n", Id);
        for (I = 0; I < Count; ++I)
            ok(BootMatches(&Partial->PartialDescriptors[I], &Devices[Index].Items[I]), "%ls boot entry %lu\n", Id, I);
    }

    Bytes = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) + Count * sizeof(IO_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyResourceRequirements, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes, "%ls requirements %lx, %lu bytes expected %lu\n", Id, Status, Length, Bytes);
    if (Status == STATUS_SUCCESS && Length == Bytes)
    {
        ok(Requests->ListSize == Bytes && Requests->InterfaceType == PNPBus && !Requests->BusNumber && !Requests->SlotNumber &&
           Requests->AlternativeLists == 1 && Requests->List->Version == 1 && Requests->List->Revision == 1 && Requests->List->Count == Count,
           "%ls requirements header\n", Id);
        for (I = 0; I < Count; ++I)
            ok(RequestMatches(&Requests->List->Descriptors[I], &Devices[Index].Items[I]), "%ls request %lu\n", Id, I);
    }
    Status = IoGetDeviceProperty(Device, DevicePropertyAllocatedResources, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && !Length, "%ls allocation %lx length %lu\n", Id, Status, Length);
}

START_TEST(IoAcpiResources)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    BOOLEAN Found[RTL_NUMBER_OF(Devices)] = {0};
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, Index, Bytes, Length, Checked = 0, I;
    NTSTATUS Status;
    WCHAR Ids[256], *Id;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Bytes = (Count + 16) * sizeof(*List);
    List = ExAllocatePoolWithTag(NonPagedPool, Bytes, 'rApK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Bytes, &Count) : STATUS_NO_MEMORY;
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; ++Index)
    {
        PDEVICE_OBJECT Device = List[Index];

        RtlZeroMemory(Ids, sizeof(Ids));
        if ((Device->Flags & DO_BUS_ENUMERATED_DEVICE) &&
            NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyHardwareID, sizeof(Ids) - 2 * sizeof(WCHAR), Ids, &Length)))
        {
            for (Id = Ids; *Id; Id += wcslen(Id) + 1)
            {
                for (I = 0; I < RTL_NUMBER_OF(Devices); ++I)
                {
                    if (!_wcsicmp(Id, Devices[I].Id))
                    {
                        ok(!Found[I], "%ls duplicate\n", Id);
                        Found[I] = TRUE;
                        ++Checked;
                        CheckResources(Device, I);
                        break;
                    }
                }
                if (I != RTL_NUMBER_OF(Devices))
                    break;
            }
        }
        ObDereferenceObject(Device);
    }
    if (List)
        ExFreePoolWithTag(List, 'rApK');
    ObDereferenceObject(Driver);
    if (!skip(Checked != 0, "IoAcpiResources.asl is missing\n"))
        for (I = 0; I < RTL_NUMBER_OF(Devices); ++I)
            ok(Found[I], "%ls missing\n", Devices[I].Id);
}
