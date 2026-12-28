/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Mounted-device removal synchronizes target notification teardown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/mountmgr.c"
#include <hostrt.h>

#define TRACKED_BLOCKS 192
#define OPERATIONS 384
#define TARGET_NOTIFICATION ((PVOID)(ULONG_PTR)0x1000)

typedef enum _OPERATION_KIND
{
    OperationFree,
    OperationUnregister,
    OperationUnregisterEx,
    OperationDeleteLink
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

typedef struct _DEVICE_FIXTURE
{
    PDEVICE_INFORMATION Information;
    PVOID SymbolicNameBuffer;
    PVOID DeviceNameBuffer;
    PVOID UniqueId;
    PSYMLINK_INFORMATION SymLink;
    PVOID SymLinkNameBuffer;
    PUNIQUE_ID_REPLICATE UniqueIdReplicate;
    PVOID ReplicatedUniqueId;
    PASSOCIATED_DEVICE_ENTRY AssociatedDevice;
    PVOID AssociatedNameBuffer;
} DEVICE_FIXTURE, *PDEVICE_FIXTURE;

static TRACKED_BLOCK Blocks[TRACKED_BLOCKS];
static OPERATION OperationLog[OPERATIONS];
static ULONG OperationCount;
static ULONG PlainUnregistrations, ExUnregistrations, FreeOperations, DeletedLinkCount;
static PDEVICE_EXTENSION CurrentExtension;
static PDEVICE_INFORMATION ExpectedDevice;
static PVOID ExpectedSymbolicNameBuffer;
static PVOID ExpectedDeviceNameBuffer;
static PVOID ExpectedUniqueId;
static LONG UnregisterMutexState = 1;
static BOOLEAN StructureActiveAtUnregister;
static BOOLEAN SymbolicNameActiveAtUnregister;
static BOOLEAN DeviceNameActiveAtUnregister;
static BOOLEAN UniqueIdActiveAtUnregister;
static BOOLEAN ReentrantAttempted;
static BOOLEAN ReentrantMadeNoProgress;
static ULONG ReentrantOperationCount;
static ULONG ReentrantFreeOperations;
static ULONG ReentrantExUnregistrations;
static WCHAR RemovalText[96];
static UNICODE_STRING RemovalName;

static VOID RecordOperation(OPERATION_KIND Kind, PVOID Subject)
{
    if (OperationCount >= OPERATIONS)
        HostFail("operation log full");
    OperationLog[OperationCount].Kind = Kind;
    OperationLog[OperationCount].Subject = Subject;
    OperationCount++;
}

static ULONG FindFirstOperation(OPERATION_KIND Kind)
{
    ULONG i;

    for (i = 0; i < OperationCount; i++)
    {
        if (OperationLog[i].Kind == Kind)
            return i + 1;
    }
    return 0;
}

static ULONG FindOperation(OPERATION_KIND Kind, PVOID Subject)
{
    ULONG i;

    for (i = 0; i < OperationCount; i++)
    {
        if (OperationLog[i].Kind == Kind && OperationLog[i].Subject == Subject)
            return i + 1;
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

static BOOLEAN BlockActive(PVOID Data)
{
    PTRACKED_BLOCK Block = FindBlock(Data);

    return Block && !Block->Freed;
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
    FreeOperations++;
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

static VOID CaptureUnregisterState(VOID)
{
    UnregisterMutexState = KeReadStateMutex(&CurrentExtension->DeviceLock);
    StructureActiveAtUnregister = BlockActive(ExpectedDevice);
    SymbolicNameActiveAtUnregister = BlockActive(ExpectedSymbolicNameBuffer);
    DeviceNameActiveAtUnregister = BlockActive(ExpectedDeviceNameBuffer);
    UniqueIdActiveAtUnregister = BlockActive(ExpectedUniqueId);
}

NTSTATUS NTAPI IoUnregisterPlugPlayNotification(PVOID NotificationEntry)
{
    PlainUnregistrations++;
    RecordOperation(OperationUnregister, NotificationEntry);
    CaptureUnregisterState();
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoUnregisterPlugPlayNotificationEx(PVOID NotificationEntry)
{
    ExUnregistrations++;
    RecordOperation(OperationUnregisterEx, NotificationEntry);
    CaptureUnregisterState();

    if (!ReentrantAttempted)
    {
        ReentrantAttempted = TRUE;
        ReentrantOperationCount = OperationCount;
        ReentrantFreeOperations = FreeOperations;
        ReentrantExUnregistrations = ExUnregistrations;
        if (UnregisterMutexState > 0)
        {
            MountMgrMountedDeviceRemoval(CurrentExtension, &RemovalName);
            ReentrantMadeNoProgress = OperationCount == ReentrantOperationCount &&
                                      FreeOperations == ReentrantFreeOperations &&
                                      ExUnregistrations == ReentrantExUnregistrations;
        }
    }

    return STATUS_SUCCESS;
}

NTSTATUS GlobalDeleteSymbolicLink(PUNICODE_STRING DosName)
{
    RecordOperation(OperationDeleteLink, DosName);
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

static VOID MakeDevice(PDEVICE_EXTENSION DeviceExtension,
                       PDEVICE_FIXTURE Fixture,
                       PCWSTR VolumeName,
                       PCWSTR DeviceName,
                       WCHAR DriveLetter,
                       BOOLEAN KeepLinks,
                       BOOLEAN RegisterNotification)
{
    PDEVICE_INFORMATION DeviceInformation;
    WCHAR LinkName[32], AssociatedName[32];

    memset(Fixture, 0, sizeof(*Fixture));
    DeviceInformation = AllocatePool(sizeof(DEVICE_INFORMATION));
    memset(DeviceInformation, 0, sizeof(*DeviceInformation));
    InitializeListHead(&DeviceInformation->SymbolicLinksListHead);
    InitializeListHead(&DeviceInformation->ReplicatedUniqueIdsListHead);
    InitializeListHead(&DeviceInformation->AssociatedDevicesHead);
    DeviceInformation->DeviceExtension = DeviceExtension;
    DeviceInformation->KeepLinks = KeepLinks;
    DeviceInformation->TargetDeviceNotificationEntry = RegisterNotification ? TARGET_NOTIFICATION : NULL;
    AllocateUnicodeString(&DeviceInformation->SymbolicName, VolumeName);
    AllocateUnicodeString(&DeviceInformation->DeviceName, DeviceName);
    DeviceInformation->UniqueId = AllocateUniqueId((UCHAR)DriveLetter);

    _snwprintf(LinkName, RTL_NUMBER_OF(LinkName), L"\\DosDevices\\%c:", DriveLetter);
    _snwprintf(AssociatedName, RTL_NUMBER_OF(AssociatedName), L"\\??\\Associated%c", DriveLetter);

    DeviceInformation->DeviceListEntry.Flink = NULL;
    DeviceInformation->DeviceListEntry.Blink = NULL;

    Fixture->Information = DeviceInformation;
    Fixture->SymbolicNameBuffer = DeviceInformation->SymbolicName.Buffer;
    Fixture->DeviceNameBuffer = DeviceInformation->DeviceName.Buffer;
    Fixture->UniqueId = DeviceInformation->UniqueId;

    Fixture->SymLink = AllocatePool(sizeof(SYMLINK_INFORMATION));
    AllocateUnicodeString(&Fixture->SymLink->Name, LinkName);
    Fixture->SymLinkNameBuffer = Fixture->SymLink->Name.Buffer;
    InsertTailList(&DeviceInformation->SymbolicLinksListHead, &Fixture->SymLink->SymbolicLinksListEntry);

    Fixture->UniqueIdReplicate = AllocatePool(sizeof(UNIQUE_ID_REPLICATE));
    Fixture->UniqueIdReplicate->UniqueId = AllocateUniqueId((UCHAR)(DriveLetter + 1));
    Fixture->ReplicatedUniqueId = Fixture->UniqueIdReplicate->UniqueId;
    InsertTailList(&DeviceInformation->ReplicatedUniqueIdsListHead, &Fixture->UniqueIdReplicate->ReplicatedUniqueIdsListEntry);

    Fixture->AssociatedDevice = AllocatePool(sizeof(ASSOCIATED_DEVICE_ENTRY));
    AllocateUnicodeString(&Fixture->AssociatedDevice->String, AssociatedName);
    Fixture->AssociatedNameBuffer = Fixture->AssociatedDevice->String.Buffer;
    Fixture->AssociatedDevice->DeviceInformation = DeviceInformation;
    InsertTailList(&DeviceInformation->AssociatedDevicesHead, &Fixture->AssociatedDevice->AssociatedDevicesEntry);
}

static VOID FreeDeviceFixture(PDEVICE_FIXTURE Fixture)
{
    PLIST_ENTRY NextEntry;
    PSYMLINK_INFORMATION SymLink;
    PUNIQUE_ID_REPLICATE UniqueId;
    PASSOCIATED_DEVICE_ENTRY AssociatedDevice;
    PDEVICE_INFORMATION DeviceInformation = Fixture->Information;

    while (!IsListEmpty(&DeviceInformation->SymbolicLinksListHead))
    {
        NextEntry = RemoveHeadList(&DeviceInformation->SymbolicLinksListHead);
        SymLink = CONTAINING_RECORD(NextEntry, SYMLINK_INFORMATION, SymbolicLinksListEntry);
        FreePool(SymLink->Name.Buffer);
        FreePool(SymLink);
    }

    while (!IsListEmpty(&DeviceInformation->ReplicatedUniqueIdsListHead))
    {
        NextEntry = RemoveHeadList(&DeviceInformation->ReplicatedUniqueIdsListHead);
        UniqueId = CONTAINING_RECORD(NextEntry, UNIQUE_ID_REPLICATE, ReplicatedUniqueIdsListEntry);
        FreePool(UniqueId->UniqueId);
        FreePool(UniqueId);
    }

    while (!IsListEmpty(&DeviceInformation->AssociatedDevicesHead))
    {
        NextEntry = RemoveHeadList(&DeviceInformation->AssociatedDevicesHead);
        AssociatedDevice = CONTAINING_RECORD(NextEntry, ASSOCIATED_DEVICE_ENTRY, AssociatedDevicesEntry);
        FreePool(AssociatedDevice->String.Buffer);
        FreePool(AssociatedDevice);
    }

    FreePool(DeviceInformation->SymbolicName.Buffer);
    FreePool(DeviceInformation->UniqueId);
    FreePool(DeviceInformation->DeviceName.Buffer);
    FreePool(DeviceInformation);
}

static VOID ResetHarness(VOID)
{
    memset(Blocks, 0, sizeof(Blocks));
    memset(OperationLog, 0, sizeof(OperationLog));
    OperationCount = 0;
    PlainUnregistrations = 0;
    ExUnregistrations = 0;
    FreeOperations = 0;
    DeletedLinkCount = 0;
    CurrentExtension = NULL;
    ExpectedDevice = NULL;
    ExpectedSymbolicNameBuffer = NULL;
    ExpectedDeviceNameBuffer = NULL;
    ExpectedUniqueId = NULL;
    UnregisterMutexState = 1;
    StructureActiveAtUnregister = FALSE;
    SymbolicNameActiveAtUnregister = FALSE;
    DeviceNameActiveAtUnregister = FALSE;
    UniqueIdActiveAtUnregister = FALSE;
    ReentrantAttempted = FALSE;
    ReentrantMadeNoProgress = FALSE;
    ReentrantOperationCount = 0;
    ReentrantFreeOperations = 0;
    ReentrantExUnregistrations = 0;
}

static ULONG DeviceListCount(PDEVICE_EXTENSION DeviceExtension)
{
    ULONG Count = 0;
    PLIST_ENTRY Entry;

    for (Entry = DeviceExtension->DeviceListHead.Flink;
         Entry != &DeviceExtension->DeviceListHead;
         Entry = Entry->Flink)
    {
        Count++;
    }
    return Count;
}

static VOID CheckFixtureFreed(PDEVICE_FIXTURE Fixture, BOOLEAN LinksKept)
{
    HOST_CHECK(!BlockActive(Fixture->Information));
    HOST_CHECK(!BlockActive(Fixture->SymbolicNameBuffer));
    HOST_CHECK(!BlockActive(Fixture->DeviceNameBuffer));
    HOST_CHECK(BlockActive(Fixture->UniqueId) == LinksKept);
    HOST_CHECK(BlockActive(Fixture->SymLink) == LinksKept);
    HOST_CHECK(BlockActive(Fixture->SymLinkNameBuffer) == LinksKept);
    HOST_CHECK(!BlockActive(Fixture->UniqueIdReplicate));
    HOST_CHECK(!BlockActive(Fixture->ReplicatedUniqueId));
    HOST_CHECK(!BlockActive(Fixture->AssociatedDevice));
    HOST_CHECK(!BlockActive(Fixture->AssociatedNameBuffer));
}

static VOID RunRemovalCase(BOOLEAN KeepLinks, PCWSTR VolumeName, PCWSTR DeviceName, WCHAR DriveLetter)
{
    DEVICE_EXTENSION DeviceExtension;
    DEVICE_FIXTURE Removed, Survivor;
    PASSOCIATED_DEVICE_ENTRY CrossAssociated;
    PASSOCIATED_DEVICE_ENTRY SavedCrossAssociated;
    PSAVED_LINK_INFORMATION SavedLinkInformation;
    PLIST_ENTRY Entry;
    ULONG Unregister, FirstFree, OperationsAfterRemoval;
    PVOID CrossAssociatedName;

    ResetHarness();
    memset(&DeviceExtension, 0, sizeof(DeviceExtension));
    KeInitializeMutex(&DeviceExtension.DeviceLock, 0);
    InitializeListHead(&DeviceExtension.DeviceListHead);
    InitializeListHead(&DeviceExtension.OfflineDeviceListHead);
    InitializeListHead(&DeviceExtension.SavedLinksListHead);

    MakeDevice(&DeviceExtension, &Removed, VolumeName, DeviceName, DriveLetter, KeepLinks, TRUE);
    MakeDevice(&DeviceExtension, &Survivor, L"\\??\\Volume{survivor}", L"\\Device\\SurvivorVolume",
               (WCHAR)(DriveLetter + 8), FALSE, FALSE);
    InsertTailList(&DeviceExtension.DeviceListHead, &Removed.Information->DeviceListEntry);
    InsertTailList(&DeviceExtension.DeviceListHead, &Survivor.Information->DeviceListEntry);

    CrossAssociated = AllocatePool(sizeof(ASSOCIATED_DEVICE_ENTRY));
    AllocateUnicodeString(&CrossAssociated->String, L"\\??\\CrossAssociated");
    CrossAssociatedName = CrossAssociated->String.Buffer;
    CrossAssociated->DeviceInformation = Removed.Information;
    InsertTailList(&Survivor.Information->AssociatedDevicesHead, &CrossAssociated->AssociatedDevicesEntry);
    SavedCrossAssociated = CrossAssociated;

    wcscpy(RemovalText, VolumeName);
    RtlInitUnicodeString(&RemovalName, RemovalText);
    CurrentExtension = &DeviceExtension;
    ExpectedDevice = Removed.Information;
    ExpectedSymbolicNameBuffer = Removed.SymbolicNameBuffer;
    ExpectedDeviceNameBuffer = Removed.DeviceNameBuffer;
    ExpectedUniqueId = Removed.UniqueId;

    MountMgrMountedDeviceRemoval(&DeviceExtension, &RemovalName);

    HOST_CHECK(PlainUnregistrations == 0);
    HOST_CHECK(ExUnregistrations == 1);
    HOST_CHECK(UnregisterMutexState > 0);
    HOST_CHECK(StructureActiveAtUnregister);
    HOST_CHECK(SymbolicNameActiveAtUnregister);
    HOST_CHECK(DeviceNameActiveAtUnregister);
    HOST_CHECK(UniqueIdActiveAtUnregister);
    HOST_CHECK(ReentrantAttempted);
    HOST_CHECK(ReentrantMadeNoProgress);

    Unregister = FindOperation(OperationUnregisterEx, TARGET_NOTIFICATION);
    FirstFree = FindFirstOperation(OperationFree);
    HOST_CHECK(Unregister != 0);
    HOST_CHECK(FirstFree != 0);
    HOST_CHECK(FirstFree > Unregister);
    HOST_CHECK(DeletedLinkCount == (KeepLinks ? 0 : 1));
    HOST_CHECK(DeviceListCount(&DeviceExtension) == 1);
    HOST_CHECK(IsListEmpty(&Survivor.Information->AssociatedDevicesHead) == FALSE);
    HOST_CHECK(!BlockActive(SavedCrossAssociated));
    HOST_CHECK(!BlockActive(CrossAssociatedName));
    CheckFixtureFreed(&Removed, KeepLinks);

    OperationsAfterRemoval = OperationCount;
    MountMgrMountedDeviceRemoval(&DeviceExtension, &RemovalName);
    HOST_CHECK(OperationCount == OperationsAfterRemoval);
    HOST_CHECK(ExUnregistrations == 1);
    HOST_CHECK(PlainUnregistrations == 0);

    if (KeepLinks)
    {
        HOST_CHECK(!IsListEmpty(&DeviceExtension.SavedLinksListHead));
        if (!IsListEmpty(&DeviceExtension.SavedLinksListHead))
        {
            Entry = RemoveHeadList(&DeviceExtension.SavedLinksListHead);
            SavedLinkInformation = CONTAINING_RECORD(Entry, SAVED_LINK_INFORMATION, SavedLinksListEntry);
            HOST_CHECK(SavedLinkInformation->UniqueId == Removed.UniqueId);
            HOST_CHECK(!IsListEmpty(&SavedLinkInformation->SymbolicLinksListHead));
            if (!IsListEmpty(&SavedLinkInformation->SymbolicLinksListHead))
            {
                HOST_CHECK(CONTAINING_RECORD(SavedLinkInformation->SymbolicLinksListHead.Flink,
                                             SYMLINK_INFORMATION,
                                             SymbolicLinksListEntry) == Removed.SymLink);
            }
            MountMgrFreeSavedLink(SavedLinkInformation);
        }
    }
    else
    {
        HOST_CHECK(IsListEmpty(&DeviceExtension.SavedLinksListHead));
    }

    HOST_CHECK(IsListEmpty(&Survivor.Information->AssociatedDevicesHead) == FALSE);
    FreeDeviceFixture(&Survivor);
    HOST_CHECK(ActiveAllocations() == 0);
}

int main(void)
{
    RunRemovalCase(FALSE, L"\\??\\Volume{removal-discard}", L"\\Device\\RemovalDiscardVolume", L'E');
    RunRemovalCase(TRUE, L"\\??\\Volume{removal-keep}", L"\\Device\\RemovalKeepVolume", L'K');
    return HOST_CHECK_DONE();
}
