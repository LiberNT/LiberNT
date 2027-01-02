/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a method can do with the handle of an ACPI table it loaded (IoAcpiTableHandle.asl)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
Call(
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

    *Value = 0x5555;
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
        *Value = 0;
        RtlCopyMemory(Value, Output->Argument[0].Data, min(Output->Argument[0].DataLength, sizeof(*Value)));
    }
    return Status;
}

START_TEST(IoAcpiTableHandle)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT *List, Loader = NULL;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index;
    ULONGLONG Value;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "ACPI driver not loaded: 0x%08lx\n", Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'hApK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count) : STATUS_NO_MEMORY;
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        if (Loader == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 && NT_SUCCESS(Call(List[Index], "GSTP", &Value)))
            Loader = List[Index];
        else
            ObDereferenceObject(List[Index]);
    }
    if (List)
        ExFreePoolWithTag(List, 'hApK');
    ObDereferenceObject(Driver);
    if (skip(Loader != NULL, "no table of IoAcpiTableHandle.asl\n"))
        return;

    ok_eq_hex(Call(Loader, "HERE", &Value), STATUS_SUCCESS);
    ok_eq_ulonglong(Value, 0ULL);
    /* ACPI 6.5, table 19.35: a table handle is object type 15 */
    ok_eq_hex(Call(Loader, "KIND", &Value), STATUS_SUCCESS);
    ok_eq_ulonglong(Value, 15ULL);
    ok_eq_hex(Call(Loader, "HERE", &Value), STATUS_SUCCESS);
    ok_eq_ulonglong(Value & MAXULONG, (ULONGLONG)MAXULONG);
    /* ToInteger gives a number that a name can hold */
    ok_eq_hex(Call(Loader, "TOIN", &Value), STATUS_SUCCESS);
    ok(Value != 0, "the handle became 0\n");
    /* The handle itself does not go into a name that holds a number */
    ok_eq_hex(Call(Loader, "STOR", &Value), STATUS_ACPI_INVALID_OBJTYPE);
    ok_eq_hex(Call(Loader, "GSTP", &Value), STATUS_SUCCESS);
    ok_eq_ulonglong(Value, 1ULL);
    ObDereferenceObject(Loader);
}
