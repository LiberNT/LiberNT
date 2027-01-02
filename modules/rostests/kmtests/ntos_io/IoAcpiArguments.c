/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a firmware method receives for each package argument (IoAcpiArguments.asl)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <acpiioct.h>

#define NDEBUG
#include <debug.h>

#define AML_BUFFER  3
#define AML_PACKAGE 4

typedef struct _ARGUMENT_CASE
{
    PCSTR Name;
    USHORT Type;
    USHORT Length;
    UCHAR Data[20];
    NTSTATUS Status;
    ULONG Kind;
    ULONG Size;
    USHORT FirstItem;
} ARGUMENT_CASE;

/* A plain package reaches the method as its bytes, an extended package as a package of its items */
static const ARGUMENT_CASE Cases[] =
{
    {"plain, empty", ACPI_METHOD_ARGUMENT_PACKAGE, 0, {0}, STATUS_SUCCESS, AML_BUFFER, 0, 0},
    {"plain, 3 bytes", ACPI_METHOD_ARGUMENT_PACKAGE, 3, {1, 2, 3}, STATUS_SUCCESS, AML_BUFFER, 3, 0},
    {"plain, a zero", ACPI_METHOD_ARGUMENT_PACKAGE, 4, {0}, STATUS_SUCCESS, AML_BUFFER, 4, 0},
    {"plain, 7 bytes", ACPI_METHOD_ARGUMENT_PACKAGE, 7, {1, 0, 0, 0x80, 5, 6, 7}, STATUS_SUCCESS, AML_BUFFER, 7, 0},
    {"plain, an integer", ACPI_METHOD_ARGUMENT_PACKAGE, 8, {0, 0, 4, 0, 9}, STATUS_SUCCESS, AML_BUFFER, 8, 0},
    {"plain, no item", ACPI_METHOD_ARGUMENT_PACKAGE, 8, {1, 0, 0, 0x80}, STATUS_SUCCESS, AML_BUFFER, 8, 0},
    {"plain, two integers", ACPI_METHOD_ARGUMENT_PACKAGE, 16, {0, 0, 4, 0, 9, 0, 0, 0, 0, 0, 4, 0, 8}, STATUS_SUCCESS, AML_BUFFER, 16, 0},
    {"unknown type", ACPI_METHOD_ARGUMENT_PACKAGE_EX + 1, 4, {1, 2, 3, 4}, STATUS_SUCCESS, AML_BUFFER, 4, 0},
    {"extended, empty", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 0, {0}, STATUS_SUCCESS, AML_PACKAGE, 0, 0},
    {"extended, 1 byte", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 1, {0}, STATUS_INVALID_PARAMETER, 0, 0, 0},
    {"extended, a zero", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 4, {0}, STATUS_INVALID_PARAMETER, 0, 0, 0},
    {"extended, 7 bytes", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 7, {0, 0, 4}, STATUS_INVALID_PARAMETER, 0, 0, 0},
    {"extended, an integer", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 8, {0, 0, 4, 0, 9}, STATUS_SUCCESS, AML_PACKAGE, 1, ACPI_METHOD_ARGUMENT_INTEGER},
    {"extended, a buffer and an integer", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 17, {2, 0, 5, 0, 1, 2, 3, 4, 5, 0, 0, 4, 0, 9}, STATUS_SUCCESS,
     AML_PACKAGE, 2, ACPI_METHOD_ARGUMENT_BUFFER},
    {"extended, a plain package", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 12, {3, 0, 8, 0, 0, 0, 4, 0, 9}, STATUS_SUCCESS, AML_PACKAGE, 1,
     ACPI_METHOD_ARGUMENT_BUFFER},
    {"extended, an extended package", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 12, {4, 0, 8, 0, 0, 0, 4, 0, 9}, STATUS_SUCCESS, AML_PACKAGE, 1,
     ACPI_METHOD_ARGUMENT_PACKAGE},
    {"extended, a short extended package", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 8, {4, 0, 4, 0}, STATUS_INVALID_PARAMETER, 0, 0, 0},
    {"extended, a long item", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 8, {2, 0, 5, 0}, STATUS_OBJECT_TYPE_MISMATCH, 0, 0, 0},
    {"extended, half an item", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 12, {0, 0, 4, 0, 9}, STATUS_OBJECT_TYPE_MISMATCH, 0, 0, 0},
    {"extended, an unknown item", ACPI_METHOD_ARGUMENT_PACKAGE_EX, 8, {5, 0, 4, 0}, STATUS_OBJECT_TYPE_MISMATCH, 0, 0, 0}
};

static
ULONG
PutArgument(
    _Out_writes_bytes_(ACPI_METHOD_ARGUMENT_LENGTH(Length)) PUCHAR Buffer,
    _In_ USHORT Type,
    _In_reads_bytes_(Length) const VOID *Data,
    _In_ USHORT Length)
{
    ACPI_METHOD_ARGUMENT Header = {0};

    Header.Type = Type;
    Header.DataLength = Length;
    RtlZeroMemory(Buffer, ACPI_METHOD_ARGUMENT_LENGTH(Length));
    RtlCopyMemory(Buffer, &Header, FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data));
    RtlCopyMemory(Buffer + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data), Data, Length);
    return ACPI_METHOD_ARGUMENT_LENGTH(Length);
}

static
NTSTATUS
Call(
    _In_ PDEVICE_OBJECT Target,
    _In_ BOOLEAN Extended,
    _In_ PCSTR Method,
    _In_ ULONG Count,
    _In_reads_bytes_(Length) const UCHAR *Arguments,
    _In_ ULONG Length,
    _Out_writes_bytes_(OutputLength) PACPI_EVAL_OUTPUT_BUFFER Output,
    _In_ ULONG OutputLength)
{
    union
    {
        ACPI_EVAL_INPUT_BUFFER_COMPLEX Short;
        ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX Long;
        UCHAR Bytes[FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX, Argument) + 64];
    } Input;
    ULONG Header = Extended ? FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX_EX, Argument) : FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Argument);
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    ASSERT(Length <= sizeof(Input) - Header);
    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(Output, OutputLength);
    if (Extended)
    {
        Input.Long.Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE_EX;
        RtlCopyMemory(Input.Long.MethodName, Method, 5);
        Input.Long.Size = Length;
        Input.Long.ArgumentCount = Count;
    }
    else
    {
        Input.Short.Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
        RtlCopyMemory(Input.Short.MethodName, Method, 4);
        Input.Short.Size = Length;
        Input.Short.ArgumentCount = Count;
    }
    RtlCopyMemory(Input.Bytes + Header, Arguments, Length);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(Extended ? IOCTL_ACPI_EVAL_METHOD_EX : IOCTL_ACPI_EVAL_METHOD, Target, &Input, Header + Length, Output,
                                        OutputLength, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
PDEVICE_OBJECT
FindMethods(VOID)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    static const ULONG One = 1;
    ULONG Buffer[16], Count = 0, Index, Length;
    PDEVICE_OBJECT *List, Found = NULL;
    PDRIVER_OBJECT Driver;
    UCHAR Argument[ACPI_METHOD_ARGUMENT_LENGTH(sizeof(One))];
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    if (skip(NT_SUCCESS(Status), "ACPI driver not loaded: 0x%08lx\n", Status))
        return NULL;
    Length = PutArgument(Argument, ACPI_METHOD_ARGUMENT_INTEGER, &One, sizeof(One));
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'aApK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count) : STATUS_NO_MEMORY;
    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        if (Found == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 &&
            NT_SUCCESS(Call(List[Index], FALSE, "KIND", 1, Argument, Length, (PVOID)Buffer, sizeof(Buffer))))
            Found = List[Index];
        else
            ObDereferenceObject(List[Index]);
    }
    if (List)
        ExFreePoolWithTag(List, 'aApK');
    ObDereferenceObject(Driver);
    return Found;
}

static
VOID
TestCase(
    _In_ PDEVICE_OBJECT Target,
    _In_ BOOLEAN Extended,
    _In_ const ARGUMENT_CASE *Case)
{
    UCHAR Argument[ACPI_METHOD_ARGUMENT_LENGTH(sizeof(Case->Data))];
    ULONG Buffer[16], Length;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    PACPI_METHOD_ARGUMENT Result = Output->Argument;
    NTSTATUS Status;

    Length = PutArgument(Argument, Case->Type, Case->Data, Case->Length);
    Status = Call(Target, Extended, "KIND", 1, Argument, Length, Output, sizeof(Buffer));
    ok(Status == Case->Status, "%s (%u): status 0x%08lx, expected 0x%08lx\n", Case->Name, Extended, Status, Case->Status);
    if (!NT_SUCCESS(Status) || !NT_SUCCESS(Case->Status))
        return;
    ok(Result->Argument == Case->Kind, "%s (%u): object type %lu, expected %lu\n", Case->Name, Extended, Result->Argument, Case->Kind);

    Status = Call(Target, Extended, "SIZE", 1, Argument, Length, Output, sizeof(Buffer));
    ok(Status == STATUS_SUCCESS && Result->Argument == Case->Size, "%s (%u): status 0x%08lx, size %lu, expected %lu\n", Case->Name, Extended,
       Status, Result->Argument, Case->Size);
    if (Case->Size == 0)
        return;

    Status = Call(Target, Extended, "ECHO", 1, Argument, Length, Output, sizeof(Buffer));
    ok(Status == STATUS_SUCCESS, "%s (%u): echo status 0x%08lx\n", Case->Name, Extended, Status);
    if (Case->Kind == AML_PACKAGE)
    {
        ok(Output->Count == Case->Size && Result->Type == Case->FirstItem, "%s (%u): %lu items, the first of type %u, expected %lu and %u\n",
           Case->Name, Extended, Output->Count, Result->Type, Case->Size, Case->FirstItem);
        return;
    }
    ok(Output->Count == 1 && Result->Type == ACPI_METHOD_ARGUMENT_BUFFER && Result->DataLength == Case->Length &&
       RtlEqualMemory(Result->Data, Case->Data, Case->Length), "%s (%u): type %u, length %u or other bytes\n", Case->Name, Extended,
       Result->Type, Result->DataLength);
}

START_TEST(IoAcpiArguments)
{
    static const UCHAR HidOverI2c[16] = {0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45, 0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE};
    static const ULONG Zero = 0, One = 1;
    PDEVICE_OBJECT Target;
    UCHAR Arguments[64];
    ULONG Buffer[16], Length, Index;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    NTSTATUS Status;

    Target = FindMethods();
    if (skip(Target != NULL, "no table of IoAcpiArguments.asl\n"))
        return;

    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        TestCase(Target, FALSE, &Cases[Index]);
        TestCase(Target, TRUE, &Cases[Index]);
    }

    /* A driver of a HID over I2C device asks for the address of the HID descriptor with a package of one zero */
    Length = PutArgument(Arguments, ACPI_METHOD_ARGUMENT_BUFFER, HidOverI2c, sizeof(HidOverI2c));
    Length += PutArgument(Arguments + Length, ACPI_METHOD_ARGUMENT_INTEGER, &One, sizeof(One));
    Length += PutArgument(Arguments + Length, ACPI_METHOD_ARGUMENT_INTEGER, &One, sizeof(One));
    Length += PutArgument(Arguments + Length, ACPI_METHOD_ARGUMENT_PACKAGE, &Zero, sizeof(Zero));
    ASSERT(Length <= sizeof(Arguments));
    Status = Call(Target, FALSE, "_DSM", 4, Arguments, Length, Output, sizeof(Buffer));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_hex(Output->Argument[0].Argument, 0x10000 + 0x400 + 0x10 + AML_BUFFER);
    ObDereferenceObject(Target);
}
