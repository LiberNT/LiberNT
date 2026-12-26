/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What is left of an ACPI table with a statement that names an object no table defines (IoAcpiFaults.asl)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

typedef enum
{
    Stops,
    GoesOn,
    PackageFault,
    LoadFault,
    DeviceFault
} OUTCOME;

/* What is left of each table. Windows 11 stops with ACPI_BIOS_ERROR at 22, 26, 31, 35 and 36, and reads past the buffer of 23 */
static const struct
{
    ULONG Number;
    OUTCOME Outcome;
    CHAR Device;
    BOOLEAN Present;
    UCHAR PortCount;
    USHORT Ports[2];
} Faults[] =
{
    {0, Stops}, {1, Stops}, {2, Stops}, {3, Stops}, {4, Stops}, {5, Stops}, {6, Stops}, {7, Stops}, {8, Stops}, {9, Stops},
    {10, PackageFault}, {11, Stops}, {12, Stops}, {13, Stops}, {14, Stops}, {15, Stops}, {16, GoesOn}, {17, Stops}, {18, Stops},
    {19, LoadFault},
    {21, DeviceFault, '0', TRUE},
    {22, DeviceFault, '1', TRUE},
    {23, DeviceFault, '2', TRUE, 1, {0x80}},
    {24, DeviceFault, '3', TRUE},
    {25, DeviceFault, '4', FALSE},
    {26, DeviceFault, '5', FALSE},
    {27, DeviceFault, '6', TRUE},
    {28, DeviceFault, '7', TRUE},
    {29, DeviceFault, '8', TRUE},
    {30, DeviceFault, '9', TRUE},
    {31, DeviceFault, 'A', TRUE, 2, {0x80, 0x84}},
    {32, DeviceFault, 'B', TRUE, 2, {0x80, 0x84}},
    {33, DeviceFault, 'C', TRUE},
    {34, DeviceFault, 'D', TRUE},
    {35, DeviceFault, 'E', TRUE},
    {36, DeviceFault, 'F', TRUE},
};

static PDEVICE_OBJECT Devices[256];
static ULONG DeviceCount;

static
NTSTATUS
Evaluate(
    _In_ PDEVICE_OBJECT Target,
    _In_ PCSTR Name,
    _Out_ PULONG Type,
    _Out_ PULONGLONG Value)
{
    UCHAR Buffer[256];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    ACPI_EVAL_INPUT_BUFFER Input;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    *Type = MAXULONG;
    *Value = 0;
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlCopyMemory(Input.MethodName, Name, sizeof(Input.MethodName));
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Target, &Input, sizeof(Input), Buffer, sizeof(Buffer), FALSE,
                                        &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (Status == STATUS_SUCCESS && Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count != 0)
    {
        *Type = Output->Argument[0].Type;
        RtlCopyMemory(Value, Output->Argument[0].Data, min(Output->Argument[0].DataLength, sizeof(*Value)));
    }
    return Status;
}

static
PDEVICE_OBJECT
FindDevice(
    _In_ PCSTR Name)
{
    ULONG Index, Type;
    ULONGLONG Value;

    for (Index = 0; Index < DeviceCount; Index++)
    {
        if (NT_SUCCESS(Evaluate(Devices[Index], Name, &Type, &Value)))
            return Devices[Index];
    }
    return NULL;
}

static
VOID
CollectDevices(VOID)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, Index;
    NTSTATUS Status;

    DeviceCount = 0;
    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "ACPI driver not loaded: 0x%08lx\n", Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'lFpK');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (DeviceCount < RTL_NUMBER_OF(Devices) && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0)
                Devices[DeviceCount++] = List[Index];
            else
                ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'lFpK');
    }
    ObDereferenceObject(Driver);
}

static
VOID
CheckValue(
    _In_ PDEVICE_OBJECT Root,
    _In_ PCSTR Name,
    _In_ ULONGLONG Mask,
    _In_ ULONGLONG Expected)
{
    ULONGLONG Value;
    ULONG Type;
    NTSTATUS Status = Evaluate(Root, Name, &Type, &Value);

    ok(Status == STATUS_SUCCESS, "%s: status 0x%08lx\n", Name, Status);
    ok(Type == ACPI_METHOD_ARGUMENT_INTEGER, "%s: type %lu\n", Name, Type);
    ok((Value & Mask) == Expected, "%s: value 0x%I64x, expected 0x%I64x\n", Name, Value, Expected);
}

static
VOID
CheckMissing(
    _In_ PDEVICE_OBJECT Root,
    _In_ PCSTR Name)
{
    ULONGLONG Value;
    ULONG Type;
    NTSTATUS Status = Evaluate(Root, Name, &Type, &Value);

    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "%s: status 0x%08lx\n", Name, Status);
}

static
VOID
CheckDevice(
    _In_ ULONG Index)
{
    UCHAR Buffer[512];
    PCM_RESOURCE_LIST List = (PVOID)Buffer;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    CHAR Name[5] = "FEV0";
    PDEVICE_OBJECT Device;
    ULONG Length = 0, Port;
    NTSTATUS Status;

    Name[3] = Faults[Index].Device;
    ok(FindDevice(Name) != NULL, "fault %lu: the device after it is missing\n", Faults[Index].Number);
    Name[1] = 'D';
    Device = FindDevice(Name);
    ok((Device != NULL) == Faults[Index].Present, "fault %lu: device %p\n", Faults[Index].Number, Device);
    if (Device == NULL || Faults[Index].PortCount == 0)
        return;
    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Length);
    ok(Status == STATUS_SUCCESS, "fault %lu: status 0x%08lx\n", Faults[Index].Number, Status);
    if (Status != STATUS_SUCCESS)
        return;
    ok(List->List[0].PartialResourceList.Count == Faults[Index].PortCount, "fault %lu: %lu resources\n", Faults[Index].Number,
       List->List[0].PartialResourceList.Count);
    for (Port = 0; Port < min(Faults[Index].PortCount, List->List[0].PartialResourceList.Count); Port++)
    {
        Descriptor = &List->List[0].PartialResourceList.PartialDescriptors[Port];
        ok(Descriptor->Type == CmResourceTypePort && Descriptor->u.Port.Start.QuadPart == Faults[Index].Ports[Port] &&
           Descriptor->u.Port.Length == 1, "fault %lu: resource %lu has type %u, start 0x%I64x, length 0x%lx\n", Faults[Index].Number,
           Port, Descriptor->Type, Descriptor->u.Port.Start.QuadPart, Descriptor->u.Port.Length);
    }
}

START_TEST(IoAcpiFaults)
{
    PDEVICE_OBJECT Root = NULL;
    ULONG Index, Type, Found = 0;
    ULONGLONG Value;
    CHAR Name[5];

    CollectDevices();
    for (Index = 0; Index < RTL_NUMBER_OF(Faults); Index++)
    {
        RtlStringCbPrintfA(Name, sizeof(Name), "FB%02lu", Faults[Index].Number);
        if (Root == NULL)
            Root = FindDevice(Name);
        if (Root == NULL || !NT_SUCCESS(Evaluate(Root, Name, &Type, &Value)))
            continue;
        trace("fault %lu\n", Faults[Index].Number);
        Found++;
        Name[1] = 'A';
        if (Faults[Index].Outcome == Stops)
            CheckMissing(Root, Name);
        else
            CheckValue(Root, Name, MAXULONGLONG, 1);
        if (Faults[Index].Number == 7)
        {
            CheckValue(Root, "FI07", 1, 1);
            CheckValue(Root, "FJ07", 1, 0);
        }
        if (Faults[Index].Outcome == PackageFault)
        {
            CheckValue(Root, "FC10", MAXULONGLONG, 13);
            CheckValue(Root, "FD10", MAXULONGLONG, 0x55);
            CheckValue(Root, "FE10", 0xf, 2);
        }
        if (Faults[Index].Outcome == LoadFault)
        {
            CheckValue(Root, "FL19", MAXULONGLONG, 0);
            CheckValue(Root, "FM19", MAXULONGLONG, 1);
            CheckMissing(Root, "FN19");
        }
        if (Faults[Index].Outcome == DeviceFault)
            CheckDevice(Index);
    }
    skip(Found != 0, "No table of IoAcpiFaults.asl is loaded\n");
    for (Index = 0; Index < DeviceCount; Index++)
        ObDereferenceObject(Devices[Index]);
}
