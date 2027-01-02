/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI boot and requested resources from IoAcpiResources.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>
#include <cfg.h>
#include <initguid.h>
#include <devpkey.h>
#include <reshub.h>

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
#define CONNECTION(Share, Class, Type, Id) {CmResourceTypeConnection, Share, 0, Id, Class, Type}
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
    {L"ACPI\\LBR0215", 4, {IRQ(3, 0x20, 22, 2, 0), IRQ(3, 0, 9, 2, 0), DMA(0x4c, 6), FIXED_DMA(7, 0x123, 3)}},
    {L"ACPI\\LBR0245", 5, {CONNECTION(1, 2, 1, 2), CONNECTION(0, 1, 2, 3), CONNECTION(1, 2, 2, 4), CONNECTION(1, 2, 3, 5), IRQ(3, 0x31, 0x401, 0, 0)}},
    {L"ACPI\\LBR0246", 2, {CONNECTION(0, 1, 2, 7), CONNECTION(0, 2, 1, 8)}},
    {L"ACPI\\LBR0247", 2, {CONNECTION(3, 2, 1, 9), IRQ(3, 0x10, 0x402, 2, 0)}},
    {L"ACPI\\LBR0220", 2, {MEM(0, 0xcf200000, 0x1000, 1, 0xcf200fff), IRQ(1, 0x10, 0x400, 2, 0)}}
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
        case CmResourceTypeConnection:
            return D->u.Connection.Class == Item->Maximum && D->u.Connection.Type == Item->Length &&
                   D->u.Connection.IdLowPart == Item->Base && !D->u.Connection.IdHighPart;
        case CmResourceTypeBusNumber:
            return D->u.BusNumber.Start == Item->Base && D->u.BusNumber.Length == Item->Length;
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
        case CmResourceTypeConnection:
            return D->u.Connection.Class == Item->Maximum && D->u.Connection.Type == Item->Length &&
                   D->u.Connection.IdLowPart == Item->Base && !D->u.Connection.IdHighPart;
        case CmResourceTypeBusNumber:
            return D->u.BusNumber.MinBusNumber == Item->Base && D->u.BusNumber.MaxBusNumber == Item->Maximum && D->u.BusNumber.Length == Item->Length;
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

static VOID CheckSecondary(PDEVICE_OBJECT Device, PCM_RESOURCE_LIST Raw, ULONG Length);

static VOID
CheckResources(PDEVICE_OBJECT Device, PCWSTR Id, const EXPECTED *Items, ULONG Count, BOOLEAN Secondary)
{
    ULONGLONG Buffer[96];
    PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_LIST Partial = &Boot->List[0].PartialResourceList;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = (PVOID)Buffer;
    ULONG I, Length = 0, Bytes;
    NTSTATUS Status;

    Bytes = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes, "%ls boot %lx, %lu bytes expected %lu\n", Id, Status, Length, Bytes);
    if (Status == STATUS_SUCCESS && Length == Bytes)
    {
        ok(Boot->Count == 1 && Boot->List->InterfaceType == PNPBus && !Boot->List->BusNumber &&
           Partial->Version == 1 && Partial->Revision == 1 && Partial->Count == Count, "%ls boot header\n", Id);
        for (I = 0; I < Count; ++I)
            ok(BootMatches(&Partial->PartialDescriptors[I], &Items[I]), "%ls boot entry %lu\n", Id, I);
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
            ok(RequestMatches(&Requests->List->Descriptors[I], &Items[I]), "%ls request %lu\n", Id, I);
    }
    Status = IoGetDeviceProperty(Device, DevicePropertyAllocatedResources, sizeof(Buffer), Buffer, &Length);
    if (Secondary && Status == STATUS_SUCCESS)
        CheckSecondary(Device, Boot, Length);
    else
        ok(Status == STATUS_SUCCESS && !Length, "%ls allocation %lx length %lu\n", Id, Status, Length);
}

static NTSTATUS
StartRaw(PDEVICE_OBJECT Device, PCM_RESOURCE_LIST List)
{
    IO_STATUS_BLOCK IoStatus = {{STATUS_NOT_SUPPORTED}};
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_START_DEVICE;
    Stack->Parameters.StartDevice.AllocatedResources = List;
    Stack->Parameters.StartDevice.AllocatedResourcesTranslated = List;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static NTSTATUS
StartChoice(PDEVICE_OBJECT Device, ULONG Port)
{
    struct { CM_RESOURCE_LIST List; CM_PARTIAL_RESOURCE_DESCRIPTOR More[2]; } Raw = {0};
    PCM_RESOURCE_LIST List = &Raw.List;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->List->PartialResourceList.PartialDescriptors;

    List->Count = 1;
    List->List->InterfaceType = PNPBus;
    List->List->PartialResourceList.Version = List->List->PartialResourceList.Revision = 1;
    List->List->PartialResourceList.Count = Port ? 1 : 3;
    if (!Port)
    {
        Item->Type = CmResourceTypeInterrupt;
        Item->ShareDisposition = CmResourceShareDeviceExclusive;
        Item->Flags = CM_RESOURCE_INTERRUPT_LATCHED;
        Item->u.Interrupt.Level = Item->u.Interrupt.Vector = 11;
        Item->u.Interrupt.Affinity = MAXULONG;
        ++Item;
    }
    Item->Type = CmResourceTypePort;
    Item->ShareDisposition = CmResourceShareDeviceExclusive;
    Item->Flags = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE;
    Item->u.Port.Start.QuadPart = Port ? Port : 0x930;
    Item->u.Port.Length = Port ? 8 : 1;
    if (!Port)
    {
        ++Item;
        Item->Type = CmResourceTypeDma;
        Item->ShareDisposition = CmResourceShareDeviceExclusive;
        Item->Flags = CM_RESOURCE_DMA_TYPE_A | CM_RESOURCE_DMA_8_AND_16;
        Item->u.Dma.Channel = 2;
    }
    return StartRaw(Device, List);
}

static ULONG
ReadSettings(PDEVICE_OBJECT Device, PUCHAR Bytes, ULONG Capacity)
{
    ACPI_EVAL_INPUT_BUFFER Input;
    ULONG Buffer[128];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(Input.MethodName, "RLOG", 4);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Device, &Input, sizeof(Input), Buffer, sizeof(Buffer), FALSE, &Event, &IoStatus);
    if (!Irp)
        return 0;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (!NT_SUCCESS(Status) || IoStatus.Information < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument[0].Data) ||
        Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || Output->Count != 1 ||
        Output->Argument[0].Type != ACPI_METHOD_ARGUMENT_BUFFER || Output->Argument[0].DataLength > Capacity ||
        Output->Argument[0].DataLength > IoStatus.Information - FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument[0].Data))
        return 0;
    RtlCopyMemory(Bytes, Output->Argument[0].Data, Output->Argument[0].DataLength);
    return Output->Argument[0].DataLength;
}

static BOOLEAN
CheckSettings(PDEVICE_OBJECT Device, UCHAR Base)
{
    UCHAR Buffer[64], Port[] = {0x47, 1, Base, 9, Base, 9, 1, 8, 0x79, 0};
    UCHAR Mixed[] = {0x47, 1, 0x30, 9, 0x30, 9, 1, 1, 0x22, 0, 8, 0x2a, 4, 0x20, 0x79, 0};
    PUCHAR Expected = Base ? Port : Mixed;
    ULONG Size = Base ? sizeof(Port) : sizeof(Mixed);

    return ReadSettings(Device, Buffer, sizeof(Buffer)) == Size && RtlCompareMemory(Buffer, Expected, Size) == Size;
}

static const struct
{
    PCWSTR Id;
    ULONG Port, Counts[2], BootEntry;
    BOOLEAN Fixed;
    EXPECTED Items[9];
} Choices[] =
{
    {L"ACPI\\LBR0216", 0x910, {1, 1}, 0, FALSE, {PORT(0x11, 0x900, 8, 8), PORT(0x11, 0x910, 8, 8)}},
    {L"ACPI\\LBR0217", 0x928, {1, 1}, 1, FALSE, {PORT(0x11, 0x760, 8, 8), {CmResourceTypePort, 1, 0x11, 0x920, 0x92f, 8, 8}}},
    {L"ACPI\\LBR0218", 0, {5, 4}, 0, FALSE, {IRQ(1, 1, 10, 0, 0), IRQ(1, 1, 11, 0, IO_RESOURCE_ALTERNATIVE), PORT(0x11, 0x930, 1, 1),
        DMA(0x14, 1), {CmResourceTypeDma, 1, 0x14, 2, 0, 0, 0, IO_RESOURCE_ALTERNATIVE},
        IRQ(1, 1, 4, 0, 0), PORT(0x11, 0x930, 1, 1), DMA(0x14, 1), {CmResourceTypeDma, 1, 0x14, 2, 0, 0, 0, IO_RESOURCE_ALTERNATIVE}}},
    {L"ACPI\\LBR0234", 0x948, {1, 1}, 2, FALSE, {PORT(0x11, 0x940, 8, 8), PORT(0x11, 0x948, 8, 8)}},
    {L"ACPI\\LBR0235", 0x968, {1, 1}, 2, TRUE, {PORT(0x11, 0x960, 8, 8), PORT(0x11, 0x968, 8, 8)}}
};

static VOID
CheckChoices(PDEVICE_OBJECT Device, ULONG Index)
{
    ULONGLONG Buffer[64];
    PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = (PVOID)Buffer;
    PIO_RESOURCE_LIST List;
    PCWSTR Id = Choices[Index].Id;
    ULONG Bytes, Length, I, J, At = 0;
    NTSTATUS Status;

    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    if (Choices[Index].BootEntry)
    {
        ok(Status == STATUS_SUCCESS && Length == sizeof(CM_RESOURCE_LIST) && Boot->Count == 1 &&
           Boot->List->PartialResourceList.Count == 1 &&
           BootMatches(Boot->List->PartialResourceList.PartialDescriptors, &Choices[Index].Items[Choices[Index].BootEntry - 1]), "%ls boot %lx, %lu bytes\n", Id, Status, Length);
    }
    else
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%ls disabled boot %lx\n", Id, Status);

    Bytes = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + 2 * FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
            (Choices[Index].Counts[0] + Choices[Index].Counts[1]) * sizeof(IO_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyResourceRequirements, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes, "%ls requirements %lx, %lu bytes expected %lu\n", Id, Status, Length, Bytes);
    if (Status == STATUS_SUCCESS && Length == Bytes)
    {
        ok(Requests->ListSize == Bytes && Requests->InterfaceType == PNPBus && !Requests->BusNumber &&
           !Requests->SlotNumber && Requests->AlternativeLists == 2, "%ls requirements header\n", Id);
        List = Requests->List;
        for (I = 0; I < 2; ++I)
        {
            ok(List->Version == 1 && List->Revision == 1 && List->Count == Choices[Index].Counts[I], "%ls list %lu\n", Id, I);
            for (J = 0; J < Choices[Index].Counts[I]; ++J)
            {
                ok(RequestMatches(&List->Descriptors[J], &Choices[Index].Items[At]), "%ls list %lu entry %lu\n", Id, I, J);
                ++At;
            }
            List = (PVOID)&List->Descriptors[J];
        }
    }
    Status = StartChoice(Device, Choices[Index].Port);
    ok(Status == STATUS_SUCCESS, "%ls start %lx\n", Id, Status);
    if (!Choices[Index].Fixed)
        ok(CheckSettings(Device, (UCHAR)Choices[Index].Port), "%ls _CRS/_STA/_SRS/_STA or buffer\n", Id);
}

static const struct
{
    PCWSTR Id;
    enum {MoveRange, KeepGpio, PickVector, NullList, EmptyList, PciRoot, SerialPort, BootValues, EnablePort, FailedSetter, FailedEnable} Action;
    ULONG Size;
    UCHAR Bytes[52];
} Starts[] =
{
    {L"ACPI\\LBR0220", KeepGpio, 49, {0x86, 9, 0, 1, 0, 0, 0x20, 0xcf, 0x10, 0, 0, 0, 0x8c, 0x20, 0, 1,
        0, 1, 0, 2, 0, 1, 0, 0, 0, 0, 0x17, 0, 0, 0x19, 0, 0x23,
        0, 0, 0, 0x23, 0, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0, 0x79,
        0}},
    {L"ACPI\\LBR0221", MoveRange, 26, {0x86, 9, 0, 0, 0, 0x10, 0x21, 0xcf, 0x10, 0, 0, 0, 0x86, 9, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0222", MoveRange, 18, {0x88, 0xd, 0, 1, 0xd, 3, 0, 0, 0xa8, 9, 0xaf, 9, 0, 0, 8, 0,
        0x79, 0}},
    {L"ACPI\\LBR0223", MoveRange, 28, {0x87, 0x17, 0, 1, 0xd, 3, 0, 0, 0, 0, 8, 0xa, 0, 0, 0xf, 0xa,
        0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0224", MoveRange, 48, {0x8a, 0x2b, 0, 0, 0xd, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10,
        0, 0x10, 1, 0, 0, 0, 0xff, 0x1f, 0, 0x10, 1, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0x10, 0, 0, 0, 0, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0225", PickVector, 19, {0x89, 0xe, 0, 0xd, 3, 0x13, 0, 0, 0, 0x13, 0, 0, 0, 0x14, 0, 0,
        0, 0x79, 0}},
    {L"ACPI\\LBR0226", MoveRange, 22, {0x72, 0xa1, 0xb2, 0x86, 9, 0, 1, 0, 0x10, 0x26, 0xcf, 0x10, 0, 0, 0, 0x84,
        2, 0, 0xcd, 0xef, 0x79, 0}},
    {L"ACPI\\LBR0227", NullList, 1, {0}},
    {L"ACPI\\LBR0228", EmptyList, 1, {0}},
    {L"ACPI\\LBR0229", MoveRange, 28, {0x87, 0x17, 0, 1, 0xc, 3, 0, 0, 0, 0, 0xb8, 9, 0, 0, 0xbf, 9,
        0, 0, 0, 0x10, 0, 0, 8, 0, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0233", PciRoot},
    {L"ACPI\\LBR0237", BootValues, 13, {0x47, 1, 0x20, 0xb, 0x20, 0xb, 1, 8, 0x22, 0, 8, 0x79, 0}},
    {L"ACPI\\LBR0238", BootValues, 30, {0x47, 1, 0x38, 0xb, 0x38, 0xb, 1, 8, 0x85, 17, 0, 1, 0, 0x10, 0x38, 0xcf,
        0, 0x10, 0x38, 0xcf, 0, 0, 0, 0, 0, 0x10, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0239", EnablePort, 16, {0x47, 1, 0x48, 0xb, 0x48, 0xb, 1, 8, 0x22, 0x20, 0, 0x2a, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0241", BootValues, 13, {0x47, 1, 0x68, 0xb, 0x68, 0xb, 1, 8, 0x22, 0, 0, 0x79, 0}},
    {L"ACPI\\LBR0242", FailedSetter, 1, {1}},
    {L"ACPI\\LBR0243", FailedEnable, 1, {1}},
    {L"ACPI\\LBR0244", SerialPort, 16, {0x47, 1, 0xf8, 2, 0xf8, 2, 1, 8, 0x22, 8, 0, 0x2a, 0, 0, 0x79, 0}}
};

static VOID
CheckPortSets(PDEVICE_OBJECT Device)
{
    ULONGLONG Buffer[168];
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = (PVOID)Buffer;
    PIO_RESOURCE_LIST List;
    static const ULONG Ports[] = {0xb48, 0xb48, 0xb50, 0xb58, 0xb60};
    static const ULONG Lines[] = {3, 4, 5, 7, 9, 10, 11, 12};
    ULONG I, J, Length, Bytes;
    NTSTATUS Status;

    Bytes = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + RTL_NUMBER_OF(Ports) * FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
            (2 + (RTL_NUMBER_OF(Ports) - 1) * (1 + RTL_NUMBER_OF(Lines))) * sizeof(IO_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyResourceRequirements, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes && Requests->ListSize == Bytes && Requests->AlternativeLists == RTL_NUMBER_OF(Ports),
       "LR39 requirements %lx, %lu bytes expected %lu\n", Status, Length, Bytes);
    if (!NT_SUCCESS(Status) || Length != Bytes)
        return;

    List = Requests->List;
    for (I = 0; I < RTL_NUMBER_OF(Ports); ++I)
    {
        EXPECTED Port = PORT(0x11, Ports[I], 8, 1);
        ULONG Count = I ? RTL_NUMBER_OF(Lines) : 1;

        ok(List->Count == Count + 1 && RequestMatches(List->Descriptors, &Port), "LR39 port in set %lu\n", I);
        for (J = 0; J < Count; ++J)
        {
            EXPECTED Line = IRQ(1, 1, I ? Lines[J] : 5, 0, J ? IO_RESOURCE_ALTERNATIVE : 0);

            ok(RequestMatches(&List->Descriptors[J + 1], &Line), "LR39 set %lu interrupt %lu\n", I, J);
        }
        List = (PVOID)&List->Descriptors[Count + 1];
    }
}

static VOID
CheckStart(PDEVICE_OBJECT Device, ULONG Index)
{
    ULONGLONG Buffer[64] = {0};
    PCM_RESOURCE_LIST Raw = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_LIST List = &Raw->List->PartialResourceList;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = List->PartialDescriptors;
    PCWSTR Id = Starts[Index].Id;
    UCHAR Bytes[512];
    ULONG Length = 0;
    NTSTATUS Status, Expected = STATUS_SUCCESS;

    if (Starts[Index].Action == PciRoot)
    {
        Length = ReadSettings(Device, Bytes, sizeof(Bytes));
        ok(Length >= 18 && Bytes[0] == 0x88 && Bytes[3] == 2 && Bytes[Length - 2] == 0x79 && !Bytes[Length - 1],
           "PCI root _SRS, %lu bytes\n", Length);
        return;
    }
    if (Starts[Index].Action == SerialPort)
    {
        Length = ReadSettings(Device, Bytes, sizeof(Bytes));
        ok(Length == Starts[Index].Size && RtlCompareMemory(Bytes, Starts[Index].Bytes, Length) == Length,
           "LR36 automatic assignment, %lu bytes\n", Length);
        return;
    }
    if (Starts[Index].Action == EnablePort || Starts[Index].Action == FailedEnable)
    {
        Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%ls disabled boot %lx\n", Id, Status);
        RtlZeroMemory(Buffer, sizeof(Buffer));
        Raw->Count = 1;
        Raw->List->InterfaceType = PNPBus;
        List->Version = List->Revision = 1;
        List->Count = 1;
        Item->Type = CmResourceTypePort;
        Item->ShareDisposition = CmResourceShareDeviceExclusive;
        Item->Flags = CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE;
        Item->u.Port.Start.QuadPart = Starts[Index].Action == EnablePort ? 0xb48 : 0xb78;
        Item->u.Port.Length = 8;
        if (Starts[Index].Action == EnablePort)
        {
            CheckPortSets(Device);
            ++List->Count;
            Item[1].Type = CmResourceTypeInterrupt;
            Item[1].ShareDisposition = CmResourceShareDeviceExclusive;
            Item[1].Flags = CM_RESOURCE_INTERRUPT_LATCHED;
            Item[1].u.Interrupt.Level = Item[1].u.Interrupt.Vector = 5;
            Item[1].u.Interrupt.Affinity = MAXULONG;
        }
    }
    else if (Starts[Index].Action == NullList)
        Raw = NULL;
    else if (Starts[Index].Action == EmptyList)
    {
        Raw->Count = 1;
        Raw->List->InterfaceType = PNPBus;
        List->Version = List->Revision = 1;
        Expected = STATUS_UNSUCCESSFUL;
    }
    else
    {
        Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
        ok(Status == STATUS_SUCCESS && Length >= sizeof(*Raw) && Raw->Count == 1 && List->Count &&
           List->Count <= (Length - FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors)) / sizeof(*Item),
           "%ls boot %lx, %lu bytes\n", Id, Status, Length);
        if (!NT_SUCCESS(Status) || Length < sizeof(*Raw) || !List->Count || List->Count > 3)
            return;
        if (Starts[Index].Action == PickVector)
        {
            List->Count = 1;
            Item->u.Interrupt.Level = Item->u.Interrupt.Vector = 19;
        }
        else if (Starts[Index].Action == MoveRange)
        {
            Item->u.Generic.Start.QuadPart += Item->u.Generic.Length;
            if (List->Count > 1 && Item[1].Type == CmResourceTypeDevicePrivate)
                Item[1].u.DevicePrivate.Data[1] += Item->u.Generic.Length;
        }
    }
    if (Starts[Index].Action == FailedSetter || Starts[Index].Action == FailedEnable)
        Expected = STATUS_ACPI_MUTEX_NOT_OWNED;
    Status = StartRaw(Device, Raw);
    ok(Status == Expected, "%ls start %lx expected %lx\n", Id, Status, Expected);
    if (Starts[Index].Action == EnablePort)
    {
        Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%ls boot after enable %lx\n", Id, Status);
    }
    Length = ReadSettings(Device, Bytes, sizeof(Bytes));
    ok(Length == Starts[Index].Size && RtlCompareMemory(Bytes, Starts[Index].Bytes, Length) == Length,
       "%ls _SRS, %lu bytes expected %lu\n", Id, Length, Starts[Index].Size);
}

static VOID
CheckRoot(PDEVICE_OBJECT Device)
{
    static const EXPECTED Entries[] =
    {
        {CmResourceTypeBusNumber, 3, 0, 0, 255, 256}, PRODUCER,
        {CmResourceTypePort, 3, 0x20, 0, 0xcf7, 0xcf8, 1}, TRANSLATED(1, 0), PRODUCER,
        {CmResourceTypePort, 3, 0x20, 0xd00, 0xffff, 0xf300, 1}, TRANSLATED(1, 0xd00), PRODUCER,
        {CmResourceTypeMemory, 3, 0x20, 0xa0000, 0xbffff, 0x20000, 1}, TRANSLATED(3, 0xa0000), PRODUCER,
        {CmResourceTypeMemory, 3, 0, 0x40000000, 0xdfffffff, 0xa0000000, 1}, TRANSLATED(3, 0x40000000), PRODUCER,
        {CmResourceTypeMemory, 3, 0, 0xf0000000, 0xfebfffff, 0xec00000, 1}, TRANSLATED(3, 0xf0000000), PRODUCER,
        {CmResourceTypeMemoryLarge, 3, 0x220, 0x380000000000, 0x3807ffffffff, 0x8000000, 1}, TRANSLATED(7, 0x380000000000), PRODUCER
    };
    ULONGLONG Buffer[180];
    PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_LIST Partial = &Boot->List->PartialResourceList;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = (PVOID)Buffer;
    PIO_RESOURCE_LIST List;
    ULONG I, J, Length, Count = RTL_NUMBER_OF(Entries), Bytes;
    NTSTATUS Status;

    Bytes = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes, "q35 boot %lx, %lu bytes expected %lu\n", Status, Length, Bytes);
    if (Status == STATUS_SUCCESS && Length == Bytes)
    {
        ok(Boot->Count == 1 && Boot->List->InterfaceType == PNPBus && !Boot->List->BusNumber &&
           Partial->Version == 1 && Partial->Revision == 1 && Partial->Count == Count, "q35 boot header\n");
        for (I = 0; I < Count; ++I)
            ok(BootMatches(&Partial->PartialDescriptors[I], &Entries[I]), "q35 boot entry %lu\n", I);
    }
    Bytes = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + 2 * FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
            (2 * Count + 1) * sizeof(IO_RESOURCE_DESCRIPTOR);
    Status = IoGetDeviceProperty(Device, DevicePropertyResourceRequirements, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == Bytes, "q35 requirements %lx, %lu bytes expected %lu\n", Status, Length, Bytes);
    if (Status != STATUS_SUCCESS || Length != Bytes)
        return;
    ok(Requests->ListSize == Bytes && Requests->InterfaceType == PNPBus && !Requests->BusNumber &&
       Requests->AlternativeLists == 2, "q35 requirements header\n");
    List = Requests->List;
    for (J = 0; J < 2; ++J)
    {
        PIO_RESOURCE_DESCRIPTOR Request = List->Descriptors;

        ok(List->Version == 1 && List->Revision == 1 && List->Count == Count + !J, "q35 list %lu\n", J);
        if (!J)
        {
            ok(Request->Type == CmResourceTypeConfigData && Request->ShareDisposition == CmResourceShareShared &&
               Request->Option == IO_RESOURCE_PREFERRED && Request->u.ConfigData.Priority == LCPRI_BOOTCONFIG, "q35 boot priority\n");
            ++Request;
        }
        for (I = 0; I < Count; ++I)
        {
            EXPECTED Item = Entries[I];

            if (!J && Item.Type != CmResourceTypeDevicePrivate)
                Item.Option = IO_RESOURCE_PREFERRED;
            if (Item.Type == CmResourceTypeMemory)
                Item.Flags |= CM_RESOURCE_MEMORY_COMPAT_FOR_INACCESSIBLE_RANGE;
            ok(RequestMatches(&Request[I], &Item), "q35 list %lu request %lu\n", J, I);
        }
        List = (PVOID)&Request[Count];
    }
}

static ULONG DeviceProblem(PDEVICE_OBJECT Device);

static VOID
CheckState(PDEVICE_OBJECT Device, PCWSTR Id, ULONG Problem, ULONG State)
{
    DEVPROPTYPE Type;
    ULONG Length, Flags = 0, Code = DeviceProblem(Device);
    NTSTATUS Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_DevNodeStatus, LOCALE_NEUTRAL, 0, sizeof(Flags), &Flags, &Length, &Type);

    ok(Code == Problem, "%ls problem %lu expected %lu\n", Id, Code, Problem);
    ok(Status == STATUS_SUCCESS && Type == DEVPROP_TYPE_UINT32 && Length == sizeof(Flags) &&
       (Flags & (DN_STARTED | DN_HAS_PROBLEM)) == State, "%ls status %lx flags %lx\n", Id, Status, Flags);
}

static VOID
CheckPortBar(PDEVICE_OBJECT Device, ULONGLONG Base, DEVICE_REGISTRY_PROPERTY Property)
{
    ULONGLONG Buffer[64];
    PCM_RESOURCE_LIST Raw = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_LIST List = &Raw->List->PartialResourceList;
    ULONG Length, I, Offset = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors);
    NTSTATUS Status = IoGetDeviceProperty(Device, Property, sizeof(Buffer), Buffer, &Length);

    ok(Status == STATUS_SUCCESS && Length >= sizeof(CM_RESOURCE_LIST), "root port property %u status %lx length %lu\n", Property, Status, Length);
    if (Status != STATUS_SUCCESS || Length < sizeof(CM_RESOURCE_LIST))
        return;
    ok(Raw->Count && Raw->List->InterfaceType == PCIBus && !Raw->List->BusNumber &&
       List->Count && List->Count <= (Length - Offset) / sizeof(*List->PartialDescriptors), "root port header %u\n", Property);
    if (List->Count > (Length - Offset) / sizeof(*List->PartialDescriptors))
        return;
    for (I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR D = &List->PartialDescriptors[I];

        if (D->Type == CmResourceTypeMemory && D->u.Memory.Start.QuadPart == Base && D->u.Memory.Length == 0x1000)
            break;
    }
    ok(I < List->Count, "root port property %u missing BAR %I64x\n", Property, Base);
}

static VOID
CheckChild(ULONGLONG Base)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\pci");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG I, Count = 0, Length, Bytes;
    WCHAR Id[256];
    NTSTATUS Status;
    BOOLEAN Found = FALSE, Port = FALSE;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Bytes = (Count + 16) * sizeof(*List);
    List = ExAllocatePoolWithTag(NonPagedPool, Bytes, 'rApK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Bytes, &Count) : STATUS_NO_MEMORY;
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (I = 0; NT_SUCCESS(Status) && I < Count; ++I)
    {
        PDEVICE_OBJECT Device = List[I];

        if (!(Device->Flags & DO_BUS_ENUMERATED_DEVICE) ||
            !NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyHardwareID, sizeof(Id), Id, &Length)))
        {
            ObDereferenceObject(Device);
            continue;
        }
        if (!_wcsnicmp(Id, L"PCI\\VEN_1B36&DEV_000C", 21))
        {
            Port = TRUE;
            CheckState(Device, Id, 0, DN_STARTED);
            CheckPortBar(Device, Base, DevicePropertyBootConfiguration);
            CheckPortBar(Device, Base, DevicePropertyAllocatedResources);
        }
        if (!_wcsnicmp(Id, L"PCI\\VEN_1B36&DEV_0005", 21))
        {
            ULONGLONG Buffer[32];
            PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Bar = Boot->List->PartialResourceList.PartialDescriptors;
            NTSTATUS Result = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);

            Found = TRUE;
            ok(Result == STATUS_SUCCESS && Length == FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + 3 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR),
               "pci-testdev boot %lx, %lu bytes\n", Result, Length);
            if (Result == STATUS_SUCCESS && Length == FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + 3 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR))
            {
                ok(Boot->Count == 1 && Boot->List->InterfaceType == PCIBus && !Boot->List->BusNumber &&
                   Boot->List->PartialResourceList.Count == 3, "pci-testdev header\n");
                ok(Bar[0].Type == CmResourceTypeMemory && Bar[0].u.Memory.Length == 0x1000 &&
                   Bar[0].u.Memory.Start.QuadPart >= 0x40000000 && Bar[0].u.Memory.Start.QuadPart <= 0xdffff000, "second memory window\n");
                ok(Bar[1].Type == CmResourceTypePort && Bar[1].u.Port.Length == 0x100 &&
                   Bar[1].u.Port.Start.QuadPart >= 0xd00 && Bar[1].u.Port.Start.QuadPart <= 0xff00, "second port window\n");
                ok(Bar[2].Type == CmResourceTypeMemoryLarge && Bar[2].Flags == 0x284 && Bar[2].u.Memory.Length == 0x2000000 &&
                   Bar[2].u.Memory.Start.QuadPart == 0x380000000000, "high memory window\n");
            }
        }
        ObDereferenceObject(Device);
    }
    if (List)
        ExFreePoolWithTag(List, 'rApK');
    ObDereferenceObject(Driver);
    ok(Port, "requires -device pcie-root-port,addr=12.0,chassis=13,slot=13,hotplug=off\n");
    skip(Found, "requires -device pci-testdev,membar=8G\n");
}

static VOID
CheckHub(VOID)
{
    static const struct
    {
        ULONG Vector, Size;
        UCHAR Bytes[37];
    } Properties[] =
    {
        {0x400, 35, {0x8c, 0x20, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
                   0x17, 0x00, 0x00, 0x19, 0x00, 0x23, 0x00, 0x00, 0x00, 0x23, 0x00, 0x5c, 0x5f, 0x53,
                   0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0, 28, {0x8e, 0x19, 0x00, 0x02, 0x00, 0x01, 0x02, 0x00, 0x00, 0x01, 0x06, 0x00, 0x80, 0x1a,
                   0x06, 0x00, 0x4a, 0x00, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0, 37, {0x8c, 0x22, 0x00, 0x01, 0x01, 0x01, 0x00, 0x09, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
                   0x17, 0x00, 0x00, 0x1b, 0x00, 0x25, 0x00, 0x00, 0x00, 0x11, 0x00, 0x12, 0x00, 0x5c,
                   0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0, 31, {0x8e, 0x1c, 0x00, 0x02, 0x00, 0x02, 0x02, 0x00, 0x00, 0x01, 0x09, 0x00, 0x40, 0x42,
                   0x0f, 0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42,
                   0x47, 0x30, 0x00}},
        {0, 32, {0x8e, 0x1d, 0x00, 0x02, 0x00, 0x03, 0x02, 0x34, 0x00, 0x01, 0x0a, 0x00, 0x00, 0xc2,
                   0x01, 0x00, 0x10, 0x00, 0x10, 0x00, 0x00, 0x03, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c,
                   0x42, 0x47, 0x30, 0x00}},
        {0x401, 35, {0x8c, 0x20, 0x00, 0x01, 0x00, 0x01, 0x00, 0x19, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00,
                   0x17, 0x00, 0x00, 0x19, 0x00, 0x23, 0x00, 0x00, 0x00, 0x14, 0x00, 0x5c, 0x5f, 0x53,
                   0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0, 35, {0x8c, 0x20, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                   0x17, 0x00, 0x00, 0x19, 0x00, 0x23, 0x00, 0x00, 0x00, 0x13, 0x00, 0x5c, 0x5f, 0x53,
                   0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0, 28, {0x8e, 0x19, 0x00, 0x01, 0x00, 0x01, 0x02, 0x00, 0x00, 0x01, 0x06, 0x00, 0xa0, 0x86,
                   0x01, 0x00, 0x4b, 0x00, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0, 28, {0x8e, 0x19, 0x00, 0x02, 0x00, 0x01, 0x06, 0x00, 0x00, 0x01, 0x06, 0x00, 0x80, 0x1a,
                   0x06, 0x00, 0x4c, 0x00, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0x402, 35, {0x8c, 0x20, 0x00, 0x01, 0x00, 0x01, 0x00, 0x0a, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
                   0x17, 0x00, 0x00, 0x19, 0x00, 0x23, 0x00, 0x00, 0x00, 0x15, 0x00, 0x5c, 0x5f, 0x53,
                   0x42, 0x2e, 0x4c, 0x42, 0x47, 0x30, 0x00}},
        {0x403, 35, {0x8c, 0x20, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
                   0x17, 0x00, 0x00, 0x19, 0x00, 0x23, 0x00, 0x00, 0x00, 0x24, 0x00, 0x5c, 0x5f, 0x53,
                   0x42, 0x2e, 0x4c, 0x42, 0x47, 0x31, 0x00}},
        {0, 28, {0x8e, 0x19, 0x00, 0x01, 0x00, 0x01, 0x02, 0x00, 0x00, 0x01, 0x06, 0x00, 0xa0, 0x86,
                   0x01, 0x00, 0x4d, 0x00, 0x5c, 0x5f, 0x53, 0x42, 0x2e, 0x4c, 0x42, 0x47, 0x31, 0x00}},
    };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);
    RH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER Input = {0};
    ULONG Block[32];
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Output = (PVOID)Block;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io = {0};
    HANDLE Handle;
    NTSTATUS Status;
    ULONG I, J, Header = FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties);

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Handle, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Input.Version = RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION;
    for (I = 0; I < RTL_NUMBER_OF(Properties); ++I)
    {
        for (J = 0; J < 2; ++J)
        {
            Input.QueryType = J && Properties[I].Vector ? InterruptVectorType : ConnectionIdType;
            Input.u.ConnectionId.QuadPart = I + 1;
            if (Input.QueryType == InterruptVectorType)
                Input.u.InterruptVector = Properties[I].Vector;
            RtlZeroMemory(Block, sizeof(Block));
            Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &Io, IOCTL_RH_QUERY_CONNECTION_PROPERTIES, &Input, sizeof(Input), Output, Header);
            ok(Status == STATUS_BUFFER_TOO_SMALL, "short query %lu/%lu status %lx\n", I + 1, J, Status);
            Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &Io, IOCTL_RH_QUERY_CONNECTION_PROPERTIES, &Input, sizeof(Input), Output, sizeof(Block));
            ok(Status == STATUS_SUCCESS && Io.Information == Header + Properties[I].Size &&
               Output->Version == RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_VERSION && Output->PropertiesLength == Properties[I].Size &&
               RtlCompareMemory(Output->ConnectionProperties, Properties[I].Bytes, Properties[I].Size) == Properties[I].Size,
               "properties %lu/%lu status %lx length %lu\n", I + 1, J, Status, Output->PropertiesLength);
        }
    }
    ZwClose(Handle);
}

static
NTSTATUS
Query(
    _In_ PDEVICE_OBJECT Device,
    _In_ UCHAR Minor,
    _Out_ PVOID *Answer)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    *Answer = NULL;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = Minor;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        *Answer = (PVOID)IoStatus.Information;
    return Status;
}

static ULONG
DeviceProblem(PDEVICE_OBJECT Device)
{
    DEVPROPTYPE Type;
    ULONG Length, Problem = MAXULONG;
    NTSTATUS Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_ProblemCode, LOCALE_NEUTRAL, 0, sizeof(Problem), &Problem, &Length, &Type);

    ok(Status == STATUS_SUCCESS && Length == sizeof(Problem) && Type == DEVPROP_TYPE_UINT32, "problem property %lx\n", Status);
    return Problem;
}

static BOOLEAN NTAPI
SecondaryIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt);
    InterlockedIncrement((PLONG)Context);
    return FALSE;
}

static VOID
CheckSecondary(PDEVICE_OBJECT Device, PCM_RESOURCE_LIST Raw, ULONG Length)
{
    IO_CONNECT_INTERRUPT_PARAMETERS Connect = {0};
    IO_DISCONNECT_INTERRUPT_PARAMETERS Disconnect = {0};
    PKINTERRUPT Interrupt = NULL;
    ULONG Problem = DeviceProblem(Device);
    UCHAR Bytes[64];
    ULONG Size = ReadSettings(Device, Bytes, sizeof(Bytes));
    LONG Calls = 0;
    NTSTATUS Status;

    if (!Length)
    {
        ok(Problem == CM_PROB_WAITING_ON_DEPENDENCY && Size == 1 && !Bytes[0], "LR20 waiting, problem %lu setter %lu\n", Problem, Size);
        return;
    }
    ok(!Problem && Size == Starts[0].Size && RtlCompareMemory(Bytes, Starts[0].Bytes, Size) == Size,
       "LR20 automatic start, problem %lu setter %lu\n", Problem, Size);
    ok(Length == FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR) &&
       Raw->Count == 1 && Raw->List->PartialResourceList.Count == 2 &&
       BootMatches(Raw->List->PartialResourceList.PartialDescriptors, &Devices[RTL_NUMBER_OF(Devices) - 1].Items[0]) &&
       BootMatches(&Raw->List->PartialResourceList.PartialDescriptors[1], &Devices[RTL_NUMBER_OF(Devices) - 1].Items[1]),
       "LR20 assigned %lu bytes\n", Length);
    Connect.Version = CONNECT_LINE_BASED;
    Connect.LineBased.PhysicalDeviceObject = Device;
    Connect.LineBased.InterruptObject = &Interrupt;
    Connect.LineBased.ServiceRoutine = SecondaryIsr;
    Connect.LineBased.ServiceContext = &Calls;
    Status = IoConnectInterruptEx(&Connect);
    ok(NT_SUCCESS(Status) ? Interrupt != NULL : Interrupt == NULL, "LR20 connect %lx object %p\n", Status, Interrupt);
    if (NT_SUCCESS(Status) && Interrupt)
    {
        Disconnect.Version = CONNECT_LINE_BASED;
        Disconnect.ConnectionContext.InterruptObject = Interrupt;
        IoDisconnectInterruptEx(&Disconnect);
    }
    ok(!Calls, "LR20 received %ld interrupts without a GPIO driver\n", Calls);
}

static const struct
{
    PCWSTR Id;
    BOOLEAN Present;
    EXPECTED Items[2];
} Controllers[] =
{
    {L"ACPI\\LBR0248", FALSE, {MEM(0, 0xcf480000, 0x1000, 1, 0xcf480fff)}},
    {L"ACPI\\LBR0249", TRUE, {MEM(0, 0xcf490000, 0x1000, 1, 0xcf490fff), IRQ(1, 0x10, 0x403, 2, 0)}},
    {L"ACPI\\LBR0250", FALSE, {MEM(0, 0xcf500000, 0x1000, 1, 0xcf500fff)}},
    {L"ACPI\\LBR0251", TRUE, {MEM(0, 0xcf510000, 0x1000, 1, 0xcf510fff), CONNECTION(0, 2, 1, 12)}}
};

static VOID
CheckController(PDEVICE_OBJECT Device, ULONG Index)
{
    ULONGLONG Buffer[32];
    PCM_RESOURCE_LIST Raw = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Raw->List->PartialResourceList.PartialDescriptors;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = NULL;
    PCM_RESOURCE_LIST Boot = NULL;
    PCWSTR Id = Controllers[Index].Id;
    const EXPECTED *Items = Controllers[Index].Items;
    BOOLEAN Present = Controllers[Index].Present;
    ULONG Length, Problem = DeviceProblem(Device);
    ULONG Size = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
    NTSTATUS Status, Expected = Present ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;

    ok(Problem == (Present ? CM_PROB_WAITING_ON_DEPENDENCY : CM_PROB_FAILED_INSTALL), "%ls problem %lu\n", Id, Problem);
    Status = IoGetDeviceProperty(Device, DevicePropertyAllocatedResources, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && !Length, "%ls allocation %lx length %lu\n", Id, Status, Length);
    Status = IoGetDeviceProperty(Device, DevicePropertyResourceRequirements, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && !Length, "%ls cached requests %lx length %lu\n", Id, Status, Length);
    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    ok(Status == Expected, "%ls boot %lx\n", Id, Status);
    if (NT_SUCCESS(Status))
        ok(Length == Size && Raw->Count == 1 && Raw->List->PartialResourceList.Count == 2 &&
           BootMatches(Item, Items) && BootMatches(Item + 1, Items + 1), "%ls boot entries %lu bytes\n", Id, Length);

    Status = Query(Device, IRP_MN_QUERY_RESOURCES, (PVOID *)&Boot);
    ok(Status == Expected && !!Boot == Present, "%ls query boot %lx\n", Id, Status);
    if (Boot)
    {
        if (Boot->Count == 1 && Boot->List->PartialResourceList.Count == 2 &&
            BootMatches(Boot->List->PartialResourceList.PartialDescriptors, Items) &&
            BootMatches(&Boot->List->PartialResourceList.PartialDescriptors[1], Items + 1))
            ok_eq_hex(StartRaw(Device, Boot), STATUS_SUCCESS);
        else
            ok(FALSE, "%ls direct boot entries\n", Id);
        ExFreePool(Boot);
    }
    Status = Query(Device, IRP_MN_QUERY_RESOURCE_REQUIREMENTS, (PVOID *)&Requests);
    ok(Status == Expected && !!Requests == Present, "%ls query requests %lx\n", Id, Status);
    if (Requests)
    {
        ok(Requests->ListSize == FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors) + 2 * sizeof(IO_RESOURCE_DESCRIPTOR) &&
           Requests->AlternativeLists == 1 && Requests->List->Count == 2 &&
           RequestMatches(Requests->List->Descriptors, Items) && RequestMatches(&Requests->List->Descriptors[1], Items + 1),
           "%ls request entries\n", Id);
        ExFreePool(Requests);
    }

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Raw->Count = 1;
    Raw->List->InterfaceType = PNPBus;
    Raw->List->PartialResourceList.Count = 1;
    Raw->List->PartialResourceList.Version = Raw->List->PartialResourceList.Revision = 1;
    Item->Type = CmResourceTypeMemory;
    Item->ShareDisposition = CmResourceShareDeviceExclusive;
    Item->u.Memory.Start.QuadPart = Items->Base;
    Item->u.Memory.Length = Items->Length;
    ok_eq_hex(StartRaw(Device, Raw), STATUS_SUCCESS);
    if (!Present)
        ok_eq_hex(StartRaw(Device, NULL), STATUS_SUCCESS);
}

static const struct
{
    PCWSTR Id;
    ULONG Count;
    EXPECTED Items[20];
} BoardDevices[] =
{
    {L"ACPI\\PNP0C01\\LR53", 1, {MEM(0, 0xe0000000, 0x10000000, 1, 0xefffffff)}},
    {L"ACPI\\PNP0C02\\LR54", 20,
     {PORT(0x11, 0x1600, 4, 1), PORT(0x11, 0x1608, 4, 1), PORT(0x11, 0x1610, 4, 1), PORT(0x11, 0x1618, 4, 1),
      PORT(0x11, 0x1620, 4, 1), PORT(0x11, 0x1628, 4, 1), PORT(0x11, 0x1630, 4, 1), PORT(0x11, 0x1638, 4, 1),
      PORT(0x11, 0x1640, 4, 1), PORT(0x11, 0x1648, 4, 1), PORT(0x11, 0x1650, 4, 1), PORT(0x11, 0x1658, 4, 1),
      MEM(0, 0xff100000, 0x1000, 1, 0xff100fff), MEM(0, 0xff102000, 0x1000, 1, 0xff102fff),
      MEM(0, 0xff104000, 0x1000, 1, 0xff104fff), MEM(0, 0xff106000, 0x1000, 1, 0xff106fff),
      MEM(0, 0xff108000, 0x1000, 1, 0xff108fff), MEM(0, 0xff10a000, 0x1000, 1, 0xff10afff),
      MEM(0, 0xff10c000, 0x1000, 1, 0xff10cfff), MEM(0, 0xff10e000, 0x1000, 1, 0xff10efff)}},
    {L"ACPI\\PNP0C02\\LR55", 2, {MEM(0, 0xff550000, 0x1000, 1, 0xff550fff), MEM(0, 0xff552000, 0x1000, 1, 0xff552fff)}},
    {L"ACPI\\PNP0C02\\LR56", 1, {MEM(0, 0xcf560000, 0x1000, 1, 0xcf560fff)}},
    {L"ACPI\\PNP0C02\\LR57", 2, {PORT(0x20, 0x10000, 8, 1), TRANSLATED(1, 0x10000)}},
    {L"ACPI\\PNP0C02\\LR58", 1, {MEM(0, 0xff580000, 0x1000, 1, 0xff580fff)}},
    {L"ACPI\\PNP0C02\\LR59", 1, {MEM(0, 0xff580000, 0x1000, 1, 0xff580fff)}},
    {L"ACPI\\PNP0C02\\LR60", 1, {MEM(0, 0xfebff000, 0x2000, 1, 0xfec00fff)}},
    {L"ACPI\\PNP0C02\\LR61", 1, {PORT(0x11, 0xcf8, 8, 1)}}
};

static const struct
{
    PCWSTR Id;
    EXPECTED Item;
    BOOLEAN Inside;
} Containers[] =
{
    {L"ACPI\\PNP0A06\\LR62", MEM(0, 0xff620000, 0x1000, 1, 0xff620fff), FALSE},
    {L"ACPI\\PNP0A06\\LR63", MEM(0, 0xcf630000, 0x1000, 1, 0xcf630fff), TRUE}
};

static VOID
CheckContainer(PDEVICE_OBJECT Device, ULONG Index)
{
    ULONGLONG Buffer[16];
    PCM_RESOURCE_LIST Raw = (PVOID)Buffer;
    PIO_RESOURCE_REQUIREMENTS_LIST Requests = NULL;
    PCWSTR Id = Containers[Index].Id;
    const EXPECTED *Item = &Containers[Index].Item;
    BOOLEAN Inside = Containers[Index].Inside;
    ULONG Length;
    NTSTATUS Status;

    CheckState(Device, Id, Inside ? 0 : CM_PROB_NORMAL_CONFLICT, Inside ? DN_STARTED : DN_HAS_PROBLEM);
    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && Length == sizeof(CM_RESOURCE_LIST) && Raw->Count == 1 &&
       Raw->List->InterfaceType == PNPBus && Raw->List->PartialResourceList.Count == 1 &&
       BootMatches(Raw->List->PartialResourceList.PartialDescriptors, Item), "%ls boot %lx length %lu\n", Id, Status, Length);
    Status = Query(Device, IRP_MN_QUERY_RESOURCE_REQUIREMENTS, (PVOID *)&Requests);
    ok(Status == STATUS_SUCCESS && Requests && Requests->ListSize == sizeof(*Requests) && Requests->InterfaceType == PNPBus &&
       Requests->AlternativeLists == 1 && Requests->List->Count == 1 && RequestMatches(Requests->List->Descriptors, Item),
       "%ls query requirements %lx\n", Id, Status);
    if (Requests)
        ExFreePool(Requests);
    Status = IoGetDeviceProperty(Device, DevicePropertyAllocatedResources, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS && (Inside ? Length >= sizeof(CM_RESOURCE_LIST) && Raw->Count == 1 &&
       Raw->List->InterfaceType == PNPBus && Raw->List->PartialResourceList.Count == 1 &&
       BootMatches(Raw->List->PartialResourceList.PartialDescriptors, Item) : !Length),
       "%ls allocation %lx length %lu\n", Id, Status, Length);
}

static ULONGLONG
CheckOverlap(PDEVICE_OBJECT Device, PCWSTR Id)
{
    CM_RESOURCE_LIST Boot;
    ULONG Length;
    ULONGLONG Base;
    NTSTATUS Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Boot), &Boot, &Length);

    CheckState(Device, Id, 0, 0);
    ok(Status == STATUS_SUCCESS && Length == sizeof(Boot), "%ls boot %lx length %lu\n", Id, Status, Length);
    if (Status != STATUS_SUCCESS || Length != sizeof(Boot))
        return 0;
    Base = Boot.List->PartialResourceList.PartialDescriptors->u.Memory.Start.QuadPart;
    ok(Base >= 0x40000000 && Base <= 0xdffff000 && !(Base & 0xfff), "%ls BAR %I64x\n", Id, Base);
    {
        EXPECTED Item = MEM(0, Base, 0x1000, 1, Base + 0xfff);

        CheckResources(Device, Id, &Item, 1, FALSE);
    }
    return Base;
}

static VOID
CheckFixedDevice(PDEVICE_OBJECT Device, PBOOLEAN Board, PBOOLEAN Raw, PULONGLONG Base)
{
    WCHAR Instance[128] = {0};
    DEVPROPTYPE Type;
    ULONG Length, I;
    NTSTATUS Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_InstanceId, LOCALE_NEUTRAL, 0, sizeof(Instance) - sizeof(WCHAR), Instance, &Length, &Type);

    if (Status != STATUS_SUCCESS || Type != DEVPROP_TYPE_STRING)
        return;
    if (!_wcsicmp(Instance, L"ACPI\\PNP0C02\\LR68"))
    {
        ok(!*Base, "%ls duplicate\n", Instance);
        *Base = CheckOverlap(Device, Instance);
        return;
    }
    for (I = 0; I < RTL_NUMBER_OF(BoardDevices); ++I)
    {
        if (_wcsicmp(Instance, BoardDevices[I].Id) != 0)
            continue;
        ok(!Board[I], "%ls duplicate\n", Instance);
        Board[I] = TRUE;
        CheckState(Device, Instance, 0, 0);
        CheckResources(Device, Instance, BoardDevices[I].Items, BoardDevices[I].Count, FALSE);
        return;
    }
    for (I = 0; I < RTL_NUMBER_OF(Containers); ++I)
    {
        if (_wcsicmp(Instance, Containers[I].Id) != 0)
            continue;
        ok(!Raw[I], "%ls duplicate\n", Instance);
        Raw[I] = TRUE;
        CheckContainer(Device, I);
        return;
    }
}

START_TEST(IoAcpiResources)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT Root = NULL;
    ULONGLONG Base = 0;
    BOOLEAN Board[RTL_NUMBER_OF(BoardDevices)] = {0};
    BOOLEAN Raw[RTL_NUMBER_OF(Containers)] = {0};
    BOOLEAN Found[RTL_NUMBER_OF(Devices)] = {0};
    BOOLEAN Seen[RTL_NUMBER_OF(Choices)] = {0};
    BOOLEAN Matched[RTL_NUMBER_OF(Controllers)] = {0};
    BOOLEAN Started[RTL_NUMBER_OF(Starts)] = {0};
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
                if (!_wcsicmp(Id, L"ACPI\\PNP0C01") || !_wcsicmp(Id, L"ACPI\\PNP0C02") || !_wcsicmp(Id, L"ACPI\\PNP0A06"))
                {
                    CheckFixedDevice(Device, Board, Raw, &Base);
                    break;
                }
                for (I = 0; I < RTL_NUMBER_OF(Controllers); ++I)
                {
                    if (!_wcsicmp(Id, Controllers[I].Id))
                    {
                        ok(!Matched[I], "%ls duplicate\n", Id);
                        Matched[I] = TRUE;
                        CheckController(Device, I);
                        break;
                    }
                }
                if (I != RTL_NUMBER_OF(Controllers))
                    break;
                if (!Root && !_wcsicmp(Id, L"ACPI\\PNP0A08"))
                {
                    Root = Device;
                    ObReferenceObject(Root);
                    break;
                }
                for (I = 0; I < RTL_NUMBER_OF(Starts); ++I)
                {
                    if (!_wcsicmp(Id, Starts[I].Id))
                    {
                        ok(!Started[I], "%ls duplicate\n", Id);
                        Started[I] = TRUE;
                        if (Starts[I].Action == KeepGpio)
                        {
                            ULONG Last = RTL_NUMBER_OF(Devices) - 1;

                            Found[Last] = TRUE;
                            CheckResources(Device, Id, Devices[Last].Items, Devices[Last].Count, TRUE);
                        }
                        CheckStart(Device, I);
                        break;
                    }
                }
                if (I != RTL_NUMBER_OF(Starts))
                    break;
                for (I = 0; I < RTL_NUMBER_OF(Choices); ++I)
                {
                    if (!_wcsicmp(Id, Choices[I].Id))
                    {
                        ok(!Seen[I], "%ls duplicate\n", Id);
                        Seen[I] = TRUE;
                        CheckChoices(Device, I);
                        break;
                    }
                }
                if (I != RTL_NUMBER_OF(Choices))
                    break;
                for (I = 0; I < RTL_NUMBER_OF(Devices); ++I)
                {
                    if (!_wcsicmp(Id, Devices[I].Id))
                    {
                        ok(!Found[I], "%ls duplicate\n", Id);
                        Found[I] = TRUE;
                        ++Checked;
                        CheckResources(Device, Id, Devices[I].Items, Devices[I].Count, FALSE);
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
    {
        ok(Root != NULL, "q35 PCI root missing\n");
        if (Root)
            CheckRoot(Root);
        ok(Base != 0, "root port overlap missing\n");
        CheckChild(Base);
        CheckHub();
        for (I = 0; I < RTL_NUMBER_OF(BoardDevices); ++I)
            ok(Board[I], "%ls missing\n", BoardDevices[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Containers); ++I)
            ok(Raw[I], "%ls missing\n", Containers[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Controllers); ++I)
            ok(Matched[I], "%ls missing\n", Controllers[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Starts); ++I)
            ok(Started[I], "%ls missing\n", Starts[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Choices); ++I)
            ok(Seen[I], "%ls missing\n", Choices[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Devices); ++I)
            ok(Found[I], "%ls missing\n", Devices[I].Id);
    }
    if (Root)
        ObDereferenceObject(Root);
}
