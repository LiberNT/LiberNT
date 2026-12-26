/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What starting a PCI function does to its command register
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define TEST_TAG 'cPmK'

static
USHORT
ReadCommand(
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot)
{
    USHORT Command = 0xFFFF;

    HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command), sizeof(Command));
    return Command;
}

static
NTSTATUS
NTAPI
CaptureInformation(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    *(PULONG_PTR)Context = Irp->IoStatus.Information;
    return STATUS_CONTINUE_COMPLETION;
}

static
NTSTATUS
SendPnp(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ UCHAR Minor,
    _In_opt_ PCM_RESOURCE_LIST Resources,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    *Information = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Pdo, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = Minor;
    if (Minor == IRP_MN_START_DEVICE)
    {
        Stack->Parameters.StartDevice.AllocatedResources = Resources;
        Stack->Parameters.StartDevice.AllocatedResourcesTranslated = Resources;
    }
    IoSetCompletionRoutine(Irp, CaptureInformation, Information, TRUE, TRUE, TRUE);
    Status = IoCallDriver(Pdo, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
VOID
CheckFunction(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ PDEVICE_OBJECT Top,
    _In_ ULONG Bus,
    _In_ PCI_SLOT_NUMBER Slot)
{
    const USHORT Decodes = PCI_ENABLE_IO_SPACE | PCI_ENABLE_MEMORY_SPACE;
    DEVICE_DESCRIPTION Description;
    PCM_RESOURCE_LIST Resources;
    PDMA_ADAPTER Adapter;
    ULONG_PTR Information;
    ULONG MapRegisters, Round;
    USHORT Command, Started;
    NTSTATUS Status;

    Status = SendPnp(Top, IRP_MN_QUERY_RESOURCES, NULL, &Information);
    Resources = (PCM_RESOURCE_LIST)Information;
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Resources != NULL, "No resources\n");
    if (!NT_SUCCESS(Status) || Resources == NULL)
        return;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = TRUE;
    Description.Dma64BitAddresses = TRUE;
    Description.InterfaceType = PCIBus;
    Description.MaximumLength = PAGE_SIZE;

    for (Round = 0; Round < 4; Round++)
    {
        Command = ReadCommand(Bus, Slot) & ~PCI_ENABLE_BUS_MASTER;
        if (Round & 1)
            Command |= PCI_ENABLE_BUS_MASTER;
        HalSetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Command, FIELD_OFFSET(PCI_COMMON_HEADER, Command), sizeof(Command));
        ok(ReadCommand(Bus, Slot) == Command, "Round %lu: command %04x, written %04x\n", Round, ReadCommand(Bus, Slot), Command);

        Status = SendPnp(Top, IRP_MN_START_DEVICE, Resources, &Information);
        ok(Status == STATUS_SUCCESS, "Round %lu: start returned %08lx\n", Round, Status);
        Started = ReadCommand(Bus, Slot);
        ok(Started & PCI_ENABLE_BUS_MASTER, "Round %lu: no bus master after the start, command %04x\n", Round, Started);
        ok(Started & PCI_DISABLE_LEVEL_INTERRUPT, "Round %lu: the unassigned interrupt line is on, command %04x\n", Round, Started);

        Adapter = IoGetDmaAdapter(Pdo, &Description, &MapRegisters);
        ok(Adapter != NULL, "Round %lu: no DMA adapter\n", Round);
        ok(ReadCommand(Bus, Slot) == Started, "Round %lu: the DMA adapter changed the command to %04x\n", Round, ReadCommand(Bus, Slot));
        if (Adapter != NULL)
            Adapter->DmaOperations->PutDmaAdapter(Adapter);

        Status = SendPnp(Top, IRP_MN_QUERY_STOP_DEVICE, NULL, &Information);
        ok(Status == STATUS_SUCCESS, "Round %lu: query stop returned %08lx\n", Round, Status);
        Status = SendPnp(Top, IRP_MN_STOP_DEVICE, NULL, &Information);
        ok(Status == STATUS_SUCCESS, "Round %lu: stop returned %08lx\n", Round, Status);
        Command = ReadCommand(Bus, Slot);
        ok(!(Command & PCI_ENABLE_BUS_MASTER), "Round %lu: bus master after the stop, command %04x\n", Round, Command);
        ok(!(Command & Decodes), "Round %lu: ranges decoded after the stop, command %04x\n", Round, Command);
    }
    ExFreePool(Resources);
}

START_TEST(IoPciStartCommand)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    UNICODE_STRING Filter = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index, Bus, Address, Length, Checked = 0;
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(*List), TEST_TAG);
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(*List), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; ++Index)
        {
            if ((List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length)) &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyAddress, sizeof(Address), &Address, &Length)))
            {
                Slot.u.AsULONG = 0;
                Slot.u.bits.DeviceNumber = Address >> 16;
                Slot.u.bits.FunctionNumber = Address & 7;
                if (HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Header, 0, sizeof(Header)) == sizeof(Header) &&
                    Header.VendorID == 0x1B36 && Header.DeviceID == 5)
                {
                    PDEVICE_OBJECT Top = IoGetAttachedDeviceReference(List[Index]);

                    if (Top->DriverObject == Driver || RtlEqualUnicodeString(&Top->DriverObject->DriverName, &Filter, TRUE))
                    {
                        CheckFunction(List[Index], Top, Bus, Slot);
                        ++Checked;
                    }
                    ObDereferenceObject(Top);
                }
            }
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, TEST_TAG);
    }
    ObDereferenceObject(Driver);
    if (!Checked)
        skip(FALSE, "No idle test function\n");
}
