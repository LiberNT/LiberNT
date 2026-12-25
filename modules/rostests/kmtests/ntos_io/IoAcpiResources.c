/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI boot and requested resources from IoAcpiResources.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>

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

START_TEST(IoAcpiResources)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    BOOLEAN Found[RTL_NUMBER_OF(Devices)] = {0};
    BOOLEAN Seen[RTL_NUMBER_OF(Choices)] = {0};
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
                for (I = 0; I < RTL_NUMBER_OF(Starts); ++I)
                {
                    if (!_wcsicmp(Id, Starts[I].Id))
                    {
                        ok(!Started[I], "%ls duplicate\n", Id);
                        Started[I] = TRUE;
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
    {
        for (I = 0; I < RTL_NUMBER_OF(Starts); ++I)
            ok(Started[I], "%ls missing\n", Starts[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Choices); ++I)
            ok(Seen[I], "%ls missing\n", Choices[I].Id);
        for (I = 0; I < RTL_NUMBER_OF(Devices); ++I)
            ok(Found[I], "%ls missing\n", Devices[I].Id);
    }
}
