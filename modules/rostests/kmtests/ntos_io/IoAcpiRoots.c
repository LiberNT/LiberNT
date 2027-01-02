/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI configuration regions below roots and functions whose numbers are methods (IoAcpiRoots.asl)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>

#define NDEBUG
#include <debug.h>

#define HOST_BRIDGE 0x29C08086
#define ISA_BRIDGE 0x29188086
#define ROOT_PORT 0x000C1B36

static const struct
{
    CHAR Method[5];
    ULONG Value;
} Cases[] =
{
    {"UR00", ISA_BRIDGE},
    {"UR01", ISA_BRIDGE},
    {"UR02", ROOT_PORT},
    {"UR03", ROOT_PORT},
    {"UR04", ROOT_PORT},
    {"UR05", ROOT_PORT},
    {"UR06", ISA_BRIDGE},
    {"UR07", ISA_BRIDGE},
    {"UR08", ISA_BRIDGE},
    {"UR09", ISA_BRIDGE},
    {"UR10", HOST_BRIDGE},
    {"UR11", PCI_INVALID_VENDORID},
    {"UR12", PCI_INVALID_VENDORID},
    {"UR13", MAXULONG},
    {"UR14", ISA_BRIDGE},
    {"UR15", ISA_BRIDGE},
    {"UR16", ISA_BRIDGE},
    {"UR17", 0},
    {"UR18", PCI_INVALID_VENDORID},
    {"UR19", MAXULONG},
    {"UR20", MAXULONG},
    {"UR21", MAXULONG},
    {"UR22", MAXULONG},
    {"UR23", MAXULONG},
    {"UR24", MAXUCHAR},
    {"UR25", MAXUCHAR},
    {"UR26", PCI_INVALID_VENDORID},
    {"UR27", MAXULONG},
    {"UR28", MAXUCHAR},
    {"UR29", 0x5A},
};

static
NTSTATUS
Evaluate(
    _In_ PDEVICE_OBJECT Target,
    _In_ PCSTR Name,
    _Out_ PULONGLONG Value)
{
    UCHAR Buffer[256];
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    ACPI_EVAL_INPUT_BUFFER Input;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    *Value = MAXULONGLONG;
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
    if (Status == STATUS_SUCCESS && Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Output->Count != 0 &&
        Output->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER)
    {
        *Value = 0;
        RtlCopyMemory(Value, Output->Argument[0].Data, min(Output->Argument[0].DataLength, sizeof(*Value)));
    }
    return Status;
}

START_TEST(IoAcpiRoots)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT *List, Root = NULL;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index, Total = 0;
    ULONGLONG Value;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "ACPI driver not loaded: 0x%08lx\n", Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Total = Count + 16;
    List = ExAllocatePoolWithTag(NonPagedPool, Total * sizeof(PDEVICE_OBJECT), 'oRmK');
    if (!skip(List != NULL, "Out of memory\n"))
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, Total * sizeof(PDEVICE_OBJECT), &Count);
        ok_eq_hex(Status, STATUS_SUCCESS);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (Root == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 &&
                NT_SUCCESS(Evaluate(List[Index], "URXX", &Value)))
            {
                Root = List[Index];
                continue;
            }
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'oRmK');
    }
    ObDereferenceObject(Driver);
    if (skip(Root != NULL, "IoAcpiRoots.asl is not loaded\n"))
        return;
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        Status = Evaluate(Root, Cases[Index].Method, &Value);
        ok(Status == STATUS_SUCCESS, "%s: status 0x%08lx\n", Cases[Index].Method, Status);
        ok(Value == Cases[Index].Value, "%s: value 0x%I64x, expected 0x%lx\n", Cases[Index].Method, Value, Cases[Index].Value);
    }
    ObDereferenceObject(Root);
}
