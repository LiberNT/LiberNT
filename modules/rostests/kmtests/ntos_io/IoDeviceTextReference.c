/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the PnP manager keeps of a device text that names a message of a driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <initguid.h>
#include <devpkey.h>
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

NTSYSAPI NTSTATUS NTAPI IoCreateDriver(_In_opt_ PUNICODE_STRING DriverName, _In_ PDRIVER_INITIALIZE InitializationFunction);
NTSYSAPI VOID NTAPI IoDeleteDriver(_In_ PDRIVER_OBJECT DriverObject);

#define SERVICES L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define ENUM_KEY L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\KMTEXT"

typedef struct _TEXT_DEVICE
{
    BOOLEAN IsChild;
    ULONG Index;
    PDEVICE_OBJECT Lower;
} TEXT_DEVICE, *PTEXT_DEVICE;

#define PCI_FILE L"@System32\\drivers\\pci.sys,#"
#define ETHERNET L"Ethernet Controller"
#define LOCATION L"PCI bus %1, device %2, function %3"
#define WHERE L"PCI bus 1, device 2, function 3"

static const struct
{
    PCWSTR Input, Stored, Resolved;
} Texts[] =
{
    { L"Plain text", NULL, NULL },
    { SERVICES L"pci,512", PCI_FILE L"512;" ETHERNET, ETHERNET },
    { SERVICES L"pci,65536", PCI_FILE L"65536;" LOCATION, LOCATION },
    { SERVICES L"pci,65536,1", PCI_FILE L"65536;" LOCATION L";(1)", L"PCI bus 1, device (null), function (null)" },
    { SERVICES L"pci,65536,1,2,3", PCI_FILE L"65536;" LOCATION L";(1,2,3)", WHERE },
    { SERVICES L"pci,65536,1,2,3,4,5", PCI_FILE L"65536;" LOCATION L";(1,2,3,4,5)", WHERE },
    { L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\SERVICES\\PCI,512", PCI_FILE L"512;" ETHERNET, ETHERNET },
    { L"\\Registry\\Machine\\System\\ControlSet001\\Services\\pci,512", PCI_FILE L"512;" ETHERNET, ETHERNET },
    { SERVICES L"NoSuchService,512", NULL, NULL },
    { SERVICES L"pci,99999", NULL, NULL },
    { PCI_FILE L"512;Own words", NULL, L"Own words" },
    { L"@some.inf,%name%;Words of an INF", NULL, L"Words of an INF" },
    { L"", NULL, NULL }
};

static PDRIVER_OBJECT TextDriver;
static PDEVICE_OBJECT Children[RTL_NUMBER_OF(Texts)];
static BOOLEAN Present;
static BOOLEAN Gone;
static KEVENT Asked;
static KEVENT Removed;

static
NTSTATUS
Finish(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
AnswerText(
    _In_ PIRP Irp,
    _In_ PCWSTR Text)
{
    SIZE_T Size = (wcslen(Text) + 1) * sizeof(WCHAR);
    PWSTR Copy = ExAllocatePoolWithTag(PagedPool, Size + sizeof(WCHAR), 'tDpK');

    if (Copy == NULL)
        return Finish(Irp, STATUS_INSUFFICIENT_RESOURCES);
    RtlCopyMemory(Copy, Text, Size);
    Copy[Size / sizeof(WCHAR)] = UNICODE_NULL;
    Irp->IoStatus.Information = (ULONG_PTR)Copy;
    return Finish(Irp, STATUS_SUCCESS);
}

static
NTSTATUS
ChildPnp(
    _In_ PDEVICE_OBJECT Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTEXT_DEVICE Child = Device->DeviceExtension;
    PDEVICE_RELATIONS Relations;
    WCHAR Id[32];

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            return Finish(Irp, STATUS_SUCCESS);
        case IRP_MN_REMOVE_DEVICE:
            if (!Present && Children[Child->Index] == Device)
            {
                Children[Child->Index] = NULL;
                IoDeleteDevice(Device);
            }
            return Finish(Irp, STATUS_SUCCESS);
        case IRP_MN_QUERY_ID:
            if (Stack->Parameters.QueryId.IdType == BusQueryInstanceID)
                return AnswerText(Irp, L"0");
            if (Stack->Parameters.QueryId.IdType != BusQueryDeviceID &&
                Stack->Parameters.QueryId.IdType != BusQueryHardwareIDs)
                break;
            RtlStringCbPrintfW(Id, sizeof(Id), L"KMTEXT\\C%02lu", Child->Index);
            return AnswerText(Irp, Id);
        case IRP_MN_QUERY_CAPABILITIES:
            Stack->Parameters.DeviceCapabilities.Capabilities->UniqueID = TRUE;
            Stack->Parameters.DeviceCapabilities.Capabilities->SilentInstall = TRUE;
            Stack->Parameters.DeviceCapabilities.Capabilities->NoDisplayInUI = TRUE;
            return Finish(Irp, STATUS_SUCCESS);
        case IRP_MN_QUERY_DEVICE_TEXT:
            return AnswerText(Irp, Texts[Child->Index].Input);
        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
                break;
            Relations = ExAllocatePoolWithTag(PagedPool, sizeof(*Relations), 'tDpK');
            if (Relations == NULL)
                return Finish(Irp, STATUS_INSUFFICIENT_RESOURCES);
            Relations->Count = 1;
            Relations->Objects[0] = Device;
            ObReferenceObject(Device);
            Irp->IoStatus.Information = (ULONG_PTR)Relations;
            return Finish(Irp, STATUS_SUCCESS);
    }
    return Finish(Irp, Irp->IoStatus.Status);
}

static
NTSTATUS
NTAPI
BusPnp(
    _In_ PDEVICE_OBJECT Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PTEXT_DEVICE Bus = Device->DeviceExtension;
    PDEVICE_RELATIONS Relations;
    PDEVICE_OBJECT Lower = Bus->Lower;
    NTSTATUS Status;
    ULONG Index;

    if (Bus->IsChild)
        return ChildPnp(Device, Irp);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != BusRelations)
                break;
            Relations = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects) + sizeof(Children), 'tDpK');
            if (Relations == NULL)
                return Finish(Irp, STATUS_INSUFFICIENT_RESOURCES);
            Relations->Count = 0;
            for (Index = 0; Present && Index < RTL_NUMBER_OF(Children); Index++)
            {
                if (Children[Index] == NULL)
                    continue;
                ObReferenceObject(Children[Index]);
                Relations->Objects[Relations->Count++] = Children[Index];
            }
            KeSetEvent(&Asked, IO_NO_INCREMENT, FALSE);
            Irp->IoStatus.Information = (ULONG_PTR)Relations;
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;
        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            if (Gone)
                Irp->IoStatus.Information |= PNP_DEVICE_REMOVED;
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;
        case IRP_MN_SURPRISE_REMOVAL:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;
        case IRP_MN_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Lower, Irp);
            IoDetachDevice(Lower);
            IoDeleteDevice(Device);
            KeSetEvent(&Removed, IO_NO_INCREMENT, FALSE);
            return Status;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Lower, Irp);
}

static
NTSTATUS
NTAPI
BusPower(
    _In_ PDEVICE_OBJECT Device,
    _In_ PIRP Irp)
{
    PTEXT_DEVICE Bus = Device->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    if (Bus->IsChild)
    {
        if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_SET_POWER)
            return Finish(Irp, STATUS_SUCCESS);
        return Finish(Irp, Irp->IoStatus.Status);
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Bus->Lower, Irp);
}

static
NTSTATUS
NTAPI
TextDriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->MajorFunction[IRP_MJ_PNP] = BusPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = BusPower;
    TextDriver = DriverObject;
    return STATUS_SUCCESS;
}

static
VOID
DeleteTree(
    _In_opt_ HANDLE Parent,
    _In_ PUNICODE_STRING Name)
{
    PKEY_BASIC_INFORMATION Entry;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Child;
    ULONG Length;
    HANDLE Key;

    InitializeObjectAttributes(&Attributes, Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Parent, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_ALL_ACCESS, &Attributes)))
        return;
    Entry = ExAllocatePoolWithTag(PagedPool, 600, 'tDpK');
    while (Entry != NULL && NT_SUCCESS(ZwEnumerateKey(Key, 0, KeyBasicInformation, Entry, 600, &Length)))
    {
        UNICODE_STRING Again;
        ULONG Before = Entry->NameLength;

        Child.Buffer = Entry->Name;
        Child.Length = Child.MaximumLength = (USHORT)Before;
        DeleteTree(Key, &Child);
        InitializeObjectAttributes(&Attributes, &Child, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Key, NULL);
        Again = Child;
        if (NT_SUCCESS(ZwOpenKey(&Parent, KEY_READ, &Attributes)))
        {
            ZwClose(Parent);
            ok(FALSE, "%wZ cannot be deleted\n", &Again);
            break;
        }
    }
    if (Entry != NULL)
        ExFreePoolWithTag(Entry, 'tDpK');
    ZwDeleteKey(Key);
    ZwClose(Key);
}

static
VOID
CheckChild(
    _In_ ULONG Index)
{
    ULONG Buffer[256];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PVOID)Buffer;
    static const PCWSTR Values[] = {L"DeviceDesc", L"LocationInformation"};
    static const DEVICE_REGISTRY_PROPERTY Old[] = {DevicePropertyDeviceDescription, DevicePropertyLocationInformation};
    static const DEVPROPKEY *Keys[] = {&DEVPKEY_Device_BusReportedDeviceDesc, &DEVPKEY_Device_DeviceDesc, &DEVPKEY_Device_LocationInfo};
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    DEVPROPTYPE Type;
    ULONG Length, I;
    WCHAR Path[160];
    NTSTATUS Status;
    HANDLE Key;

    PCWSTR Stored = Texts[Index].Stored ? Texts[Index].Stored : Texts[Index].Input;
    PCWSTR Resolved = Texts[Index].Resolved ? Texts[Index].Resolved : Stored;
    PCWSTR Tail = wcschr(Stored, L';');
    ULONG Size = (ULONG)(wcslen(Stored) + 1) * sizeof(WCHAR);
    ULONG LegacySize = Tail ? (ULONG)(wcslen(Tail + 1) + 1) * sizeof(WCHAR) : Size;
    DEVPROPTYPE ExpectedType = Tail ? DEVPROP_TYPE_STRING_INDIRECT : DEVPROP_TYPE_STRING;

    RtlStringCbPrintfW(Path, sizeof(Path), ENUM_KEY L"\\C%02lu\\0", Index);
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_READ, &Attributes);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    for (I = 0; I < RTL_NUMBER_OF(Values); I++)
    {
        RtlZeroMemory(Buffer, sizeof(Buffer));
        RtlInitUnicodeString(&Name, Values[I]);
        Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Value, sizeof(Buffer) - 2, &Length);
        ok(Status == STATUS_SUCCESS && Value->Type == REG_SZ && Value->DataLength == Size &&
           !_wcsicmp((PWSTR)Value->Data, Stored), "case %lu %ls status %lx type %lu size %lu '%ls'\n",
           Index, Values[I], Status, Value->Type, Value->DataLength, (PWSTR)Value->Data);
        RtlZeroMemory(Buffer, sizeof(Buffer));
        Status = IoGetDeviceProperty(Children[Index], Old[I], sizeof(Buffer), Buffer, &Length);
        ok(Status == STATUS_SUCCESS && Length == LegacySize && !wcscmp((PWSTR)Buffer, Resolved),
           "case %lu %ls status %lx length %lu expected %lu '%ls'\n", Index, Values[I], Status, Length, LegacySize, (PWSTR)Buffer);
    }
    ZwClose(Key);
    for (I = 0; I < RTL_NUMBER_OF(Keys); I++)
    {
        RtlZeroMemory(Buffer, sizeof(Buffer));
        Type = 0;
        Status = IoGetDevicePropertyData(Children[Index], Keys[I], 0, 0, sizeof(Buffer), Buffer, &Length, &Type);
        ok(Status == STATUS_SUCCESS && Type == ExpectedType && Length == Size && !_wcsicmp((PWSTR)Buffer, Stored),
           "case %lu property %lu status %lx type %lx size %lu '%ls'\n", Index, I, Status, Type, Length, (PWSTR)Buffer);
    }
}

START_TEST(IoDeviceTextReference)
{
    UNICODE_STRING DriverName = RTL_CONSTANT_STRING(L"\\Driver\\KmtestTextBus");
    UNICODE_STRING EnumName = RTL_CONSTANT_STRING(ENUM_KEY);
    PDEVICE_OBJECT Pdo = NULL, Bus = NULL;
    PTEXT_DEVICE Extension;
    NTSTATUS Status;
    ULONG Index;

    DeleteTree(NULL, &EnumName);
    KeInitializeEvent(&Asked, SynchronizationEvent, FALSE);
    KeInitializeEvent(&Removed, NotificationEvent, FALSE);
    Status = IoCreateDriver(&DriverName, TextDriverEntry);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "no driver\n"))
        return;
    Status = IoReportDetectedDevice(TextDriver, InterfaceTypeUndefined, (ULONG)-1, (ULONG)-1, NULL, NULL, FALSE, &Pdo);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "no device\n"))
    {
        IoDeleteDriver(TextDriver);
        return;
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Children); Index++)
    {
        Status = IoCreateDevice(TextDriver, sizeof(TEXT_DEVICE), NULL, FILE_DEVICE_UNKNOWN,
                                FILE_AUTOGENERATED_DEVICE_NAME, FALSE, &Children[Index]);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
            continue;
        Extension = Children[Index]->DeviceExtension;
        Extension->IsChild = TRUE;
        Extension->Index = Index;
        Children[Index]->Flags &= ~DO_DEVICE_INITIALIZING;
    }
    Status = IoCreateDevice(TextDriver, sizeof(TEXT_DEVICE), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &Bus);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Extension = Bus->DeviceExtension;
        Extension->Lower = IoAttachDeviceToDeviceStack(Bus, Pdo);
        ok(Extension->Lower != NULL, "attach failed\n");
        if (!Extension->Lower)
        {
            IoDeleteDevice(Bus);
            Bus = NULL;
        }
    }
    if (!Bus)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(Children); Index++)
            if (Children[Index])
                IoDeleteDevice(Children[Index]);
        IoDeleteDriver(TextDriver);
        return;
    }
    Bus->Flags &= ~DO_DEVICE_INITIALIZING;

    /* The second question comes only after the answer to the first one was worked through */
    Present = TRUE;
    IoInvalidateDeviceRelations(Pdo, BusRelations);
    KeWaitForSingleObject(&Asked, Executive, KernelMode, FALSE, NULL);
    IoInvalidateDeviceRelations(Pdo, BusRelations);
    KeWaitForSingleObject(&Asked, Executive, KernelMode, FALSE, NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(Children); Index++)
        if (Children[Index])
            CheckChild(Index);

    Present = FALSE;
    IoInvalidateDeviceRelations(Pdo, BusRelations);
    KeWaitForSingleObject(&Asked, Executive, KernelMode, FALSE, NULL);
    IoInvalidateDeviceRelations(Pdo, BusRelations);
    KeWaitForSingleObject(&Asked, Executive, KernelMode, FALSE, NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(Children); Index++)
        ok(Children[Index] == NULL, "child %lu still exists\n", Index);
    DeleteTree(NULL, &EnumName);
    Gone = TRUE;
    IoInvalidateDeviceState(Pdo);
    KeWaitForSingleObject(&Removed, Executive, KernelMode, FALSE, NULL);
    IoDeleteDriver(TextDriver);
}
