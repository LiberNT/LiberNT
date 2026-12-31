/*
 * PROJECT:     LiberNT Port Class Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adapter devices, their subdevices and the wires between them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "portcls.hpp"

const GUID IID_IPcpPort = { 0x7B0D2E15, 0x94C8, 0x4F3A, { 0xA6, 0x5D, 0x18, 0xE2, 0x70, 0x3C, 0xB9, 0x41 } };

typedef struct _PCP_TIMEOUT
{
    LIST_ENTRY ListEntry;
    PIO_TIMER_ROUTINE Routine;
    PVOID Context;
} PCP_TIMEOUT, *PPCP_TIMEOUT;

/* Copies with a terminator; RtlFreeUnicodeString frees it */
static
NTSTATUS
PcpDuplicateString(
    _In_ PCUNICODE_STRING Source,
    _Out_ PUNICODE_STRING Copy)
{
    UNICODE_STRING Terminated;
    NTSTATUS Status;
    PWSTR Buffer;

    RtlZeroMemory(Copy, sizeof(*Copy));
    Buffer = static_cast<PWSTR>(ExAllocatePoolWithTag(PagedPool, Source->Length + sizeof(WCHAR), PCP_TAG));
    if (Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Buffer, Source->Buffer, Source->Length);
    Buffer[Source->Length / sizeof(WCHAR)] = UNICODE_NULL;
    RtlInitUnicodeString(&Terminated, Buffer);
    Status = RtlCreateUnicodeString(Copy, Terminated.Buffer) ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    ExFreePoolWithTag(Buffer, PCP_TAG);
    return Status;
}

static DRIVER_DISPATCH PcpDispatchCreate;
static DRIVER_DISPATCH PcpDispatchPnp;
static DRIVER_DISPATCH PcpDispatchPowerIrp;
static DRIVER_DISPATCH PcpDispatchSystemControl;
static DRIVER_DISPATCH PcpCreateSubdeviceFile;
static IO_TIMER_ROUTINE PcpTimer;

NTSTATUS
PcpCompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    ASSERT(Status != STATUS_PENDING);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

VOID
PcpAcquireDevice(
    _Inout_ PPCP_DEVICE Device)
{
    PAGED_CODE();
    PcpLock(&Device->Mutex);
}

VOID
PcpReleaseDevice(
    _Inout_ PPCP_DEVICE Device)
{
    PcpUnlock(&Device->Mutex);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcInitializeAdapterDriver(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPathName,
    _In_ PDRIVER_ADD_DEVICE AddDevice)
{
    static const UCHAR Streaming[] =
    {
        IRP_MJ_CLOSE, IRP_MJ_DEVICE_CONTROL, IRP_MJ_FLUSH_BUFFERS, IRP_MJ_QUERY_SECURITY, IRP_MJ_READ, IRP_MJ_SET_SECURITY, IRP_MJ_WRITE
    };
    ULONG i;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(RegistryPathName);

    if (DriverObject == NULL || AddDevice == NULL)
        return STATUS_INVALID_PARAMETER;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = PcpDispatchCreate;
    DriverObject->MajorFunction[IRP_MJ_PNP] = PcpDispatchPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = PcpDispatchPowerIrp;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = PcpDispatchSystemControl;
    for (i = 0; i < RTL_NUMBER_OF(Streaming); i++)
        KsSetMajorFunctionHandler(DriverObject, Streaming[i]);
    DriverObject->DriverExtension->AddDevice = AddDevice;
    DriverObject->DriverUnload = KsNullDriverUnload;
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcDispatchIrp(
    _In_ PDEVICE_OBJECT pDeviceObject,
    _In_ PIRP pIrp)
{
    switch (IoGetCurrentIrpStackLocation(pIrp)->MajorFunction)
    {
        case IRP_MJ_CREATE:
            return PcpDispatchCreate(pDeviceObject, pIrp);
        case IRP_MJ_PNP:
            return PcpDispatchPnp(pDeviceObject, pIrp);
        case IRP_MJ_POWER:
            return PcpDispatchPowerIrp(pDeviceObject, pIrp);
        case IRP_MJ_SYSTEM_CONTROL:
            return PcpDispatchSystemControl(pDeviceObject, pIrp);
        default:
            return KsDispatchIrp(pDeviceObject, pIrp);
    }
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcCompleteIrp(
    _In_ PDEVICE_OBJECT pDeviceObject,
    _In_ PIRP pIrp,
    _In_ NTSTATUS ntStatus)
{
    UNREFERENCED_PARAMETER(pDeviceObject);
    PcpCompleteIrp(pIrp, ntStatus);
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcForwardIrpSynchronous(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PDEVICE_OBJECT LowerDevice = PcpDevice(DeviceObject)->LowerDevice;

    PAGED_CODE();

    /* An adapter driver may send a request of its own, which is written in the next stack location and has no current one */
    if (Irp->CurrentLocation > Irp->StackCount)
        return KsForwardAndCatchIrp(LowerDevice, Irp, IoGetNextIrpStackLocation(Irp)->FileObject, KsStackUseNewLocation);
    return KsForwardAndCatchIrp(LowerDevice, Irp, IoGetCurrentIrpStackLocation(Irp)->FileObject, KsStackCopyToNewLocation);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcAddAdapterDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ PCPFNSTARTDEVICE StartDevice,
    _In_ ULONG MaxObjects,
    _In_ ULONG DeviceExtensionSize)
{
    PDEVICE_OBJECT DeviceObject;
    PPCP_EXTENSION Extension;
    PPCP_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();
    if (DriverObject == NULL || PhysicalDeviceObject == NULL || StartDevice == NULL || MaxObjects == 0)
        return STATUS_INVALID_PARAMETER;
    if (DeviceExtensionSize != 0 && DeviceExtensionSize < PORT_CLASS_DEVICE_EXTENSION_SIZE)
        return STATUS_INVALID_PARAMETER;
    DeviceExtensionSize = max(DeviceExtensionSize, static_cast<ULONG>(PORT_CLASS_DEVICE_EXTENSION_SIZE));

    Device = static_cast<PPCP_DEVICE>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Device), PCP_TAG));
    if (Device == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Device, sizeof(*Device));
    Device->PhysicalDevice = PhysicalDeviceObject;
    Device->StartDevice = StartDevice;
    Device->MaximumSubdevices = MaxObjects;
    Device->PowerState = PowerDeviceD0;
    Device->SystemState = PowerSystemWorking;
    ExInitializeFastMutex(&Device->Mutex);
    InitializeListHead(&Device->Subdevices);
    InitializeListHead(&Device->Connections);
    KeInitializeSpinLock(&Device->TimeoutsLock);
    InitializeListHead(&Device->Timeouts);
    IoInitializeRemoveLock(&Device->RemoveLock, PCP_TAG, 0, 0);

    Status = KsAllocateDeviceHeader(&Device->Header, 0, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Device, PCP_TAG);
        return Status;
    }
    Status = IoCreateDevice(DriverObject, DeviceExtensionSize, NULL, FILE_DEVICE_KS, FILE_DEVICE_SECURE_OPEN | FILE_AUTOGENERATED_DEVICE_NAME, FALSE,
                            &DeviceObject);
    if (!NT_SUCCESS(Status))
    {
        KsFreeDeviceHeader(Device->Header);
        ExFreePoolWithTag(Device, PCP_TAG);
        return Status;
    }
    RtlZeroMemory(DeviceObject->DeviceExtension, DeviceExtensionSize);
    Extension = static_cast<PPCP_EXTENSION>(DeviceObject->DeviceExtension);
    Extension->Header = Device->Header;
    Extension->Device = Device;
    Extension->PhysicalDevice = PhysicalDeviceObject;
    Extension->StartDevice = StartDevice;
    Device->DeviceObject = DeviceObject;
    Device->WakeWork = IoAllocateWorkItem(DeviceObject);
    if (Device->WakeWork != NULL)
        Device->LowerDevice = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDeviceObject);
    if (Device->LowerDevice == NULL)
    {
        Status = Device->WakeWork ? STATUS_DEVICE_REMOVED : STATUS_INSUFFICIENT_RESOURCES;
        if (Device->WakeWork)
            IoFreeWorkItem(Device->WakeWork);
        IoDeleteDevice(DeviceObject);
        KsFreeDeviceHeader(Device->Header);
        ExFreePoolWithTag(Device, PCP_TAG);
        return Status;
    }
    KsSetDevicePnpAndBaseObject(Device->Header, Device->LowerDevice, DeviceObject);
    DeviceObject->Flags |= DO_DIRECT_IO | (Device->LowerDevice->Flags & DO_POWER_PAGABLE);
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcGetPhysicalDeviceObject(
    _In_ PDEVICE_OBJECT pDeviceObject,
    _Out_ PDEVICE_OBJECT *ppPhysicalObject)
{
    if (pDeviceObject == NULL || ppPhysicalObject == NULL)
        return STATUS_INVALID_PARAMETER;
    *ppPhysicalObject = PcpDevice(pDeviceObject)->PhysicalDevice;
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcGetDeviceProperty(
    _In_ PVOID DeviceObject,
    _In_ DEVICE_REGISTRY_PROPERTY DeviceProperty,
    _In_ ULONG BufferLength,
    _Out_ PVOID PropertyBuffer,
    _Out_ PULONG ResultLength)
{
    PAGED_CODE();
    return IoGetDeviceProperty(PcpDevice(static_cast<PDEVICE_OBJECT>(DeviceObject))->PhysicalDevice, DeviceProperty, BufferLength, PropertyBuffer,
                               ResultLength);
}

/* The header of the device finds the subdevice by the name behind the device, and calls its create routine */
static
NTSTATUS
NTAPI
PcpDispatchCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoAcquireRemoveLock(&Device->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return PcpCompleteIrp(Irp, Status);
    if (!Device->Started)
        Status = PcpCompleteIrp(Irp, STATUS_DEVICE_NOT_READY);
    else
        Status = KsDispatchIrp(DeviceObject, Irp);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
PcpCreateSubdeviceFile(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PPCP_SUBDEVICE Subdevice = static_cast<PPCP_SUBDEVICE>(KSCREATE_ITEM_IRP_STORAGE(Irp)->Context);

    PAGED_CODE();
    ASSERT(Subdevice->Device->DeviceObject == DeviceObject);
    DBG_UNREFERENCED_PARAMETER(DeviceObject);
    return PcpCompleteIrp(Irp, Subdevice->Port->CreateFilter(Irp));
}

static
VOID
PcpDisableInterface(
    _In_ PUNICODE_STRING Link)
{
    NTSTATUS Status = IoSetDeviceInterfaceState(Link, FALSE);

    if (!NT_SUCCESS(Status))
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "portcls: interface %wZ was not switched off (0x%08lx)\n", Link, Status);
}

static
VOID
PcpFreeSubdevice(
    _In_ PPCP_SUBDEVICE Subdevice)
{
    PPCP_INTERFACE Interface;
    UNICODE_STRING Name;

    PAGED_CODE();
    RtlInitUnicodeString(&Name, Subdevice->Name);
    KsFreeObjectCreateItem(Subdevice->Device->Header, &Name);
    while (!IsListEmpty(&Subdevice->Interfaces))
    {
        Interface = CONTAINING_RECORD(RemoveHeadList(&Subdevice->Interfaces), PCP_INTERFACE, ListEntry);
        if (Interface->Enabled)
            PcpDisableInterface(&Interface->Link);
        RtlFreeUnicodeString(&Interface->Link);
        ExFreePoolWithTag(Interface, PCP_TAG);
    }
    Subdevice->Port->Release();
    ExFreePoolWithTag(Subdevice, PCP_TAG);
}

static
VOID
PcpEnableSubdevice(
    _In_ PPCP_SUBDEVICE Subdevice,
    _In_ BOOLEAN Enable)
{
    PPCP_INTERFACE Interface;
    PLIST_ENTRY Current;

    for (Current = Subdevice->Interfaces.Flink; Current != &Subdevice->Interfaces; Current = Current->Flink)
    {
        Interface = CONTAINING_RECORD(Current, PCP_INTERFACE, ListEntry);
        if (Interface->Enabled != Enable && NT_SUCCESS(IoSetDeviceInterfaceState(&Interface->Link, Enable)))
            Interface->Enabled = Enable;
    }
}

static
VOID
PcpEnableInterfaces(
    _Inout_ PPCP_DEVICE Device,
    _In_ BOOLEAN Enable)
{
    PLIST_ENTRY Current;

    PcpAcquireDevice(Device);
    Device->InterfacesEnabled = Enable;
    for (Current = Device->Subdevices.Flink; Current != &Device->Subdevices; Current = Current->Flink)
        PcpEnableSubdevice(CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry), Enable);
    PcpReleaseDevice(Device);
}

static
NTSTATUS
PcpRegisterInterfaces(
    _Inout_ PPCP_SUBDEVICE Subdevice)
{
    UNICODE_STRING Name;
    PPCP_INTERFACE Interface;
    const GUID *Categories;
    NTSTATUS Status;
    ULONG Count, i;

    RtlInitUnicodeString(&Name, Subdevice->Name);
    Categories = Subdevice->Port->GetCategories(&Count);
    for (i = 0; i < Count; i++)
    {
        Interface = static_cast<PPCP_INTERFACE>(ExAllocatePoolWithTag(PagedPool, sizeof(*Interface), PCP_TAG));
        if (Interface == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Interface->Enabled = FALSE;
        Status = IoRegisterDeviceInterface(Subdevice->Device->PhysicalDevice, &Categories[i], &Name, &Interface->Link);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Interface, PCP_TAG);
            return Status;
        }
        InsertTailList(&Subdevice->Interfaces, &Interface->ListEntry);
    }
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterSubdevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PWCHAR Name,
    _In_ PUNKNOWN Unknown)
{
    KSOBJECT_CREATE_ITEM Item;
    PPCP_SUBDEVICE Subdevice;
    PPCP_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();
    if (DeviceObject == NULL || Name == NULL || Unknown == NULL)
        return STATUS_INVALID_PARAMETER;
    Device = PcpDevice(DeviceObject);
    Subdevice = static_cast<PPCP_SUBDEVICE>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Subdevice), PCP_TAG));
    if (Subdevice == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Subdevice, sizeof(*Subdevice));
    Subdevice->Device = Device;
    Subdevice->Name = Name;
    InitializeListHead(&Subdevice->Interfaces);
    Status = Unknown->QueryInterface(IID_IPcpPort, reinterpret_cast<PVOID *>(&Subdevice->Port));
    if (NT_SUCCESS(Status) && Subdevice->Port->GetFilterDescriptor() == NULL)
    {
        Subdevice->Port->Release();
        Status = STATUS_INVALID_DEVICE_STATE;
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Subdevice, PCP_TAG);
        return Status;
    }

    PcpAcquireDevice(Device);
    if (Device->SubdevicesCount >= Device->MaximumSubdevices)
        Status = STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
    {
        /* The header copies the name, which need not outlive this call */
        RtlZeroMemory(&Item, sizeof(Item));
        Item.Create = PcpCreateSubdeviceFile;
        Item.Context = Subdevice;
        RtlInitUnicodeString(&Item.ObjectClass, Name);
        Status = KsAllocateObjectCreateItem(Device->Header, &Item, TRUE, NULL);
    }
    if (NT_SUCCESS(Status))
    {
        Status = PcpRegisterInterfaces(Subdevice);
        if (NT_SUCCESS(Status))
        {
            InsertTailList(&Device->Subdevices, &Subdevice->ListEntry);
            Device->SubdevicesCount++;
            if (Device->InterfacesEnabled)
                PcpEnableSubdevice(Subdevice, TRUE);
        }
        else
        {
            PcpFreeSubdevice(Subdevice);
        }
        PcpReleaseDevice(Device);
        return Status;
    }
    PcpReleaseDevice(Device);
    Subdevice->Port->Release();
    ExFreePoolWithTag(Subdevice, PCP_TAG);
    return Status;
}

static
NTSTATUS
PcpQueryPort(
    _In_ PUNKNOWN Unknown,
    _Outptr_ IPcpPort **Port)
{
    return Unknown->QueryInterface(IID_IPcpPort, reinterpret_cast<PVOID *>(Port));
}

NTSTATUS
PcpUnregisterSubdevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN Unknown)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    PPCP_SUBDEVICE Subdevice = NULL;
    PLIST_ENTRY Current;
    IPcpPort *Port;
    NTSTATUS Status;

    PAGED_CODE();
    Status = PcpQueryPort(Unknown, &Port);
    if (!NT_SUCCESS(Status))
        return Status;
    PcpAcquireDevice(Device);
    for (Current = Device->Subdevices.Flink; Current != &Device->Subdevices; Current = Current->Flink)
    {
        if (CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry)->Port != Port)
            continue;
        Subdevice = CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry);
        RemoveEntryList(Current);
        Device->SubdevicesCount--;
        break;
    }
    PcpReleaseDevice(Device);
    Port->Release();
    if (Subdevice == NULL)
        return STATUS_NOT_FOUND;
    PcpFreeSubdevice(Subdevice);
    return STATUS_SUCCESS;
}

static
VOID
PcpFreeConnection(
    _In_ PPCP_CONNECTION Connection)
{
    if (Connection->From.Port != NULL)
        Connection->From.Port->Release();
    if (Connection->To.Port != NULL)
        Connection->To.Port->Release();
    RtlFreeUnicodeString(&Connection->From.Name);
    RtlFreeUnicodeString(&Connection->To.Name);
    ExFreePoolWithTag(Connection, PCP_TAG);
}

static
NTSTATUS
PcpSetConnectionEnd(
    _Out_ PPCP_CONNECTION_END End,
    _In_opt_ PUNKNOWN Unknown,
    _In_opt_ PUNICODE_STRING Name,
    _In_ ULONG Pin)
{
    End->Pin = Pin;
    if (Unknown != NULL)
        return PcpQueryPort(Unknown, &End->Port);
    if (Name == NULL || Name->Length == 0)
        return STATUS_INVALID_PARAMETER;
    return PcpDuplicateString(Name, &End->Name);
}

static
NTSTATUS
PcpRegisterConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PUNKNOWN FromUnknown,
    _In_opt_ PUNICODE_STRING FromString,
    _In_ ULONG FromPin,
    _In_opt_ PUNKNOWN ToUnknown,
    _In_opt_ PUNICODE_STRING ToString,
    _In_ ULONG ToPin)
{
    PPCP_CONNECTION Connection;
    PPCP_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();
    if (DeviceObject == NULL)
        return STATUS_INVALID_PARAMETER;
    Device = PcpDevice(DeviceObject);
    Connection = static_cast<PPCP_CONNECTION>(ExAllocatePoolWithTag(PagedPool, sizeof(*Connection), PCP_TAG));
    if (Connection == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Connection, sizeof(*Connection));
    Status = PcpSetConnectionEnd(&Connection->From, FromUnknown, FromString, FromPin);
    if (NT_SUCCESS(Status))
        Status = PcpSetConnectionEnd(&Connection->To, ToUnknown, ToString, ToPin);
    if (!NT_SUCCESS(Status))
    {
        PcpFreeConnection(Connection);
        return Status;
    }
    PcpAcquireDevice(Device);
    InsertTailList(&Device->Connections, &Connection->ListEntry);
    PcpReleaseDevice(Device);
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterPhysicalConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN FromUnknown,
    _In_ ULONG FromPin,
    _In_ PUNKNOWN ToUnknown,
    _In_ ULONG ToPin)
{
    if (FromUnknown == NULL || ToUnknown == NULL)
        return STATUS_INVALID_PARAMETER;
    return PcpRegisterConnection(DeviceObject, FromUnknown, NULL, FromPin, ToUnknown, NULL, ToPin);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterPhysicalConnectionToExternal(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNKNOWN FromUnknown,
    _In_ ULONG FromPin,
    _In_ PUNICODE_STRING ToString,
    _In_ ULONG ToPin)
{
    if (FromUnknown == NULL)
        return STATUS_INVALID_PARAMETER;
    return PcpRegisterConnection(DeviceObject, FromUnknown, NULL, FromPin, NULL, ToString, ToPin);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterPhysicalConnectionFromExternal(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PUNICODE_STRING FromString,
    _In_ ULONG FromPin,
    _In_ PUNKNOWN ToUnknown,
    _In_ ULONG ToPin)
{
    if (ToUnknown == NULL)
        return STATUS_INVALID_PARAMETER;
    return PcpRegisterConnection(DeviceObject, NULL, FromString, FromPin, ToUnknown, NULL, ToPin);
}

static
BOOLEAN
PcpIsConnectionEnd(
    _In_ const PCP_CONNECTION_END *End,
    _In_opt_ PUNKNOWN Port,
    _In_opt_ PUNICODE_STRING Name,
    _In_ ULONG Pin)
{
    if (End->Pin != Pin || (End->Port != NULL) != (Port != NULL))
        return FALSE;
    return Port != NULL ? End->Port == Port : RtlEqualUnicodeString(&End->Name, Name, TRUE);
}

NTSTATUS
PcpUnregisterConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PUNKNOWN FromUnknown,
    _In_opt_ PUNICODE_STRING FromString,
    _In_ ULONG FromPin,
    _In_opt_ PUNKNOWN ToUnknown,
    _In_opt_ PUNICODE_STRING ToString,
    _In_ ULONG ToPin)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    PPCP_CONNECTION Connection, Found = NULL;
    CReference<IPcpPort> From, To;
    PLIST_ENTRY Current;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    if ((FromUnknown == NULL && FromString == NULL) || (ToUnknown == NULL && ToString == NULL))
        return STATUS_INVALID_PARAMETER;
    if (FromUnknown != NULL)
        Status = From.Query(FromUnknown, IID_IPcpPort);
    if (NT_SUCCESS(Status) && ToUnknown != NULL)
        Status = To.Query(ToUnknown, IID_IPcpPort);
    if (!NT_SUCCESS(Status))
        return Status;

    PcpAcquireDevice(Device);
    for (Current = Device->Connections.Flink; Current != &Device->Connections && Found == NULL; Current = Current->Flink)
    {
        Connection = CONTAINING_RECORD(Current, PCP_CONNECTION, ListEntry);
        if (PcpIsConnectionEnd(&Connection->From, From.Get(), FromString, FromPin) && PcpIsConnectionEnd(&Connection->To, To.Get(), ToString, ToPin))
            Found = Connection;
    }
    if (Found != NULL)
        RemoveEntryList(&Found->ListEntry);
    PcpReleaseDevice(Device);
    if (Found == NULL)
        return STATUS_NOT_FOUND;
    PcpFreeConnection(Found);
    return STATUS_SUCCESS;
}

/* A port is known to others by the first interface of its subdevice */
static
PUNICODE_STRING
PcpNameOfPort(
    _In_ PPCP_DEVICE Device,
    _In_ IPcpPort *Port)
{
    PPCP_SUBDEVICE Subdevice;
    PLIST_ENTRY Current;

    for (Current = Device->Subdevices.Flink; Current != &Device->Subdevices; Current = Current->Flink)
    {
        Subdevice = CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry);
        if (Subdevice->Port == Port && !IsListEmpty(&Subdevice->Interfaces))
            return &CONTAINING_RECORD(Subdevice->Interfaces.Flink, PCP_INTERFACE, ListEntry)->Link;
    }
    return NULL;
}

NTSTATUS
PcpFindConnection(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ IPcpPort *Port,
    _In_ ULONG PinId,
    _Out_ PUNICODE_STRING Name,
    _Out_ PULONG OtherPin)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    const PCP_CONNECTION_END *Other = NULL;
    PUNICODE_STRING Found = NULL;
    PPCP_CONNECTION Connection;
    PLIST_ENTRY Current;
    NTSTATUS Status = STATUS_NOT_FOUND;

    PAGED_CODE();
    PcpAcquireDevice(Device);
    for (Current = Device->Connections.Flink; Current != &Device->Connections && Other == NULL; Current = Current->Flink)
    {
        Connection = CONTAINING_RECORD(Current, PCP_CONNECTION, ListEntry);
        if (Connection->From.Port == Port && Connection->From.Pin == PinId)
            Other = &Connection->To;
        else if (Connection->To.Port == Port && Connection->To.Pin == PinId)
            Other = &Connection->From;
    }
    if (Other != NULL)
        Found = Other->Port != NULL ? PcpNameOfPort(Device, Other->Port) : const_cast<PUNICODE_STRING>(&Other->Name);
    if (Found != NULL)
    {
        *OtherPin = Other->Pin;
        Status = PcpDuplicateString(Found, Name);
    }
    PcpReleaseDevice(Device);
    return Status;
}

static
VOID
NTAPI
PcpTimer(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID Context)
{
    PPCP_DEVICE Device = static_cast<PPCP_DEVICE>(Context);
    PPCP_TIMEOUT Timeout;
    PLIST_ENTRY Current;
    CLockGuard Guard(&Device->TimeoutsLock);

    for (Current = Device->Timeouts.Flink; Current != &Device->Timeouts; Current = Current->Flink)
    {
        Timeout = CONTAINING_RECORD(Current, PCP_TIMEOUT, ListEntry);
        Timeout->Routine(DeviceObject, Timeout->Context);
    }
}

static
PPCP_TIMEOUT
PcpFindTimeout(
    _In_ PPCP_DEVICE Device,
    _In_ PIO_TIMER_ROUTINE Routine,
    _In_ PVOID Context)
{
    PPCP_TIMEOUT Timeout;
    PLIST_ENTRY Current;

    for (Current = Device->Timeouts.Flink; Current != &Device->Timeouts; Current = Current->Flink)
    {
        Timeout = CONTAINING_RECORD(Current, PCP_TIMEOUT, ListEntry);
        if (Timeout->Routine == Routine && Timeout->Context == Context)
            return Timeout;
    }
    return NULL;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterIoTimeout(
    _In_ PDEVICE_OBJECT pDeviceObject,
    _In_ PIO_TIMER_ROUTINE pTimerRoutine,
    _In_ PVOID pContext)
{
    PPCP_DEVICE Device;
    PPCP_TIMEOUT Timeout;
    NTSTATUS Status;

    PAGED_CODE();
    if (pDeviceObject == NULL || pTimerRoutine == NULL)
        return STATUS_INVALID_PARAMETER;
    Device = PcpDevice(pDeviceObject);
    Timeout = static_cast<PPCP_TIMEOUT>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Timeout), PCP_TAG));
    if (Timeout == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Timeout->Routine = pTimerRoutine;
    Timeout->Context = pContext;
    if (!Device->TimerReady)
    {
        Status = IoInitializeTimer(pDeviceObject, PcpTimer, Device);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Timeout, PCP_TAG);
            return Status;
        }
        Device->TimerReady = TRUE;
        IoStartTimer(pDeviceObject);
    }

    {
        CLockGuard Guard(&Device->TimeoutsLock);

        if (PcpFindTimeout(Device, pTimerRoutine, pContext) == NULL)
        {
            InsertTailList(&Device->Timeouts, &Timeout->ListEntry);
            return STATUS_SUCCESS;
        }
    }
    ExFreePoolWithTag(Timeout, PCP_TAG);
    return STATUS_UNSUCCESSFUL;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcUnregisterIoTimeout(
    _In_ PDEVICE_OBJECT pDeviceObject,
    _In_ PIO_TIMER_ROUTINE pTimerRoutine,
    _In_ PVOID pContext)
{
    PPCP_DEVICE Device;
    PPCP_TIMEOUT Timeout;

    PAGED_CODE();
    if (pDeviceObject == NULL || pTimerRoutine == NULL)
        return STATUS_INVALID_PARAMETER;
    Device = PcpDevice(pDeviceObject);
    {
        CLockGuard Guard(&Device->TimeoutsLock);

        Timeout = PcpFindTimeout(Device, pTimerRoutine, pContext);
        if (Timeout != NULL)
            RemoveEntryList(&Timeout->ListEntry);
    }
    if (Timeout == NULL)
        return STATUS_NOT_FOUND;
    ExFreePoolWithTag(Timeout, PCP_TAG);
    return STATUS_SUCCESS;
}

static
VOID
PcpStopSubdevices(
    _Inout_ PPCP_DEVICE Device)
{
    PLIST_ENTRY Current;

    PcpAcquireDevice(Device);
    for (Current = Device->Subdevices.Flink; Current != &Device->Subdevices; Current = Current->Flink)
        CONTAINING_RECORD(Current, PCP_SUBDEVICE, ListEntry)->Port->StopStreams();
    PcpReleaseDevice(Device);
}

/* Connections keep the ports they lead to, so they go before the subdevices */
static
VOID
PcpCleanDevice(
    _Inout_ PPCP_DEVICE Device)
{
    PPCP_SUBDEVICE Subdevice;

    PAGED_CODE();
    PcpAcquireDevice(Device);
    while (!IsListEmpty(&Device->Connections))
        PcpFreeConnection(CONTAINING_RECORD(RemoveHeadList(&Device->Connections), PCP_CONNECTION, ListEntry));
    while (!IsListEmpty(&Device->Subdevices))
    {
        Subdevice = CONTAINING_RECORD(RemoveHeadList(&Device->Subdevices), PCP_SUBDEVICE, ListEntry);
        Device->SubdevicesCount--;
        PcpFreeSubdevice(Subdevice);
    }
    ASSERT(Device->SubdevicesCount == 0);
    PcpReleaseDevice(Device);
    PcUnregisterAdapterPowerManagement(Device->DeviceObject);
    PcUnregisterAdapterPnpManagement(Device->DeviceObject);
    if (Device->TimerReady)
        IoStopTimer(Device->DeviceObject);
    while (!IsListEmpty(&Device->Timeouts))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Device->Timeouts), PCP_TIMEOUT, ListEntry), PCP_TAG);
}

static
NTSTATUS
PcpStartDevice(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    CReference<IResourceList> Resources;
    NTSTATUS Status;

    Status = PcForwardIrpSynchronous(Device->DeviceObject, Irp);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = PcNewResourceList(Resources.Out(), NULL, PagedPool, IoStack->Parameters.StartDevice.AllocatedResourcesTranslated,
                               IoStack->Parameters.StartDevice.AllocatedResources);
    if (!NT_SUCCESS(Status))
        return Status;
    Device->PowerState = PowerDeviceD0;
    Status = Device->StartDevice(Device->DeviceObject, Irp, Resources.Get());
    ASSERT(Status != STATUS_PENDING);
    if (!NT_SUCCESS(Status))
        return Status;
    WriteBooleanRelease(&Device->Started, TRUE);
    PcpEnableInterfaces(Device, TRUE);
    return STATUS_SUCCESS;
}

static IO_WORKITEM_ROUTINE_EX PcpFinishStart;

static
VOID
NTAPI
PcpFinishStart(
    _In_ PVOID IoObject,
    _In_opt_ PVOID Context,
    _In_ PIO_WORKITEM WorkItem)
{
    PPCP_DEVICE Device = PcpDevice(static_cast<PDEVICE_OBJECT>(IoObject));
    PIRP Irp = static_cast<PIRP>(Context);

    PAGED_CODE();
    ASSERT(Irp != NULL);
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_START_DEVICE);
    PcpCompleteIrp(Irp, PcpStartDevice(Device, Irp));
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    IoFreeWorkItem(WorkItem);
}

/* The start routine of the adapter driver may take long, and the system starts other devices meanwhile. The work item owns the remove lock */
static
NTSTATUS
PcpQueueStart(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PIO_WORKITEM WorkItem = IoAllocateWorkItem(Device->DeviceObject);

    PAGED_CODE();
    if (WorkItem == NULL)
    {
        PcpCompleteIrp(Irp, STATUS_INSUFFICIENT_RESOURCES);
        IoReleaseRemoveLock(&Device->RemoveLock, Irp);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    IoMarkIrpPending(Irp);
    IoQueueWorkItemEx(WorkItem, PcpFinishStart, DelayedWorkQueue, Irp);
    return STATUS_PENDING;
}

static
VOID
PcpStopDevice(
    _Inout_ PPCP_DEVICE Device)
{
    if (!Device->Started)
        return;
    PcpEnableInterfaces(Device, FALSE);
    WriteBooleanRelease(&Device->Started, FALSE);
    PcpStopSubdevices(Device);
}

static
NTSTATUS
PcpQueryStop(
    _In_ PPCP_DEVICE Device)
{
    PC_REBALANCE_TYPE Rebalance = PcRebalanceNotSupported;

    PcpAcquireDevice(Device);
    if (Device->Pnp != NULL)
        Rebalance = Device->Pnp->GetSupportedRebalanceType();
    if (Rebalance != PcRebalanceNotSupported)
        Device->Pnp->PnpQueryStop();
    PcpReleaseDevice(Device);
    return Rebalance != PcRebalanceNotSupported || Device->SubdevicesCount == 0 ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static
NTSTATUS
PcpRemoveDevice(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    PDEVICE_OBJECT DeviceObject = Device->DeviceObject;
    NTSTATUS Status;

    PcpStopDevice(Device);
    IoReleaseRemoveLockAndWait(&Device->RemoveLock, Irp);
    IoFreeWorkItem(Device->WakeWork);
    PcpCleanDevice(Device);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    Status = IoCallDriver(Device->LowerDevice, Irp);
    IoDetachDevice(Device->LowerDevice);
    static_cast<PPCP_EXTENSION>(DeviceObject->DeviceExtension)->Device = NULL;
    KsFreeDeviceHeader(Device->Header);
    ExFreePoolWithTag(Device, PCP_TAG);
    IoDeleteDevice(DeviceObject);
    return Status;
}

static
NTSTATUS
PcpServicePnp(
    _In_ PPCP_DEVICE Device,
    _In_ PIRP Irp)
{
    NTSTATUS Status;

    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction)
    {
        case IRP_MN_QUERY_CAPABILITIES:
            return PcpCompleteIrp(Irp, PcpQueryCapabilities(Device, Irp));

        case IRP_MN_QUERY_STOP_DEVICE:
            Status = PcpQueryStop(Device);
            if (!NT_SUCCESS(Status))
                return PcpCompleteIrp(Irp, Status);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_CANCEL_STOP_DEVICE:
            PcpAcquireDevice(Device);
            if (Device->Pnp != NULL)
                Device->Pnp->PnpCancelStop();
            PcpReleaseDevice(Device);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_STOP_DEVICE:
            PcpStopDevice(Device);
            if (Device->Pnp != NULL)
                Device->Pnp->PnpStop();
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_SURPRISE_REMOVAL:
            PcpStopDevice(Device);
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Device->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
PcpDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    NTSTATUS Status;

    PAGED_CODE();
    Status = IoAcquireRemoveLock(&Device->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return PcpCompleteIrp(Irp, Status);
    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_REMOVE_DEVICE)
        return PcpRemoveDevice(Device, Irp);
    if (IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_START_DEVICE)
        return PcpQueueStart(Device, Irp);
    Status = PcpServicePnp(Device, Irp);
    IoReleaseRemoveLock(&Device->RemoveLock, Irp);
    return Status;
}

static
NTSTATUS
NTAPI
PcpDispatchPowerIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    NTSTATUS Status;

    Status = IoAcquireRemoveLock(&Device->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
        if (Stack->MinorFunction == IRP_MN_SET_POWER && Stack->Parameters.Power.Type == SystemPowerState)
            Status = STATUS_SUCCESS;
        PoStartNextPowerIrp(Irp);
        return PcpCompleteIrp(Irp, Status);
    }
    return PcpDispatchPower(Device, Irp);
}

static
NTSTATUS
NTAPI
PcpDispatchSystemControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PAGED_CODE();
    return KsDefaultForwardIrp(DeviceObject, Irp);
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRegisterAdapterPnpManagement(
    _In_ PUNKNOWN Unknown,
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    IAdapterPnpManagement *Pnp;
    NTSTATUS Status;

    PAGED_CODE();
    Status = Unknown->QueryInterface(IID_IAdapterPnpManagement, reinterpret_cast<PVOID *>(&Pnp));
    if (!NT_SUCCESS(Status))
        return Status;
    PcpAcquireDevice(Device);
    Status = Device->Pnp == NULL ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;
    if (NT_SUCCESS(Status))
        Device->Pnp = Pnp;
    PcpReleaseDevice(Device);
    if (!NT_SUCCESS(Status))
        Pnp->Release();
    return Status;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcUnregisterAdapterPnpManagement(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPCP_DEVICE Device = PcpDevice(DeviceObject);
    IAdapterPnpManagement *Pnp;

    PAGED_CODE();
    PcpAcquireDevice(Device);
    Pnp = Device->Pnp;
    Device->Pnp = NULL;
    PcpReleaseDevice(Device);
    if (Pnp != NULL)
        Pnp->Release();
    return STATUS_SUCCESS;
}

/* TODO: the scheduler does not learn which threads and interrupts carry the streams */
PORTCLASSAPI
NTSTATUS
NTAPI
PcAddStreamResource(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_opt_ PVOID ResourceSet,
    _In_ PPCSTREAMRESOURCE_DESCRIPTOR ResourceDescriptor,
    _Out_ PCSTREAMRESOURCE *ResourceHandle)
{
    PPCSTREAMRESOURCE_DESCRIPTOR Resource;

    PAGED_CODE();
    if (PhysicalDeviceObject == NULL || ResourceSet != NULL || ResourceDescriptor == NULL || ResourceHandle == NULL ||
        ResourceDescriptor->Size != sizeof(*ResourceDescriptor) || ResourceDescriptor->Flags != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Resource = static_cast<PPCSTREAMRESOURCE_DESCRIPTOR>(ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Resource), PCP_TAG));
    if (Resource == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Resource = *ResourceDescriptor;
    if (Resource->Type == ePcStreamResourceThread)
        ObReferenceObject(Resource->Resource.Thread);
    *ResourceHandle = reinterpret_cast<PCSTREAMRESOURCE>(Resource);
    return STATUS_SUCCESS;
}

PORTCLASSAPI
NTSTATUS
NTAPI
PcRemoveStreamResource(
    _In_ PCSTREAMRESOURCE ResourceHandle)
{
    PPCSTREAMRESOURCE_DESCRIPTOR Resource = reinterpret_cast<PPCSTREAMRESOURCE_DESCRIPTOR>(ResourceHandle);

    PAGED_CODE();
    if (Resource == NULL || Resource->Size != sizeof(*Resource))
        return STATUS_INVALID_PARAMETER;
    if (Resource->Type == ePcStreamResourceThread)
        ObDereferenceObject(Resource->Resource.Thread);
    ExFreePoolWithTag(Resource, PCP_TAG);
    return STATUS_SUCCESS;
}
