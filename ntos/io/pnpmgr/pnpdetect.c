/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Letting a legacy driver report what it found by itself
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include <umpnpmgr/sysguid.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

/* The names of the INTERFACE_TYPE values, in their order */
static const PCWSTR IopInterfaceTypeNames[MaximumInterfaceType] =
{
    L"Internal", L"Isa", L"Eisa", L"MicroChannel", L"TurboChannel", L"PCIBus",
    L"VMEBus", L"NuBus", L"PCMCIABus", L"CBus", L"MPIBus", L"MPSABus",
    L"ProcessorInternal", L"InternalPowerBus", L"PNPISABus", L"PNPBus", L"Vmcs",
    L"ACPIBus"
};

/* A driver without a service key, as IoCreateDriver makes them, goes by the last part of its object name */
static
BOOLEAN
IopGetDetectedServiceName(
    _In_ PDRIVER_OBJECT DriverObject,
    _Out_ PUNICODE_STRING ServiceName)
{
    PEXTENDED_DRIVER_EXTENSION Extension = IoGetDrvObjExtension(DriverObject);
    USHORT Count;

    *ServiceName = Extension->ServiceKeyName.Length != 0 ?
                   Extension->ServiceKeyName : DriverObject->DriverName;

    for (Count = ServiceName->Length / sizeof(WCHAR); Count > 0; Count--)
    {
        if (ServiceName->Buffer[Count - 1] == OBJ_NAME_PATH_SEPARATOR) break;
    }

    ServiceName->Buffer += Count;
    ServiceName->Length -= Count * sizeof(WCHAR);
    ServiceName->MaximumLength = ServiceName->Length;

    return ServiceName->Length != 0;
}

/* DETECTED<interface of the first listed bus, Internal without one>\<service> and DETECTED\<service> */
static
NTSTATUS
IopBuildDetectedIds(
    _In_ PCUNICODE_STRING ServiceName,
    _In_opt_ PCM_RESOURCE_LIST ResourceList,
    _Out_ PWSTR *CompatibleIds,
    _Out_ PULONG Size)
{
    INTERFACE_TYPE Interface = Internal;
    PWSTR Buffer;
    size_t Remaining;
    PWSTR Second;
    NTSTATUS Status;

    *CompatibleIds = NULL;
    *Size = 0;

    if (ResourceList != NULL && ResourceList->Count != 0 &&
        ResourceList->List[0].InterfaceType > InterfaceTypeUndefined &&
        ResourceList->List[0].InterfaceType < MaximumInterfaceType)
    {
        Interface = ResourceList->List[0].InterfaceType;
    }

    Remaining = (2 * (sizeof(L"DETECTED\\") + ServiceName->Length) +
                 wcslen(IopInterfaceTypeNames[Interface]) * sizeof(WCHAR) +
                 sizeof(WCHAR));

    Buffer = ExAllocatePoolZero(PagedPool, Remaining, TAG_IO);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlStringCbPrintfW(Buffer, Remaining, L"DETECTED%ws\\%wZ",
                                IopInterfaceTypeNames[Interface], ServiceName);
    if (NT_SUCCESS(Status))
    {
        Second = Buffer + wcslen(Buffer) + 1;
        Status = RtlStringCbPrintfW(Second,
                                    Remaining - (Second - Buffer) * sizeof(WCHAR),
                                    L"DETECTED\\%wZ",
                                    ServiceName);
        *Size = (ULONG)((Second - Buffer) + wcslen(Second) + 2) * sizeof(WCHAR);
    }

    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_IO);
        *Size = 0;
        return Status;
    }

    *CompatibleIds = Buffer;
    return STATUS_SUCCESS;
}

static
NTSTATUS
IopCreateDetectedDeviceNode(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PCM_RESOURCE_LIST ResourceList,
    _Out_ PDEVICE_OBJECT *PhysicalDeviceObject,
    _Out_ PDEVICE_NODE *DeviceNode)
{
    UNICODE_STRING InstancePath;
    UNICODE_STRING ServiceName;
    PDEVICE_OBJECT Pdo = NULL;
    PWSTR CompatibleIds;
    PDEVICE_NODE Node;
    NTSTATUS Status;
    ULONG Size;

    PAGED_CODE();

    *PhysicalDeviceObject = NULL;
    *DeviceNode = NULL;

    if (!IopGetDetectedServiceName(DriverObject, &ServiceName))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = IopBuildDetectedIds(&ServiceName, ResourceList, &CompatibleIds, &Size);
    if (!NT_SUCCESS(Status)) return Status;

    RtlInitEmptyUnicodeString(&InstancePath, NULL, 0);

    Status = PnpRootCreateDevice(&ServiceName, CompatibleIds, Size, &Pdo, &InstancePath);
    ExFreePoolWithTag(CompatibleIds, TAG_IO);
    if (!NT_SUCCESS(Status)) return Status;

    Node = PipAllocateDeviceNode(Pdo);
    if (Node == NULL)
    {
        if (InstancePath.Buffer != NULL) ExFreePool(InstancePath.Buffer);
        PnpRootRetireDevice(Pdo);
        IoDeleteDevice(Pdo);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Node->InstancePath = InstancePath;

    PiSetDevNodeFlag(Node, DNF_MADEUP | DNF_ENUMERATED | DNF_IDS_QUERIED);

    /* A reporting driver with an AddDevice routine is a PnP driver, not a legacy one */
    if (DriverObject->DriverExtension->AddDevice == NULL) PiSetDevNodeFlag(Node, DNF_LEGACY_DRIVER);

    if (IopRootDeviceNode != NULL) PiInsertDevNode(Node, IopRootDeviceNode);

    *PhysicalDeviceObject = Pdo;
    *DeviceNode = Node;

    return STATUS_SUCCESS;
}

/* A reported device's identifiers are not queried, so its instance key gets them here,
   with the reporting driver's service, which is the full object name of a driver without a service key */
static
VOID
IopSaveDetectedIds(
    _In_ HANDLE InstanceKey,
    _In_ PDRIVER_OBJECT DriverObject,
    _In_opt_ PCM_RESOURCE_LIST ResourceList)
{
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"CompatibleIDs");
    UNICODE_STRING ServiceValueName = RTL_CONSTANT_STRING(L"Service");
    PEXTENDED_DRIVER_EXTENSION Extension = IoGetDrvObjExtension(DriverObject);
    PUNICODE_STRING Service;
    UNICODE_STRING ServiceName;
    PWSTR CompatibleIds;
    PWSTR ServiceString;
    ULONG Size;

    Service = (Extension->ServiceKeyName.Length != 0) ? &Extension->ServiceKeyName : &DriverObject->DriverName;
    ASSERT((Service->Length % sizeof(WCHAR)) == 0);
    if (Service->Length != 0)
    {
        ServiceString = ExAllocatePoolZero(PagedPool, Service->Length + sizeof(UNICODE_NULL), TAG_IO);
        if (ServiceString != NULL)
        {
            RtlCopyMemory(ServiceString, Service->Buffer, Service->Length);
            ZwSetValueKey(InstanceKey, &ServiceValueName, 0, REG_SZ, ServiceString,
                          Service->Length + sizeof(UNICODE_NULL));
            ExFreePoolWithTag(ServiceString, TAG_IO);
        }
    }

    if (!IopGetDetectedServiceName(DriverObject, &ServiceName)) return;
    if (!NT_SUCCESS(IopBuildDetectedIds(&ServiceName, ResourceList, &CompatibleIds, &Size))) return;

    ZwSetValueKey(InstanceKey, &ValueName, 0, REG_MULTI_SZ, CompatibleIds, Size);
    ExFreePoolWithTag(CompatibleIds, TAG_IO);
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
IoReportDetectedDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ INTERFACE_TYPE LegacyBusType,
    _In_ ULONG BusNumber,
    _In_ ULONG SlotNumber,
    _In_opt_ PCM_RESOURCE_LIST ResourceList,
    _In_opt_ PIO_RESOURCE_REQUIREMENTS_LIST ResourceRequirements,
    _In_ BOOLEAN ResourceAssigned,
    _Inout_ PDEVICE_OBJECT *DeviceObject)
{
    PDEVICE_OBJECT Pdo = NULL;
    PDEVICE_NODE Node = NULL;
    BOOLEAN Created = FALSE;
    NTSTATUS Status;
    HANDLE InstanceKey;
    ULONG Size;

    PAGED_CODE();

    if (*DeviceObject != NULL)
    {
        Pdo = *DeviceObject;
        Node = IopGetDeviceNode(Pdo);
        if (Node == NULL) return STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        Status = IopCreateDetectedDeviceNode(DriverObject, ResourceList, &Pdo, &Node);
        if (!NT_SUCCESS(Status)) return Status;

        Created = TRUE;
    }

    if (ResourceAssigned && ResourceList)
    {
        Status = IopResDbReserve(Node, ResourceList, NULL);
        if (!NT_SUCCESS(Status))
        {
            if (Created)
            {
                IopFreeDeviceNode(Node);
                PnpRootRetireDevice(Pdo);
                IoDeleteDevice(Pdo);
            }
            return Status;
        }
    }

    Node->InterfaceType = LegacyBusType;
    Node->BusNumber = BusNumber;
    Node->ChildInterfaceType = LegacyBusType;
    Node->ChildBusNumber = BusNumber;

    UNREFERENCED_PARAMETER(SlotNumber);

    if (ResourceList != NULL)
    {
        Size = PnpDetermineResourceListSize(ResourceList);

        Node->BootResources = ExAllocatePoolZero(PagedPool,
                                                 Size,
                                                 TAG_IO_RESOURCE);
        if (Node->BootResources != NULL)
        {
            RtlCopyMemory(Node->BootResources, ResourceList, Size);
            PiSetDevNodeFlag(Node, DNF_HAS_BOOT_CONFIG);
        }
    }

    if (ResourceRequirements != NULL)
    {
        Node->ResourceRequirements =
            ExAllocatePoolZero(PagedPool,
                               ResourceRequirements->ListSize,
                               TAG_IO_RESOURCE);
        if (Node->ResourceRequirements != NULL)
        {
            RtlCopyMemory(Node->ResourceRequirements,
                          ResourceRequirements,
                          ResourceRequirements->ListSize);
        }
    }
    else
    {
        PiSetDevNodeFlag(Node, DNF_NO_RESOURCE_REQUIRED);
    }

    if (ResourceAssigned && ResourceList != NULL)
    {
        PCM_RESOURCE_LIST Raw;

        Size = PnpDetermineResourceListSize(ResourceList);

        Raw = ExAllocatePoolZero(PagedPool, Size, TAG_IO_RESOURCE);
        if (Raw != NULL)
        {
            RtlCopyMemory(Raw, ResourceList, Size);
            IopSetDeviceResources(Node, Raw);
        }
    }

    Status = PnpDeviceObjectToDeviceInstance(Pdo,
                                             &InstanceKey,
                                             KEY_ALL_ACCESS);
    if (!NT_SUCCESS(Status))
    {
        UNICODE_STRING KeyPath;
        USHORT Length;
        PWCHAR Buffer;

        static const UNICODE_STRING EnumRoot =
            RTL_CONSTANT_STRING(ENUM_ROOT);

        Length = EnumRoot.Length + sizeof(WCHAR) +
                 Node->InstancePath.Length + sizeof(WCHAR);

        Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_IO);
        if (Buffer != NULL)
        {
            KeyPath.Buffer = Buffer;
            KeyPath.Length = 0;
            KeyPath.MaximumLength = Length;

            RtlAppendUnicodeStringToString(&KeyPath,
                                           (PUNICODE_STRING)&EnumRoot);
            RtlAppendUnicodeToString(&KeyPath, L"\\");
            RtlAppendUnicodeStringToString(&KeyPath, &Node->InstancePath);

            Status = IopCreateDeviceKeyPath(&KeyPath,
                                            REG_OPTION_NON_VOLATILE,
                                            &InstanceKey);

            ExFreePoolWithTag(Buffer, TAG_IO);
        }
    }

    if (NT_SUCCESS(Status))
    {
        UNICODE_STRING ValueName;
        ULONG Value = 1;

        RtlInitUnicodeString(&ValueName, L"Legacy");

        ZwSetValueKey(InstanceKey,
                      &ValueName,
                      0,
                      REG_DWORD,
                      &Value,
                      sizeof(Value));

        IopSetDeviceInstanceData(InstanceKey, Node);

        if (Created) IopSaveDetectedIds(InstanceKey, DriverObject, ResourceList);

        ZwClose(InstanceKey);
    }

    PiSetDevNodeState(Node, DeviceNodeStarted);

    /* A device reported as started is asked for its children like any other */
    if (Created) PiSetDevNodeFlag(Node, DNF_REENUMERATE);

    if (Created) IopQueueDeviceInstallEvent(&GUID_DEVICE_ARRIVAL,
                                            &Node->InstancePath);

    *DeviceObject = Pdo;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoReportRootDevice(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PDEVICE_OBJECT Pdo = NULL;
    PDEVICE_NODE Node = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IopCreateDetectedDeviceNode(DriverObject, NULL, &Pdo, &Node);
    if (!NT_SUCCESS(Status)) return Status;

    PiSetDevNodeFlag(Node, DNF_NO_RESOURCE_REQUIRED | DNF_REENUMERATE);
    PiSetDevNodeState(Node, DeviceNodeStarted);

    IopQueueDeviceInstallEvent(&GUID_DEVICE_ARRIVAL, &Node->InstancePath);

    return STATUS_SUCCESS;
}
