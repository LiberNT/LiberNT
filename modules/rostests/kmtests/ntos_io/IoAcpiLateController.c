/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Devices of IoAcpiLateController.asl start once the controller they wait for appears
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <kmt_test.h>
#include <ndk/iofuncs.h>
#include <acpiioct.h>
#include <cfg.h>
#include <initguid.h>
#include <devpkey.h>
#include <wdmguid.h>

#define NDEBUG
#include <debug.h>

enum { LateController, GpioUser, SerialUser, Sender, LateDevices };

static const PCWSTR Ids[LateDevices] = { L"ACPI\\LBR0260", L"ACPI\\LBR0261", L"ACPI\\LBR0262", L"ACPI\\LBR0263" };

static
ULONG
DeviceProblem(
    _In_ PDEVICE_OBJECT Device)
{
    DEVPROPTYPE Type;
    ULONG Length;
    ULONG Problem = MAXULONG;
    NTSTATUS Status;

    Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_ProblemCode, LOCALE_NEUTRAL, 0, sizeof(Problem), &Problem, &Length, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Problem;
}

static
ULONG
AssignedCount(
    _In_ PDEVICE_OBJECT Device)
{
    ULONGLONG Buffer[32];
    PCM_RESOURCE_LIST List = (PVOID)Buffer;
    ULONG Length = 0;
    NTSTATUS Status;

    Status = IoGetDeviceProperty(Device, DevicePropertyAllocatedResources, sizeof(Buffer), Buffer, &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) && Length ? List->List[0].PartialResourceList.Count : 0;
}

/* Fills in the devices of the table that are there, referenced, and the device object below the firmware bus */
static
VOID
FindDevices(
    _Out_writes_(LateDevices) PDEVICE_OBJECT *Found,
    _Out_ PDEVICE_OBJECT *Root)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0;
    ULONG Length;
    ULONG Size;
    ULONG Index;
    ULONG Id;
    WCHAR Text[256];
    NTSTATUS Status;

    RtlZeroMemory(Found, LateDevices * sizeof(*Found));
    *Root = NULL;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Size = (Count + 16) * sizeof(*List);
    List = ExAllocatePoolWithTag(NonPagedPool, Size, 'LcoI');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Size, &Count) : STATUS_NO_MEMORY;
    ok_eq_hex(Status, STATUS_SUCCESS);

    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        RtlZeroMemory(Text, sizeof(Text));
        if (!(List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE))
        {
            PDEVICE_OBJECT Lower = IoGetLowerDeviceObject(List[Index]);

            if (Lower != NULL && *Root == NULL &&
                NT_SUCCESS(IoGetDeviceProperty(Lower, DevicePropertyHardwareID, sizeof(Text) - sizeof(WCHAR), Text, &Length)) &&
                wcsstr(Text, L"PNP0C08") != NULL)
            {
                *Root = Lower;
            }
            else if (Lower != NULL)
            {
                ObDereferenceObject(Lower);
            }
        }
        else if (NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyHardwareID, sizeof(Text) - sizeof(WCHAR), Text, &Length)))
        {
            for (Id = 0; Id < LateDevices; Id++)
            {
                if (Found[Id] == NULL && !_wcsicmp(Text, Ids[Id]))
                {
                    ObReferenceObject(List[Index]);
                    Found[Id] = List[Index];
                }
            }
        }
        ObDereferenceObject(List[Index]);
    }

    if (List != NULL) ExFreePoolWithTag(List, 'LcoI');
    ObDereferenceObject(Driver);
}

static
VOID
ReleaseDevices(
    _Inout_updates_(LateDevices) PDEVICE_OBJECT *Found,
    _In_opt_ PDEVICE_OBJECT Root)
{
    ULONG Id;

    for (Id = 0; Id < LateDevices; Id++)
    {
        if (Found[Id] != NULL) ObDereferenceObject(Found[Id]);
    }
    if (Root != NULL) ObDereferenceObject(Root);
}

static
VOID
NTAPI
Notified(
    _In_ PVOID Context,
    _In_ ULONG Code)
{
    if (Code == 0x80) KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
}

static
NTSTATUS
Arrive(
    _In_ PDEVICE_OBJECT Device)
{
    ACPI_EVAL_INPUT_BUFFER Input = { ACPI_EVAL_INPUT_BUFFER_SIGNATURE };
    ACPI_EVAL_OUTPUT_BUFFER Output;
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlCopyMemory(Input.MethodName, "ARRV", 4);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Device, &Input, sizeof(Input), &Output, sizeof(Output), FALSE, &Event, &IoStatus);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
QueryAcpiInterface(
    _In_ PDEVICE_OBJECT Device,
    _Out_ PACPI_INTERFACE_STANDARD2 Interface)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Interface, sizeof(*Interface));
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_ACPI_INTERFACE_STANDARD2;
    Stack->Parameters.QueryInterface.Size = sizeof(*Interface);
    Stack->Parameters.QueryInterface.Version = 2;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Interface;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

START_TEST(IoAcpiLateController)
{
    PDEVICE_OBJECT Found[LateDevices];
    PDEVICE_OBJECT Root;
    ACPI_INTERFACE_STANDARD2 Interface;
    KEVENT Event;
    NTSTATUS Status;
    ULONG Round;
    ULONG Id;

    FindDevices(Found, &Root);
    if (skip(Root != NULL && Found[GpioUser] != NULL && Found[SerialUser] != NULL && Found[Sender] != NULL, "the table of this test is not loaded\n") ||
        skip(Found[LateController] == NULL, "the controller is there already\n"))
    {
        ReleaseDevices(Found, Root);
        return;
    }

    for (Id = GpioUser; Id <= SerialUser; Id++)
    {
        ok_eq_ulong(DeviceProblem(Found[Id]), (ULONG)CM_PROB_WAITING_ON_DEPENDENCY);
        ok_eq_ulong(AssignedCount(Found[Id]), 0UL);
    }

    Status = QueryAcpiInterface(Found[Sender], &Interface);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!skip(NT_SUCCESS(Status), "no notifications\n"))
    {
        KeInitializeEvent(&Event, NotificationEvent, FALSE);
        Status = Interface.RegisterForDeviceNotifications(Interface.Context, Notified, &Event);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            /* The notification of the controller comes first, so its bus is invalidated once the second one arrives */
            Status = Arrive(Found[Sender]);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status)) KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Interface.UnregisterForDeviceNotifications(Interface.Context);

            /* The first one lists the bus again, the second one comes after what that listing queued */
            for (Round = 0; Round < 2; Round++)
            {
                Status = IoSynchronousInvalidateDeviceRelations(Root, BusRelations);
                ok_eq_hex(Status, STATUS_SUCCESS);
            }
        }
        Interface.InterfaceDereference(Interface.Context);

        for (Id = GpioUser; Id <= SerialUser; Id++)
        {
            ok_eq_ulong(DeviceProblem(Found[Id]), 0UL);
            ok_eq_ulong(AssignedCount(Found[Id]), 2UL);
        }
    }
    ReleaseDevices(Found, Root);

    FindDevices(Found, &Root);
    ok(Found[LateController] != NULL, "The controller did not appear\n");
    ReleaseDevices(Found, Root);
}
