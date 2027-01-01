/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bus driver with two children, the first of which holds its bus relations request pending
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>
#include <ntstrsafe.h>

#define IOCTL_ASYNCENUM_RELEASE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_NEITHER, FILE_ANY_ACCESS)

typedef enum _FIXTURE_KIND
{
    FixtureBus,
    FixtureChild,
    FixtureControl
} FIXTURE_KIND;

typedef struct _FIXTURE_BUS FIXTURE_BUS, *PFIXTURE_BUS;

typedef struct _FIXTURE_COMMON
{
    FIXTURE_KIND Kind;
    PFIXTURE_BUS Bus;
} FIXTURE_COMMON, *PFIXTURE_COMMON;

typedef struct _FIXTURE_CHILD
{
    FIXTURE_COMMON Common;
    ULONG Index;
    volatile LONG Queries;
    BOOLEAN Present;
    BOOLEAN Deleted;
} FIXTURE_CHILD, *PFIXTURE_CHILD;

struct _FIXTURE_BUS
{
    FIXTURE_COMMON Common;
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT LowerDevice;
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT Control;
    PDEVICE_OBJECT Children[2];
    PIRP HeldRelations;
    BOOLEAN BlockRelations;
    volatile LONG FirstBlocked;
    KEVENT Unblock;
    volatile LONG Enumerations;
    volatile LONG Starts;
    PKEVENT FirstHeld;
    HANDLE FirstHeldHandle;
    PKEVENT SecondStarted;
    HANDLE SecondStartedHandle;
    WCHAR ValuePath[300];
};

static WCHAR ServicePath[260];

static VOID FixtureRecord(PFIXTURE_BUS Bus, PCWSTR Name, ULONG Value)
{
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, Bus->ValuePath, Name, REG_DWORD, &Value, sizeof(Value));
}

static NTSTATUS FixtureComplete(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID FixtureCompleteHeldRelations(PFIXTURE_BUS Bus)
{
    PIRP Held = InterlockedExchangePointer((PVOID *)&Bus->HeldRelations, NULL);

    KeSetEvent(&Bus->Unblock, IO_NO_INCREMENT, FALSE);
    if (Held)
        FixtureComplete(Held, Held->IoStatus.Status);
}

static NTSTATUS FixtureChildQueryId(PFIXTURE_CHILD Child, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    static const WCHAR DeviceId[] = L"KMTEST\\ASYNCENUM";
    static const WCHAR HardwareIds[] = L"KMTEST\\ASYNCENUM\0";
    WCHAR InstanceId[2];
    PCWSTR Source;
    SIZE_T Size;
    PWSTR Buffer;

    InstanceId[0] = (WCHAR)(L'0' + Child->Index);
    InstanceId[1] = UNICODE_NULL;

    switch (Stack->Parameters.QueryId.IdType)
    {
        case BusQueryDeviceID: Source = DeviceId; Size = sizeof(DeviceId); break;
        case BusQueryHardwareIDs: Source = HardwareIds; Size = sizeof(HardwareIds); break;
        case BusQueryInstanceID: Source = InstanceId; Size = sizeof(InstanceId); break;
        default: return FixtureComplete(Irp, Irp->IoStatus.Status);
    }

    Buffer = ExAllocatePoolWithTag(PagedPool, Size, 'EAmK');
    if (!Buffer)
        return FixtureComplete(Irp, STATUS_INSUFFICIENT_RESOURCES);
    RtlCopyMemory(Buffer, Source, Size);
    Irp->IoStatus.Information = (ULONG_PTR)Buffer;
    return FixtureComplete(Irp, STATUS_SUCCESS);
}

static NTSTATUS FixtureChildStart(PFIXTURE_CHILD Child, PIRP Irp)
{
    PFIXTURE_BUS Bus = Child->Common.Bus;
    LONG Order = InterlockedIncrement(&Bus->Starts);

    if (Order == 2)
    {
        FixtureRecord(Bus, L"SecondChild", Child->Index);
        FixtureRecord(Bus, L"SecondWhileFirstHeld", Bus->HeldRelations != NULL || Bus->FirstBlocked);
        FixtureCompleteHeldRelations(Bus);
        KeSetEvent(Bus->SecondStarted, IO_NO_INCREMENT, FALSE);
    }

    return FixtureComplete(Irp, STATUS_SUCCESS);
}

/* The first child enumerated after its start holds its bus relations, pending or inside this routine */
static NTSTATUS FixtureChildBusRelations(PFIXTURE_CHILD Child, PIRP Irp)
{
    PFIXTURE_BUS Bus = Child->Common.Bus;
    LONG Order = InterlockedIncrement(&Bus->Enumerations);

    FixtureRecord(Bus, Child->Index ? L"Child1Enumerated" : L"Child0Enumerated", 1);
    FixtureRecord(Bus, Child->Index ? L"Child1Queries" : L"Child0Queries", InterlockedIncrement(&Child->Queries));
    if (Order != 1)
        return FixtureComplete(Irp, Irp->IoStatus.Status);

    FixtureRecord(Bus, L"FirstChild", Child->Index);
    if (Bus->BlockRelations)
    {
        InterlockedExchange(&Bus->FirstBlocked, 1);
        KeSetEvent(Bus->FirstHeld, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(&Bus->Unblock, Executive, KernelMode, FALSE, NULL);
        InterlockedExchange(&Bus->FirstBlocked, 0);
        return FixtureComplete(Irp, Irp->IoStatus.Status);
    }

    IoMarkIrpPending(Irp);
    InterlockedExchangePointer((PVOID *)&Bus->HeldRelations, Irp);
    KeSetEvent(Bus->FirstHeld, IO_NO_INCREMENT, FALSE);
    return STATUS_PENDING;
}

static NTSTATUS FixtureChildRelations(PFIXTURE_CHILD Child, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PFIXTURE_BUS Bus = Child->Common.Bus;
    PDEVICE_RELATIONS Relations;

    if (Stack->Parameters.QueryDeviceRelations.Type == BusRelations)
        return FixtureChildBusRelations(Child, Irp);

    if (Stack->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
        return FixtureComplete(Irp, Irp->IoStatus.Status);

    Relations = ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS), 'EAmK');
    if (!Relations)
        return FixtureComplete(Irp, STATUS_INSUFFICIENT_RESOURCES);
    Relations->Count = 1;
    Relations->Objects[0] = Bus->Children[Child->Index];
    ObReferenceObject(Relations->Objects[0]);
    Irp->IoStatus.Information = (ULONG_PTR)Relations;
    return FixtureComplete(Irp, STATUS_SUCCESS);
}

static NTSTATUS FixtureChildPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_CHILD Child = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_CAPABILITIES Capabilities;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_QUERY_ID:
            return FixtureChildQueryId(Child, Irp);

        case IRP_MN_QUERY_CAPABILITIES:
            Capabilities = Stack->Parameters.DeviceCapabilities.Capabilities;
            Capabilities->RawDeviceOK = TRUE;
            Capabilities->SilentInstall = TRUE;
            Capabilities->Removable = TRUE;
            return FixtureComplete(Irp, STATUS_SUCCESS);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            return FixtureChildRelations(Child, Irp);

        case IRP_MN_START_DEVICE:
            return FixtureChildStart(Child, Irp);

        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            return FixtureComplete(Irp, STATUS_SUCCESS);

        case IRP_MN_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            if (!Child->Present && !Child->Deleted)
            {
                Child->Deleted = TRUE;
                IoDeleteDevice(DeviceObject);
            }
            return STATUS_SUCCESS;

        default:
            return FixtureComplete(Irp, Irp->IoStatus.Status);
    }
}

static NTSTATUS FixtureCreateChildren(PFIXTURE_BUS Bus)
{
    PFIXTURE_CHILD Child;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Bus->Children); Index++)
    {
        if (Bus->Children[Index])
            continue;

        Status = IoCreateDevice(Bus->Self->DriverObject, sizeof(FIXTURE_CHILD), NULL, FILE_DEVICE_UNKNOWN,
                                FILE_AUTOGENERATED_DEVICE_NAME, FALSE, &Bus->Children[Index]);
        if (!NT_SUCCESS(Status))
            return Status;

        Child = Bus->Children[Index]->DeviceExtension;
        RtlZeroMemory(Child, sizeof(*Child));
        Child->Common.Kind = FixtureChild;
        Child->Common.Bus = Bus;
        Child->Index = Index;
        Child->Present = TRUE;
        Bus->Children[Index]->Flags &= ~DO_DEVICE_INITIALIZING;
    }

    return STATUS_SUCCESS;
}

static VOID FixtureDeleteBus(PFIXTURE_BUS Bus)
{
    PFIXTURE_CHILD Child;
    ULONG Index;

    FixtureCompleteHeldRelations(Bus);

    for (Index = 0; Index < RTL_NUMBER_OF(Bus->Children); Index++)
    {
        if (!Bus->Children[Index])
            continue;

        Child = Bus->Children[Index]->DeviceExtension;
        Child->Present = FALSE;
        if (!Child->Deleted)
        {
            Child->Deleted = TRUE;
            IoDeleteDevice(Bus->Children[Index]);
        }
    }

    if (Bus->Control)
        IoDeleteDevice(Bus->Control);
    if (Bus->FirstHeldHandle)
        ZwClose(Bus->FirstHeldHandle);
    if (Bus->SecondStartedHandle)
        ZwClose(Bus->SecondStartedHandle);
}

static NTSTATUS FixtureBusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_BUS Bus = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PDEVICE_OBJECT Lower = Bus->LowerDevice;
    PDEVICE_RELATIONS Relations;
    PFIXTURE_CHILD Child;
    NTSTATUS Status;
    ULONG Index;

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            if (!IoForwardIrpSynchronously(Lower, Irp))
                return FixtureComplete(Irp, STATUS_UNSUCCESSFUL);
            Status = Irp->IoStatus.Status;
            if (NT_SUCCESS(Status))
                Status = FixtureCreateChildren(Bus);
            return FixtureComplete(Irp, Status);

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (Stack->Parameters.QueryDeviceRelations.Type != BusRelations)
                break;
            Relations = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects[2]), 'EAmK');
            if (!Relations)
                return FixtureComplete(Irp, STATUS_INSUFFICIENT_RESOURCES);
            Relations->Count = 0;
            for (Index = 0; Index < RTL_NUMBER_OF(Bus->Children); Index++)
            {
                if (!Bus->Children[Index])
                    continue;
                Child = Bus->Children[Index]->DeviceExtension;
                if (!Child->Present)
                    continue;
                ObReferenceObject(Bus->Children[Index]);
                Relations->Objects[Relations->Count++] = Bus->Children[Index];
            }
            Irp->IoStatus.Information = (ULONG_PTR)Relations;
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Lower, Irp);
            IoDetachDevice(Lower);
            FixtureDeleteBus(Bus);
            IoDeleteDevice(DeviceObject);
            return Status;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Lower, Irp);
}

static NTSTATUS NTAPI FixturePnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_COMMON Common = DeviceObject->DeviceExtension;

    if (Common->Kind == FixtureBus)
        return FixtureBusPnp(DeviceObject, Irp);
    if (Common->Kind == FixtureChild)
        return FixtureChildPnp(DeviceObject, Irp);
    return FixtureComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

static NTSTATUS NTAPI FixtureCreateClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    return FixtureComplete(Irp, STATUS_SUCCESS);
}

static NTSTATUS NTAPI FixtureDeviceControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_COMMON Common = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    if (Common->Kind != FixtureControl || Stack->Parameters.DeviceIoControl.IoControlCode != IOCTL_ASYNCENUM_RELEASE)
        return FixtureComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);

    FixtureCompleteHeldRelations(Common->Bus);
    return FixtureComplete(Irp, STATUS_SUCCESS);
}

static NTSTATUS NTAPI FixturePower(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFIXTURE_COMMON Common = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    if (Common->Kind != FixtureBus)
        return FixtureComplete(Irp, STATUS_SUCCESS);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(((PFIXTURE_BUS)Common)->LowerDevice, Irp);
}

static NTSTATUS FixtureOpenEvent(PCWSTR Name, PKEVENT *Event, PHANDLE Handle)
{
    UNICODE_STRING EventName;

    RtlInitUnicodeString(&EventName, Name);
    *Event = IoCreateNotificationEvent(&EventName, Handle);
    if (!*Event)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeClearEvent(*Event);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FixtureAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING ControlName = RTL_CONSTANT_STRING(L"\\Device\\KmtestAsyncEnum");
    UNICODE_STRING BlockId = RTL_CONSTANT_STRING(L"ROOT\\KMTESTASYNCENUMBLOCK");
    PFIXTURE_COMMON ControlExtension;
    WCHAR HardwareIds[64];
    UNICODE_STRING Id;
    PFIXTURE_BUS Bus;
    PDEVICE_OBJECT Fdo;
    ULONG Length = 0;
    NTSTATUS Status;

    RtlZeroMemory(HardwareIds, sizeof(HardwareIds));
    Status = IoGetDeviceProperty(Pdo, DevicePropertyHardwareID, sizeof(HardwareIds) - sizeof(WCHAR), HardwareIds,
                                 &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Id, HardwareIds);

    Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_BUS), NULL, FILE_DEVICE_BUS_EXTENDER,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Fdo);
    if (!NT_SUCCESS(Status))
        return Status;

    Bus = Fdo->DeviceExtension;
    RtlZeroMemory(Bus, sizeof(*Bus));
    Bus->Common.Kind = FixtureBus;
    Bus->Common.Bus = Bus;
    Bus->Self = Fdo;
    Bus->Pdo = Pdo;
    Bus->BlockRelations = RtlEqualUnicodeString(&Id, &BlockId, TRUE);
    KeInitializeEvent(&Bus->Unblock, NotificationEvent, FALSE);
    RtlStringCbPrintfW(Bus->ValuePath, sizeof(Bus->ValuePath), L"%s\\%s", ServicePath,
                       Bus->BlockRelations ? L"ResultsBlock" : L"Results");
    RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, Bus->ValuePath);

    Status = FixtureOpenEvent(L"\\BaseNamedObjects\\KmtestAsyncEnumFirstHeld", &Bus->FirstHeld,
                              &Bus->FirstHeldHandle);
    if (NT_SUCCESS(Status))
        Status = FixtureOpenEvent(L"\\BaseNamedObjects\\KmtestAsyncEnumSecondStarted", &Bus->SecondStarted,
                                  &Bus->SecondStartedHandle);
    if (NT_SUCCESS(Status))
        Status = IoCreateDevice(DriverObject, sizeof(FIXTURE_COMMON), &ControlName, FILE_DEVICE_UNKNOWN,
                                FILE_DEVICE_SECURE_OPEN, FALSE, &Bus->Control);
    if (!NT_SUCCESS(Status))
    {
        FixtureDeleteBus(Bus);
        IoDeleteDevice(Fdo);
        return Status;
    }

    ControlExtension = Bus->Control->DeviceExtension;
    ControlExtension->Kind = FixtureControl;
    ControlExtension->Bus = Bus;
    Bus->Control->Flags &= ~DO_DEVICE_INITIALIZING;

    Bus->LowerDevice = IoAttachDeviceToDeviceStack(Fdo, Pdo);
    if (!Bus->LowerDevice)
    {
        FixtureDeleteBus(Bus);
        IoDeleteDevice(Fdo);
        return STATUS_NO_SUCH_DEVICE;
    }

    Fdo->Flags |= DO_POWER_PAGABLE;
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI FixtureUnload(PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    if (RegistryPath->Length >= sizeof(ServicePath))
        return STATUS_NAME_TOO_LONG;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;

    DriverObject->DriverUnload = FixtureUnload;
    DriverObject->DriverExtension->AddDevice = FixtureAddDevice;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = FixtureCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = FixtureDeviceControl;
    DriverObject->MajorFunction[IRP_MJ_PNP] = FixturePnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = FixturePower;
    return STATUS_SUCCESS;
}
