/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A PCI function has version 1 of the standard bus interface and no other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <wdmguid.h>

#define NDEBUG
#include <debug.h>

#define FILLER 0xA5

static
NTSTATUS
QueryInterface(
    _In_ PDEVICE_OBJECT Target,
    _In_ CONST GUID *Type,
    _In_ USHORT Size,
    _In_ USHORT Version,
    _Out_ PVOID Interface)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = Type;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Version = Version;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
VOID
TestBusInterface(
    _In_ PDEVICE_OBJECT Pdo)
{
    static const USHORT Versions[] = { 0, 2, 3, 0x100, 0x101, MAXUSHORT };
    union { BUS_INTERFACE_STANDARD Bus; UCHAR Bytes[sizeof(BUS_INTERFACE_STANDARD) + 16]; } Data;
    ULONG Index, Id;
    USHORT Size;
    NTSTATUS Status;

    for (Index = 0; Index < RTL_NUMBER_OF(Versions); Index++)
    {
        RtlFillMemory(&Data, sizeof(Data), FILLER);
        Status = QueryInterface(Pdo, &GUID_BUS_INTERFACE_STANDARD, sizeof(Data.Bus), Versions[Index], &Data);
        ok(Status == STATUS_NOT_SUPPORTED, "version %u: 0x%08lx\n", Versions[Index], Status);
        ok_eq_uint(Data.Bytes[0], FILLER);
        if (NT_SUCCESS(Status))
            Data.Bus.InterfaceDereference(Data.Bus.Context);
    }

    RtlFillMemory(&Data, sizeof(Data), FILLER);
    Status = QueryInterface(Pdo, &GUID_BUS_INTERFACE_STANDARD, sizeof(Data.Bus) - 1, 1, &Data);
    ok(!NT_SUCCESS(Status), "short: 0x%08lx\n", Status);
    ok_eq_uint(Data.Bytes[sizeof(Data.Bus) - 1], FILLER);

    for (Size = sizeof(Data.Bus); Size <= sizeof(Data); Size += 16)
    {
        RtlFillMemory(&Data, sizeof(Data), FILLER);
        Status = QueryInterface(Pdo, &GUID_BUS_INTERFACE_STANDARD, Size, 1, &Data);
        ok(Status == STATUS_SUCCESS, "size %u: 0x%08lx\n", Size, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok_eq_uint(Data.Bus.Version, 1);
        ok_eq_uint(Data.Bus.Size, (ULONG)sizeof(Data.Bus));
        ok_eq_uint(Data.Bytes[sizeof(Data.Bus)], FILLER);
        Id = 0;
        ok_eq_ulong(Data.Bus.GetBusData(Data.Bus.Context, PCI_WHICHSPACE_CONFIG, &Id, 0, sizeof(Id)), (ULONG)sizeof(Id));
        ok(Id != 0 && Id != MAXULONG, "id 0x%08lx\n", Id);
        Data.Bus.InterfaceDereference(Data.Bus.Context);
    }
}

START_TEST(IoPciInterfaceVersion)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDEVICE_OBJECT *List;
    PDRIVER_OBJECT PciDriver;
    ULONG Count = 0, Index, Tested = 0, Bus, Length;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'vIpK');
    ok(List != NULL, "out of memory\n");
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        ok_eq_hex(Status, STATUS_SUCCESS);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (Tested < 4 && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length)))
            {
                TestBusInterface(List[Index]);
                Tested++;
            }
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'vIpK');
    }
    ObDereferenceObject(PciDriver);
    ok(Tested != 0, "no PCI function\n");
}
