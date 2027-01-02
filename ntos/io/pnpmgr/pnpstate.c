/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Moving a device node from enumerated to started, and back
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include "../pnpio.h"
#include <umpnpmgr/sysguid.h>
#include <wdmguid.h>
#include <devpkey.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

KSPIN_LOCK IopDeviceActionLock;
LIST_ENTRY IopDeviceActionRequestList;
BOOLEAN IopDeviceActionInProgress = FALSE;
WORK_QUEUE_ITEM IopDeviceActionWorkItem;

/* PRIVATE DATA ***************************************************************/

static const UNICODE_STRING IopEnumRootName = RTL_CONSTANT_STRING(ENUM_ROOT);

static const UNICODE_STRING IopServicesName = RTL_CONSTANT_STRING(
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services");

static const UNICODE_STRING IopControlClassName = RTL_CONSTANT_STRING(
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class");

static BOOLEAN IopRemovingRenamedStack = FALSE;

/* PRIVATE FUNCTIONS **********************************************************/

BOOLEAN
PiIsRemovingRenamedStack(VOID)
{
    return IopRemovingRenamedStack;
}

/* The bus driver tells which bus the device sits on and its number there */
static
VOID
PiQueryBusInformation(
    _Inout_ PDEVICE_NODE DeviceNode)
{
    IO_STACK_LOCATION StackLocation;
    PPNP_BUS_INFORMATION Information = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&StackLocation, sizeof(StackLocation));

    StackLocation.MajorFunction = IRP_MJ_PNP;
    StackLocation.MinorFunction = IRP_MN_QUERY_BUS_INFORMATION;

    Status = IopSynchronousCall(DeviceNode->PhysicalDeviceObject,
                                &StackLocation,
                                (PVOID *)&Information);
    if (!NT_SUCCESS(Status) || Information == NULL) return;

    DeviceNode->ChildBusTypeIndex = IopGetBusTypeGuidIndex(&Information->BusTypeGuid);
    DeviceNode->ChildInterfaceType = Information->LegacyBusType;
    DeviceNode->ChildBusNumber = Information->BusNumber;

    ExFreePool(Information);
}

static
NTSTATUS
PiIrpQueryId(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BUS_QUERY_ID_TYPE IdType,
    _Out_ PWSTR *Id)
{
    IO_STACK_LOCATION StackLocation;

    PAGED_CODE();

    *Id = NULL;

    RtlZeroMemory(&StackLocation, sizeof(StackLocation));

    StackLocation.MajorFunction = IRP_MJ_PNP;
    StackLocation.MinorFunction = IRP_MN_QUERY_ID;
    StackLocation.Parameters.QueryId.IdType = IdType;

    return IopSynchronousCall(DeviceNode->PhysicalDeviceObject,
                              &StackLocation,
                              (PVOID *)Id);
}

static
NTSTATUS
PiSetMultiSzValue(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ PWSTR MultiSz)
{
    UNICODE_STRING Name;
    PWCHAR Cursor = MultiSz;
    ULONG Length = 0;

    if (MultiSz == NULL) return STATUS_SUCCESS;

    while (*Cursor != UNICODE_NULL)
    {
        ULONG One = (ULONG)((wcslen(Cursor) + 1) * sizeof(WCHAR));

        Length += One;
        Cursor += One / sizeof(WCHAR);
    }

    Length += sizeof(WCHAR);

    RtlInitUnicodeString(&Name, ValueName);

    return ZwSetValueKey(Key, &Name, 0, REG_MULTI_SZ, MultiSz, Length);
}

/* TRUE when the device was known under other IDs. New IDs are stored only once the choice of a driver is requested:
 * without them the next start of the device sees the change again */
static
BOOLEAN
PiUpdateIds(
    _In_ HANDLE InstanceKey,
    _In_ PWSTR ValueName,
    _In_ PWSTR Ids,
    _Inout_ PBOOLEAN Requested)
{
    PKEY_VALUE_FULL_INFORMATION Stored;
    BOOLEAN Changed = FALSE;
    PCWSTR Id = Ids;
    SIZE_T Length;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(InstanceKey != NULL);
    ASSERT(Ids != NULL);

    while (*Id != UNICODE_NULL) Id += wcslen(Id) + 1;
    Length = (Id - Ids + 1) * sizeof(WCHAR);

    Status = IopGetRegistryValue(InstanceKey, ValueName, &Stored);
    if (NT_SUCCESS(Status))
    {
        Changed = Stored->Type != REG_MULTI_SZ || Stored->DataLength != Length ||
                  RtlCompareMemory((PUCHAR)Stored + Stored->DataOffset, Ids, Length) != Length;
        ExFreePool(Stored);
        if (!Changed || !IopRequestDriverChoice(InstanceKey, Requested)) return FALSE;
    }
    else if (Status != STATUS_OBJECT_NAME_NOT_FOUND)
    {
        return FALSE;
    }

    PiSetMultiSzValue(InstanceKey, ValueName, Ids);
    return Changed;
}

static
ULONG
PiGetDwordValue(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ ULONG Default);

/* The IDs of a device user mode created are in the registry already: its creator asks for the installation */
static
BOOLEAN
PiIsSoftwareDeviceReinstall(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey)
{
    PAGED_CODE();

    if (DeviceNode->Parent != IopRootDeviceNode || !PnpSwIsDevice(DeviceNode->PhysicalDeviceObject)) return FALSE;

    return (PiGetDwordValue(InstanceKey, L"ConfigFlags", 0) & CONFIGFLAG_REINSTALL) != 0;
}

static
NTSTATUS
PiBuildInstancePath(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PWSTR DeviceId,
    _In_ PWSTR InstanceId,
    _In_ BOOLEAN UniqueId)
{
    UNICODE_STRING Prefix;
    UNICODE_STRING Path;
    USHORT Length;
    PWCHAR Buffer;

    PAGED_CODE();

    RtlInitEmptyUnicodeString(&Prefix, NULL, 0);

    /* An identifier the bus cannot promise is unique is made so by its parent */
    if (!UniqueId)
    {
        IopGetParentIdPrefix(DeviceNode, &Prefix);
    }

    Length = (USHORT)((wcslen(DeviceId) + 1) * sizeof(WCHAR)) +
             Prefix.Length + sizeof(WCHAR) +
             (USHORT)((InstanceId != NULL)
                          ? wcslen(InstanceId) * sizeof(WCHAR)
                          : 0) +
             sizeof(WCHAR);

    Buffer = ExAllocatePoolZero(NonPagedPool, Length, TAG_IO_DEVNODE);
    if (Buffer == NULL)
    {
        if (Prefix.Buffer != NULL) ExFreePool(Prefix.Buffer);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Path.Buffer = Buffer;
    Path.Length = 0;
    Path.MaximumLength = Length;

    RtlAppendUnicodeToString(&Path, DeviceId);
    RtlAppendUnicodeToString(&Path, L"\\");

    if (Prefix.Length != 0)
    {
        RtlAppendUnicodeStringToString(&Path, &Prefix);
        if (InstanceId != NULL && *InstanceId != UNICODE_NULL)
            RtlAppendUnicodeToString(&Path, L"&");
    }

    if (Prefix.Buffer != NULL) ExFreePool(Prefix.Buffer);

    if (InstanceId != NULL) RtlAppendUnicodeToString(&Path, InstanceId);

    DeviceNode->InstancePath = Path;

    return STATUS_SUCCESS;
}

static
VOID
PiSetDwordValue(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ ULONG Data)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, ValueName);

    ZwSetValueKey(Key, &Name, 0, REG_DWORD, &Data, sizeof(Data));
}

#define PI_CAPABILITY_RAW_DEVICE_OK 0x00000040

/* The Capabilities value carries the CM_DEVCAP_* bits of cfgmgr32.h */
static
VOID
PiSaveCapabilities(
    _In_ HANDLE InstanceKey,
    _In_ PDEVICE_CAPABILITIES Capabilities)
{
    ULONG Flags = 0;

    if (Capabilities->LockSupported) Flags |= 0x00000001;
    if (Capabilities->EjectSupported) Flags |= 0x00000002;
    if (Capabilities->Removable) Flags |= 0x00000004;
    if (Capabilities->DockDevice) Flags |= 0x00000008;
    if (Capabilities->UniqueID) Flags |= 0x00000010;
    if (Capabilities->SilentInstall) Flags |= 0x00000020;
    if (Capabilities->RawDeviceOK) Flags |= PI_CAPABILITY_RAW_DEVICE_OK;
    if (Capabilities->SurpriseRemovalOK) Flags |= 0x00000080;
    if (Capabilities->HardwareDisabled) Flags |= 0x00000100;
    if (Capabilities->NonDynamic) Flags |= 0x00000200;

    PiSetDwordValue(InstanceKey, L"Capabilities", Flags);

    if (Capabilities->UINumber != MAXULONG)
    {
        PiSetDwordValue(InstanceKey, L"UINumber", Capabilities->UINumber);
    }

    if (Capabilities->Address != MAXULONG)
    {
        PiSetDwordValue(InstanceKey, L"Address", Capabilities->Address);
    }
}

/*
 * Every device belongs to a container: the one its bus names for it, the one
 * its parent belongs to, or, at the root of the tree, the machine itself.
 * The GUID of the machine's container is the one Windows uses for it.
 */
static
VOID
PiSaveContainerId(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey)
{
    static CONST UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"ContainerID");
    static CONST GUID MachineContainer =
        {0x00000000, 0x0000, 0x0000, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}};
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    UNICODE_STRING ContainerId;
    PDEVICE_NODE Parent;
    HANDLE ParentKey;
    PWSTR Queried = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    /* What the bus says about its child comes first */
    Status = PiIrpQueryId(DeviceNode, BusQueryContainerID, &Queried);
    if (NT_SUCCESS(Status) && Queried != NULL && Queried[0] != UNICODE_NULL)
    {
        RtlInitUnicodeString(&ContainerId, Queried);
        ZwSetValueKey(InstanceKey,
                      (PUNICODE_STRING)&ValueName,
                      0,
                      REG_SZ,
                      ContainerId.Buffer,
                      ContainerId.Length + sizeof(WCHAR));
        ExFreePool(Queried);
        return;
    }

    if (Queried != NULL) ExFreePool(Queried);

    /* Otherwise the device is part of whatever its parent is part of */
    Parent = DeviceNode->Parent;
    if (Parent != NULL && Parent->InstancePath.Length != 0 &&
        NT_SUCCESS(PnpDeviceObjectToDeviceInstance(Parent->PhysicalDeviceObject,
                                                   &ParentKey,
                                                   KEY_READ)))
    {
        Status = IopGetRegistryValue(ParentKey, L"ContainerID", &Information);
        ZwClose(ParentKey);

        if (NT_SUCCESS(Status))
        {
            if (Information->Type == REG_SZ && Information->DataLength != 0)
            {
                ZwSetValueKey(InstanceKey,
                              (PUNICODE_STRING)&ValueName,
                              0,
                              REG_SZ,
                              (PUCHAR)Information + Information->DataOffset,
                              Information->DataLength);
                ExFreePool(Information);
                return;
            }

            ExFreePool(Information);
        }
    }

    Status = RtlStringFromGUID(&MachineContainer, &ContainerId);
    if (!NT_SUCCESS(Status)) return;

    ZwSetValueKey(InstanceKey,
                  (PUNICODE_STRING)&ValueName,
                  0,
                  REG_SZ,
                  ContainerId.Buffer,
                  ContainerId.Length + sizeof(WCHAR));

    RtlFreeUnicodeString(&ContainerId);
}

/* A device plugged in again while its old stack still waits for its last close takes the instance name, and the
 * old node waits on without one (Windows 11) */
static
VOID
PiTakeInstanceName(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_NODE Node = IopRootDeviceNode;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&IopDeviceTreeResource, TRUE);

    while (Node != NULL)
    {
        if (Node != DeviceNode &&
            (Node->State == DeviceNodeRemovePendingCloses || Node->State == DeviceNodeDeletePendingCloses) &&
            PiCompareInstancePath(&Node->InstancePath, &DeviceNode->InstancePath) == 0)
        {
            Node->InstancePath.Length = 0;
        }

        if (Node->Child != NULL)
        {
            Node = Node->Child;
            continue;
        }

        while (Node != NULL && Node->Sibling == NULL)
        {
            Node = Node->Parent;
        }

        if (Node != NULL) Node = Node->Sibling;
    }

    ExReleaseResourceLite(&IopDeviceTreeResource);
    KeLeaveCriticalRegion();
}

/* Every new child's firmware setting is held before any of its siblings is given resources */
static
VOID
PiReserveBootConfiguration(
    _In_ PDEVICE_NODE DeviceNode)
{
    PCM_RESOURCE_LIST BootResources;

    PAGED_CODE();

    if (DeviceNode->BootResources != NULL)
        return;

    if (NT_SUCCESS(PiIrpQueryResources(DeviceNode, &BootResources)) && BootResources != NULL)
    {
        NTSTATUS Status = IopResDbReserveBoot(DeviceNode, BootResources);

        if (!NT_SUCCESS(Status))
        {
            DPRINT1("PnP: cannot reserve boot configuration for %p (%lx)\n", DeviceNode->PhysicalDeviceObject, Status);
            ExFreePool(BootResources);
            return;
        }
        DeviceNode->BootResources = BootResources;
        PiSetDevNodeFlag(DeviceNode, DNF_HAS_BOOT_CONFIG);
    }
}

static
VOID
PiSaveBootConfiguration(
    _In_ HANDLE InstanceKey,
    _In_ PDEVICE_NODE DeviceNode)
{
    UNICODE_STRING Name;
    HANDLE Key;
    NTSTATUS Status;
    ULONG Size;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(InstanceKey != NULL);
    ASSERT(DeviceNode != NULL);

    if (!DeviceNode->BootResources)
        return;

    ASSERT(DeviceNode->Flags & DNF_HAS_BOOT_CONFIG);
    Size = PnpDetermineResourceListSize(DeviceNode->BootResources);
    ASSERT(Size >= FIELD_OFFSET(CM_RESOURCE_LIST, List));
    RtlInitUnicodeString(&Name, L"LogConf");
    Status = IopCreateRegistryKeyEx(&Key, InstanceKey, &Name, KEY_SET_VALUE, REG_OPTION_NON_VOLATILE, NULL);
    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(&Name, L"BootConfig");
        Status = ZwSetValueKey(Key, &Name, 0, REG_RESOURCE_LIST, DeviceNode->BootResources, Size);
        ZwClose(Key);
    }
    if (!NT_SUCCESS(Status))
        DPRINT1("PnP: cannot save boot configuration for %wZ (%lx)\n", &DeviceNode->InstancePath, Status);
}

static
NTSTATUS
PiQueryAndSaveIds(
    _In_ PDEVICE_NODE DeviceNode,
    _Out_ PHANDLE InstanceKey)
{
    PWSTR DeviceId = NULL;
    PWSTR InstanceId = NULL;
    PWSTR HardwareIds = NULL;
    PWSTR CompatibleIds = NULL;
    DEVICE_CAPABILITIES Capabilities;
    BOOLEAN HaveCapabilities;
    BOOLEAN UniqueId;
    BOOLEAN Arriving;
    BOOLEAN IdsChanged = FALSE, Requested = FALSE;
    UNICODE_STRING KeyPath;
    NTSTATUS Status;
    HANDLE EnumKey;
    PWCHAR Buffer;
    USHORT Length;

    PAGED_CODE();

    *InstanceKey = NULL;

    Status = PiIrpQueryId(DeviceNode, BusQueryDeviceID, &DeviceId);
    if (!NT_SUCCESS(Status) || DeviceId == NULL)
    {
        PiSetDevNodeProblem(DeviceNode, CM_PROB_INVALID_DATA);
        return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
    }

    Status = PiIrpQueryId(DeviceNode, BusQueryInstanceID, &InstanceId);
    if (!NT_SUCCESS(Status)) InstanceId = NULL;

    UniqueId = FALSE;
    HaveCapabilities = NT_SUCCESS(IopQueryDeviceCapabilities(DeviceNode, &Capabilities));
    if (HaveCapabilities)
    {
        UniqueId = (BOOLEAN)Capabilities.UniqueID;
    }

    /* A removed node that is set up again keeps the instance path it was enumerated with */
    Arriving = DeviceNode->InstancePath.Length == 0;
    if (!Arriving)
    {
        Status = STATUS_SUCCESS;
    }
    else
    {
        Status = PiBuildInstancePath(DeviceNode, DeviceId, InstanceId, UniqueId);
        if (NT_SUCCESS(Status)) PiTakeInstanceName(DeviceNode);
    }

    if (InstanceId != NULL) ExFreePool(InstanceId);
    ExFreePool(DeviceId);

    if (!NT_SUCCESS(Status)) return Status;

    Length = IopEnumRootName.Length + sizeof(WCHAR) +
             DeviceNode->InstancePath.Length + sizeof(WCHAR);

    Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_IO);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    KeyPath.Buffer = Buffer;
    KeyPath.Length = 0;
    KeyPath.MaximumLength = Length;

    RtlAppendUnicodeStringToString(&KeyPath,
                                   (PUNICODE_STRING)&IopEnumRootName);
    RtlAppendUnicodeToString(&KeyPath, L"\\");
    RtlAppendUnicodeStringToString(&KeyPath, &DeviceNode->InstancePath);

    Status = IopCreateDeviceKeyPath(&KeyPath,
                                    REG_OPTION_NON_VOLATILE,
                                    &EnumKey);

    ExFreePoolWithTag(Buffer, TAG_IO);

    if (!NT_SUCCESS(Status)) return Status;

    if (HaveCapabilities) PiSaveCapabilities(EnumKey, &Capabilities);

    Status = PiIrpQueryId(DeviceNode, BusQueryHardwareIDs, &HardwareIds);
    if (NT_SUCCESS(Status) && HardwareIds != NULL)
    {
        IdsChanged |= PiUpdateIds(EnumKey, L"HardwareID", HardwareIds, &Requested);
        ExFreePool(HardwareIds);
    }

    Status = PiIrpQueryId(DeviceNode, BusQueryCompatibleIDs, &CompatibleIds);
    if (NT_SUCCESS(Status) && CompatibleIds != NULL)
    {
        IdsChanged |= PiUpdateIds(EnumKey, L"CompatibleIDs", CompatibleIds, &Requested);
        ExFreePool(CompatibleIds);
    }

    if (PiIsSoftwareDeviceReinstall(DeviceNode, EnumKey)) IdsChanged = Requested = TRUE;

    PiSaveContainerId(DeviceNode, EnumKey);

    ASSERT(DeviceNode->InstancePath.Length != 0);
    ASSERT(DeviceNode->PhysicalDeviceObject != NULL);
    ASSERT(DeviceNode->Parent != NULL);
    /* A device the registry knows no driver for, or that returned as another one, is configured from the driver database */
    if (IopConfigureDeviceFromDriverDatabase(DeviceNode, IdsChanged, Requested))
    {
        LARGE_INTEGER Now, First;
        ULONG Size;
        DEVPROPTYPE Type;

        KeQuerySystemTime(&Now);
        Status = IoGetDevicePropertyData(DeviceNode->PhysicalDeviceObject, &DEVPKEY_Device_FirstInstallDate, 0, 0, sizeof(First), &First, &Size, &Type);
        if (Status == STATUS_OBJECT_NAME_NOT_FOUND)
            PiSetInstanceProperty(EnumKey, &DEVPKEY_Device_FirstInstallDate, DEVPROP_TYPE_FILETIME, sizeof(Now), &Now);
        PiSetInstanceProperty(EnumKey, &DEVPKEY_Device_InstallDate, DEVPROP_TYPE_FILETIME, sizeof(Now), &Now);
    }

    if (Arriving && DeviceNode->Parent != IopRootDeviceNode)
    {
        LARGE_INTEGER Now;

        KeQuerySystemTime(&Now);
        PiSetInstanceProperty(EnumKey, &DEVPKEY_Device_LastArrivalDate, DEVPROP_TYPE_FILETIME, sizeof(Now), &Now);
    }

    PiQueryBusInformation(DeviceNode);

    PiReserveBootConfiguration(DeviceNode);
    PiSaveBootConfiguration(EnumKey, DeviceNode);

    /* The capability query came before the bus was known */
    if (HaveCapabilities) PiUpdateRemovalPolicy(DeviceNode, (BOOLEAN)Capabilities.Removable);

    PiSetDevNodeText(DeviceNode, EnumKey);
    IopSetDeviceInstanceData(EnumKey, DeviceNode);

    PiSetDevNodeFlag(DeviceNode, DNF_IDS_QUERIED);

    *InstanceKey = EnumKey;

    return STATUS_SUCCESS;
}

typedef struct _PI_DRIVER_LIST
{
    PDRIVER_OBJECT *Drivers;
    ULONG Count;
    ULONG Capacity;
    ULONG FunctionIndex;
} PI_DRIVER_LIST, *PPI_DRIVER_LIST;

static
NTSTATUS
PiDriverListAppend(
    _Inout_ PPI_DRIVER_LIST List,
    _In_ PDRIVER_OBJECT DriverObject)
{
    PDRIVER_OBJECT *Drivers;
    ULONG Capacity;

    if (List->Count == List->Capacity)
    {
        Capacity = (List->Capacity == 0) ? 4 : List->Capacity * 2;

        Drivers = ExAllocatePoolZero(NonPagedPool,
                                     Capacity * sizeof(PDRIVER_OBJECT),
                                     TAG_IO_DEVNODE);
        if (Drivers == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        if (List->Drivers != NULL)
        {
            RtlCopyMemory(Drivers, List->Drivers, List->Count * sizeof(PDRIVER_OBJECT));
            ExFreePoolWithTag(List->Drivers, TAG_IO_DEVNODE);
        }

        List->Drivers = Drivers;
        List->Capacity = Capacity;
    }

    List->Drivers[List->Count++] = DriverObject;
    return STATUS_SUCCESS;
}

static
VOID
PiDriverListFree(
    _Inout_ PPI_DRIVER_LIST List)
{
    ULONG Index;

    for (Index = 0; Index < List->Count; Index++)
    {
        ObDereferenceObject(List->Drivers[Index]);
    }

    if (List->Drivers != NULL) ExFreePoolWithTag(List->Drivers, TAG_IO_DEVNODE);

    RtlZeroMemory(List, sizeof(*List));
}

static
BOOLEAN
PiIsServiceDisabled(
    _In_ HANDLE ServiceKey)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    BOOLEAN Disabled = FALSE;

    PAGED_CODE();

    if (!NT_SUCCESS(IopGetRegistryValue(ServiceKey, L"Start", &Information)))
        return FALSE;

    if ((Information->Type == REG_DWORD) &&
        (Information->DataLength == sizeof(ULONG)))
    {
        Disabled = (*(PULONG)((PUCHAR)Information + Information->DataOffset) == SERVICE_DISABLED);
    }

    ExFreePool(Information);
    return Disabled;
}

static
NTSTATUS
PiResolveServiceDriver(
    _In_ PUNICODE_STRING ServiceName,
    _In_ BOOLEAN SafeBootClassAllowed,
    _Out_ PDRIVER_OBJECT *DriverObject,
    _Out_opt_ PBOOLEAN NoServiceKey,
    _Out_opt_ PBOOLEAN Disabled,
    _Out_ PBOOLEAN EntryFailed)
{
    HANDLE ServicesKey;
    HANDLE ServiceKey;
    NTSTATUS Status;

    *DriverObject = NULL;
    *EntryFailed = FALSE;
    if (NoServiceKey != NULL) *NoServiceKey = FALSE;
    if (Disabled != NULL) *Disabled = FALSE;

    Status = IopOpenRegistryKeyEx(&ServicesKey,
                                  NULL,
                                  (PUNICODE_STRING)&IopServicesName,
                                  KEY_READ);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopOpenRegistryKeyEx(&ServiceKey, ServicesKey, ServiceName, KEY_READ);
    ZwClose(ServicesKey);
    if (!NT_SUCCESS(Status))
    {
        if (NoServiceKey != NULL) *NoServiceKey = TRUE;
        return Status;
    }

    if (Disabled != NULL && PiIsServiceDisabled(ServiceKey))
    {
        ZwClose(ServiceKey);
        *Disabled = TRUE;
        return STATUS_DRIVER_UNABLE_TO_LOAD;
    }

    Status = IopLoadDriverForDevice(ServiceKey, SafeBootClassAllowed, DriverObject, EntryFailed);
    ZwClose(ServiceKey);

    ASSERT(NT_SUCCESS(Status) || *DriverObject == NULL);
    return Status;
}

static
NTSTATUS
PiCollectFilters(
    _Inout_ PPI_DRIVER_LIST List,
    _In_opt_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ BOOLEAN SafeBootClassAllowed)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    PUNICODE_STRING Filters = NULL;
    PDRIVER_OBJECT DriverObject;
    BOOLEAN EntryFailed;
    ULONG FilterCount = 0;
    NTSTATUS Status;
    ULONG Index;

    PAGED_CODE();

    if (Key == NULL) return STATUS_SUCCESS;

    Status = IopGetRegistryValue(Key, (PWSTR)ValueName, &Information);
    if (!NT_SUCCESS(Status)) return STATUS_SUCCESS;

    Status = PnpRegMultiSzToUnicodeStrings(Information, &Filters, &FilterCount);
    ExFreePool(Information);
    if (!NT_SUCCESS(Status)) return STATUS_SUCCESS;

    for (Index = 0; Index < FilterCount; Index++)
    {
        Status = PiResolveServiceDriver(&Filters[Index], SafeBootClassAllowed, &DriverObject, NULL, NULL, &EntryFailed);
        if (!NT_SUCCESS(Status))
        {
            /* Before the system drivers can load, the whole stack waits for them */
            if (!PnPBootDriversInitialized) break;

            DPRINT1("PnP: the filter %wZ did not load (%lx)\n", &Filters[Index], Status);
            Status = STATUS_SUCCESS;
            continue;
        }

        Status = PiDriverListAppend(List, DriverObject);
        if (!NT_SUCCESS(Status))
        {
            ObDereferenceObject(DriverObject);
            break;
        }
    }

    PnpFreeUnicodeStringList(Filters, FilterCount);
    return Status;
}

static
ULONG
PiGetDwordValue(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _In_ ULONG Default)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    ULONG Value = Default;

    PAGED_CODE();

    if (!NT_SUCCESS(IopGetRegistryValue(Key, (PWSTR)ValueName, &Information)))
        return Default;

    if ((Information->Type == REG_DWORD) &&
        (Information->DataLength == sizeof(ULONG)))
    {
        Value = *(PULONG)((PUCHAR)Information + Information->DataOffset);
    }

    ExFreePool(Information);
    return Value;
}

/* TODO: a driver that is refused with STATUS_DRIVER_BLOCKED counts as one that could not be loaded, not as CM_PROB_DRIVER_BLOCKED */
static
ULONG
PiGetDriverLoadProblem(
    _In_ NTSTATUS Status,
    _In_ BOOLEAN EntryFailed)
{
    ASSERT(!NT_SUCCESS(Status));

    if (EntryFailed)
        return CM_PROB_FAILED_DRIVER_ENTRY;
    if (Status == STATUS_INVALID_IMAGE_HASH)
        return CM_PROB_UNSIGNED_DRIVER;
    if (Status == STATUS_IMAGE_ALREADY_LOADED)
        return CM_PROB_DRIVER_FAILED_PRIOR_UNLOAD;
    return CM_PROB_DRIVER_FAILED_LOAD;
}

static
NTSTATUS
PiCollectFunctionDriver(
    _Inout_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey,
    _In_ BOOLEAN SafeBootClassAllowed,
    _Inout_ PPI_DRIVER_LIST List)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    PDRIVER_OBJECT DriverObject;
    UNICODE_STRING ServiceName;
    BOOLEAN NoServiceKey;
    BOOLEAN Disabled;
    BOOLEAN EntryFailed;
    NTSTATUS Status;
    PWCHAR Buffer;

    PAGED_CODE();

    Status = IopGetRegistryValue(InstanceKey, L"Service", &Information);
    if (!NT_SUCCESS(Status)) Information = NULL;

    if (Information == NULL ||
        Information->Type != REG_SZ ||
        Information->DataLength <= sizeof(WCHAR))
    {
        if (Information != NULL) ExFreePool(Information);

        PiSetDevNodeFlag(DeviceNode, DNF_NO_SERVICE);
        return STATUS_SUCCESS;
    }

    PiClearDevNodeFlag(DeviceNode, DNF_NO_SERVICE);

    ServiceName.Buffer = (PWCHAR)((PUCHAR)Information + Information->DataOffset);
    ServiceName.Length = (USHORT)(Information->DataLength - sizeof(WCHAR));
    ServiceName.MaximumLength = ServiceName.Length;

    if (DeviceNode->ServiceName.Buffer == NULL)
    {
        Buffer = ExAllocatePoolZero(NonPagedPool,
                                    ServiceName.Length + sizeof(WCHAR),
                                    TAG_IO_DEVNODE);
        if (Buffer != NULL)
        {
            RtlCopyMemory(Buffer, ServiceName.Buffer, ServiceName.Length);

            DeviceNode->ServiceName.Buffer = Buffer;
            DeviceNode->ServiceName.Length = ServiceName.Length;
            DeviceNode->ServiceName.MaximumLength = ServiceName.Length + sizeof(WCHAR);
        }
    }

    Status = PiResolveServiceDriver(&ServiceName, SafeBootClassAllowed, &DriverObject, &NoServiceKey, &Disabled, &EntryFailed);
    ExFreePool(Information);

    if (NoServiceKey)
    {
        PiSetDevNodeProblem(DeviceNode, CM_PROB_DEVICE_NOT_THERE);
        return Status;
    }

    if (Disabled)
    {
        ASSERT(!NT_SUCCESS(Status));
        ASSERT(DriverObject == NULL);
        PiSetDevNodeProblem(DeviceNode, CM_PROB_DISABLED_SERVICE);
        return Status;
    }

    if (!NT_SUCCESS(Status))
    {
        /* Only boot drivers run before the system root exists; the device gets another pass */
        if (PnPBootDriversInitialized)
        {
            PiSetDevNodeProblemStatus(DeviceNode, PiGetDriverLoadProblem(Status, EntryFailed), Status);
        }

        return Status;
    }

    Status = PiDriverListAppend(List, DriverObject);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(DriverObject);
        return Status;
    }

    List->FunctionIndex = List->Count - 1;
    return STATUS_SUCCESS;
}

HANDLE
PiOpenDeviceClassKey(
    _In_ HANDLE InstanceKey)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    UNICODE_STRING ClassName;
    HANDLE ClassRoot;
    HANDLE ClassKey = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IopGetRegistryValue(InstanceKey, L"ClassGUID", &Information);
    if (!NT_SUCCESS(Status)) return NULL;

    if (Information->Type == REG_SZ && Information->DataLength > sizeof(WCHAR))
    {
        ClassName.Buffer = (PWCHAR)((PUCHAR)Information + Information->DataOffset);
        ClassName.Length = (USHORT)(Information->DataLength - sizeof(WCHAR));
        ClassName.MaximumLength = ClassName.Length;

        Status = IopOpenRegistryKeyEx(&ClassRoot,
                                      NULL,
                                      (PUNICODE_STRING)&IopControlClassName,
                                      KEY_READ);
        if (NT_SUCCESS(Status))
        {
            Status = IopOpenRegistryKeyEx(&ClassKey, ClassRoot, &ClassName, KEY_READ);
            if (!NT_SUCCESS(Status)) ClassKey = NULL;

            ZwClose(ClassRoot);
        }
    }

    ExFreePool(Information);
    return ClassKey;
}

/* In safe mode a device of a listed class may load every driver of its stack */
static
BOOLEAN
PiIsSafeBootDeviceClass(
    _In_ HANDLE InstanceKey)
{
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    UNICODE_STRING ClassGuid;
    BOOLEAN Allowed = FALSE;

    PAGED_CODE();

    if (InitSafeBootMode == 0) return FALSE;

    if (!NT_SUCCESS(IopGetRegistryValue(InstanceKey, L"ClassGUID", &Information))) return FALSE;

    if ((Information->Type == REG_SZ) && (Information->DataLength > sizeof(WCHAR)))
    {
        ClassGuid.Buffer = (PWCHAR)((PUCHAR)Information + Information->DataOffset);
        ClassGuid.Length = (USHORT)(Information->DataLength - sizeof(WCHAR));
        ClassGuid.MaximumLength = ClassGuid.Length;

        Allowed = IopIsSafeBootDeviceClass(&ClassGuid);
    }

    ExFreePool(Information);
    return Allowed;
}

/* Every driver of the stack is found before any of them sees the device */
static
NTSTATUS
PiCollectDeviceDrivers(
    _Inout_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey,
    _In_opt_ HANDLE ClassKey,
    _In_ BOOLEAN SafeBootClassAllowed,
    _Inout_ PPI_DRIVER_LIST List)
{
    NTSTATUS Status;

    Status = PiCollectFilters(List, InstanceKey, L"LowerFilters", SafeBootClassAllowed);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PiCollectFilters(List, ClassKey, L"LowerFilters", SafeBootClassAllowed);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PiCollectFunctionDriver(DeviceNode, InstanceKey, SafeBootClassAllowed, List);
    if (!NT_SUCCESS(Status)) return Status;

    Status = PiCollectFilters(List, InstanceKey, L"UpperFilters", SafeBootClassAllowed);
    if (!NT_SUCCESS(Status)) return Status;

    return PiCollectFilters(List, ClassKey, L"UpperFilters", SafeBootClassAllowed);
}

/* An installation configured the device: it has its driver key and is not marked for another one */
static
BOOLEAN
PiIsDeviceConfigured(
    _In_ HANDLE InstanceKey,
    _In_ ULONG ConfigFlags)
{
    PKEY_VALUE_FULL_INFORMATION Information;
    BOOLEAN Configured;

    PAGED_CODE();

    if (ConfigFlags & (CONFIGFLAG_REINSTALL | CONFIGFLAG_FAILEDINSTALL)) return FALSE;
    if (!NT_SUCCESS(IopGetRegistryValue(InstanceKey, L"Driver", &Information))) return FALSE;

    Configured = (Information->Type == REG_SZ) && (Information->DataLength > sizeof(WCHAR));
    ExFreePool(Information);
    return Configured;
}

#if DBG
static
BOOLEAN
PiStackHoldsListedDriver(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ const PI_DRIVER_LIST *List)
{
    PDEVICE_OBJECT Device;
    BOOLEAN Found = FALSE;
    KIRQL OldIrql;
    ULONG Index;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);
    for (Device = PhysicalDeviceObject->AttachedDevice; Device != NULL && !Found; Device = Device->AttachedDevice)
    {
        for (Index = 0; Index < List->Count && !Found; Index++)
            Found = (Device->DriverObject == List->Drivers[Index]);
    }
    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
    return Found;
}
#endif

/* The HAL records the PCI functions the kernel debugger took for this boot under the volatile PCI\Debug key */
static
BOOLEAN
PiIsKernelDebuggerDevice(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey)
{
    UNICODE_STRING DebugKeyName =
        RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\PCI\\Debug");
    struct
    {
        KEY_BASIC_INFORMATION Information;
        WCHAR Name[16];
    } Entry;
    UNICODE_STRING EntryName;
    PCI_SLOT_NUMBER Slot;
    HANDLE DebugKey;
    HANDLE EntryKey;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;
    ULONG ResultLength;
    ULONG Address;
    ULONG Index;
    GUID BusType;

    PAGED_CODE();
    ASSERT(InstanceKey != NULL);

    if (!NT_SUCCESS(PnpBusTypeGuidGet(DeviceNode->ChildBusTypeIndex, &BusType)) ||
        !IsEqualGUID(&BusType, &GUID_BUS_TYPE_PCI))
    {
        return FALSE;
    }

    Address = PiGetDwordValue(InstanceKey, L"Address", MAXULONG);
    if (Address == MAXULONG) return FALSE;

    if (!NT_SUCCESS(IopOpenRegistryKeyEx(&DebugKey, NULL, &DebugKeyName, KEY_READ))) return FALSE;

    /* FIXME: the HAL's record names no PCI segment, so the same bus and slot on another segment also matches */
    for (Index = 0; !Found; Index++)
    {
        Status = ZwEnumerateKey(DebugKey, Index, KeyBasicInformation, &Entry, sizeof(Entry), &ResultLength);
        if (Status == STATUS_BUFFER_OVERFLOW || Status == STATUS_BUFFER_TOO_SMALL) continue;
        if (!NT_SUCCESS(Status)) break;

        ASSERT(Entry.Information.NameLength <= sizeof(Entry) - FIELD_OFFSET(KEY_BASIC_INFORMATION, Name));
        EntryName.Buffer = Entry.Information.Name;
        EntryName.Length = (USHORT)Entry.Information.NameLength;
        EntryName.MaximumLength = EntryName.Length;
        if (!NT_SUCCESS(IopOpenRegistryKeyEx(&EntryKey, DebugKey, &EntryName, KEY_READ))) continue;

        Slot.u.AsULONG = PiGetDwordValue(EntryKey, L"Slot", MAXULONG);
        Found = (PiGetDwordValue(EntryKey, L"Bus", MAXULONG) == DeviceNode->ChildBusNumber) &&
                (Slot.u.AsULONG != MAXULONG) &&
                (Address == (((ULONG)Slot.u.bits.DeviceNumber << 16) | Slot.u.bits.FunctionNumber));
        ZwClose(EntryKey);
    }

    ZwClose(DebugKey);
    return Found;
}

static
VOID
PiSetStackExtensionFlag(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ ULONG Flag,
    _In_ BOOLEAN Set)
{
    PDEVICE_OBJECT Device;
    KIRQL OldIrql;

    ASSERT(PhysicalDeviceObject != NULL);
    ASSERT(Flag == DOE_START_PENDING || Flag == DOE_REMOVE_PENDING);

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    for (Device = PhysicalDeviceObject; Device != NULL; Device = Device->AttachedDevice)
    {
        if (Set)
            InterlockedOr((PLONG)&IoGetDevObjExtension(Device)->ExtensionFlags, Flag);
        else
            InterlockedAnd((PLONG)&IoGetDevObjExtension(Device)->ExtensionFlags, ~Flag);
    }

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);
}

static
NTSTATUS
PiAttachDeviceDrivers(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey,
    _Out_ PBOOLEAN NullDriver)
{
    PDRIVER_ADD_DEVICE AddDevice;
    PI_DRIVER_LIST List;
    PVOID Previous;
    NTSTATUS AddStatus;
    NTSTATUS Status;
    ULONG ConfigFlags;
    HANDLE ClassKey;
    ULONG Index;

    PAGED_CODE();

    *NullDriver = FALSE;

    /* The kernel debugger keeps its device for the whole boot: no driver is added and the device reports code 53 */
    if (PiIsKernelDebuggerDevice(DeviceNode, InstanceKey))
    {
        ASSERT(DeviceNode->PhysicalDeviceObject != NULL);
        PiSetDevNodeProblem(DeviceNode, CM_PROB_USED_BY_DEBUGGER);
        return STATUS_SUCCESS;
    }

    if (PiGetDwordValue(InstanceKey, L"ConfigFlags", 0) & CONFIGFLAG_DISABLED)
    {
        PiSetDevNodeProblem(DeviceNode, CM_PROB_DISABLED);
        return STATUS_SUCCESS;
    }

    if (LbpWaitingForController(DeviceNode->PhysicalDeviceObject))
    {
        PiSetDevNodeProblem(DeviceNode, CM_PROB_WAITING_ON_DEPENDENCY);
        return STATUS_SUCCESS;
    }

    RtlZeroMemory(&List, sizeof(List));
    List.FunctionIndex = MAXULONG;

    ClassKey = PiOpenDeviceClassKey(InstanceKey);

    Status = PiCollectDeviceDrivers(DeviceNode,
                                    InstanceKey,
                                    ClassKey,
                                    PiIsSafeBootDeviceClass(InstanceKey),
                                    &List);

    /*
     * A device with nothing to drive it is not a device that runs: it waits
     * for an installation, and only a bus that says its children may run raw
     * lets one start without a function driver.
     */
    if (NT_SUCCESS(Status) &&
        (List.FunctionIndex == MAXULONG) &&
        !(PiGetDwordValue(InstanceKey, L"Capabilities", 0) & PI_CAPABILITY_RAW_DEVICE_OK))
    {
        PIO_RESOURCE_REQUIREMENTS_LIST Requirements;

        ASSERT(DeviceNode->PhysicalDeviceObject != NULL);
        if (!DeviceNode->ResourceRequirements &&
            NT_SUCCESS(PiIrpQueryResourceRequirements(DeviceNode, &Requirements)) && Requirements)
        {
            ASSERT(Requirements->ListSize >= FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List));
            DeviceNode->ResourceRequirements = Requirements;
            PiSetDevNodeFlag(DeviceNode, DNF_RESOURCE_REQUIREMENTS_NEED_FILTERED);
        }

        ConfigFlags = PiGetDwordValue(InstanceKey, L"ConfigFlags", 0);

        /* Configured with a null driver (AddService = ,2): Windows 11 leaves it down, without a problem */
        if (PiIsDeviceConfigured(InstanceKey, ConfigFlags))
        {
            *NullDriver = TRUE;
        }
        else
        {
            /* FIXME: Windows 11 leaves a device user mode created under the root without a problem until it is set up */
            PiSetDevNodeProblem(DeviceNode, CM_PROB_FAILED_INSTALL);

            /* Windows 11 never offers a device user mode created under the root (CM_Create_DevInst) */
            if (!(ConfigFlags & CONFIGFLAG_FAILEDINSTALL) && DeviceNode->Parent != IopRootDeviceNode)
            {
                IopQueueDeviceInstallEvent(&GUID_DEVICE_ENUMERATED, &DeviceNode->InstancePath);
            }
        }

        /* A device that cannot run gets no stack, its filters included */
        List.Count = 0;
    }

    /* A bus filter may already hold a PDO filter here; a failed stack of the device's own drivers was removed */
    ASSERT(!NT_SUCCESS(Status) || !PiStackHoldsListedDriver(DeviceNode->PhysicalDeviceObject, &List));

    /* What attaches from here on takes the flag over from the device below it */
    if (NT_SUCCESS(Status) && !*NullDriver && !(DeviceNode->Flags & DNF_HAS_PROBLEM))
        PiSetStackExtensionFlag(DeviceNode->PhysicalDeviceObject, DOE_START_PENDING, TRUE);

    Previous = InterlockedExchangePointer((PVOID *)&IopDeviceNodeAddingDrivers, DeviceNode);
    ASSERT(Previous == NULL);
    for (Index = 0; NT_SUCCESS(Status) && Index < List.Count; Index++)
    {
        AddDevice = IoGetDrvObjExtension(List.Drivers[Index])->AddDevice;
        if (AddDevice == NULL) continue;

        AddStatus = AddDevice(List.Drivers[Index], DeviceNode->PhysicalDeviceObject);
        if (Index == List.FunctionIndex && !NT_SUCCESS(AddStatus))
        {
            PiSetDevNodeProblem(DeviceNode, CM_PROB_FAILED_ADD);
            Status = AddStatus;
        }
    }
    Previous = InterlockedExchangePointer((PVOID *)&IopDeviceNodeAddingDrivers, NULL);
    ASSERT(Previous == DeviceNode);

    PiDriverListFree(&List);

    if (ClassKey != NULL) ZwClose(ClassKey);

    return Status;
}

#define SDDL_REVISION_1 1

static
PKEY_VALUE_FULL_INFORMATION
PiQueryClassSecurity(
    _In_ HANDLE InstanceKey)
{
    UNICODE_STRING ClassRootName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\Class");
    UNICODE_STRING PropertiesName = RTL_CONSTANT_STRING(L"Properties");
    PKEY_VALUE_FULL_INFORMATION ClassGuid, Security = NULL;
    UNICODE_STRING GuidName;
    HANDLE ClassRoot, ClassKey, PropertiesKey;
    NTSTATUS Status;

    PAGED_CODE();

    if (!NT_SUCCESS(IopGetRegistryValue(InstanceKey, REGSTR_VAL_CLASSGUID, &ClassGuid)))
        return NULL;
    if (ClassGuid->Type != REG_SZ || ClassGuid->DataLength < sizeof(WCHAR) || ClassGuid->DataLength > MAXUSHORT)
    {
        ExFreePool(ClassGuid);
        return NULL;
    }
    GuidName.Buffer = (PWCHAR)((PUCHAR)ClassGuid + ClassGuid->DataOffset);
    GuidName.Length = (USHORT)(ClassGuid->DataLength - sizeof(WCHAR));
    GuidName.MaximumLength = (USHORT)ClassGuid->DataLength;
    while (GuidName.Length && !GuidName.Buffer[GuidName.Length / sizeof(WCHAR) - 1])
        GuidName.Length -= sizeof(WCHAR);

    Status = IopOpenRegistryKeyEx(&ClassRoot, NULL, &ClassRootName, KEY_READ);
    if (NT_SUCCESS(Status))
    {
        Status = IopOpenRegistryKeyEx(&ClassKey, ClassRoot, &GuidName, KEY_READ);
        ZwClose(ClassRoot);
    }
    ExFreePool(ClassGuid);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = IopOpenRegistryKeyEx(&PropertiesKey, ClassKey, &PropertiesName, KEY_READ);
    ZwClose(ClassKey);
    if (!NT_SUCCESS(Status))
        return NULL;
    if (!NT_SUCCESS(IopGetRegistryValue(PropertiesKey, REGSTR_VAL_DEVICE_SECURITY_DESCRIPTOR, &Security)))
        Security = NULL;
    ZwClose(PropertiesKey);
    return Security;
}

/* A security descriptor the device's registry holds covers every device object of its stack once its drivers are
 * added: its DACL, and its integrity label when it has one (SPDRP_SECURITY) */
static
NTSTATUS
PiApplyDeviceSecurity(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ HANDLE InstanceKey,
    _In_ BOOLEAN WholeStack)
{
    UNICODE_STRING ParametersName = RTL_CONSTANT_STRING(L"Device Parameters");
    SECURITY_INFORMATION SecurityInformation = DACL_SECURITY_INFORMATION;
    PKEY_VALUE_FULL_INFORMATION Information = NULL;
    PSECURITY_DESCRIPTOR Converted = NULL;
    PSECURITY_DESCRIPTOR Descriptor;
    PDEVICE_OBJECT UpperDevice;
    HANDLE ParametersKey;
    BOOLEAN SaclPresent, SaclDefaulted;
    PACE_HEADER Ace;
    PWSTR Sddl;
    PACL Sacl;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    if (NT_SUCCESS(IopOpenRegistryKeyEx(&ParametersKey, InstanceKey, &ParametersName, KEY_QUERY_VALUE)))
    {
        if (!NT_SUCCESS(IopGetRegistryValue(ParametersKey, REGSTR_VAL_DEVICE_SECURITY_DESCRIPTOR, &Information)))
            Information = NULL;
        ZwClose(ParametersKey);
    }
    if (Information == NULL &&
        !NT_SUCCESS(IopGetRegistryValue(InstanceKey, REGSTR_VAL_DEVICE_SECURITY_DESCRIPTOR, &Information)))
    {
        Information = PiQueryClassSecurity(InstanceKey);
        if (Information == NULL)
            return STATUS_SUCCESS;
    }

    Descriptor = (PUCHAR)Information + Information->DataOffset;

    if (Information->Type == REG_BINARY)
    {
        Status = RtlValidRelativeSecurityDescriptor(Descriptor, Information->DataLength, DACL_SECURITY_INFORMATION)
                     ? STATUS_SUCCESS
                     : STATUS_INVALID_SECURITY_DESCR;
    }
    else if (Information->Type == REG_SZ && Information->DataLength >= sizeof(WCHAR) &&
             (Information->DataLength % sizeof(WCHAR)) == 0)
    {
        Sddl = ExAllocatePoolZero(PagedPool, Information->DataLength + sizeof(WCHAR), TAG_IO);
        Status = (Sddl != NULL) ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
        if (Sddl != NULL)
        {
            RtlCopyMemory(Sddl, Descriptor, Information->DataLength);
            Status = SeConvertStringSecurityDescriptorToSecurityDescriptor(Sddl, SDDL_REVISION_1, &Converted, NULL);
            ExFreePoolWithTag(Sddl, TAG_IO);
        }
        Descriptor = Converted;
    }
    else
    {
        Status = STATUS_OBJECT_TYPE_MISMATCH;
    }

    if (NT_SUCCESS(Status))
        Status = RtlGetSaclSecurityDescriptor(Descriptor, &SaclPresent, &Sacl, &SaclDefaulted);

    for (Index = 0; NT_SUCCESS(Status) && SaclPresent && Sacl != NULL && Index < Sacl->AceCount; Index++)
    {
        Status = RtlGetAce(Sacl, Index, (PVOID *)&Ace);
        if (NT_SUCCESS(Status) && Ace->AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE)
            SecurityInformation |= LABEL_SECURITY_INFORMATION;
    }

    if (NT_SUCCESS(Status))
    {
        if (WholeStack)
        {
            UpperDevice = IoGetAttachedDeviceReference(DeviceNode->PhysicalDeviceObject);
        }
        else
        {
            UpperDevice = DeviceNode->PhysicalDeviceObject;
            ObReferenceObject(UpperDevice);
        }
        Status = IopSetDeviceSecurityDescriptors(UpperDevice,
                                                 DeviceNode->PhysicalDeviceObject,
                                                 &SecurityInformation,
                                                 Descriptor,
                                                 PagedPool,
                                                 &IopFileMapping);
        ObDereferenceObject(UpperDevice);
    }

    if (Converted != NULL) ExFreePoolWithTag(Converted, TAG_SD);
    ExFreePool(Information);

    return Status;
}

static
VOID
PiRemoveFailedStack(
    _In_ PDEVICE_NODE DeviceNode);

VOID
PiDevNodeAddDrivers(
    _In_ PDEVICE_NODE DeviceNode)
{
    NTSTATUS Security = STATUS_SUCCESS;
    NTSTATUS Status;
    HANDLE InstanceKey = NULL;
    BOOLEAN NullDriver;

    PAGED_CODE();

    if (PipDeviceAwaitsProviders(DeviceNode->PhysicalDeviceObject, PNP_DEPENDENCY_TYPE_INITIALIZATION))
        return;

    if (!(DeviceNode->Flags & DNF_IDS_QUERIED))
    {
        Status = PiQueryAndSaveIds(DeviceNode, &InstanceKey);
        if (!NT_SUCCESS(Status)) return;
    }
    else
    {
        Status = PnpDeviceObjectToDeviceInstance(
            DeviceNode->PhysicalDeviceObject,
            &InstanceKey,
            KEY_ALL_ACCESS);
        if (!NT_SUCCESS(Status)) return;
    }

    /* The PDO is secured before any driver sees it, so the device is never open to all while its stack is built */
    Security = PiApplyDeviceSecurity(DeviceNode, InstanceKey, FALSE);
    if (!NT_SUCCESS(Security))
    {
        DPRINT1("PnP: %wZ has a security descriptor that cannot be applied (%lx)\n", &DeviceNode->InstancePath, Security);
        PiSetDevNodeProblem(DeviceNode, CM_PROB_REGISTRY);
        ZwClose(InstanceKey);
        return;
    }

    Status = PiAttachDeviceDrivers(DeviceNode, InstanceKey, &NullDriver);
    if (NT_SUCCESS(Status) && !(DeviceNode->Flags & DNF_HAS_PROBLEM))
    {
        Security = PiApplyDeviceSecurity(DeviceNode, InstanceKey, TRUE);
        PiUpdateServiceEnum(DeviceNode, TRUE);
    }

    ZwClose(InstanceKey);

    /*
     * A driver that asked to go on initializing is called back once the whole
     * stack has loaded and seen the device, not before.
     */
    IopReinitializeLoadedDrivers();

    if (NT_SUCCESS(Status) && !(DeviceNode->Flags & DNF_HAS_PROBLEM))
    {
        /* Drivers whose device cannot get the security its registry holds are removed, and the device does not start */
        if (!NT_SUCCESS(Security))
        {
            DPRINT1("PnP: %wZ has a security descriptor that cannot be applied (%lx)\n", &DeviceNode->InstancePath, Security);
            PiSetDevNodeProblem(DeviceNode, CM_PROB_REGISTRY);
            PiRemoveFailedStack(DeviceNode);
            return;
        }
        PiSetDevNodeState(DeviceNode, NullDriver ? DeviceNodeInitialized : DeviceNodeDriversAdded);
        return;
    }

    /* The drivers a failed AddDevice left attached are removed */
    if ((DeviceNode->Flags & DNF_HAS_PROBLEM) && (DeviceNode->PhysicalDeviceObject->AttachedDevice != NULL))
    {
        PiRemoveFailedStack(DeviceNode);
        return;
    }

    PiSetStackExtensionFlag(DeviceNode->PhysicalDeviceObject, DOE_START_PENDING, FALSE);

    /* Only a null driver keeps the state machine from looking at the device again */
    PiClearDevNodeFlag(DeviceNode, DNF_NO_SERVICE);
    PiSetDevNodeState(DeviceNode, DeviceNodeInitialized);
}

/* A device that no longer runs gives back what it was started with, its message interrupts included */
static
VOID
PiReleaseDeviceResources(
    _In_ PDEVICE_NODE DeviceNode)
{
    PAGED_CODE();

    IopResDbRelease(DeviceNode);
    IopReleaseMessageTokens(DeviceNode->ResourceList);

    if (DeviceNode->ResourceList != NULL)
    {
        ExFreePool(DeviceNode->ResourceList);
        DeviceNode->ResourceList = NULL;
    }

    if (DeviceNode->ResourceListTranslated != NULL)
    {
        ExFreePool(DeviceNode->ResourceListTranslated);
        DeviceNode->ResourceListTranslated = NULL;
    }

    IopUpdateControlKeyWithResources(DeviceNode);
}

/* The drivers attached above a PDO, held across the remove request that may leave them without a device */
static
PDRIVER_OBJECT *
PiReferenceStackDrivers(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _Out_ PULONG Count)
{
    PDRIVER_OBJECT *Drivers;
    PDEVICE_OBJECT Device;
    ULONG Size = 0;
    ULONG Index = 0;
    KIRQL OldIrql;

    PAGED_CODE();

    *Count = 0;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);
    for (Device = PhysicalDeviceObject->AttachedDevice; Device != NULL; Device = Device->AttachedDevice) Size++;
    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);

    if (Size == 0) return NULL;

    Drivers = ExAllocatePoolWithTag(NonPagedPool, Size * sizeof(*Drivers), TAG_IO);
    if (Drivers == NULL) return NULL;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);
    for (Device = PhysicalDeviceObject->AttachedDevice;
         Device != NULL && Index < Size;
         Device = Device->AttachedDevice)
    {
        ASSERT(Device->DriverObject != NULL);
        ObReferenceObject(Device->DriverObject);
        Drivers[Index++] = Device->DriverObject;
    }
    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);

    *Count = Index;
    return Drivers;
}

static
VOID
PiUnloadRemovedStackDrivers(
    _In_reads_opt_(Count) PDRIVER_OBJECT *Drivers,
    _In_ ULONG Count)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(Drivers != NULL || Count == 0);

    for (Index = 0; Index < Count; Index++)
    {
        IopUnloadUnusedPnpDriver(Drivers[Index]);
        ObDereferenceObject(Drivers[Index]);
    }

    if (Drivers != NULL) ExFreePoolWithTag(Drivers, TAG_IO);
}

/* A device that fails once its drivers are added has its stack removed, as a failed start has (IRP_MN_REMOVE_DEVICE) */
static
VOID
PiRemoveFailedStack(
    _In_ PDEVICE_NODE DeviceNode)
{
    IO_STACK_LOCATION StackLocation;
    PDRIVER_OBJECT *Drivers;
    ULONG DriverCount;

    PAGED_CODE();
    ASSERT(DeviceNode->Flags & DNF_HAS_PROBLEM);

    Drivers = PiReferenceStackDrivers(DeviceNode->PhysicalDeviceObject, &DriverCount);

    RtlZeroMemory(&StackLocation, sizeof(StackLocation));
    StackLocation.MajorFunction = IRP_MJ_PNP;
    StackLocation.MinorFunction = IRP_MN_REMOVE_DEVICE;
    IopSynchronousCall(DeviceNode->PhysicalDeviceObject, &StackLocation, NULL);
    PiSetStackExtensionFlag(DeviceNode->PhysicalDeviceObject, DOE_START_PENDING, FALSE);

    IopDisableDeviceInterfaces(DeviceNode);
    PiReleaseDeviceResources(DeviceNode);

    if (DeviceNode->ResourceRequirements != NULL)
    {
        ExFreePool(DeviceNode->ResourceRequirements);
        DeviceNode->ResourceRequirements = NULL;
    }
    if (!(DeviceNode->Flags & DNF_MADEUP)) PiClearDevNodeFlag(DeviceNode, DNF_NO_RESOURCE_REQUIRED);

    PiSetDevNodeState(DeviceNode, DeviceNodeRemoved);

    PiUnloadRemovedStackDrivers(Drivers, DriverCount);
}

static
BOOLEAN
PiAsyncStartAllowed(
    _In_ PDEVICE_NODE DeviceNode)
{
    if (!(ReadULongAcquire(&PnpAsyncOptions) & PNP_ASYNC_START)) return FALSE;
    if (InitSafeBootMode != 0) return FALSE;
    if (DeviceNode->Flags & DNF_ASYNC_START_NOT_SUPPORTED) return FALSE;
    return !(DeviceNode->PhysicalDeviceObject->Flags & DO_POWER_INRUSH);
}

static
BOOLEAN
PiAsyncEnumerationAllowed(
    _In_ PDEVICE_NODE DeviceNode)
{
    if (!(ReadULongAcquire(&PnpAsyncOptions) & PNP_ASYNC_ENUMERATION)) return FALSE;
    if (InitSafeBootMode != 0) return FALSE;
    return !(DeviceNode->Flags & DNF_ASYNC_ENUMERATION_NOT_SUPPORTED);
}

static
VOID
PiRestartInPlace(
    _In_ PDEVICE_NODE DeviceNode);

static
VOID
PiProcessQueryDeviceState(
    _In_ PDEVICE_NODE DeviceNode)
{
    PNP_DEVICE_STATE DeviceState = 0;

    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeStarted);

    if (!NT_SUCCESS(PiIrpQueryPnPDeviceState(DeviceNode, &DeviceState))) return;

    if (DeviceState & PNP_DEVICE_DONT_DISPLAY_IN_UI)
    {
        IopDeviceNodeSetUserFlag(DeviceNode,
                                 DNUF_DONT_SHOW_IN_UI);
    }

    if (DeviceState & PNP_DEVICE_NOT_DISABLEABLE)
    {
        IopDeviceNodeSetUserFlag(DeviceNode,
                                 DNUF_NOT_DISABLEABLE);
    }

    if ((DeviceState & PNP_DEVICE_REMOVED) ||
        ((DeviceState & PNP_DEVICE_FAILED) && DeviceNode->State == DeviceNodeStarted))
    {
        if (DeviceState & PNP_DEVICE_FAILED)
        {
            PiSetDevNodeProblem(DeviceNode, CM_PROB_FAILED_POST_START);
        }

        /* Both are surprise removals (IRP_MN_SURPRISE_REMOVAL documentation) */
        PiSetDevNodeState(DeviceNode,
                          DeviceNodeAwaitingQueuedDeletion);
        PiDevNodeStateMachine(DeviceNode);
    }
    else if ((DeviceState & PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED) &&
             DeviceNode->State == DeviceNodeStarted)
    {
        PiRestartInPlace(DeviceNode);
    }
}

/* DEVPKEY_Device_SafeRemovalRequired: a started device that is removable or has a removable ancestor and is not surprise-removal-OK */
static
VOID
PiQueryStartedCapabilities(
    _In_ PDEVICE_NODE DeviceNode)
{
    DEVICE_CAPABILITIES Capabilities;
    DEVPROP_BOOLEAN Required;
    HANDLE InstanceKey;
    BOOLEAN Removable;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeStarted);
    ASSERT(DeviceNode->PhysicalDeviceObject != NULL);

    Status = IopQueryDeviceCapabilities(DeviceNode, &Capabilities);
    if (!NT_SUCCESS(Status)) return;

    Status = PnpDeviceObjectToDeviceInstance(DeviceNode->PhysicalDeviceObject, &InstanceKey, KEY_ALL_ACCESS);
    if (!NT_SUCCESS(Status)) return;

    PiSaveCapabilities(InstanceKey, &Capabilities);

    Removable = (DeviceNode->HardwareRemovalPolicy != RemovalPolicyExpectNoRemoval);
    ASSERT(!Capabilities.Removable || Removable);
    /* TODO: DEVPKEY_Device_SafeRemovalRequiredOverride */
    Required = (Removable && !Capabilities.SurpriseRemovalOK) ? DEVPROP_TRUE : DEVPROP_FALSE;

    PiSetInstanceProperty(InstanceKey, &DEVPKEY_Device_SafeRemovalRequired, DEVPROP_TYPE_BOOLEAN, sizeof(Required), &Required);
    ZwClose(InstanceKey);
}

static
VOID
PiCompleteStartDevice(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ NTSTATUS Status)
{
    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeStartPending);

    PiSetDevNodeState(DeviceNode, DeviceNodeStartCompletion);

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PnP: %wZ did not start (%lx)\n",
                &DeviceNode->InstancePath,
                Status);

        PiSetDevNodeProblemStatus(DeviceNode, CM_PROB_FAILED_START, Status);
        PiRemoveFailedStack(DeviceNode);

        return;
    }

    PiSetDevNodeState(DeviceNode, DeviceNodeStartPostWork);

    ASSERT(IoGetDevObjExtension(DeviceNode->PhysicalDeviceObject)->ExtensionFlags & DOE_START_PENDING);
    PiSetStackExtensionFlag(DeviceNode->PhysicalDeviceObject, DOE_START_PENDING, FALSE);

    IopUpdateResourceMapForPnPDevice(DeviceNode);

    IopDoDeferredSetInterfaceState(DeviceNode);

    /* The PnP manager asks for the capabilities again once the drivers started the device (IRP_MN_QUERY_CAPABILITIES documentation) */
    PiQueryStartedCapabilities(DeviceNode);

    /* The PnP manager asks a device for its state right after starting it, before it asks for its children (PNP_DEVICE_STATE documentation) */
    PiProcessQueryDeviceState(DeviceNode);
    if (DeviceNode->State != DeviceNodeStarted) return;

    PopFxNotifyDeviceStarted(DeviceNode->PhysicalDeviceObject);

    PipProviderStarted(DeviceNode->PhysicalDeviceObject);

    InbvIndicateProgress();

    /* A device that just started is asked for its children */
    PiSetDevNodeFlag(DeviceNode, DNF_REENUMERATE);

    IopQueueDeviceInstallEvent(&GUID_DEVICE_ARRIVAL,
                               &DeviceNode->InstancePath);
}

/* A bridge forwards more to a device that does not fit behind it, as long as no other device behind it was given resources */
static
BOOLEAN
PiRebalanceParent(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_NODE Parent = DeviceNode->Parent;
    PCM_RESOURCE_LIST Translated;
    PCM_RESOURCE_LIST Raw;
    PDEVICE_NODE Sibling;
    NTSTATUS Status;

    PAGED_CODE();

    if (Parent == NULL || Parent->State != DeviceNodeStarted || Parent->ResourceList == NULL) return FALSE;

    for (Sibling = Parent->Child; Sibling != NULL; Sibling = Sibling->Sibling)
    {
        if (Sibling->ResourceList != NULL) return FALSE;
    }

    Status = PiIrpQueryStopDevice(Parent);
    if (NT_SUCCESS(Status)) Status = IopReassignDeviceResources(Parent, &Raw, &Translated);
    if (!NT_SUCCESS(Status))
    {
        PiIrpCancelStopDevice(Parent);
        return FALSE;
    }

    PiIrpStopDevice(Parent);

    Status = PiIrpStartDevice(Parent);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PnP: %wZ did not start with other resources (%lx)\n", &Parent->InstancePath, Status);

        IopRestoreDeviceResources(Parent, &Raw, &Translated);
        Status = PiIrpStartDevice(Parent);
        if (!NT_SUCCESS(Status))
        {
            PiSetDevNodeProblemStatus(Parent, CM_PROB_FAILED_START, Status);
            PiQueueDeviceAction(Parent->PhysicalDeviceObject, PiActionRemoveDevice, NULL, NULL);
        }
        return FALSE;
    }

    IopReleaseDeviceLists(&Raw, &Translated);
    IopUpdateControlKeyWithResources(Parent);
    IopUpdateResourceMapForPnPDevice(Parent);
    return TRUE;
}

/* A start the stack holds pending is finished once it completes; the walk goes on with the other devices */
static
VOID
PiProcessStartDevice(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BOOLEAN Walk)
{
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeDriversAdded);

    /* A device starts after the devices it declared it depends on; their start brings it back here */
    if (PipDeviceAwaitsProviders(DeviceNode->PhysicalDeviceObject, PNP_DEPENDENCY_TYPE_START))
        return;

    Status = IopAssignDeviceResources(DeviceNode);
    if (!NT_SUCCESS(Status) && PiRebalanceParent(DeviceNode))
        Status = IopAssignDeviceResources(DeviceNode);
    if (!NT_SUCCESS(Status))
    {
        PiSetDevNodeProblem(DeviceNode, CM_PROB_NORMAL_CONFLICT);
        IopDeviceNodeSetUserFlag(DeviceNode, DNUF_NEED_RESTART);
        PiRemoveFailedStack(DeviceNode);
        return;
    }

    PiSetDevNodeState(DeviceNode, DeviceNodeResourcesAssigned);

    PiSetDevNodeState(DeviceNode, DeviceNodeStartPending);

    if (!PiAsyncStartAllowed(DeviceNode))
    {
        PiCompleteStartDevice(DeviceNode, PiIrpStartDevice(DeviceNode));
        return;
    }

    if (PiDispatchDeviceRequest(DeviceNode, IRP_MN_START_DEVICE, Walk, &IoStatus))
        PiCompleteStartDevice(DeviceNode, IoStatus.Status);
}

static
VOID
PiCompleteEnumeration(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PIO_STATUS_BLOCK IoStatus);

/* Every request dispatched while an action ran is finished before the action completes */
static
VOID
PiProcessCompletedRequests(VOID)
{
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_NODE DeviceNode;
    UCHAR MinorFunction;
    BOOLEAN Walk;

    PAGED_CODE();

    while (PiHasDispatchedRequests())
    {
        DeviceNode = PiWaitForCompletedRequest(&MinorFunction, &IoStatus, &Walk);

        if (MinorFunction == IRP_MN_START_DEVICE)
        {
            PiCompleteStartDevice(DeviceNode, IoStatus.Status);
        }
        else
        {
            ASSERT(MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS);
            PiCompleteEnumeration(DeviceNode, &IoStatus);
        }

        if (Walk) PiDevNodeStateMachine(DeviceNode);
    }
}

static
BOOLEAN
PiIsPendingCloses(
    _In_ PDEVICE_NODE DeviceNode);

/* An eject removes the device first and leaves the eject itself to its bus driver (IoRequestDeviceEject) */
static
NTSTATUS
PiEjectDevice(
    _In_ PDEVICE_NODE DeviceNode)
{
    DEVICE_CAPABILITIES Capabilities;
    IO_STACK_LOCATION StackLocation;
    PI_QUERY_REMOVE_DATA RemoveData = { 0 };
    BOOLEAN Supported = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    /* A stack waiting for its last close is surprise-removed already: its close path removes it */
    if (PiIsPendingCloses(DeviceNode)) return STATUS_DELETE_PENDING;

    IopQueueTargetDeviceEvent(&GUID_DEVICE_KERNEL_INITIATED_EJECT, &DeviceNode->InstancePath);

    if (NT_SUCCESS(IopQueryDeviceCapabilities(DeviceNode, &Capabilities))) Supported = Capabilities.EjectSupported;

    /* TODO: the removal and ejection relations of the device are not queried and removed with it */
    Status = (DeviceNode->State == DeviceNodeRemoved) ? STATUS_SUCCESS :
             PiQueryRemoveDevice(DeviceNode->PhysicalDeviceObject, &RemoveData);
    if (NT_SUCCESS(Status))
    {
        if (DeviceNode->State != DeviceNodeRemoved)
        {
            PiSetDevNodeState(DeviceNode, DeviceNodeAwaitingQueuedRemoval);
            PiDevNodeStateMachine(DeviceNode);
        }

        PiSetDevNodeProblem(DeviceNode, CM_PROB_HELD_FOR_EJECT);

        /* TODO: an eject whose removal waits for a child's last close is not sent once that child is gone */
        if (Supported && DeviceNode->State == DeviceNodeRemoved)
        {
            RtlZeroMemory(&StackLocation, sizeof(StackLocation));
            StackLocation.MajorFunction = IRP_MJ_PNP;
            StackLocation.MinorFunction = IRP_MN_EJECT;
            Status = IopSynchronousCall(DeviceNode->PhysicalDeviceObject, &StackLocation, NULL);
        }
    }

    IopQueueTargetDeviceEvent(NT_SUCCESS(Status) ? &GUID_DEVICE_EJECT : &GUID_DEVICE_EJECT_VETOED,
                              &DeviceNode->InstancePath);

    PiReleaseQueryRemoveData(&RemoveData);

    return Status;
}

/* New requirements restart a started device in place with the resources it holds, as Windows 11 does */
static
VOID
PiRestartInPlace(
    _In_ PDEVICE_NODE DeviceNode)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    if (!NT_SUCCESS(PiIrpQueryResourceRequirements(DeviceNode, &Requirements))) Requirements = NULL;

    if (DeviceNode->ResourceRequirements != NULL) ExFreePool(DeviceNode->ResourceRequirements);
    DeviceNode->ResourceRequirements = Requirements;

    IopFilterResourceRequirements(DeviceNode);

    Status = PiIrpStartDevice(DeviceNode);
    if (NT_SUCCESS(Status)) return;

    DPRINT1("PnP: %wZ did not restart (%lx)\n", &DeviceNode->InstancePath, Status);

    PiSetDevNodeProblemStatus(DeviceNode, CM_PROB_FAILED_START, Status);
    PiSetDevNodeState(DeviceNode, DeviceNodeAwaitingQueuedRemoval);
    PiDevNodeStateMachine(DeviceNode);
}

static
VOID
PiProcessRemoval(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BOOLEAN Surprise,
    _In_ BOOLEAN ParentRemoved);

/* A child its bus no longer reports is gone: it is surprise-removed and leaves the tree after its last close */
static
VOID
PiRemoveMissingChildren(
    _In_ PDEVICE_NODE DeviceNode,
    _In_opt_ PDEVICE_RELATIONS Relations)
{
    PDEVICE_NODE ChildNode;
    PDEVICE_NODE Next;
    BOOLEAN Reported;
    ULONG Index;

    PAGED_CODE();

    for (ChildNode = DeviceNode->Child; ChildNode != NULL; ChildNode = Next)
    {
        Next = ChildNode->Sibling;

        Reported = FALSE;
        for (Index = 0; Relations != NULL && Index < Relations->Count && !Reported; Index++)
        {
            Reported = (Relations->Objects[Index] == ChildNode->PhysicalDeviceObject);
        }
        if (Reported) continue;

        PiSetDevNodeFlag(ChildNode, DNF_DEVICE_GONE);
        PiProcessRemoval(ChildNode, TRUE, FALSE);
    }
}

static
VOID
PiProcessNewChildren(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_RELATIONS Relations;
    PDEVICE_NODE ChildNode;
    PDEVICE_OBJECT Child;
    ULONG Index;

    PAGED_CODE();

    Relations = DeviceNode->OverUsed1.PendingDeviceRelations;
    DeviceNode->OverUsed1.PendingDeviceRelations = NULL;

    PiRemoveMissingChildren(DeviceNode, Relations);
    if (Relations == NULL) return;

    for (Index = 0; Index < Relations->Count; Index++)
    {
        Child = Relations->Objects[Index];

        ChildNode = IopGetDeviceNode(Child);
        if (ChildNode != NULL)
        {
            /* A removed device its bus still reports is set up again, its instance key and IDs included */
            if (ChildNode->State == DeviceNodeRemoved &&
                !(ChildNode->Flags & DNF_DEVICE_GONE) &&
                (!(ChildNode->Flags & DNF_HAS_PROBLEM) ||
                 (ChildNode->Flags & DNF_UNINSTALLED)))
            {
                if (ChildNode->Flags & DNF_UNINSTALLED)
                {
                    PiClearDevNodeProblem(ChildNode);
                    IopDeviceNodeClearUserFlag(ChildNode, DNUF_NEED_RESTART);
                }

                PiClearDevNodeFlag(ChildNode, DNF_IDS_QUERIED | DNF_UNINSTALLED);
                PiSetDevNodeState(ChildNode, DeviceNodeUninitialized);
            }

            ObDereferenceObject(Child);
            continue;
        }

        ChildNode = PipAllocateDeviceNode(Child);
        if (ChildNode == NULL)
        {
            ObDereferenceObject(Child);
            continue;
        }

        PiSetDevNodeFlag(ChildNode, DNF_ENUMERATED);
        PiInsertDevNode(ChildNode, DeviceNode);

        InterlockedOr((PLONG)&Child->Flags, DO_BUS_ENUMERATED_DEVICE);

        PiReserveBootConfiguration(ChildNode);

        ObDereferenceObject(Child);
    }

    ExFreePool(Relations);
}

/* A reported device is asked for its hardware IDs once its driver has put a function device on the reported PDO */
static
VOID
PiSaveReportedHardwareIds(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_OBJECT TopDevice;
    PWSTR HardwareIds;
    HANDLE InstanceKey;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(DeviceNode->Flags & DNF_MADEUP);
    ASSERT(DeviceNode->PhysicalDeviceObject != NULL);

    TopDevice = IoGetAttachedDeviceReference(DeviceNode->PhysicalDeviceObject);
    ObDereferenceObject(TopDevice);
    if (TopDevice == DeviceNode->PhysicalDeviceObject) return;

    Status = PiIrpQueryId(DeviceNode, BusQueryHardwareIDs, &HardwareIds);
    if (!NT_SUCCESS(Status) || HardwareIds == NULL) return;

    Status = PnpDeviceObjectToDeviceInstance(DeviceNode->PhysicalDeviceObject, &InstanceKey, KEY_SET_VALUE);
    if (NT_SUCCESS(Status))
    {
        PiSetMultiSzValue(InstanceKey, L"HardwareID", HardwareIds);
        ZwClose(InstanceKey);
    }

    ExFreePool(HardwareIds);
}

static
VOID
PiCompleteEnumeration(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    NTSTATUS Status = IoStatus->Status;

    PAGED_CODE();
    ASSERT(DeviceNode->State == DeviceNodeEnumeratePending);
    ASSERT(DeviceNode->OverUsed1.PendingDeviceRelations == NULL);

    if (NT_SUCCESS(Status))
        DeviceNode->OverUsed1.PendingDeviceRelations = (PDEVICE_RELATIONS)IoStatus->Information;
    Status = PnpSwDeviceAddChildren(DeviceNode, Status);

    PiSetDevNodeState(DeviceNode, DeviceNodeEnumerateCompletion);

    if (NT_SUCCESS(Status)) PiProcessNewChildren(DeviceNode);

    PiSetDevNodeState(DeviceNode, DeviceNodeStarted);
}

/* Relations the bus holds pending are processed once it completes them; the walk goes on with the other devices */
static
VOID
PiProcessEnumeration(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BOOLEAN Walk)
{
    IO_STATUS_BLOCK IoStatus;

    PAGED_CODE();

    PiSetDevNodeState(DeviceNode, DeviceNodeEnumeratePending);

    if (DeviceNode->Flags & DNF_MADEUP) PiSaveReportedHardwareIds(DeviceNode);

    /* A bus invalidating its relations while they are being processed is asked again */
    PiClearDevNodeFlag(DeviceNode, DNF_REENUMERATE);

    if (!PiAsyncEnumerationAllowed(DeviceNode))
    {
        IoStatus.Status = PiIrpQueryDeviceRelations(DeviceNode, BusRelations);
        IoStatus.Information = (ULONG_PTR)DeviceNode->OverUsed1.PendingDeviceRelations;
        DeviceNode->OverUsed1.PendingDeviceRelations = NULL;
        PiCompleteEnumeration(DeviceNode, &IoStatus);
        return;
    }

    if (PiDispatchDeviceRequest(DeviceNode, IRP_MN_QUERY_DEVICE_RELATIONS, Walk, &IoStatus))
        PiCompleteEnumeration(DeviceNode, &IoStatus);
}

/* A surprise-removed stack takes no new opens until its remove request (IRP_MN_SURPRISE_REMOVAL documentation) */
static
VOID
PiSetStackRemovePending(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject,
    _In_ BOOLEAN Pending)
{
    PiSetStackExtensionFlag(PhysicalDeviceObject, DOE_REMOVE_PENDING, Pending);
}

BOOLEAN
PiStackIsOpen(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PDEVICE_OBJECT Device;
    BOOLEAN Open = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceTreeLock, &OldIrql);

    for (Device = PhysicalDeviceObject; Device != NULL && !Open; Device = Device->AttachedDevice)
    {
        Open = (Device->ReferenceCount != 0);
    }

    KeReleaseSpinLock(&IopDeviceTreeLock, OldIrql);

    return Open;
}

static
VOID
PiSendRemoval(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BOOLEAN Surprise)
{
    IO_STACK_LOCATION StackLocation;
    PDRIVER_OBJECT *Drivers = NULL;
    ULONG DriverCount = 0;

    PAGED_CODE();

    /* Registrants learn a device goes before its drivers do; a surprise-removed one told them at its surprise removal */
    if (!Surprise && !PiIsPendingCloses(DeviceNode))
    {
        PiNotifyTargetDeviceChange(&GUID_TARGET_DEVICE_REMOVE_COMPLETE, DeviceNode->PhysicalDeviceObject, NULL);
    }

    RtlZeroMemory(&StackLocation, sizeof(StackLocation));

    StackLocation.MajorFunction = IRP_MJ_PNP;
    StackLocation.MinorFunction = Surprise ? IRP_MN_SURPRISE_REMOVAL
                                           : IRP_MN_REMOVE_DEVICE;

    if (!Surprise) Drivers = PiReferenceStackDrivers(DeviceNode->PhysicalDeviceObject, &DriverCount);

    IopSynchronousCall(DeviceNode->PhysicalDeviceObject,
                       &StackLocation,
                       NULL);

    if (!Surprise) PnpSwDeviceParentRemoved(DeviceNode->PhysicalDeviceObject);

    IopDisableDeviceInterfaces(DeviceNode);
    PiReleaseDeviceResources(DeviceNode);

    /* The next start asks the stack again, so that its filters and the device's interrupt policy apply anew */
    if (DeviceNode->ResourceRequirements != NULL)
    {
        ExFreePool(DeviceNode->ResourceRequirements);
        DeviceNode->ResourceRequirements = NULL;
    }
    if (!(DeviceNode->Flags & DNF_MADEUP)) PiClearDevNodeFlag(DeviceNode, DNF_NO_RESOURCE_REQUIRED);

    /* A surprise-removed device keeps its stack until nothing holds it open (IRP_MN_REMOVE_DEVICE documentation) */
    if (Surprise)
    {
        PiSetStackRemovePending(DeviceNode->PhysicalDeviceObject, TRUE);
        PiNotifyTargetDeviceChange(&GUID_TARGET_DEVICE_REMOVE_COMPLETE,
                                   DeviceNode->PhysicalDeviceObject,
                                   NULL);
        PiSetDevNodeState(DeviceNode, DeviceNodeRemovePendingCloses);
    }
    else
    {
        PiSetStackRemovePending(DeviceNode->PhysicalDeviceObject, FALSE);
        PiSetStackExtensionFlag(DeviceNode->PhysicalDeviceObject, DOE_START_PENDING, FALSE);
        PiSetDevNodeState(DeviceNode, DeviceNodeRemoved);
    }

    /* A node that gave its instance name to a device plugged in again has nothing left to report */
    if (DeviceNode->InstancePath.Length != 0)
    {
        IopQueueTargetDeviceEvent(Surprise ? &GUID_DEVICE_SURPRISE_REMOVAL
                                           : &GUID_DEVICE_SAFE_REMOVAL,
                                  &DeviceNode->InstancePath);
    }

    PiUnloadRemovedStackDrivers(Drivers, DriverCount);
}

/* A device whose stack was removed while it was present keeps its PDO; once its bus stops reporting it, the PDO gets
 * the second remove request with which the bus driver deletes it (removing-a-device-in-a-bus-driver) */
static
VOID
PiRemoveGonePdo(
    _In_ PDEVICE_NODE DeviceNode)
{
    IO_STACK_LOCATION StackLocation;

    PAGED_CODE();

    ASSERT(DeviceNode->State == DeviceNodeRemoved);
    ASSERT(DeviceNode->Flags & DNF_DEVICE_GONE);
    ASSERT(DeviceNode->PhysicalDeviceObject->AttachedDevice == NULL);

    RtlZeroMemory(&StackLocation, sizeof(StackLocation));
    StackLocation.MajorFunction = IRP_MJ_PNP;
    StackLocation.MinorFunction = IRP_MN_REMOVE_DEVICE;

    IopSynchronousCall(DeviceNode->PhysicalDeviceObject, &StackLocation, NULL);
}

/* A node out of the tree lives as long as its device object, whose delete routine frees it */
static
VOID
PiDeleteDevNode(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_OBJECT DeviceObject = DeviceNode->PhysicalDeviceObject;

    PAGED_CODE();

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&IopDeviceTreeResource, TRUE);
    PiUnlinkDevNode(DeviceNode);
    PiSetDevNodeState(DeviceNode, DeviceNodeDeleted);
    ExReleaseResourceLite(&IopDeviceTreeResource);
    KeLeaveCriticalRegion();

    IopForgetDeviceInterfaces(DeviceObject);

    ObDereferenceObject(DeviceObject);
}

static
BOOLEAN
PiIsPendingCloses(
    _In_ PDEVICE_NODE DeviceNode)
{
    return DeviceNode->State == DeviceNodeRemovePendingCloses ||
           DeviceNode->State == DeviceNodeDeletePendingCloses;
}

/* A surprise-removed device gets its remove request once its children are gone and nothing holds its stack open;
 * one that is gone then leaves the tree */
static
BOOLEAN
PiCloseRemovedNode(
    _In_ PDEVICE_NODE DeviceNode)
{
    BOOLEAN Delete;

    PAGED_CODE();
    ASSERT(PiIsPendingCloses(DeviceNode));

    if (DeviceNode->Child != NULL || PiStackIsOpen(DeviceNode->PhysicalDeviceObject)) return FALSE;

    Delete = (DeviceNode->State == DeviceNodeDeletePendingCloses);

    PiSendRemoval(DeviceNode, FALSE);
    ASSERT(DeviceNode->State == DeviceNodeRemoved);

    if (Delete) PiDeleteDevNode(DeviceNode);

    return TRUE;
}

/* Once a device is closed, its parent may be next */
static
VOID
PiCloseRemovedDevice(
    _In_ PDEVICE_NODE DeviceNode)
{
    PDEVICE_NODE Parent;

    PAGED_CODE();

    while (DeviceNode != NULL && PiIsPendingCloses(DeviceNode))
    {
        Parent = DeviceNode->Parent;
        if (!PiCloseRemovedNode(DeviceNode)) return;

        DeviceNode = Parent;
    }
}

static
VOID
PiProcessRemoval(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ BOOLEAN Surprise,
    _In_ BOOLEAN ParentRemoved)
{
    PDEVICE_NODE Child;
    PDEVICE_NODE Next;
    BOOLEAN Gone;
    BOOLEAN WasRemoved;

    PAGED_CODE();

    Child = DeviceNode->Child;
    while (Child != NULL)
    {
        ASSERT(Child->Parent == DeviceNode);
        Next = Child->Sibling;
        PiProcessRemoval(Child, Surprise, TRUE);
        Child = Next;
    }
    ASSERT(DeviceNode->State != DeviceNodeDeleted);
    ASSERT(DeviceNode->State != DeviceNodeStartPending);
    ASSERT(DeviceNode->State != DeviceNodeEnumeratePending);

    Gone = ParentRemoved || (DeviceNode->Flags & DNF_DEVICE_GONE);
    WasRemoved = (DeviceNode->State == DeviceNodeRemoved);

    if (!PiIsPendingCloses(DeviceNode) && DeviceNode->State != DeviceNodeRemoved)
    {
        if (Surprise || DeviceNode->Child == NULL)
        {
            PiSendRemoval(DeviceNode, Surprise);
        }
        else
        {
            /* A child still waiting for its last close is removed before its parent */
            PiSetStackRemovePending(DeviceNode->PhysicalDeviceObject, TRUE);
            PiSetDevNodeState(DeviceNode, DeviceNodeRemovePendingCloses);
        }
    }

    if (PiIsPendingCloses(DeviceNode))
    {
        if (Gone) PiSetDevNodeState(DeviceNode, DeviceNodeDeletePendingCloses);

        /* The parent's own removal is still walking its children and closes the parent after them */
        if (ParentRemoved)
            PiCloseRemovedNode(DeviceNode);
        else
            PiCloseRemovedDevice(DeviceNode);
        return;
    }

    if (Gone)
    {
        /* A child of a removed parent is deleted by the parent's bus driver, which gets its own remove request */
        if (WasRemoved && (DeviceNode->Flags & DNF_DEVICE_GONE)) PiRemoveGonePdo(DeviceNode);
        PiDeleteDevNode(DeviceNode);
    }
}

VOID
PiEnumerationFinished(
    _In_opt_ PDEVICE_NODE DeviceNode)
{
    UNREFERENCED_PARAMETER(DeviceNode);

    if (!PnPBootDriversInitialized) return;

    IopQueueDeviceInstallEvent(&GUID_DEVICE_ENUMERATED, NULL);
}

VOID
PiDevNodeStateMachine(
    _In_ PDEVICE_NODE RootNode)
{
    PDEVICE_NODE Node = RootNode;
    BOOLEAN Progress;

    PAGED_CODE();

    while (TRUE)
    {
        Progress = FALSE;

        switch (Node->State)
        {
            case DeviceNodeUninitialized:
                PiClearDevNodeFlag(Node, DNF_NO_SERVICE);
                PiSetDevNodeState(Node, DeviceNodeInitialized);
                Progress = TRUE;
                break;

            case DeviceNodeInitialized:
                if (Node->Flags & (DNF_HAS_PROBLEM | DNF_NO_SERVICE)) break;

                PiDevNodeAddDrivers(Node);
                Progress = (Node->State == DeviceNodeDriversAdded);
                break;

            case DeviceNodeDriversAdded:
                if (Node->Flags & DNF_HAS_PROBLEM) break;

                PiProcessStartDevice(Node, TRUE);
                Progress = (Node->State == DeviceNodeStarted);
                break;

            case DeviceNodeStartPending:
            case DeviceNodeEnumeratePending:
                break;

            case DeviceNodeStarted:
                if (Node->Flags & DNF_REENUMERATE)
                {
                    PiProcessEnumeration(Node, TRUE);
                    Progress = (Node->State == DeviceNodeStarted);
                }
                break;

            case DeviceNodeAwaitingQueuedRemoval:
                PiProcessRemoval(Node, FALSE, FALSE);
                Progress = TRUE;
                break;

            case DeviceNodeAwaitingQueuedDeletion:
                PiProcessRemoval(Node, TRUE, FALSE);
                Progress = TRUE;
                break;

            default:
                break;
        }

        if (Progress) continue;

        /* Children whose subtrees were walked in parallel are done; the walk goes on with the next sibling */
        if (Node->Child != NULL && Node->State != DeviceNodeStartPending &&
            Node->State != DeviceNodeEnumeratePending &&
            !(PnpEnableParallelEnum && PiProcessChildrenParallel(Node)))
        {
            Node = Node->Child;
            continue;
        }

        while (Node != RootNode && Node->Sibling == NULL)
        {
            Node = Node->Parent;
            if (Node == NULL) return;
        }

        if (Node == RootNode) break;

        Node = Node->Sibling;
    }

    PiEnumerationFinished(RootNode);
}

/* DEVICE ACTIONS *************************************************************/

/* The boot has one of these and cannot go without it, so it needs no pool */
static IOP_DEVICE_ACTION_REQUEST PiSystemStartRequest;
static KEVENT PnpSystemDeviceEnumerationComplete;

static
VOID
PiRunDeviceAction(
    _In_ PIOP_DEVICE_ACTION_REQUEST Request)
{
    PDEVICE_NODE DeviceNode;
    PI_QUERY_REMOVE_DATA RemoveData;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    DeviceNode = IopGetDeviceNode(Request->DeviceObject);
    if (DeviceNode == NULL || DeviceNode->State == DeviceNodeDeleted)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else
    {
        switch (Request->Action)
        {
            case PiActionEnumRootDevices:
                PiSetDevNodeFlag(DeviceNode, DNF_REENUMERATE);
                PiDevNodeStateMachine(DeviceNode);
                break;

            case PiActionEnumDeviceTree:
                PiDevNodeStateMachine(DeviceNode);
                break;

            case PiActionAddBootDevices:
                if (DeviceNode->State == DeviceNodeInitialized)
                {
                    PiDevNodeAddDrivers(DeviceNode);
                }
                break;

            case PiActionStartDevice:
                if (DeviceNode->State == DeviceNodeDriversAdded)
                {
                    PiProcessStartDevice(DeviceNode, FALSE);
                }
                break;

            case PiActionResetDevice:
                /* A stack waiting for its last close keeps waiting; its close path removes it */
                if (PiIsPendingCloses(DeviceNode)) break;

                /* Only a device without a stack starts over; a stack is never added twice */
                if ((DeviceNode->State != DeviceNodeInitialized) && (DeviceNode->State != DeviceNodeRemoved)) break;

                PiClearDevNodeProblem(DeviceNode);
                PiSetDevNodeState(DeviceNode, DeviceNodeUninitialized);
                PiDevNodeStateMachine(DeviceNode);
                break;

            case PiActionQueryState:
                /* Only a started device is asked for its state (IRP_MN_QUERY_PNP_DEVICE_STATE documentation) */
                if (DeviceNode->State != DeviceNodeStarted) break;

                PiProcessQueryDeviceState(DeviceNode);
                break;

            case PiActionQueryRemoveDevice:
                /* A stack that is removed already is asked nothing more */
                if (DeviceNode->State == DeviceNodeRemoved || PiIsPendingCloses(DeviceNode))
                {
                    RtlZeroMemory(&RemoveData, sizeof(RemoveData));
                    Status = STATUS_SUCCESS;
                }
                else
                {
                    Status = PiQueryRemoveDevice(Request->DeviceObject,
                                                 &RemoveData);
                }
                if (Request->RemoveData != NULL)
                    *Request->RemoveData = RemoveData;
                else
                    PiReleaseQueryRemoveData(&RemoveData);
                break;

            case PiActionRemoveDevice:
                /* A removed stack gets no second remove request; a removed node that is gone leaves the tree */
                if (DeviceNode->State == DeviceNodeRemoved || PiIsPendingCloses(DeviceNode))
                {
                    if (DeviceNode->State == DeviceNodeRemoved && (DeviceNode->Flags & DNF_DEVICE_GONE) &&
                        DeviceNode->Child == NULL)
                    {
                        PiRemoveGonePdo(DeviceNode);
                        PiDeleteDevNode(DeviceNode);
                    }
                    break;
                }

                PiSetDevNodeState(DeviceNode,
                                  DeviceNodeAwaitingQueuedRemoval);
                PiDevNodeStateMachine(DeviceNode);
                break;

            case PiActionCloseRemovedDevice:
                PiCloseRemovedDevice(DeviceNode);
                break;

            case PiActionEjectDevice:
                Status = PiEjectDevice(DeviceNode);
                break;

            case PiActionStartSystemDevices:
                PiDevNodeStateMachine(DeviceNode);
                PiProcessCompletedRequests();
                IopCompleteSystemStart();
                KeSetEvent(&PnpSystemDeviceEnumerationComplete, IO_NO_INCREMENT, FALSE);
                break;

            default:
                Status = STATUS_INVALID_PARAMETER;
                break;
        }
    }

    PiProcessCompletedRequests();
    ASSERT(!PiHasDispatchedRequests());

    if (Request->CompletionStatus != NULL)
    {
        *Request->CompletionStatus = Status;
    }

    if (Request->CompletionEvent != NULL)
    {
        KeSetEvent(Request->CompletionEvent, IO_NO_INCREMENT, FALSE);
    }

    ObDereferenceObject(Request->DeviceObject);
    if (Request != &PiSystemStartRequest) ExFreePoolWithTag(Request, TAG_PNP_DEVACTION);
}

static
VOID
NTAPI
PiDeviceActionWorker(
    _In_ PVOID Context)
{
    PIOP_DEVICE_ACTION_REQUEST Request;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Context);

    while (TRUE)
    {
        KeAcquireSpinLock(&IopDeviceActionLock, &OldIrql);

        if (IsListEmpty(&IopDeviceActionRequestList))
        {
            IopDeviceActionInProgress = FALSE;
            KeReleaseSpinLock(&IopDeviceActionLock, OldIrql);
            return;
        }

        Entry = RemoveHeadList(&IopDeviceActionRequestList);

        KeReleaseSpinLock(&IopDeviceActionLock, OldIrql);

        Request = CONTAINING_RECORD(Entry,
                                    IOP_DEVICE_ACTION_REQUEST,
                                    ListEntry);

        PiRunDeviceAction(Request);
    }
}

static
VOID
PiInsertDeviceAction(
    _Inout_ PIOP_DEVICE_ACTION_REQUEST Request)
{
    BOOLEAN Queue = FALSE;
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopDeviceActionLock, &OldIrql);

    InsertTailList(&IopDeviceActionRequestList, &Request->ListEntry);

    if (!IopDeviceActionInProgress)
    {
        IopDeviceActionInProgress = TRUE;
        Queue = TRUE;
    }

    KeReleaseSpinLock(&IopDeviceActionLock, OldIrql);

    if (!Queue) return;

    ExInitializeWorkItem(&IopDeviceActionWorkItem,
                         PiDeviceActionWorker,
                         NULL);
    ExQueueWorkItem(&IopDeviceActionWorkItem, DelayedWorkQueue);
}

/* The devices start beside the boot; what has to follow their start is part of the same action */
VOID
PiQueueSystemStart(VOID)
{
    PAGED_CODE();
    ASSERT(PiSystemStartRequest.DeviceObject == NULL);

    KeInitializeEvent(&PnpSystemDeviceEnumerationComplete, NotificationEvent, FALSE);
    PiSystemStartRequest.DeviceObject = IopRootDeviceNode->PhysicalDeviceObject;
    PiSystemStartRequest.Action = PiActionStartSystemDevices;
    ObReferenceObject(PiSystemStartRequest.DeviceObject);

    PiInsertDeviceAction(&PiSystemStartRequest);
}

/* The programs that run before the first session need the disks and the boot volume left alone by the device start */
NTSTATUS
NTAPI
NtSerializeBoot(VOID)
{
    KPROCESSOR_MODE PreviousMode = KeGetPreviousMode();

    PAGED_CODE();

    if (PreviousMode != KernelMode && !SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
        return STATUS_PRIVILEGE_NOT_HELD;
    if (!PnPBootDriversInitialized || PiSystemStartRequest.DeviceObject == NULL)
        return STATUS_UNSUCCESSFUL;

    return KeWaitForSingleObject(&PnpSystemDeviceEnumerationComplete, Executive, KernelMode, FALSE, NULL);
}

VOID
PiQueueDeviceAction(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ DEVICE_ACTION Action,
    _In_opt_ PKEVENT CompletionEvent,
    _Out_opt_ NTSTATUS *CompletionStatus)
{
    PiQueueDeviceActionEx(DeviceObject,
                          Action,
                          CompletionEvent,
                          CompletionStatus,
                          NULL);
}

/* The same, for an action whose answer is more than a status */
VOID
PiQueueDeviceActionEx(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ DEVICE_ACTION Action,
    _In_opt_ PKEVENT CompletionEvent,
    _Out_opt_ NTSTATUS *CompletionStatus,
    _Out_opt_ PPI_QUERY_REMOVE_DATA RemoveData)
{
    PIOP_DEVICE_ACTION_REQUEST Request;

    Request = ExAllocatePoolZero(NonPagedPool,
                                 sizeof(IOP_DEVICE_ACTION_REQUEST),
                                 TAG_PNP_DEVACTION);
    if (Request == NULL)
    {
        if (CompletionStatus != NULL)
        {
            *CompletionStatus = STATUS_INSUFFICIENT_RESOURCES;
        }

        if (CompletionEvent != NULL)
        {
            KeSetEvent(CompletionEvent, IO_NO_INCREMENT, FALSE);
        }

        return;
    }

    /* Who waits for the action, and where its answers go */
    Request->RemoveData = RemoveData;
    Request->CompletionStatus = CompletionStatus;
    Request->CompletionEvent = CompletionEvent;

    /* The request keeps the device until the action is done */
    Request->Action = Action;
    Request->DeviceObject = DeviceObject;
    ObReferenceObject(Request->DeviceObject);

    PiInsertDeviceAction(Request);
}

NTSTATUS
PiPerformSyncDeviceAction(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ DEVICE_ACTION Action)
{
    return PiPerformSyncDeviceActionEx(DeviceObject, Action, NULL);
}

/* The same, for an action whose answer is more than a status */
NTSTATUS
PiPerformSyncDeviceActionEx(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ DEVICE_ACTION Action,
    _Out_opt_ PPI_QUERY_REMOVE_DATA RemoveData)
{
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    KEVENT Event;

    PAGED_CODE();

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    PiQueueDeviceActionEx(DeviceObject, Action, &Event, &Status, RemoveData);

    KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);

    return Status;
}
