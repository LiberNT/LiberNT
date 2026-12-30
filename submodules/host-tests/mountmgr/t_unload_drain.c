/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unload drains mounted devices without deleting their links
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/mountmgr.c"
#include <hostrt.h>

#define TRACKED_BLOCKS 128
#define OPERATIONS 256
#define DELETED_LINKS 8
#define DELETED_NAME_CHARS 128
#define CONTROL_LINK L"\\DosDevices\\MountPointMgrTest"
#define DEVICE_OBJECT_NAME L"\\Device\\MountPointMgrTest"
#define REGISTRY_PATH L"\\Registry\\Machine\\System\\Test"
#define EXTENSION_NOTIFICATION ((PVOID)(ULONG_PTR)0xe000)
#define TARGET_NOTIFICATION(n) ((PVOID)(ULONG_PTR)(0x1000 + (n)))

typedef enum _OPERATION_KIND
{
    OperationFree,
    OperationUnregister,
    OperationUnregisterEx,
    OperationDeleteLink,
    OperationWaitOnline,
    OperationDeleteDevice
} OPERATION_KIND;

typedef struct _TRACKED_BLOCK
{
    PVOID Data;
    BOOLEAN Freed;
} TRACKED_BLOCK, *PTRACKED_BLOCK;

typedef struct _OPERATION
{
    OPERATION_KIND Kind;
    PVOID Subject;
} OPERATION, *POPERATION;

UNICODE_STRING DosDevicesMount;

static TRACKED_BLOCK Blocks[TRACKED_BLOCKS];
static OPERATION OperationLog[OPERATIONS];
static ULONG OperationCount;
static ULONG PlainUnregistrations, ExUnregistrations, ShutdownUnregistrations;
static WCHAR DeletedNames[DELETED_LINKS][DELETED_NAME_CHARS];
static ULONG DeletedLinkCount;
static PDEVICE_EXTENSION CurrentExtension;
static PDEVICE_INFORMATION Devices[2];
static PVOID TargetEntries[2];
static LONG TargetMutexStates[2] = { -1, -1 };
static LONG WaitOnlineMutexState = 1;
static ULONG WaitOnlineCount;

static VOID RecordOperation(OPERATION_KIND Kind, PVOID Subject)
{
    if (OperationCount >= OPERATIONS)
        HostFail("operation log full");
    OperationLog[OperationCount].Kind = Kind;
    OperationLog[OperationCount].Subject = Subject;
    OperationCount++;
}

static ULONG FindOperation(OPERATION_KIND Kind, PVOID Subject)
{
    ULONG i;

    for (i = OperationCount; i; i--)
    {
        if (OperationLog[i - 1].Kind == Kind && OperationLog[i - 1].Subject == Subject)
            return i;
    }
    return 0;
}

static PTRACKED_BLOCK FindBlock(PVOID Data)
{
    ULONG i;

    for (i = 0; i < TRACKED_BLOCKS; i++)
    {
        if (Blocks[i].Data == Data)
            return &Blocks[i];
    }
    return NULL;
}

static ULONG ActiveAllocations(VOID)
{
    ULONG i, Active = 0;

    for (i = 0; i < TRACKED_BLOCKS; i++)
    {
        if (Blocks[i].Data && !Blocks[i].Freed)
            Active++;
    }
    return Active;
}

static VOID FreeTracked(PVOID Data)
{
    PTRACKED_BLOCK Block = FindBlock(Data);

    if (!Block)
        HostFail("free of untracked pool block %p", Data);
    if (Block->Freed)
        HostFail("double free of pool block %p", Data);
    Block->Freed = TRUE;
    RecordOperation(OperationFree, Data);
    free(Data);
}

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    ULONG i;
    PVOID Data;

    (void)PoolType;
    (void)Tag;
    Data = malloc(NumberOfBytes ? NumberOfBytes : 1);
    if (!Data)
        HostFail("out of host memory");
    memset(Data, 0xa5, NumberOfBytes);
    for (i = 0; i < TRACKED_BLOCKS; i++)
    {
        if (!Blocks[i].Data)
        {
            Blocks[i].Data = Data;
            Blocks[i].Freed = FALSE;
            return Data;
        }
    }
    HostFail("tracked block table full");
    return NULL;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    (void)Tag;
    FreeTracked(P);
}

VOID NTAPI ExFreePool(PVOID P)
{
    FreeTracked(P);
}

NTSTATUS NTAPI IoUnregisterPlugPlayNotification(PVOID NotificationEntry)
{
    PlainUnregistrations++;
    RecordOperation(OperationUnregister, NotificationEntry);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoUnregisterPlugPlayNotificationEx(PVOID NotificationEntry)
{
    ULONG i;

    ExUnregistrations++;
    RecordOperation(OperationUnregisterEx, NotificationEntry);
    for (i = 0; i < RTL_NUMBER_OF(TargetEntries); i++)
    {
        if (TargetEntries[i] == NotificationEntry)
            TargetMutexStates[i] = KeReadStateMutex(&CurrentExtension->DeviceLock);
    }
    return STATUS_SUCCESS;
}

VOID NTAPI IoUnregisterShutdownNotification(PDEVICE_OBJECT DeviceObject)
{
    ShutdownUnregistrations++;
}

VOID WaitForOnlinesToComplete(PDEVICE_EXTENSION DeviceExtension)
{
    WaitOnlineCount++;
    WaitOnlineMutexState = KeReadStateMutex(&DeviceExtension->DeviceLock);
    RecordOperation(OperationWaitOnline, DeviceExtension);
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject)
{
    RecordOperation(OperationDeleteDevice, DeviceObject);
    if (DeviceObject->DriverObject)
    {
        PDEVICE_OBJECT *Link = &DeviceObject->DriverObject->DeviceObject;
        while (*Link && *Link != DeviceObject)
            Link = &(*Link)->NextDevice;
        if (*Link)
            *Link = DeviceObject->NextDevice;
    }
    ExFreePool(DeviceObject);
}

NTSTATUS GlobalDeleteSymbolicLink(PUNICODE_STRING DosName)
{
    ULONG Length;

    RecordOperation(OperationDeleteLink, DosName);
    if (DeletedLinkCount < DELETED_LINKS)
    {
        Length = DosName->Length / sizeof(WCHAR);
        if (Length >= DELETED_NAME_CHARS)
            Length = DELETED_NAME_CHARS - 1;
        memcpy(DeletedNames[DeletedLinkCount], DosName->Buffer, Length * sizeof(WCHAR));
        DeletedNames[DeletedLinkCount][Length] = 0;
    }
    DeletedLinkCount++;
    return STATUS_SUCCESS;
}

static VOID AllocateUnicodeString(PUNICODE_STRING String, PCWSTR Text)
{
    SIZE_T Length = (wcslen(Text) + 1) * sizeof(WCHAR);

    String->Buffer = AllocatePool(Length);
    String->MaximumLength = (USHORT)Length;
    String->Length = (USHORT)(Length - sizeof(WCHAR));
    memcpy(String->Buffer, Text, Length);
}

static PMOUNTDEV_UNIQUE_ID AllocateUniqueId(UCHAR Seed)
{
    PMOUNTDEV_UNIQUE_ID UniqueId = AllocatePool(sizeof(MOUNTDEV_UNIQUE_ID) + 4);

    UniqueId->UniqueIdLength = 4;
    memset(UniqueId->UniqueId, Seed, 4);
    return UniqueId;
}

static PDEVICE_INFORMATION MakeDevice(PDEVICE_EXTENSION DeviceExtension, ULONG Index,
                                      BOOLEAN PopulateChildren, BOOLEAN RegisterNotification)
{
    PDEVICE_INFORMATION DeviceInformation = AllocatePool(sizeof(DEVICE_INFORMATION));
    PSYMLINK_INFORMATION SymLink;
    PUNIQUE_ID_REPLICATE UniqueId;
    PASSOCIATED_DEVICE_ENTRY AssociatedDevice;
    WCHAR VolumeName[64], DeviceName[64], LinkName[64], AssociatedName[64];

    _snwprintf(VolumeName, RTL_NUMBER_OF(VolumeName),
               L"\\??\\Volume{00000000-0000-0000-0000-00000000000%u}", Index + 1);
    _snwprintf(DeviceName, RTL_NUMBER_OF(DeviceName), L"\\Device\\HarddiskVolume%u", Index + 1);

    InitializeListHead(&DeviceInformation->SymbolicLinksListHead);
    InitializeListHead(&DeviceInformation->ReplicatedUniqueIdsListHead);
    InitializeListHead(&DeviceInformation->AssociatedDevicesHead);
    DeviceInformation->DeviceExtension = DeviceExtension;
    DeviceInformation->TargetDeviceNotificationEntry = RegisterNotification ? TARGET_NOTIFICATION(Index) : NULL;
    AllocateUnicodeString(&DeviceInformation->SymbolicName, VolumeName);
    AllocateUnicodeString(&DeviceInformation->DeviceName, DeviceName);
    DeviceInformation->UniqueId = AllocateUniqueId((UCHAR)(Index + 1));

    if (!PopulateChildren)
        return DeviceInformation;

    _snwprintf(LinkName, RTL_NUMBER_OF(LinkName), L"\\DosDevices\\%c:", L'E' + Index);
    _snwprintf(AssociatedName, RTL_NUMBER_OF(AssociatedName), L"\\??\\Associated%u", Index + 1);

    SymLink = AllocatePool(sizeof(SYMLINK_INFORMATION));
    AllocateUnicodeString(&SymLink->Name, LinkName);
    InsertTailList(&DeviceInformation->SymbolicLinksListHead, &SymLink->SymbolicLinksListEntry);

    UniqueId = AllocatePool(sizeof(UNIQUE_ID_REPLICATE));
    UniqueId->UniqueId = AllocateUniqueId((UCHAR)(Index + 0x11));
    InsertTailList(&DeviceInformation->ReplicatedUniqueIdsListHead, &UniqueId->ReplicatedUniqueIdsListEntry);

    AssociatedDevice = AllocatePool(sizeof(ASSOCIATED_DEVICE_ENTRY));
    AllocateUnicodeString(&AssociatedDevice->String, AssociatedName);
    AssociatedDevice->DeviceInformation = DeviceInformation;
    InsertTailList(&DeviceInformation->AssociatedDevicesHead, &AssociatedDevice->AssociatedDevicesEntry);

    return DeviceInformation;
}

int main(void)
{
    DRIVER_OBJECT DriverObject;
    UNICODE_STRING DeviceName;
    PDEVICE_EXTENSION DeviceExtension;
    NTSTATUS Status;
    ULONG i;

    memset(&DriverObject, 0, sizeof(DriverObject));
    RtlInitUnicodeString(&DosDevicesMount, CONTROL_LINK);
    RtlInitUnicodeString(&DeviceName, DEVICE_OBJECT_NAME);

    Status = IoCreateDevice(&DriverObject, sizeof(DEVICE_EXTENSION), &DeviceName,
                            FILE_DEVICE_UNKNOWN, 0, FALSE, &gdeviceObject);
    HOST_CHECK(NT_SUCCESS(Status));
    if (!NT_SUCCESS(Status))
        return HOST_CHECK_DONE();

    DeviceExtension = gdeviceObject->DeviceExtension;
    CurrentExtension = DeviceExtension;
    DeviceExtension->DeviceObject = gdeviceObject;
    DeviceExtension->DriverObject = &DriverObject;
    KeInitializeMutex(&DeviceExtension->DeviceLock, 0);
    KeInitializeSemaphore(&DeviceExtension->WorkerSemaphore, 0, 1);
    InitializeListHead(&DeviceExtension->DeviceListHead);
    InitializeListHead(&DeviceExtension->OfflineDeviceListHead);
    InitializeListHead(&DeviceExtension->SavedLinksListHead);
    InitializeListHead(&DeviceExtension->UniqueIdWorkerItemListHead);
    InitializeListHead(&DeviceExtension->IrpListHead);
    DeviceExtension->WorkerReferences = -1;
    DeviceExtension->NotificationEntry = EXTENSION_NOTIFICATION;
    AllocateUnicodeString(&DeviceExtension->RegistryPath, REGISTRY_PATH);
    DeviceExtension->DriveLetterData = AllocatePool(32);

    for (i = 0; i < RTL_NUMBER_OF(Devices); i++)
    {
        Devices[i] = MakeDevice(DeviceExtension, i, i == 0, i == 0);
        TargetEntries[i] = Devices[i]->TargetDeviceNotificationEntry;
        InsertTailList(&DeviceExtension->DeviceListHead, &Devices[i]->DeviceListEntry);
    }

    HOST_CHECK(IsListEmpty(&Devices[1]->SymbolicLinksListHead));
    HOST_CHECK(IsListEmpty(&Devices[1]->ReplicatedUniqueIdsListHead));
    HOST_CHECK(IsListEmpty(&Devices[1]->AssociatedDevicesHead));
    HOST_CHECK(Devices[1]->TargetDeviceNotificationEntry == NULL);

    MountMgrUnload(&DriverObject);

    HOST_CHECK(ShutdownUnregistrations == 1);
    HOST_CHECK(PlainUnregistrations == 0);
    HOST_CHECK(ExUnregistrations == 2);
    HOST_CHECK(ActiveAllocations() == 0);
    HOST_CHECK(DeletedLinkCount == 1);
    HOST_CHECK(wcscmp(DeletedNames[0], CONTROL_LINK) == 0);

    for (i = 0; i < RTL_NUMBER_OF(Devices); i++)
    {
        ULONG Unregister, Free;

        Free = FindOperation(OperationFree, Devices[i]);
        HOST_CHECK(Free != 0);
        if (!TargetEntries[i])
            continue;

        Unregister = FindOperation(OperationUnregisterEx, TargetEntries[i]);
        HOST_CHECK(Unregister != 0);
        HOST_CHECK(Free > Unregister);
        HOST_CHECK(TargetMutexStates[i] > 0);
    }

    /* The online notification drain runs once, with the device lock held,
     * after every notification unregistration, before the device goes away */
    HOST_CHECK(WaitOnlineCount == 1);
    HOST_CHECK(WaitOnlineMutexState <= 0);

    {
        ULONG WaitOnline, DeleteDevice;
        ULONG LastUnregisterEx = 0;

        for (i = 0; i < OperationCount; i++)
        {
            if (OperationLog[i].Kind == OperationUnregisterEx)
                LastUnregisterEx = i + 1;
        }

        WaitOnline = FindOperation(OperationWaitOnline, DeviceExtension);
        DeleteDevice = FindOperation(OperationDeleteDevice, gdeviceObject);
        HOST_CHECK(WaitOnline != 0);
        HOST_CHECK(WaitOnline > LastUnregisterEx);
        HOST_CHECK(DeleteDevice != 0);
        HOST_CHECK(DeleteDevice > WaitOnline);
    }

    return HOST_CHECK_DONE();
}
