/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel-Mode Test Suite ACPI namespace requests of a device stack
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <acpiioct.h>
#include <libernt/drivers/acpi/acpipci.h>
#include <poclass.h>
#include <initguid.h>
#include <libernt/drivers/acpigpio.h>
#include <libernt/drivers/reshubio.h>
#include <spb.h>

#define NDEBUG
#include <debug.h>

NTKERNELAPI
PDEVICE_OBJECT
NTAPI
IoGetDeviceAttachmentBaseRef(
    _In_ PDEVICE_OBJECT DeviceObject);

typedef NTSTATUS (NTAPI *GET_FIRMWARE_TABLE)(ULONG, ULONG, PVOID, ULONG, PULONG);

static PDEVICE_OBJECT Target;
static BOOLEAN PrivateBus;

static
BOOLEAN
HasFirmwareControl(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"ExGetSystemFirmwareTable");
    GET_FIRMWARE_TABLE GetTable = (GET_FIRMWARE_TABLE)(ULONG_PTR)MmGetSystemRoutineAddress(&Name);
    UCHAR Table[512] = {0};
    ULONG Address, Length = 0;
    ULONGLONG Extended = 0;
    NTSTATUS Status;

    if (GetTable == NULL)
        return FALSE;
    Status = GetTable('ACPI', 'PCAF', Table, sizeof(Table), &Length);
    if (!NT_SUCCESS(Status) || Length < 44)
        return FALSE;
    RtlCopyMemory(&Address, &Table[36], sizeof(Address));
    if (Length >= 140)
        RtlCopyMemory(&Extended, &Table[132], sizeof(Extended));
    return Address != 0 || Extended != 0;
}

static
NTSTATUS
Send(
    _In_ ULONG Code,
    _In_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    *Information = 0;
    IoStatus.Status = STATUS_UNSUCCESSFUL;
    IoStatus.Information = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(Code, Target, Input, InputLength, Output, OutputLength, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    if (!NT_ERROR(Status))
        *Information = IoStatus.Information;
    return Status;
}

static
PDEVICE_OBJECT
FindDevice(
    _In_opt_ PCSTR HardwareId)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    UCHAR Buffer[sizeof(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER) + 64];
    PACPI_EVAL_OUTPUT_BUFFER Result = (PVOID)Buffer;
    UCHAR InputData[32];
    PACPI_ENUM_CHILDREN_INPUT_BUFFER Input = (PVOID)InputData;
    ACPI_EVAL_INPUT_BUFFER Method;
    PDEVICE_OBJECT *List, Found = NULL;
    ULONG_PTR Information;
    PDRIVER_OBJECT Driver;
    ULONG Count = 0, Index;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&DriverName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&Driver);
    if (!NT_SUCCESS(Status))
        return NULL;

    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'tpcA');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(Driver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        if (NT_SUCCESS(Status))
        {
            for (Index = 0; Index < Count; Index++)
            {
                if (Found == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0)
                {
                    Target = List[Index];
                    if (HardwareId)
                    {
                        Method.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
                        Method.MethodNameAsUlong = 'DIH_';
                        RtlZeroMemory(Buffer, sizeof(Buffer));
                        Status = Send(IOCTL_ACPI_EVAL_METHOD, &Method, sizeof(Method), Buffer, sizeof(Buffer), &Information);
                        if (NT_SUCCESS(Status) && Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_STRING &&
                            strcmp((PCSTR)Result->Argument[0].Data, HardwareId) == 0)
                        {
                            Found = List[Index];
                            continue;
                        }
                    }
                    else
                    {
                        RtlZeroMemory(InputData, sizeof(InputData));
                        Input->Signature = ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE;
                        Input->Flags = ENUM_CHILDREN_IMMEDIATE_ONLY | ENUM_CHILDREN_NAME_IS_FILTER;
                        Input->NameLength = 5;
                        RtlCopyMemory(Input->Name, "_PRT", 5);
                        Status = Send(IOCTL_ACPI_ENUM_CHILDREN, Input, FIELD_OFFSET(ACPI_ENUM_CHILDREN_INPUT_BUFFER, Name) + 5,
                                      Buffer, sizeof(Buffer), &Information);
                        if (NT_SUCCESS(Status) && ((PACPI_ENUM_CHILDREN_OUTPUT_BUFFER)Buffer)->NumberOfChildren == 1)
                        {
                            Found = List[Index];
                            continue;
                        }
                    }
                }

                ObDereferenceObject(List[Index]);
            }
        }

        ExFreePoolWithTag(List, 'tpcA');
    }

    Target = NULL;
    ObDereferenceObject(Driver);
    return Found;
}

static
NTSTATUS
Enumerate(
    _In_ ULONG Signature,
    _In_ ULONG Flags,
    _In_opt_ PCSTR Name,
    _In_ ULONG InputLength,
    _Out_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    UCHAR Buffer[128];
    PACPI_ENUM_CHILDREN_INPUT_BUFFER Input = (PVOID)Buffer;

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Input->Signature = Signature;
    Input->Flags = Flags;
    if (Name != NULL)
    {
        Input->NameLength = (ULONG)strlen(Name) + 1;
        RtlCopyMemory(Input->Name, Name, Input->NameLength);
        InputLength = max(sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER),
                          FIELD_OFFSET(ACPI_ENUM_CHILDREN_INPUT_BUFFER, Name) + Input->NameLength);
    }

    return Send(IOCTL_ACPI_ENUM_CHILDREN, Input, InputLength, Output, OutputLength, Information);
}

static
NTSTATUS
Evaluate(
    _In_ ULONG Method,
    _Out_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    ACPI_EVAL_INPUT_BUFFER Input;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    Input.MethodNameAsUlong = Method;
    return Send(IOCTL_ACPI_EVAL_METHOD, &Input, sizeof(Input), Output, OutputLength, Information);
}

static
PDEVICE_OBJECT
FindPciDevice(
    _Out_ PULONG Address)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    UNICODE_STRING AcpiName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    UCHAR Buffer[sizeof(ACPI_EVAL_OUTPUT_BUFFER) + 32];
    PACPI_EVAL_OUTPUT_BUFFER Result = (PVOID)Buffer;
    PDEVICE_OBJECT *List, Device, Found = NULL;
    PDRIVER_OBJECT PciDriver, AcpiDriver;
    ULONG_PTR Information;
    ULONG Count = 0, Index, Length;
    NTSTATUS Status;

    *Address = 0;
    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    if (!NT_SUCCESS(Status))
        return NULL;

    Status = ObReferenceObjectByName(&AcpiName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&AcpiDriver);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(PciDriver);
        return NULL;
    }

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'tpcA');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        if (NT_SUCCESS(Status))
        {
            for (Index = 0; Index < Count; Index++)
            {
                if (Found == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 &&
                    NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyAddress, sizeof(*Address), Address, &Length)))
                {
                    /* Windows attaches an ACPI filter above a PCI PDO that has a namespace node. */
                    Device = List[Index];
                    while (Device->AttachedDevice != NULL && Device->AttachedDevice->DriverObject == AcpiDriver)
                        Device = Device->AttachedDevice;

                    Target = Device;
                    RtlZeroMemory(Buffer, sizeof(Buffer));
                    Status = Evaluate('RDA_', Buffer, sizeof(Buffer), &Information);
                    if (NT_SUCCESS(Status) && Result->Count == 1 &&
                        Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER && Result->Argument[0].Argument == *Address)
                    {
                        ObReferenceObject(Device);
                        Found = Device;
                    }
                }

                ObDereferenceObject(List[Index]);
            }
        }

        ExFreePoolWithTag(List, 'tpcA');
    }

    Target = NULL;
    ObDereferenceObject(AcpiDriver);
    ObDereferenceObject(PciDriver);
    return Found;
}

static
PDEVICE_OBJECT
FindDisplayStackTop(
    _Out_ PULONG Address)
{
    UNICODE_STRING PciName = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    PDEVICE_OBJECT *List, Top, Found = NULL;
    PDRIVER_OBJECT PciDriver;
    ULONG Count = 0, Index, Length;
    WCHAR ClassName[32];
    NTSTATUS Status;

    *Address = 0;
    Status = ObReferenceObjectByName(&PciName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&PciDriver);
    if (!NT_SUCCESS(Status))
        return NULL;

    IoEnumerateDeviceObjectList(PciDriver, NULL, 0, &Count);
    List = ExAllocatePoolWithTag(NonPagedPool, (Count + 16) * sizeof(PDEVICE_OBJECT), 'tpcA');
    if (List != NULL)
    {
        Status = IoEnumerateDeviceObjectList(PciDriver, List, (Count + 16) * sizeof(PDEVICE_OBJECT), &Count);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            if (Found == NULL && (List[Index]->Flags & DO_BUS_ENUMERATED_DEVICE) != 0 &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyClassName, sizeof(ClassName), ClassName, &Length)) &&
                _wcsicmp(ClassName, L"Display") == 0 &&
                NT_SUCCESS(IoGetDeviceProperty(List[Index], DevicePropertyAddress, sizeof(*Address), Address, &Length)))
            {
                Top = IoGetAttachedDeviceReference(List[Index]);
                if (Top->DriverObject != PciDriver && Top->DriverObject != List[Index]->DriverObject)
                    Found = Top;
                else
                    ObDereferenceObject(Top);
            }
            ObDereferenceObject(List[Index]);
        }
        ExFreePoolWithTag(List, 'tpcA');
    }

    ObDereferenceObject(PciDriver);
    return Found;
}

static
VOID
TestComplexHeader(VOID)
{
    const ULONG HeaderLength = FIELD_OFFSET(ACPI_EVAL_INPUT_BUFFER_COMPLEX, Argument);
    ULONG Buffer[16], Simple[16];
    PACPI_EVAL_OUTPUT_BUFFER Result = (PVOID)Buffer;
    ACPI_EVAL_INPUT_BUFFER_COMPLEX Input;
    ULONG_PTR Information;
    NTSTATUS Status;

    RtlZeroMemory(Simple, sizeof(Simple));
    Status = Evaluate('RDA_', Simple, sizeof(Simple), &Information);
    ok(Status == STATUS_SUCCESS && Information == sizeof(ACPI_EVAL_OUTPUT_BUFFER), "simple _ADR: status=%lx information=%Iu\n",
       Status, Information);

    RtlZeroMemory(&Input, sizeof(Input));
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
    Input.MethodNameAsUlong = 'RDA_';
    Input.Size = HeaderLength;

    /* Without arguments the request ends where the first one would begin */
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = Send(IOCTL_ACPI_EVAL_METHOD, &Input, HeaderLength, Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS, "complex header of %lu bytes: status=%lx\n", HeaderLength, Status);
    ok(Information == sizeof(ACPI_EVAL_OUTPUT_BUFFER) && Result->Count == 1, "complex header: information=%Iu count=%lu\n",
       Information, Result->Count);
    ok(RtlEqualMemory(Buffer, Simple, sizeof(Buffer)), "the complex form gave another _ADR\n");

    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = Send(IOCTL_ACPI_EVAL_METHOD, &Input, sizeof(Input), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS && RtlEqualMemory(Buffer, Simple, sizeof(Buffer)), "complex with unused room: status=%lx\n",
       Status);

    Status = Send(IOCTL_ACPI_EVAL_METHOD, &Input, sizeof(ULONG), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH, "complex of four bytes: status=%lx\n", Status);
}

/* The LiberNT bus interface takes an explicit PCI location. A request on
 * the PDO itself must always address that PDO, even with an empty location. */
static VOID
TestPciLocation(ULONG Address)
{
    struct
    {
        ACPI_PCI_EVAL_INPUT_BUFFER Header;
        ACPI_EVAL_INPUT_BUFFER Method;
    } Request = {0};
    ACPI_EVAL_OUTPUT_BUFFER Result;
    PDEVICE_OBJECT Original = Target, Interface, Pdo;
    PFILE_OBJECT File;
    UNICODE_STRING Name;
    PWSTR Paths = NULL;
    ULONG Length, Bus;
    ULONG_PTR Information;
    NTSTATUS Status;

    Status = IoGetDeviceInterfaces(&GUID_ACPI_PCI_INTERFACE, NULL, 0, &Paths);
    if (!NT_SUCCESS(Status) || !Paths || !*Paths)
    {
        if (Paths)
            ExFreePool(Paths);
        skip(0, "LiberNT ACPI PCI interface unavailable\n");
        return;
    }
    RtlInitUnicodeString(&Name, Paths);
    PrivateBus = TRUE;
    Status = IoGetDeviceObjectPointer(&Name, FILE_READ_DATA | FILE_WRITE_DATA, &File, &Interface);
    ExFreePool(Paths);
    ok(NT_SUCCESS(Status), "ACPI PCI open: %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    Request.Header.Signature = ACPI_PCI_EVAL_INPUT_BUFFER_SIGNATURE;
    Request.Header.TotalSize = sizeof(Request);
    Request.Header.InputBufferOffset = sizeof(Request.Header);
    Request.Header.InputBufferSize = sizeof(Request.Method);
    Request.Method.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    Request.Method.MethodNameAsUlong = 'RDA_';
    RtlZeroMemory(&Result, sizeof(Result));
    Status = Send(IOCTL_ACPI_EVAL_METHOD_FOR_PCI, &Request, sizeof(Request), &Result, sizeof(Result), &Information);
    ok(NT_SUCCESS(Status) && Result.Count == 1 && Result.Argument[0].Argument == Address,
       "PCI PDO _ADR: %lx value %lx expected %lx\n", Status, Result.Argument[0].Argument, Address);

    Pdo = IoGetDeviceAttachmentBaseRef(Original);
    Status = IoGetDeviceProperty(Pdo, DevicePropertyBusNumber, sizeof(Bus), &Bus, &Length);
    ObDereferenceObject(Pdo);
    ok(NT_SUCCESS(Status), "PCI bus number: %lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Target = Interface;
        Request.Header.Segment = Bus >> 8;
        Request.Header.Bus = Bus & 0xff;
        Request.Header.Device = Address >> 16;
        Request.Header.Function = Address & 0xffff;
        RtlZeroMemory(&Result, sizeof(Result));
        Status = Send(IOCTL_ACPI_EVAL_METHOD_FOR_PCI, &Request, sizeof(Request), &Result, sizeof(Result), &Information);
        ok(NT_SUCCESS(Status) && Result.Count == 1 && Result.Argument[0].Argument == Address,
           "PCI interface _ADR: %lx value %lx expected %lx\n", Status, Result.Argument[0].Argument, Address);
        Request.Header.Device = PCI_MAX_DEVICES;
        Status = Send(IOCTL_ACPI_EVAL_METHOD_FOR_PCI, &Request, sizeof(Request), &Result, sizeof(Result), &Information);
        ok(!NT_SUCCESS(Status) && !Information, "invalid PCI slot: %lx, %Iu bytes\n", Status, Information);
        Target = Original;
    }
    ObDereferenceObject(File);
}

static
int
TestConversions(VOID)
{
    typedef struct
    {
        CHAR Name[5];
        NTSTATUS Status;
        USHORT Type;
        USHORT Length;
        UCHAR Data[24];
    } METHOD_CASE;
    static const METHOD_CASE Conversions[] = {
        {"TBUF", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 8, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88}},
        {"TSTR", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 3, "ab"},
        {"TEND", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 1, {0}},
        {"TCOP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x61, 0x62}},
        {"TNUM", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, "0x1B"},
        {"THEX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 15, "0x00,0x0F,0xF0"},
        {"TNUL", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TZER", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TALL", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, "a\0c"},
        {"TWID", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TEMT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 1, ""},
        {"TBAD", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"TOOB", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"TARG", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"TSIZ", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"TTYP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {3}},
        {"TRES", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"TDST", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"TMTH", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {8}},
        {"LCII", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 16, {0x22, 0x11, 0, 0, 0, 0, 0, 0, 0x44, 0x33}},
        {"LCIS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 16, {1, 0, 0, 0, 0, 0, 0, 0, 0x0A}},
        {"LCIB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 16, {1, 0, 0, 0, 0, 0, 0, 0, 0xAB, 0xCD}},
        {"LCFX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 16, {1, 0, 0, 0, 0, 0, 0, 0, 0xFE}},
        {"LCCX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 16, {1, 0, 0, 0, 0, 0, 0, 0, 0x0C}},
        {"LCSI", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, "abac"},
        {"LCSZ", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, "ab0"},
        {"LCNF", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 19, "abffffffffffffffff"},
        {"LCSS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, "ab"},
        {"LCSB", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"LCBT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, "Xab"},
        {"LCTE", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, "abAB"},
        {"LCBS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {1, 0x61, 0x62}},
        {"LCBI", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 9, {1, 2}},
        {"LCBB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0, 0x79, 0xFF}},
        {"LCSP", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"LCRT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 8, {0x22, 8, 0, 0x22, 4, 0, 0x79, 0x37}},
        {"LCBE", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x79, 0x87}},
        {"LCRE", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"LCRB", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"LMAT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"LMEQ", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"LMLE", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {1}},
        {"LMLT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {1}},
        {"LMGT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"LMSK", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMBN", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMNH", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LMCX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMHX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMTB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"LMBU", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMSP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMNW", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LMBF", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"LMSR", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"LRVP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"LRVS", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"LOSS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 21, "Microsoft Windows NT"},
        {"LOSI", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LO21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LO22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LO23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LO24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LO25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LO26", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LOSU", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LOME", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LOSC", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LREF", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"LCRF", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 17, "LiberNT AML test"},
        {"LCRN", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LCRY", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LRIX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x2D}},
        {"LRIK", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x11}},
        {"LIDX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"LIDP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {1}},
        {"LRTB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"LCOP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {1, 2}},
        {"LCPG", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"LALS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {5}},
        {"LMDY", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x12}},
        {"LIMP", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"LACQ", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LREC", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LSIG", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LCNT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LRES", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LMUT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {9}},
        {"LEVT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {7}},
        {"LFLW", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LCKS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 14, {0x86, 9, 0, 1, 0x79, 2, 0, 0, 0, 4, 0, 0, 0x79, 0x78}},
        {"LOTP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {8}},
        {"LRCN", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {8}},
        {"LDFR", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"LSZS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {3}},
        {"LSZB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {5}},
        {"LSZP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {7}},
        {"XLOP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2, 0, 4}},
        {"XY00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XY02", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"XY03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XY04", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"XY05", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"XY06", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"XY07", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"XY08", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"XY09", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"XY10", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"XW03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XW04", STATUS_ACPI_INVALID_DATA, 0, 0, {0}},
        {"XW08", STATUS_ACPI_INVALID_DATA, 0, 0, {0}},
        {"UA00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0xCD, 0xAB}},
        {"UA01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x61, 0x62}},
        {"UA02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x42}},
        {"UA03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x31, 0x30}},
        {"UA04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, {0xCD, 0xAB}},
        {"UA05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, {0x61, 0x42, 0x63}},
        {"UA06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xCD, 0xAB}},
        {"UA07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UA08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UA09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UA10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UA11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UA12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UA13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x42, 0x41}},
        {"UA14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UA17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 1, {0x58}},
        {"UA18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 1, {0x12}},
        {"UA19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x32, 0x32}},
        {"UA20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UA21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UA22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UA23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VM10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF}},
        {"VM11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF}},
        {"VM12", STATUS_ACPI_MUTEX_NOT_OWNED, 0, 0, {0}},
        {"VM13", STATUS_ACPI_INVALID_MUTEX_LEVEL, 0, 0, {0}},
        {"VM14", STATUS_ACPI_INVALID_MUTEX_LEVEL, 0, 0, {0}},
        {"VM15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x44}},
        {"VM16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VM17", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VM18", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VM19", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VM20", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VM21", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VM22", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VM23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x12}},
        {"UA24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x09}},
        {"UA25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x17}},
        {"UA26", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x24}},
        {"UA27", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UA28", STATUS_SUCCESS, 0, 0, {0}},
        {"UA29", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 1, {0x42}},
        {"UA31", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x09}},
        {"UA32", STATUS_SUCCESS, 0, 0, {0}},
        {"UA33", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UA34", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"UA35", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x42, 0x41}},
        {"UA36", STATUS_SUCCESS, 0, 0, {0}},
        {"UA37", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"UA38", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UA39", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UB00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UB01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UB02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UB03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x7B}},
        {"UB04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x53}},
        {"UB05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x7B}},
        {"UB06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x85, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UB07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x11, 0x24, 0x15, 0xF2, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UB08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0D, 0x0C}},
        {"UB09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UB10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UB11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UB12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x23, 0x01}},
        {"UB13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xAD, 0xDE, 0x01}},
        {"UB14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0C}},
        {"UB15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 3, {0x01, 0x02, 0x03}},
        {"UB16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UB17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UB18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 3, {0x21, 0x4C, 0x03}},
        {"UB19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01, 0x02, 0x03}},
        {"UB20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x06}},
        {"UB21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x04}},
        {"UB22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x04}},
        {"UB23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UB24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, {0x78, 0x79, 0x7A}},
        {"UB25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 1, {0}},
        {"UB26", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 1, {0}},
        {"UC00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFD}},
        {"UC01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x10, 0x02}},
        {"UC02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UC03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UC04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x78, 0x56}},
        {"UC05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UC06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UC07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UC21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UC22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UC23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x20, 0x08}},
        {"UC08", STATUS_SUCCESS, 0, 0, {0}},
        {"UC09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"UC10", STATUS_SUCCESS, 0, 0, {0}},
        {"UC11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x55}},
        {"UC12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x57, 0x48, 0x59, 0x3F}},
        {"UC13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x41, 0x42}},
        {"UC14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x41, 0x42}},
        {"UC15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x21, 0x43}},
        {"UC16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x77}},
        {"UC17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x77}},
        {"UC18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x23, 0x01}},
        {"UC19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x78, 0x79}},
        {"UC20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x78, 0x79}},
        {"UD00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x22}},
        {"UD01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x12}},
        {"UD02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"UD03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UD04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x74, 0x68, 0x69, 0x73}},
        {"UD05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UD06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"UD07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFE}},
        {"UD08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x77}},
        {"UD09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x78, 0x79}},
        {"UD10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x77}},
        {"UD11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFE}},
        {"UD12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0xCA, 0x41}},
        {"UD13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0xCA, 0x42}},
        {"UD14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UD15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x61, 0x62, 0x63, 0x64}},
        {"UD16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x61, 0x62, 0x63, 0x64}},
        {"UD17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x06}},
        {"UD18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x78, 0x79}},
        {"UD19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x78, 0x79}},
        {"UD20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x61, 0x62, 0x63, 0x64}},
        {"UD21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UD22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UD23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x99}},
        {"UD24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55}},
        {"UD25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x78, 0x79}},
        {"UE00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UE01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x12, 0x34}},
        {"UE02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x61, 0x62, 0x63, 0x64}},
        {"UE03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x61, 0x62}},
        {"UE04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x61, 0x62}},
        {"UE05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x61, 0x62, 0x63, 0x64}},
        {"UE06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, {0x58, 0x59}},
        {"UE07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x78, 0x79}},
        {"UE08", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UE09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x44}},
        {"UE10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFE}},
        {"UE11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFE}},
        {"UE12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x88}},
        {"UE13", STATUS_ACPI_INVALID_TARGETTYPE, 0, 0, {0}},
        {"UE14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UE15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UE19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UE20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x23, 0x01}},
        {"UE21", STATUS_SUCCESS, 0, 0, {0}},
        {"UF00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x23}},
        {"UF01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x37, 0x13}},
        {"UF02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"UF08", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UF09", STATUS_SUCCESS, 0, 0, {0}},
        {"UH00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"UH01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UH02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UH03", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UH04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"UH05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UH06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UH07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x05}},
        {"UH08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UH11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UH21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UH22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UH23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UH25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UL00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UL01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UL02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UL03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UL04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UL05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UM00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0C}},
        {"UM01", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UM02", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UM03", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"UM04", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"UM05", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"UM06", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"UM07", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"UN00", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN01", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN02", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x05}},
        {"UN04", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UN06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UN07", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN08", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN09", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"UN11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x10}},
        {"UN12", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN13", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UN15", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UN16", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UO00", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UO01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UO02", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UO03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UO04", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UO05", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"UO06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UQ00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x31, 0x20, 0x40, 0x80}},
        {"UQ04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x31, 0x05, 0x40, 0x80}},
        {"UQ05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x09, 0x03, 0x40, 0x80}},
        {"UQ06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0xD1, 0x03, 0x40, 0x80}},
        {"UQ08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x01, 0x20, 0x40, 0x80}},
        {"UQ12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x09, 0xA6, 0x40, 0x80}},
        {"UQ16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x09, 0xA6, 0x00, 0x80}},
        {"UQ17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x09, 0x61, 0x00, 0x80}},
        {"UQ20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 1, {0}},
        {"UQ21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 1, {0xA6}},
        {"UQ22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0xA6}},
        {"UQ24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 3, {0x61, 0x42, 0xA6}},
        {"UR00", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UR03", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"UR09", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UR12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UR13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x62}},
        {"UR14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x61}},
        {"UR18", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UR21", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"UR27", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"UT00", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"UT01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UT02", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"UT03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UT04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UT05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UV00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x06}},
        {"UV01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x75}},
        {"UV02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UV03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UV04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0C}},
        {"UV05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x75}},
        {"UV06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UV07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UV08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0D}},
        {"UV09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x75}},
        {"UV10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UV11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UV12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0B}},
        {"UV13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x75}},
        {"UV14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UV15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UV16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x66}},
        {"UV17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x1A}},
        {"UV18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x35}},
        {"UV19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UV20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UV21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x73}},
        {"UV22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UV23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x56, 0x9F}},
        {"UV24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x56, 0x4E, 0x32, 0x34}},
        {"UV25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 6, {0x5E, 0x56, 0x4E, 0x32, 0x35}},
        {"UW00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x30}},
        {"UW01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UW02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UW03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x31}},
        {"UW06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x32}},
        {"UW07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UW09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x33}},
        {"UW12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 10, {0x55, 0x57, 0x58, 0x32, 0x2E, 0x56, 0x30, 0x30, 0x32}},
        {"UW15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 16, {0x5C, 0x5F, 0x53, 0x42, 0x5F, 0x2E, 0x50, 0x43, 0x49, 0x30, 0x2E, 0x55, 0x57, 0x58, 0x30}},
        {"UW21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x56, 0x30, 0x31, 0x31}},
        {"UW24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 6, {0x5E, 0x55, 0x57, 0x58, 0x30}},
        {"UW33", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 11, {0x5E, 0x55, 0x57, 0x58, 0x32, 0x2E, 0x56, 0x30, 0x30, 0x32}},
        {"UX04", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"UX05", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"UX06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x30}},
        {"UX07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x31}},
        {"UX08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x32}},
        {"UX09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x33}},
        {"UX10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 11, {0x5E, 0x55, 0x57, 0x58, 0x32, 0x2E, 0x56, 0x30, 0x30, 0x32}},
        {"UX11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 16, {0x5C, 0x5F, 0x53, 0x42, 0x5F, 0x2E, 0x50, 0x43, 0x49, 0x30, 0x2E, 0x55, 0x57, 0x58, 0x30}},
        {"UX12", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"UX13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UX14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x30}},
        {"UX15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x55, 0x57, 0x58, 0x32}},
        {"UY00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x56, 0x59, 0x30, 0x30}},
        {"UY01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 5, {0x56, 0x59, 0x30, 0x30}},
        {"UY02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 6, {0x5E, 0x55, 0x59, 0x50, 0x31}},
        {"UY03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UY04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UY05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UY06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x63}},
        {"UY07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x09}},
        {"DY00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"DY02", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"DY03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"DY04", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"DY05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"DY06", STATUS_ACPI_INVALID_SUPERNAME, 0, 0, {0}},
        {"DY07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"DY08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"DY09", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"VZ00", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ02", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ06", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ08", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ09", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ11", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ12", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VZ14", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VZ15", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ24", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ28", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VZ30", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"VZ34", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"VZ35", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"VZ38", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"VZ39", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"VZ45", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"DW00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DW07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DW08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DW11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DW12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DW14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW26", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DW31", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"DW34", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW37", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW39", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW42", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW55", STATUS_INVALID_PARAMETER, 0, 0, {0}},
        {"DW59", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"DW61", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"DW62", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX35", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX40", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX44", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX47", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX49", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX52", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"DX54", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DX56", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DZ00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x40}},
        {"DZ01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x41}},
        {"DZ02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"DZ03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x43}},
        {"DZ04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DZ05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x45}},
        {"DZ08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x48}},
        {"DZ13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"DZ14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x54}},
        {"DZ15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DZ16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xCC}},
        {"DZ19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x59}},
        {"DZ20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x61}},
        {"DZ21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x23, 0x45}},
        {"DZ22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x63}},
        {"DZ23", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"DZ24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"DZ25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x65}},
        {"DZ27", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x67}},
        {"DZ28", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"EA00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02, 0x00, 0x08}},
        {"EA01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01, 0x00, 0x01}},
        {"EA02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"EA03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01, 0x08, 0x80}},
        {"EA10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"EA11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"EA12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x32, 0x42}},
        {"EA13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"EA15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x32, 0x67}},
        {"EA17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"EA18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x31, 0x41}},
        {"EA20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x31, 0x41}},
        {"EA22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x23}},
        {"EA32", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x43}},
        {"EA39", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x43}},
        {"EA40", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x63}},
        {"EA42", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x63}},
        {"EA43", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x41}},
        {"VI00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VI01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VI02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VI03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VI04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VI05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VI06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VP01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VP02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VP03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VP04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VP05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
    };
    static const METHOD_CASE Aslts[] = {
        {"T000", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"T001", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"T002", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"T003", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"T004", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"T005", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x77, 0x39, 0x05}},
        {"T006", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x77, 0x39, 0x05}},
        {"T007", STATUS_ACPI_INVALID_OPCODE, 0, 0, {0}},
        {"T008", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"T009", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"T010", STATUS_ACPI_FATAL, 0, 0, {0}},
        {"T011", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T012", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"T013", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0, 5}}
    };
    static const METHOD_CASE Tables[] = {
        {"ZBAD", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"ZUNK", STATUS_OBJECT_NAME_NOT_FOUND, 0, 0, {0}},
        {"ZINT", STATUS_ACPI_INVALID_OBJTYPE, 0, 0, {0}},
        {"ZBFR", STATUS_ACPI_INVALID_ARGTYPE, 0, 0, {0}},
        {"ZNVS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZREG", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {15}},
        {"ZNVS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {255, 255, 255, 255, 255, 255, 255, 255}},
        {"ZCHK", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZLDT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {15}},
        {"ZCHK", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {255, 255, 255, 255, 255, 255, 255, 255}},
        {"ZDYN", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x22, 0x43}}
    };
    static const METHOD_CASE Unloads[] = {
        {"ZULR", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZNVS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZULT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZCHK", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZDYN", STATUS_OBJECT_NAME_NOT_FOUND, 0, 0, {0}},
        {"ZULR", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"ZULT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}}
    };
    static const METHOD_CASE Controllers[] = {
        {"UBG0", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {6}},
        {"UBI0", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {6}}
    };
    static const METHOD_CASE Pci[] = {
        {"UP04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"UP10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x36, 0x1B, 0x0C}},
        {"UP11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UP12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x36, 0x1B, 0x05}},
        {"UP13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF}},
        {"UP14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF}},
        {"UP15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x36, 0x1B, 0x0C}},
        {"UP16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x36, 0x1B, 0x0C}},
        {"UP17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x36, 0x1B, 0x05}},
        {"UP18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x36, 0x1B, 0x05}},
        {"UP19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UP20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x5A}}
    };
    static const METHOD_CASE Partial[] = {
        {"UK00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {3}},
        {"UK01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}},
        {"UK02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}},
        {"UK03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UK04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UK05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}},
        {"UK06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}}
    };
    static const METHOD_CASE Fields[] = {
        {"UX00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x21}},
        {"UX01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x43}},
        {"UX02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x55}},
        {"UX03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x49}},
        {"UX04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x5A}},
        {"UX05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x5A}},
        {"UX06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xAA, 0x11}},
        {"UX07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xAA, 0xAA}},
        {"UX08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x6B, 0x13}},
        {"UX09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x6D, 0x01}},
        {"UX10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x7E, 0xA5}},
        {"UX11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0xA5}},
        {"UX12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x33, 0x42}},
        {"UX13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x43}},
        {"UX14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x60, 0x06}},
        {"UX15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x01}},
        {"UX16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 4, {0x03}},
        {"UX17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x25}},
        {"UX18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x4A}},
        {"UX19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12}},
        {"UX20", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x11, 0x22}},
        {"UX21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x55}},
        {"UX22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11}},
        {"UX23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88}},
        {"UX24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x34, 0x12, 255, 255, 255, 255, 255, 255}},
        {"UX25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xD4, 0xC3, 0xB2, 0xA1}},
        {"UX26", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x88, 0x77, 0x66, 0x55}},
        {"UX27", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xD4, 0xC3}},
        {"XF01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x2D}},
        {"XV01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x07}},
        {"XV06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0x0F}},
        {"XV08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0x03}},
        {"XV11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x43, 0x5A}},
        {"XV12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x5A, 0x5A}},
        {"XV13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x63, 0x5A}},
        {"XV14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0xBC, 0x5A}}
    };
    /* Windows 11 departs from the ACPI specification in these methods and LiberNT follows the specification. */
    static const METHOD_CASE Specified[] = {
        {"DW08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW37", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW39", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DW55", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"DW59", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"DW61", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"DW62", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX40", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX44", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX47", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX49", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DX56", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"DY02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"DY04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"DY06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"DY09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"DZ24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"LCBE", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x79}},
        {"LCKS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 14, {0x86, 0x09, 0, 0x01, 0x79, 0x02, 0, 0, 0, 0x04, 0, 0, 0x79}},
        {"LCRT", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 8, {0x22, 0x08, 0, 0x22, 0x04, 0, 0x79}},
        {"LCSB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 8, "abAB CD"},
        {"LIMP", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x11}},
        {"LMBF", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"LMBU", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LMHX", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"LMSR", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"LMTB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"LRES", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"LRVS", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x22, 0x12, 0x26, 0x20}},
        {"TALL", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TARG", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TBAD", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TDST", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"TOOB", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 2, "a"},
        {"TSIZ", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"TWID", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, "ab"},
        {"TZER", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 1, ""},
        {"UA05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 8, "aBcd123"},
        {"UA22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UB22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UC08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x42}},
        {"UC10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x57, 0x48, 0x59, 0x3F}},
        {"UE03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x33}},
        {"UE04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x33}},
        {"UE21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x23, 0x01}},
        {"UF08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 7, "String"},
        {"UF09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x57, 0x48, 0x59, 0x3F}},
        {"UH23", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UH24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UH25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UK00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x1F}},
        {"UK03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UK04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UM01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0C}},
        {"UM02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UM03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, "DSDT"},
        {"UM04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"UM05", STATUS_OBJECT_NAME_NOT_FOUND, 0, 0, {0}},
        {"UM06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, "SSDT"},
        {"UM07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, "FACS"},
        {"UN00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UN01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0A}},
        {"UN02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x05}},
        {"UN04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UN07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UN08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UN09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UN12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x03}},
        {"UN13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x04}},
        {"UN15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"UN16", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x09}},
        {"UO00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UO02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"UO04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UO05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x08}},
        {"UR00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UR03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UR09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UR18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UR21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UR27", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UT00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UT02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0E}},
        {"UV22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UV24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x63}},
        {"UV25", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xAA}},
        {"UW00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x41}},
        {"UW01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UW02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"UW03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 4, "foo"},
        {"UW06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 15, "\\_SB.PCI0.UWX2"},
        {"UW07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x06}},
        {"UW09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x61, 0x62}},
        {"UW12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x65}},
        {"UW15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x41}},
        {"UW21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x72}},
        {"UW24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x41}},
        {"UW33", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x65}},
        {"UX12", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"UX14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x41}},
        {"UX15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 15, "\\_SB.PCI0.UWX2"},
        {"UY00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x54}},
        {"UY02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x63}},
        {"VM10", STATUS_ACPI_INVALID_MUTEX_LEVEL, 0, 0, {0}},
        {"VM11", STATUS_ACPI_INVALID_MUTEX_LEVEL, 0, 0, {0}},
        {"VM13", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x44}},
        {"VM14", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x55}},
        {"VM17", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VM18", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VM19", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VM20", STATUS_ACPI_MUTEX_NOT_OWNED, 0, 0, {0}},
        {"VM21", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"VM22", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x12}},
        {"VZ00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"VZ02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"VZ06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VZ08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VZ09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VZ11", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"VZ15", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VZ24", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VZ30", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VZ35", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"VZ38", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {"XW04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XW08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XY00", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"XY02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"XY03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x02}},
        {"XY04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_BUFFER, 2, {0x61}},
        {"XY05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XY06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x0B}},
        {"XY07", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"XY10", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_STRING, 3, "aa"},
        {"ZUNK", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"VP01", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VP02", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VP03", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VP04", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
        {"VP05", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x01}},
    };
    static const METHOD_CASE SpecifiedFields[] = {
        {"UX09", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0x2D}},
        {"XV06", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0x01}},
        {"XV08", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0xFF, 0x7F}}
    };
    static const METHOD_CASE SpecifiedAslts[] = {
        {"T001", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T002", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T003", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T007", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T008", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T009", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}},
        {"T010", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {2}},
        {"T012", STATUS_SUCCESS, ACPI_METHOD_ARGUMENT_INTEGER, 8, {0}}
    };
    const METHOD_CASE *Cases, *Case, *Differences = Specified;
    ACPI_EVAL_INPUT_BUFFER_EX Input = {0};
    ULONG Buffer[16];
    BOOLEAN Specification = *(volatile ULONG *)(KI_USER_SHARED_DATA + PAGE_SIZE - sizeof(ULONG)) == 0x8eac705;
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    PACPI_METHOD_ARGUMENT Arg = Output->Argument;
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG I, Size, Count, DifferenceCount = RTL_NUMBER_OF(Specified);

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    RtlCopyMemory(Input.MethodName, "LBTS", 5);
    RtlZeroMemory(Buffer, sizeof(Buffer));
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &Input, sizeof(Input), Buffer, sizeof(Buffer), &Information);
    if (skip(Status == STATUS_SUCCESS && Information >= FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument[0].Data) + sizeof("LiberNT AML test") &&
             Arg->Type == ACPI_METHOD_ARGUMENT_STRING && Arg->DataLength == sizeof("LiberNT AML test"), "AML test SSDT absent\n"))
        return 0;
    if (!memcmp(Arg->Data, "LiberNT BUS test", sizeof("LiberNT BUS test")))
    {
        Cases = Controllers;
        Count = RTL_NUMBER_OF(Controllers);
    }
    else if (!memcmp(Arg->Data, "LiberNT PCI test", sizeof("LiberNT PCI test")))
    {
        Cases = Pci;
        Count = RTL_NUMBER_OF(Pci);
    }
    else if (!memcmp(Arg->Data, "LiberNT MOD test", sizeof("LiberNT MOD test")))
    {
        Cases = Partial;
        Count = RTL_NUMBER_OF(Partial);
    }
    else if (!memcmp(Arg->Data, "LiberNT FLD test", sizeof("LiberNT FLD test")))
    {
        Cases = Fields;
        Differences = SpecifiedFields;
        DifferenceCount = RTL_NUMBER_OF(SpecifiedFields);
        Count = RTL_NUMBER_OF(Fields);
    }
    else if (!memcmp(Arg->Data, "LiberNT DDU test", sizeof("LiberNT DDU test")))
    {
        Cases = Unloads;
        Count = RTL_NUMBER_OF(Unloads);
    }
    else if (!memcmp(Arg->Data, "LiberNT DDB test", sizeof("LiberNT DDB test")))
    {
        Cases = Tables;
        Count = RTL_NUMBER_OF(Tables);
    }
    else if (!memcmp(Arg->Data, "LiberNT ASL test", sizeof("LiberNT ASL test")))
    {
        Cases = Aslts;
        Differences = SpecifiedAslts;
        DifferenceCount = RTL_NUMBER_OF(SpecifiedAslts);
        Count = RTL_NUMBER_OF(Aslts);
    }
    else
    {
        if (skip(!memcmp(Arg->Data, "LiberNT AML test", sizeof("LiberNT AML test")), "Unknown AML test SSDT\n"))
            return 0;
        Cases = Conversions;
        Count = RTL_NUMBER_OF(Conversions);
    }

    for (I = 0; I < Count; ++I)
    {
        Case = &Cases[I];
        if (Specification && !memcmp(Case->Name, "UM07", sizeof(Case->Name)) &&
            skip(HasFirmwareControl(), "the firmware has no FACS\n"))
            continue;
        for (Size = 0; Specification && Size < DifferenceCount; ++Size)
        {
            if (!memcmp(Differences[Size].Name, Case->Name, sizeof(Case->Name)))
            {
                Case = &Differences[Size];
                break;
            }
        }
        RtlCopyMemory(Input.MethodName, Case->Name, sizeof(Case->Name));
        RtlZeroMemory(Buffer, sizeof(Buffer));
        Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &Input, sizeof(Input), Buffer, sizeof(Buffer), &Information);
        ok(Status == Case->Status, "%s status %lx expected %lx\n", Case->Name, Status, Case->Status);
        if (!NT_SUCCESS(Case->Status))
        {
            ok(!Information, "%s returned %Iu bytes on failure\n", Case->Name, Information);
            continue;
        }
        if (!Case->Length)
        {
            ok(!Information, "%s returned %Iu bytes for an object reference\n", Case->Name, Information);
            continue;
        }
        Size = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + ACPI_METHOD_ARGUMENT_LENGTH(Case->Length);
        ok(Information == Size && Output->Length == Size && Output->Count == 1 &&
           Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE, "%s invalid output, %Iu bytes\n", Case->Name, Information);
        ok(Arg->Type == Case->Type && Arg->DataLength == Case->Length &&
           !memcmp(Arg->Data, Case->Data, Case->Length), "%s type %u length %u or data mismatch\n",
           Case->Name, Arg->Type, Arg->DataLength);
    }
    return Cases == Controllers ? 2 : Cases == Conversions;
}

static NTSTATUS
WaitMethod(PCSTR Method, ULONGLONG Expected)
{
    ACPI_EVAL_INPUT_BUFFER_EX Input = {0};
    ULONG Buffer[16] = {0};
    PACPI_EVAL_OUTPUT_BUFFER Output = (PVOID)Buffer;
    PACPI_METHOD_ARGUMENT Arg = Output->Argument;
    ULONG_PTR Information;
    NTSTATUS Status;

    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    RtlCopyMemory(Input.MethodName, Method, 5);
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &Input, sizeof(Input), Buffer, sizeof(Buffer), &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information != FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + ACPI_METHOD_ARGUMENT_LENGTH(sizeof(Expected)) ||
        Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || Output->Length != Information || Output->Count != 1 ||
        Arg->Type != ACPI_METHOD_ARGUMENT_INTEGER || Arg->DataLength != sizeof(Expected) ||
        memcmp(Arg->Data, &Expected, sizeof(Expected)))
        return STATUS_DATA_ERROR;
    return STATUS_SUCCESS;
}

static VOID NTAPI
WaitResponder(PVOID Parameter)
{
    PNTSTATUS Status = Parameter;
    *Status = WaitMethod("XSRV", 2);
    if (*Status != STATUS_SUCCESS)
        WaitMethod("XABT", 0);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID
TestAmlWait(VOID)
{
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Thread;
    NTSTATUS Status, Reply = STATUS_UNSUCCESSFUL;

    Status = WaitMethod("XINI", 0);
    ok(Status == STATUS_SUCCESS, "XINI returned %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = PsCreateSystemThread(&Thread, SYNCHRONIZE, &Attributes, NULL, NULL, WaitResponder, &Reply);
    ok(Status == STATUS_SUCCESS, "Cannot start AML responder %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = WaitMethod("XCLT", 2);
    if (Status != STATUS_SUCCESS)
        WaitMethod("XABT", 0);
    ZwWaitForSingleObject(Thread, FALSE, NULL);
    ZwClose(Thread);
    ok(Status == STATUS_SUCCESS, "XCLT returned %lx\n", Status);
    ok(Reply == STATUS_SUCCESS, "XSRV returned %lx\n", Reply);
}

static NTSTATUS NTAPI
GpioTransfer(PVOID Context, BOOLEAN Write, const UCHAR *Data, ULONG Size, ULONG Index, ULONG Count, PULONG64 Value)
{
    PULONG Calls = Context;

    if (Size < 25 || Data[0] != 0x8c || Data[4] != 1 || Data[23] != 0x10 || Data[24] || Index || Count != 1)
        return STATUS_INVALID_PARAMETER;
    if (Write)
    {
        if (*Calls || *Value != 1)
            return STATUS_DATA_ERROR;
    }
    else
    {
        if (*Calls != 1)
            return STATUS_DATA_ERROR;
        *Value = 1;
    }
    ++*Calls;
    return STATUS_SUCCESS;
}

static NTSTATUS
QueryGpioInterface(PACPI_GPIO_REGION_INTERFACE Gpio, USHORT Version, USHORT Size)
{
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &Io);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_ACPI_GPIO_REGION_INTERFACE;
    Stack->Parameters.QueryInterface.Version = Version;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Gpio;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Io.Status;
    }
    return Status;
}

static VOID
TestGpioController(VOID)
{
    static const USHORT Pins[] = {0x19, 0x23, 0x1234};
    static const USHORT Flags[] = {1, 2, 3};
    ACPI_GPIO_REGION_INTERFACE Gpio = {0};
    PACPI_GPIO_EVENT Events = NULL, Event;
    NTSTATUS Status;
    ULONG I, Calls = 0;

    Status = QueryGpioInterface(&Gpio, 1, ACPI_GPIO_REGION_INTERFACE_V1_SIZE);
    ok(Status == STATUS_SUCCESS, "GPIO v1 query returned %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    ok(Gpio.Version == 1 && Gpio.Size == ACPI_GPIO_REGION_INTERFACE_V1_SIZE, "GPIO v1 layout changed\n");
    ok(Gpio.Connect && Gpio.Disconnect && !Gpio.QueryEvents && !Gpio.DispatchEvent, "GPIO v1 callbacks\n");
    Gpio.InterfaceDereference(Gpio.Context);
    RtlZeroMemory(&Gpio, sizeof(Gpio));
    Status = QueryGpioInterface(&Gpio, 2, ACPI_GPIO_REGION_INTERFACE_V1_SIZE);
    ok(Status == STATUS_NOT_SUPPORTED, "Short GPIO v2 query returned %lx\n", Status);
    if (NT_SUCCESS(Status))
        Gpio.InterfaceDereference(Gpio.Context);
    Status = QueryGpioInterface(&Gpio, 2, sizeof(Gpio));
    ok(Status == STATUS_SUCCESS, "GPIO v2 query returned %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    ok(Gpio.Version == 2 && Gpio.Size == sizeof(Gpio), "GPIO v2 layout\n");
    ok(Gpio.Connect && Gpio.Disconnect && Gpio.QueryEvents && Gpio.DispatchEvent, "GPIO v2 callbacks\n");
    if (!Gpio.Connect || !Gpio.Disconnect || !Gpio.QueryEvents || !Gpio.DispatchEvent)
        goto Exit;
    Status = Gpio.Connect(Gpio.Context, GpioTransfer, &Calls);
    ok(Status == STATUS_SUCCESS, "GPIO connect returned %lx\n", Status);
    if (Status != STATUS_SUCCESS)
        goto Exit;
    ok(WaitMethod("GREG", 1) == STATUS_SUCCESS, "GPIO region offline\n");
    ok(WaitMethod("GCNT", 1) == STATUS_SUCCESS, "GPIO connect count\n");
    Status = Gpio.QueryEvents(Gpio.Context, 65536, &Events);
    ok(Status == STATUS_SUCCESS, "GPIO _AEI query returned %lx\n", Status);
    for (I = 0; Events; ++I)
    {
        Event = Events;
        Events = Event->Next;
        ok(I < RTL_NUMBER_OF(Pins) && Event->Pin == Pins[I] && (Event->InterruptFlags & 7) == Flags[I],
           "GPIO event %lu pin %x flags %x\n", I, Event->Pin, Event->InterruptFlags);
        ok(Event->DebounceTimeout == (I ? 0 : 25), "GPIO debounce %u\n", Event->DebounceTimeout);
        Status = Gpio.DispatchEvent(Gpio.Context, Event->Pin, Event->InterruptFlags & 1);
        ok(Status == STATUS_SUCCESS, "GPIO %x dispatch returned %lx\n", Event->Pin, Status);
        ExFreePoolWithTag(Event, ACPI_GPIO_EVENT_TAG);
    }
    ok(I == RTL_NUMBER_OF(Pins), "Got %lu GPIO events\n", I);
    ok(Calls == 2, "Got %lu GPIO transfers\n", Calls);
    ok(WaitMethod("GEVT", 1) == STATUS_SUCCESS, "GPIO _E19 count\n");
    ok(WaitMethod("GLVL", 1) == STATUS_SUCCESS, "GPIO _L23 data\n");
    ok(WaitMethod("GPIN", 0x1234) == STATUS_SUCCESS, "GPIO _EVT pin\n");
    Gpio.Disconnect(Gpio.Context);
    ok(WaitMethod("GREG", 0) == STATUS_SUCCESS, "GPIO region still online\n");
    ok(WaitMethod("GCNT", 2) == STATUS_SUCCESS, "GPIO disconnect count\n");
    Status = Gpio.DispatchEvent(Gpio.Context, Pins[0], TRUE);
    ok(Status == STATUS_NO_SUCH_DEVICE && Calls == 2, "GPIO dispatch after disconnect returned %lx\n", Status);
Exit:
    Gpio.InterfaceDereference(Gpio.Context);
}

NTKERNELAPI NTSTATUS NTAPI IoCreateDriver(PUNICODE_STRING Name, PDRIVER_INITIALIZE Initialize);
NTKERNELAPI VOID NTAPI IoDeleteDriver(PDRIVER_OBJECT Driver);

typedef struct
{
    PDEVICE_OBJECT Lower;
    IO_REMOVE_LOCK RemoveLock;
    LONG Opens, Transfers, Closes;
} TEST_I2C_CONTROLLER, *PTEST_I2C_CONTROLLER;

static PDEVICE_OBJECT TestController;

static NTSTATUS
TestI2cSequence(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PSPB_TRANSFER_LIST List = Irp->AssociatedIrp.SystemBuffer;
    ULONG Length = Stack->Parameters.DeviceIoControl.InputBufferLength;
    PSPB_TRANSFER_LIST_ENTRY Out, In;
    PUCHAR Data;

    if (!List || Length < sizeof(*List) || List->Size != sizeof(*List) || List->Reserved ||
        (List->TransferCount != 1 && List->TransferCount != 2) ||
        Length != sizeof(*List) + (List->TransferCount - 1) * sizeof(*Out))
        return STATUS_INVALID_PARAMETER;
    Out = &List->Transfers[0];
    if (Out->Direction != SpbTransferDirectionToDevice || Out->Buffer.Format != SpbTransferBufferFormatSimple ||
        Out->DelayInUs || !Out->Buffer.Simple.Buffer)
        return STATUS_INVALID_PARAMETER;
    Data = Out->Buffer.Simple.Buffer;
    if (List->TransferCount == 1)
    {
        if (Out->Buffer.Simple.BufferCb != 2 || Data[0] != 0x10 || Data[1] != 0x5a)
            return STATUS_DATA_ERROR;
        Irp->IoStatus.Information = 2;
    }
    else
    {
        In = &List->Transfers[1];
        if (Out->Buffer.Simple.BufferCb != 1 || Data[0] != 0x11 || In->Direction != SpbTransferDirectionFromDevice ||
            In->Buffer.Format != SpbTransferBufferFormatSimple || In->DelayInUs || In->Buffer.Simple.BufferCb != 2 ||
            !In->Buffer.Simple.Buffer)
            return STATUS_DATA_ERROR;
        Data = In->Buffer.Simple.Buffer;
        Data[0] = 0x34;
        Data[1] = 0x12;
        Irp->IoStatus.Information = 3;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
TestI2cDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PTEST_I2C_CONTROLLER Controller = Device->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT File = Stack->FileObject;
    NTSTATUS Status = IoAcquireRemoveLock(&Controller->RemoveLock, Irp);

    if (NT_SUCCESS(Status))
    {
        if (Stack->MajorFunction == IRP_MJ_CREATE && Irp->RequestorMode == KernelMode && File &&
            File->FileName.Length == RESOURCE_HUB_CONNECTION_FILE_SIZE && File->FileName.Buffer[0] == L'\\')
        {
            File->FsContext = Controller;
            InterlockedIncrement(&Controller->Opens);
            Irp->IoStatus.Information = FILE_OPENED;
        }
        else if (File && File->FsContext == Controller && Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
                 Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_SPB_EXECUTE_SEQUENCE && Irp->RequestorMode == KernelMode)
        {
            Irp->IoStatus.Information = 0;
            Status = TestI2cSequence(Irp, Stack);
            if (NT_SUCCESS(Status))
                InterlockedIncrement(&Controller->Transfers);
        }
        else if (File && File->FsContext == Controller &&
                 (Stack->MajorFunction == IRP_MJ_CLOSE || Stack->MajorFunction == IRP_MJ_CLEANUP))
        {
            if (Stack->MajorFunction == IRP_MJ_CLOSE)
            {
                File->FsContext = NULL;
                InterlockedIncrement(&Controller->Closes);
            }
            Irp->IoStatus.Information = 0;
        }
        else
        {
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Controller->Lower, Irp);
            IoReleaseRemoveLock(&Controller->RemoveLock, Irp);
            return Status;
        }
        IoReleaseRemoveLock(&Controller->RemoveLock, Irp);
    }
    else
        Irp->IoStatus.Information = 0;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI
TestI2cInitialize(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath)
{
    PTEST_I2C_CONTROLLER Controller;
    PDEVICE_OBJECT Device;
    NTSTATUS Status;
    ULONG I;

    UNREFERENCED_PARAMETER(RegistryPath);
    for (I = 0; I <= IRP_MJ_MAXIMUM_FUNCTION; ++I)
        Driver->MajorFunction[I] = TestI2cDispatch;
    Status = IoCreateDevice(Driver, sizeof(*Controller), NULL, FILE_DEVICE_CONTROLLER, 0, FALSE, &Device);
    if (!NT_SUCCESS(Status))
        return Status;
    Controller = Device->DeviceExtension;
    IoInitializeRemoveLock(&Controller->RemoveLock, 'ibmA', 0, 0);
    Status = IoAttachDeviceToDeviceStackSafe(Device, Target, &Controller->Lower);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(Device);
        return Status;
    }
    Device->Flags |= Controller->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    Device->Flags &= ~DO_DEVICE_INITIALIZING;
    TestController = Device;
    return STATUS_SUCCESS;
}

static VOID
TestSerialController(VOID)
{
    PTEST_I2C_CONTROLLER Controller;
    UNICODE_STRING Path = {0};
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT Top;
    PWCHAR Paths = NULL;
    NTSTATUS Status;
    BOOLEAN Present;

    Top = IoGetAttachedDeviceReference(Target);
    Present = Top == Target;
    ObDereferenceObject(Top);
    ok(Present, "Another device is attached to the test I2C controller\n");
    if (!Present)
        return;
    Status = IoCreateDriver(NULL, TestI2cInitialize);
    ok(Status == STATUS_SUCCESS, "I2C test driver returned %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Driver = TestController->DriverObject;
    Controller = TestController->DeviceExtension;
    Status = IoAcquireRemoveLock(&Controller->RemoveLock, &Path);
    ok(Status == STATUS_SUCCESS, "I2C controller lock returned %lx\n", Status);
    if (!NT_SUCCESS(Status))
        goto Detach;
    Status = IoRegisterDeviceInterface(Target, &GUID_DEVINTERFACE_RESOURCE_HUB_CONTROLLER, NULL, &Path);
    ok(NT_SUCCESS(Status), "I2C controller registration returned %lx\n", Status);
    if (!NT_SUCCESS(Status))
        goto Remove;
    Status = IoSetDeviceInterfaceState(&Path, TRUE);
    ok(NT_SUCCESS(Status), "I2C controller enable returned %lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Status = IoGetDeviceInterfaces(&GUID_DEVINTERFACE_RESOURCE_HUB_CONTROLLER, Target, 0, &Paths);
        Present = NT_SUCCESS(Status) && Paths && *Paths;
        ok(Present, "I2C controller unavailable, status %lx\n", Status);
        if (Paths)
            ExFreePool(Paths);
        if (Present)
        {
            Status = WaitMethod("ISYN", 1);
            ok(Status == STATUS_SUCCESS, "I2C _REG connect returned %lx\n", Status);
            ok(WaitMethod("ICNT", 1) == STATUS_SUCCESS, "I2C registration count\n");
            Status = WaitMethod("IRDW", 0x12340000);
            ok(Status == STATUS_SUCCESS, "I2C read returned %lx\n", Status);
            Status = WaitMethod("IWRT", 0x5a0100);
            ok(Status == STATUS_SUCCESS, "I2C write returned %lx\n", Status);
        }
        Status = IoSetDeviceInterfaceState(&Path, FALSE);
        ok(NT_SUCCESS(Status), "I2C controller disable returned %lx\n", Status);
        if (NT_SUCCESS(Status) && Present)
        {
            Status = WaitMethod("ISYN", 0);
            ok(Status == STATUS_SUCCESS, "I2C _REG disconnect returned %lx\n", Status);
            ok(WaitMethod("ICNT", 2) == STATUS_SUCCESS, "I2C disconnect count\n");
            ok(WaitMethod("IRDW", 0) == STATUS_ACPI_INVALID_DATA, "I2C read after disconnect\n");
        }
    }
    RtlFreeUnicodeString(&Path);
Remove:
    IoReleaseRemoveLockAndWait(&Controller->RemoveLock, &Path);
    ok(Controller->Opens == 2, "I2C opens %ld\n", Controller->Opens);
    ok(Controller->Transfers == 2, "I2C transfers %ld\n", Controller->Transfers);
    ok(Controller->Closes == 2, "I2C closes %ld\n", Controller->Closes);
Detach:
    IoDetachDevice(Controller->Lower);
    IoDeleteDevice(TestController);
    TestController = NULL;
    IoDeleteDriver(Driver);
}

static VOID
TestControllers(VOID)
{
    PDEVICE_OBJECT Saved = Target;

    if (skip(PrivateBus, "LiberNT controller interfaces unavailable\n"))
        return;
    Target = FindDevice("LBR0011");
    ok(Target != NULL, "GPIO controller missing\n");
    if (Target)
    {
        TestGpioController();
        ObDereferenceObject(Target);
    }
    Target = FindDevice("LBR0012");
    ok(Target != NULL, "I2C controller missing\n");
    if (Target)
    {
        TestSerialController();
        ObDereferenceObject(Target);
    }
    Target = Saved;
}

/* A PCI bridge can have a long subtree under its namespace node */
#define PCI_CHILDREN_LENGTH 0x10000

START_TEST(IoAcpiIoctl)
{
    UCHAR Buffer[1024], Second[1024];
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER Children = (PVOID)Buffer;
    PACPI_EVAL_OUTPUT_BUFFER Result = (PVOID)Buffer, Large;
    ACPI_EVAL_INPUT_BUFFER_EX InputEx;
    PACPI_ENUM_CHILD Child;
    ULONG_PTR Information, Full;
    CHAR Self[128], Path[256];
    PWSTR List = NULL;
    ULONG Index, Count, Round, Address;
    NTSTATUS Status;
    size_t Length;
    UNICODE_STRING AcpiName = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT AcpiDriver;
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER PciChildren;

    Status = ObReferenceObjectByName(&AcpiName, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL,
                                     (PVOID *)&AcpiDriver);
    if (skip(NT_SUCCESS(Status), "ACPI driver not loaded: status=%lx\n", Status))
        return;
    ObDereferenceObject(AcpiDriver);

    Status = IoGetDeviceInterfaces(&GUID_DEVICE_PROCESSOR, NULL, 0, &List);
    ok(NT_SUCCESS(Status) && List != NULL && List[0] != UNICODE_NULL, "no processor device interface: status=%lx\n", Status);
    if (NT_SUCCESS(Status) && List != NULL)
        ExFreePool(List);

    Target = FindPciDevice(&Address);
    PciChildren = ExAllocatePoolUninitialized(NonPagedPoolNx, PCI_CHILDREN_LENGTH, 'cAmK');
    ok(PciChildren != NULL, "no memory for the children of a PCI function\n");
    if (!skip(Target != NULL, "no PCI function with an ACPI namespace node\n") && PciChildren != NULL)
    {
        TestComplexHeader();
        TestPciLocation(Address);

        RtlFillMemory(PciChildren, PCI_CHILDREN_LENGTH, 0xEE);
        Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                           sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), PciChildren, PCI_CHILDREN_LENGTH, &Information);
        ok(Status == STATUS_SUCCESS, "PCI enumerate: status=%lx address=%lx\n", Status, Address);
        if (NT_SUCCESS(Status))
        {
            Child = PciChildren->Children;
            ok(PciChildren->Signature == ACPI_ENUM_CHILDREN_OUTPUT_BUFFER_SIGNATURE, "PCI enumerate: signature=%lx\n",
               PciChildren->Signature);
            ok(PciChildren->NumberOfChildren >= 1, "PCI enumerate: count=%lu\n", PciChildren->NumberOfChildren);
            ok(Child->NameLength >= 2 && Child->NameLength < 128 && Child->Name[0] == '\\',
               "PCI entry 0: length=%lu\n", Child->NameLength);
            if (Child->NameLength >= 2 && Child->NameLength < 128 && Child->Name[Child->NameLength - 1] == ANSI_NULL)
            {
                RtlZeroMemory(&InputEx, sizeof(InputEx));
                InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
                RtlStringCbPrintfA(InputEx.MethodName, sizeof(InputEx.MethodName), "%s._ADR", Child->Name);
                RtlZeroMemory(Second, sizeof(Second));
                Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Second, sizeof(Second), &Information);
                ok(Status == STATUS_SUCCESS, "PCI entry 0 address: status=%lx name=%s\n", Status, Child->Name);
                if (NT_SUCCESS(Status))
                {
                    ok(((PACPI_EVAL_OUTPUT_BUFFER)Second)->Argument[0].Argument == Address,
                       "PCI entry 0 address: %lx, device %lx, name=%s\n",
                       ((PACPI_EVAL_OUTPUT_BUFFER)Second)->Argument[0].Argument, Address, Child->Name);
                }
            }
        }
    }
    if (Target != NULL)
        ObDereferenceObject(Target);
    if (PciChildren != NULL)
        ExFreePoolWithTag(PciChildren, 'cAmK');

    Target = FindDisplayStackTop(&Address);
    if (!skip(Target != NULL, "no display adapter stack on a PCI function\n"))
    {
        RtlZeroMemory(Buffer, sizeof(Buffer));
        Status = Evaluate('RDA_', Buffer, sizeof(Buffer), &Information);
        ok(Status == STATUS_SUCCESS, "display stack top _ADR: status=%lx address=%lx\n", Status, Address);
        if (NT_SUCCESS(Status))
        {
            ok(Result->Count == 1 && Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER &&
               Result->Argument[0].Argument == Address,
               "display stack top _ADR: count=%lu value=%lx address=%lx\n",
               Result->Count, Result->Argument[0].Argument, Address);
        }
        ObDereferenceObject(Target);
    }

    Target = FindDevice("ACPI0007");
    if (skip(Target != NULL, "no processor device\n"))
        return;

    RtlFillMemory(Buffer, sizeof(Buffer), 0xEE);
    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS, "enumerate: status=%lx\n", Status);
    Full = Information;
    Self[0] = ANSI_NULL;
    Count = 0;
    if (NT_SUCCESS(Status))
    {
        ok(Children->Signature == ACPI_ENUM_CHILDREN_OUTPUT_BUFFER_SIGNATURE, "enumerate: signature=%lx\n", Children->Signature);
        ok(Children->NumberOfChildren >= 1, "enumerate: count=%lu\n", Children->NumberOfChildren);
        Count = Children->NumberOfChildren;
        Child = Children->Children;
        Length = FIELD_OFFSET(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER, Children);
        for (Index = 0; Index < Count && Length + FIELD_OFFSET(ACPI_ENUM_CHILD, Name) <= Information; Index++)
        {
            ok(Child->NameLength >= 2 && Child->NameLength < 128, "entry %lu: length=%lu\n", Index, Child->NameLength);
            if (Child->NameLength < 2 || Child->NameLength >= 128)
                break;

            ok(Child->Name[Child->NameLength - 1] == ANSI_NULL, "entry %lu: name is not terminated\n", Index);
            ok(strlen(Child->Name) + 1 == Child->NameLength, "entry %lu: length %lu, text %s\n", Index, Child->NameLength, Child->Name);
            ok(Child->Name[0] == '\\', "entry %lu: name=%s\n", Index, Child->Name);
            ok(strstr(Child->Name, "_.") == NULL, "entry %lu: padded segment in %s\n", Index, Child->Name);
            if (Index == 0)
            {
                ok(Child->Flags == 1, "entry 0: flags=%lx name=%s\n", Child->Flags, Child->Name);
                RtlStringCbCopyA(Self, sizeof(Self), Child->Name);
            }
            else
            {
                ok(Child->Flags == 0 || Child->Flags == 1, "entry %lu: flags=%lx\n", Index, Child->Flags);
                ok(strncmp(Child->Name, Self, strlen(Self)) == 0 && Child->Name[strlen(Self)] == '.',
                   "entry %lu: %s is not below %s\n", Index, Child->Name, Self);
            }

            Length += FIELD_OFFSET(ACPI_ENUM_CHILD, Name) + Child->NameLength;
            Child = ACPI_ENUM_CHILD_NEXT(Child);
        }

        ok(Index == Count, "enumerate: walked %lu of %lu entries\n", Index, Count);
        ok(Length == Information, "enumerate: information=%Iu, entries end at %Iu\n", Information, Length);
    }

    RtlFillMemory(Second, sizeof(Second), 0xEE);
    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       FIELD_OFFSET(ACPI_ENUM_CHILDREN_INPUT_BUFFER, Name), Second, sizeof(Second), &Information);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH, "short input: status=%lx\n", Status);

    Status = Enumerate(0x12345678, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL, sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_INVALID_PARAMETER_1, "wrong signature: status=%lx\n", Status);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, 0, NULL, sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_ACPI_INVALID_DATA, "no flags: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY | ENUM_CHILDREN_MULTILEVEL, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, sizeof(Second), &Information);
    ok(Status == STATUS_ACPI_INVALID_DATA, "both depths: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY | 0x10, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, sizeof(Second), &Information);
    ok(Status == STATUS_SUCCESS && Information == Full, "unknown flag: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY | ENUM_CHILDREN_NAME_IS_FILTER,
                       "_UID", 0, Second, sizeof(Second), &Information);
    ok(Status == STATUS_SUCCESS, "filter: status=%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Children = (PVOID)Second;
        ok(Children->NumberOfChildren == 1, "filter: count=%lu information=%Iu\n", Children->NumberOfChildren, Information);
        Length = strlen(Children->Children[0].Name);
        ok(Children->Children[0].NameLength == Length + 1 && Length > 4 &&
           RtlCompareMemory(Children->Children[0].Name + Length - 4, "_UID", sizeof("_UID")) == sizeof("_UID"),
           "filter: length=%lu name=%.60s\n", Children->Children[0].NameLength, Children->Children[0].Name);
        ok(Children->Children[0].Flags == 0, "filter: flags=%lx\n", Children->Children[0].Flags);
        Children = (PVOID)Buffer;
    }

    if (Self[0] != ANSI_NULL)
    {
        Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, Self, 0, Second,
                           sizeof(Second), &Information);
        ok(Status == STATUS_OBJECT_NAME_INVALID, "own path %s: status=%lx information=%Iu\n", Self, Status, Information);
    }

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_MULTILEVEL, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, sizeof(Second), &Information);
    ok(Status == STATUS_SUCCESS, "multilevel: status=%lx\n", Status);
    ok(Information >= Full, "multilevel: information=%Iu, immediate %Iu\n", Information, Full);
    if (NT_SUCCESS(Status))
    {
        PACPI_ENUM_CHILD Other;
        ULONG Inner, Wrong = 0;
        BOOLEAN Parent;

        Children = (PVOID)Second;
        Child = Children->Children;
        for (Index = 0; Index < Children->NumberOfChildren; Index++)
        {
            Parent = FALSE;
            Other = Children->Children;
            Length = strlen(Child->Name);
            for (Inner = 0; Inner < Children->NumberOfChildren; Inner++)
            {
                if (strncmp(Other->Name, Child->Name, Length) == 0 && Other->Name[Length] == '.')
                    Parent = TRUE;
                Other = ACPI_ENUM_CHILD_NEXT(Other);
            }

            if (((Child->Flags & ACPI_OBJECT_HAS_CHILDREN) != 0) != Parent || (Child->Flags & ~ACPI_OBJECT_HAS_CHILDREN) != 0)
                Wrong++;
            Child = ACPI_ENUM_CHILD_NEXT(Child);
        }

        ok(Wrong == 0, "multilevel: %lu of %lu entries have a wrong children flag\n", Wrong, Children->NumberOfChildren);
        Children = (PVOID)Buffer;
    }

    RtlFillMemory(Second, sizeof(Second), 0xEE);
    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, sizeof(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER), &Information);
    ok(Status == STATUS_BUFFER_OVERFLOW, "small output: status=%lx\n", Status);
    ok(Information == sizeof(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER), "small output: information=%Iu\n", Information);
    ok(((PACPI_ENUM_CHILDREN_OUTPUT_BUFFER)Second)->Signature == ACPI_ENUM_CHILDREN_OUTPUT_BUFFER_SIGNATURE,
       "small output: signature=%lx\n", ((PACPI_ENUM_CHILDREN_OUTPUT_BUFFER)Second)->Signature);
    ok(((PACPI_ENUM_CHILDREN_OUTPUT_BUFFER)Second)->NumberOfChildren == Full, "small output: required=%lu, full size %Iu\n",
       ((PACPI_ENUM_CHILDREN_OUTPUT_BUFFER)Second)->NumberOfChildren, Full);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, (ULONG)Full, &Information);
    ok(Status == STATUS_SUCCESS && Information == Full, "exact output: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, (ULONG)Full - 1, &Information);
    ok(Status == STATUS_BUFFER_OVERFLOW, "one byte short: status=%lx\n", Status);
    ok(Information == sizeof(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER), "one byte short: information=%Iu\n", Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, sizeof(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER) - 1, &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "output below the fixed part: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, FIELD_OFFSET(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER, Children),
                       &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "output of the two counters: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), NULL, 0, &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "no output: status=%lx information=%Iu\n", Status, Information);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                       sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, 4, &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "tiny output: status=%lx\n", Status);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, "XXXX", 0, Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "missing child: status=%lx\n", Status);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, "_UID", 0, Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_SUCCESS, "existing child: status=%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Children = (PVOID)Second;
        Length = strlen(Children->Children[0].Name);
        ok(Children->NumberOfChildren == 1 && Children->Children[0].Flags == 0 && Length > 4 &&
           RtlCompareMemory(Children->Children[0].Name + Length - 4, "_UID", sizeof("_UID")) == sizeof("_UID"),
           "existing child: count=%lu flags=%lx name=%.60s information=%Iu\n", Children->NumberOfChildren,
           Children->Children[0].Flags, Children->Children[0].Name, Information);
        Children = (PVOID)Buffer;
    }

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, "AB.CD", 0, Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_OBJECT_NAME_INVALID, "dotted name: status=%lx\n", Status);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, "ABCDE", 0, Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_OBJECT_NAME_INVALID, "five character name: status=%lx\n", Status);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, "AB", 0, Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "two character name: status=%lx\n", Status);

    Status = Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, "\\_SB", 0, Second,
                       sizeof(Second), &Information);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "root path: status=%lx\n", Status);

    RtlFillMemory(Buffer, sizeof(Buffer), 0xEE);
    Status = Evaluate('DIU_', Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS, "_UID: status=%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(Result->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE, "_UID: signature=%lx\n", Result->Signature);
        ok(Result->Count == 1, "_UID: count=%lu\n", Result->Count);
        ok(Result->Length == Information, "_UID: length=%lu information=%Iu\n", Result->Length, Information);
        ok(Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER, "_UID: type=%u\n", Result->Argument[0].Type);
        ok(Result->Argument[0].DataLength == sizeof(ULONG), "_UID: data length=%u\n", Result->Argument[0].DataLength);
        ok(Information == 20, "_UID: information=%Iu\n", Information);
    }

    RtlFillMemory(Buffer, sizeof(Buffer), 0xEE);
    Status = Evaluate('DIH_', Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS, "_HID: status=%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(Result->Count == 1, "_HID: count=%lu\n", Result->Count);
        ok(Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_STRING, "_HID: type=%u\n", Result->Argument[0].Type);
        ok(Result->Argument[0].DataLength == strlen((PCSTR)Result->Argument[0].Data) + 1, "_HID: data length=%u text=%s\n",
           Result->Argument[0].DataLength, (PCSTR)Result->Argument[0].Data);
        ok(Result->Length == Information, "_HID: length=%lu information=%Iu\n", Result->Length, Information);
        ok(Information == FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) +
                          Result->Argument[0].DataLength,
           "_HID: information=%Iu data length=%u\n", Information, Result->Argument[0].DataLength);
    }

    Status = Evaluate('ZYX_', Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "missing method: status=%lx\n", Status);

    RtlFillMemory(Buffer, sizeof(Buffer), 0xEE);
    Status = Evaluate('DIH_', Buffer, sizeof(ACPI_EVAL_OUTPUT_BUFFER), &Information);
    ok(Status == STATUS_BUFFER_OVERFLOW, "_HID small output: status=%lx\n", Status);
    ok(Information == sizeof(ACPI_EVAL_OUTPUT_BUFFER), "_HID small output: information=%Iu\n", Information);
    if (Status == STATUS_BUFFER_OVERFLOW)
        ok(Result->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Result->Length > sizeof(ACPI_EVAL_OUTPUT_BUFFER),
           "_HID small output: signature=%lx length=%lu\n", Result->Signature, Result->Length);

    Status = Evaluate('DIH_', Buffer, 4, &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "_HID tiny output: status=%lx\n", Status);

    Status = Evaluate('DIH_', Buffer, sizeof(ACPI_EVAL_OUTPUT_BUFFER) - 1, &Information);
    ok(Status == STATUS_BUFFER_TOO_SMALL, "_HID output below the fixed part: status=%lx information=%Iu\n", Status, Information);

    Status = Evaluate('DIH_', Buffer, sizeof(ACPI_EVAL_OUTPUT_BUFFER) + 4, &Information);
    ok(Status == STATUS_BUFFER_OVERFLOW && Information == sizeof(ACPI_EVAL_OUTPUT_BUFFER),
       "_HID four bytes short: status=%lx information=%Iu\n", Status, Information);

    Status = Evaluate('DIU_', Buffer, sizeof(ACPI_EVAL_OUTPUT_BUFFER), &Information);
    ok(Status == STATUS_SUCCESS && Information == sizeof(ACPI_EVAL_OUTPUT_BUFFER), "_UID exact output: status=%lx information=%Iu\n",
       Status, Information);

    RtlZeroMemory(&InputEx, sizeof(InputEx));
    InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "_UID");
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS, "extended _UID: status=%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(Result->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && Result->Length == Information && Result->Count == 1,
           "extended _UID: signature=%lx length=%lu count=%lu information=%Iu\n", Result->Signature, Result->Length,
           Result->Count, Information);
        ok(Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER && Result->Argument[0].DataLength == sizeof(ULONGLONG) &&
           Information == 24,
           "extended _UID: type=%u data length=%u information=%Iu raw=%08lx %08lx %08lx\n", Result->Argument[0].Type,
           Result->Argument[0].DataLength, Information, ((PULONG)Buffer)[3], ((PULONG)Buffer)[4], ((PULONG)Buffer)[5]);
    }

    if (Self[0] != ANSI_NULL)
    {
        RtlStringCbPrintfA(Path, sizeof(Path), "%s._UID", Self);
        RtlZeroMemory(&InputEx, sizeof(InputEx));
        InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
        RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), Path);
        Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
        ok(Status == STATUS_SUCCESS && Information == 24, "extended full path %s: status=%lx information=%Iu\n", Path, Status,
           Information);
    }

    RtlZeroMemory(&InputEx, sizeof(InputEx));
    InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "XXXX._UID");
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "extended missing path: status=%lx\n", Status);

    RtlZeroMemory(&InputEx, sizeof(InputEx));
    InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    RtlFillMemory(InputEx.MethodName, sizeof(InputEx.MethodName), 'A');
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_OBJECT_NAME_INVALID, "extended unterminated name: status=%lx\n", Status);

    RtlZeroMemory(&InputEx, sizeof(InputEx));
    InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_NO_SUCH_DEVICE, "extended empty name: status=%lx information=%Iu\n", Status, Information);

    RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "_HID");
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_SUCCESS && Information == Result->Length && Result->Argument[0].Type == ACPI_METHOD_ARGUMENT_STRING,
       "extended _HID: status=%lx information=%Iu type=%u length=%u\n", Status, Information, Result->Argument[0].Type,
       Result->Argument[0].DataLength);

    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx) - 1, Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH, "extended short input: status=%lx\n", Status);

    RtlZeroMemory(&InputEx, sizeof(InputEx));
    InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "_UID");
    Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_INVALID_PARAMETER_1, "extended with the short signature: status=%lx\n", Status);

    InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
    Status = Send(IOCTL_ACPI_EVAL_METHOD, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_INVALID_PARAMETER_1, "short with the extended signature: status=%lx\n", Status);

    Status = Send(IOCTL_ACPI_EVAL_METHOD, &InputEx, sizeof(ULONG), Buffer, sizeof(Buffer), &Information);
    ok(Status == STATUS_INFO_LENGTH_MISMATCH, "four byte input: status=%lx\n", Status);

    Status = Evaluate('DIU_', NULL, 0, &Information);
    ok(Status == STATUS_SUCCESS && Information == 0, "_UID without output: status=%lx information=%Iu\n", Status, Information);

    if (Self[0] != ANSI_NULL)
    {
        RtlZeroMemory(&InputEx, sizeof(InputEx));
        InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
        RtlStringCbPrintfA(InputEx.MethodName, sizeof(InputEx.MethodName), "%s.XXXX", Self);
        Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "extended missing full path: status=%lx\n", Status);

        RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "\\_SB.XXXX._UID");
        Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
        ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "extended path of a missing device: status=%lx\n", Status);

        RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "\\_SB");
        Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Buffer, sizeof(Buffer), &Information);
        ok(Status == STATUS_OBJECT_PATH_INVALID, "extended path of the parent: status=%lx\n", Status);
    }

    for (Round = 0; Round < 500; Round++)
    {
        if (!NT_SUCCESS(Enumerate(ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE, ENUM_CHILDREN_IMMEDIATE_ONLY, NULL,
                                  sizeof(ACPI_ENUM_CHILDREN_INPUT_BUFFER), Second, sizeof(Second), &Information)) ||
            Information != Full ||
            !NT_SUCCESS(Evaluate('DIU_', Buffer, sizeof(Buffer), &Information)) ||
            Information != 20)
        {
            break;
        }
    }
    ok(Round == 500, "torture stopped at round %lu\n", Round);

    ObDereferenceObject(Target);

    Target = FindDevice(NULL);
    Large = ExAllocatePoolWithTag(NonPagedPool, 0x10000, 'tpcA');
    if (!skip(Target != NULL && Large != NULL, "no device with an interrupt routing package\n"))
    {
        switch (TestConversions())
        {
            case 1: TestAmlWait(); break;
            case 2: TestControllers(); break;
        }
        RtlZeroMemory(&InputEx, sizeof(InputEx));
        InputEx.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
        RtlStringCbCopyA(InputEx.MethodName, sizeof(InputEx.MethodName), "_PRT");
        Status = Send(IOCTL_ACPI_EVAL_METHOD_EX, &InputEx, sizeof(InputEx), Large, 0x10000, &Information);
        ok(Status == STATUS_SUCCESS, "routing: status=%lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            PACPI_METHOD_ARGUMENT Entry = Large->Argument;
            PACPI_METHOD_ARGUMENT Field = (PACPI_METHOD_ARGUMENT)Entry->Data;

            ok(Large->Count >= 1 && Large->Length == Information, "routing: count=%lu length=%lu information=%Iu\n",
               Large->Count, Large->Length, Information);
            ok(Entry->Type == ACPI_METHOD_ARGUMENT_PACKAGE, "routing entry: type=%u length=%u\n", Entry->Type, Entry->DataLength);
            ok(Field->Type == ACPI_METHOD_ARGUMENT_INTEGER && Field->DataLength == sizeof(ULONGLONG),
               "routing field: type=%u length=%u\n", Field->Type, Field->DataLength);
            Field = ACPI_METHOD_NEXT_ARGUMENT(Field);
            ok(Field->Type == ACPI_METHOD_ARGUMENT_INTEGER && Field->DataLength == sizeof(ULONGLONG),
               "routing second field: type=%u length=%u\n", Field->Type, Field->DataLength);
        }

        RtlFillMemory(Large, 0x10000, 0xEE);
        Status = Evaluate('TRP_', Large, 0x10000, &Information);
        ok(Status == STATUS_SUCCESS, "short routing: status=%lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            PACPI_METHOD_ARGUMENT Entry = Large->Argument;
            PACPI_METHOD_ARGUMENT Field = (PACPI_METHOD_ARGUMENT)Entry->Data;

            ok(Entry->Type == ACPI_METHOD_ARGUMENT_PACKAGE, "short routing entry: type=%u length=%u\n", Entry->Type,
               Entry->DataLength);
            ok(Field->Type == ACPI_METHOD_ARGUMENT_INTEGER && Field->DataLength == sizeof(ULONG),
               "short routing field: type=%u length=%u\n", Field->Type, Field->DataLength);
        }
    }

    if (Large != NULL)
        ExFreePoolWithTag(Large, 'tpcA');
    if (Target != NULL)
        ObDereferenceObject(Target);
}
