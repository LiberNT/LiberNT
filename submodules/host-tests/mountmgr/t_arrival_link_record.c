/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device arrival records a link only after its creation, redirection or lookup of the intended target
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/mountmgr.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

/* symlink.c sends the deprecated Windows 2000 notification after the Windows 2003 one */
#define IOCTL_MOUNTDEV_LINK_CREATED_UNSECURE_DEPRECATED     CTL_CODE(MOUNTDEVCONTROLTYPE, 4, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* The database paths live in database.c, which this test does not compile */
PWSTR DatabasePath = L"\\Registry\\Machine\\System\\MountedDevices";
PWSTR OfflinePath = L"\\Registry\\Machine\\System\\MountedDevices\\Offline";

/* The volume device below the mount manager and the object table of the test */
static DEVICE_OBJECT VolumeDevice, ForeignDevice;
static FILE_OBJECT VolumeFile, ForeignFile;
static DRIVER_OBJECT VolumeDriver;
static UNICODE_STRING VolumeLinkName;
static WCHAR VolumeLinkBuffer[MAX_PATH];

/* Emulated object manager: a link name resolves to this device, or the open fails */
static PDEVICE_OBJECT LinkTargetDevice;
static BOOLEAN LinkObjectExists;

/* Emulated device answers */
static NTSTATUS VolumeNameStatus, ForeignNameStatus;
static ULONG LinkCreatedNotifications, LinkCreatedDeprecatedNotifications;
static ULONG CreateCalls, DeleteCalls, OnlineNotifications, UniqueIdNotifications;

/* Creation of the symlink itself is scripted: fail the first creations, then answer */
#define CREATE_ALWAYS 0
#define CREATE_NEVER 1
#define CREATE_FAIL_ONCE 2
static LONG CreateMode;
static NTSTATUS CreateStatus = STATUS_OBJECT_NAME_COLLISION;

static LONG LiveAllocations;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block = calloc(1, NumberOfBytes ? NumberOfBytes : 1);
    if (Block)
        LiveAllocations++;
    return Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (P)
        LiveAllocations--;
    free(P);
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING ObjectName, ACCESS_MASK DesiredAccess, PFILE_OBJECT *FileObject,
                                        PDEVICE_OBJECT *DeviceObject)
{
    static const WCHAR ArrivalPrefix[] = L"\\Device\\";

    if (ObjectName->Length >= sizeof(ArrivalPrefix) - sizeof(WCHAR) &&
        memcmp(ObjectName->Buffer, ArrivalPrefix, sizeof(ArrivalPrefix) - sizeof(WCHAR)) == 0)
    {
        VolumeFile.FileName.Length = 0;
        VolumeFile.DeviceObject = &VolumeDevice;
        *FileObject = &VolumeFile;
        *DeviceObject = &VolumeDevice;
        return STATUS_SUCCESS;
    }
    if (LinkObjectExists && LinkTargetDevice)
    {
        if (LinkTargetDevice == &ForeignDevice)
        {
            ForeignFile.FileName.Length = 0;
            ForeignFile.DeviceObject = &ForeignDevice;
            *FileObject = &ForeignFile;
            *DeviceObject = &ForeignDevice;
        }
        else
        {
            VolumeFile.FileName.Length = 0;
            VolumeFile.DeviceObject = &VolumeDevice;
            *FileObject = &VolumeFile;
            *DeviceObject = &VolumeDevice;
        }
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI IoCreateSymbolicLink2(PUNICODE_STRING SymbolicLinkName, PIO_SYMBOLIC_LINK_PARAMETERS Parameters)
{
    CreateCalls++;
    if (CreateMode == CREATE_ALWAYS)
    {
        /* A created link resolves to the volume device from then on */
        LinkObjectExists = TRUE;
        LinkTargetDevice = &VolumeDevice;
        return STATUS_SUCCESS;
    }
    if (CreateMode == CREATE_FAIL_ONCE)
    {
        CreateMode = CREATE_ALWAYS;
        return CreateStatus;
    }
    return CreateStatus;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    DeleteCalls++;
    LinkObjectExists = FALSE;
    LinkTargetDevice = NULL;
    return STATUS_SUCCESS;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    static UCHAR Buffer[sizeof(IRP) + sizeof(IO_STACK_LOCATION)];
    PIRP Irp = (PIRP)Buffer;
    PIO_STACK_LOCATION Stack;

    IoInitializeIrp(Irp, sizeof(Buffer), 1);
    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    Irp->UserBuffer = OutputBuffer;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputBufferLength;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputBufferLength;
    return Irp;
}

static NTSTATUS AnswerName(PVOID OutputBuffer, ULONG OutputBufferLength, PCWSTR Text, NTSTATUS Answer)
{
    PMOUNTDEV_NAME Name = OutputBuffer;
    ULONG Length = 0;

    if (!NT_SUCCESS(Answer))
        return Answer;
    while (Text[Length])
        Length++;
    Length *= sizeof(WCHAR);
    if (OutputBufferLength < sizeof(MOUNTDEV_NAME) + Length - sizeof(WCHAR))
    {
        Name->NameLength = (USHORT)Length;
        return STATUS_BUFFER_OVERFLOW;
    }
    Name->NameLength = (USHORT)Length;
    memcpy(Name->Name, Text, Length);
    return STATUS_SUCCESS;
}

static UCHAR TestUniqueIdBytes[4] = { 7, 3, 9, 1 };

static NTSTATUS AnswerUniqueId(PVOID OutputBuffer, ULONG OutputBufferLength)
{
    PMOUNTDEV_UNIQUE_ID Id = OutputBuffer;

    if (OutputBufferLength < sizeof(MOUNTDEV_UNIQUE_ID) + sizeof(TestUniqueIdBytes) - 1)
    {
        Id->UniqueIdLength = sizeof(TestUniqueIdBytes);
        return STATUS_BUFFER_OVERFLOW;
    }
    Id->UniqueIdLength = sizeof(TestUniqueIdBytes);
    memcpy(Id->UniqueId, TestUniqueIdBytes, sizeof(TestUniqueIdBytes));
    return STATUS_SUCCESS;
}

/* The volume device answers its name, unique id and stable GUID; partition and
 * device-number queries fail, which keeps the letter allowed and the volume basic. */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack;
    ULONG IoControlCode;
    NTSTATUS Status = STATUS_INVALID_DEVICE_REQUEST;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->DeviceObject = DeviceObject;
    IoControlCode = Stack->Parameters.DeviceIoControl.IoControlCode;

    switch (IoControlCode)
    {
    case IOCTL_MOUNTDEV_QUERY_DEVICE_NAME:
        if (DeviceObject == &ForeignDevice)
            Status = AnswerName(Irp->UserBuffer, Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                L"\\Device\\ForeignVolume0", ForeignNameStatus);
        else
            Status = AnswerName(Irp->UserBuffer, Stack->Parameters.DeviceIoControl.OutputBufferLength,
                                L"\\Device\\HarddiskVolume1", VolumeNameStatus);
        break;

    case IOCTL_MOUNTDEV_QUERY_UNIQUE_ID:
        Status = AnswerUniqueId(Irp->UserBuffer, Stack->Parameters.DeviceIoControl.OutputBufferLength);
        break;

    case IOCTL_MOUNTDEV_QUERY_STABLE_GUID:
        if (Stack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(GUID))
        {
            static const GUID StableGuid = { 0xaabbccdd, 0x1122, 0x3344, { 0x55, 0x66, 0x77, 0x88, 0x99, 0x00, 0xaa, 0xbb } };
            memcpy(Irp->UserBuffer, &StableGuid, sizeof(GUID));
            Status = STATUS_SUCCESS;
        }
        else
        {
            Status = STATUS_BUFFER_TOO_SMALL;
        }
        break;

    case IOCTL_MOUNTDEV_QUERY_SUGGESTED_LINK_NAME:
        Status = STATUS_NOT_FOUND;
        break;

    case IOCTL_DISK_GET_PARTITION_INFO_EX:
    case IOCTL_STORAGE_GET_DEVICE_NUMBER:
        Status = STATUS_INVALID_DEVICE_REQUEST;
        break;

    case IOCTL_MOUNTDEV_LINK_CREATED:
        LinkCreatedNotifications++;
        Status = STATUS_SUCCESS;
        break;

#if (NTDDI_VERSION >= NTDDI_WS03)
    case IOCTL_MOUNTDEV_LINK_CREATED_UNSECURE_DEPRECATED:
        LinkCreatedDeprecatedNotifications++;
        Status = STATUS_SUCCESS;
        break;
#endif
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* The registry of the test holds no link values and no offline entries */
NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData,
                                     ULONG ValueLength)
{
    return STATUS_SUCCESS;
}

VOID NTAPI SendOnlineNotification(PUNICODE_STRING SymbolicName)
{
    OnlineNotifications++;
}

VOID NTAPI IssueUniqueIdChangeNotify(IN PDEVICE_EXTENSION DeviceExtension, IN PUNICODE_STRING DeviceName, IN PMOUNTDEV_UNIQUE_ID UniqueId)
{
    UniqueIdNotifications++;
}

VOID NTAPI DeleteFromLocalDatabase(IN PUNICODE_STRING SymbolicLink, IN PMOUNTDEV_UNIQUE_ID UniqueId)
{
}

/* Database and notification routines the arrival path does not reach in these scenarios */
VOID NTAPI RegisterForTargetDeviceNotification(IN PDEVICE_EXTENSION DeviceExtension, IN PDEVICE_INFORMATION DeviceInformation)
{
    HostFail("manual registration must not register for notifications");
}

VOID NTAPI ReconcileThisDatabaseWithMaster(IN PDEVICE_EXTENSION DeviceExtension, IN PDEVICE_INFORMATION DeviceInformation)
{
    HostFail("no database reconciliation without automatic drive letters");
}

static BOOLEAN EqualUnicodeString(PCUNICODE_STRING Left, PCWSTR Right)
{
    ULONG Length = 0;

    while (Right[Length])
        Length++;
    return Left->Length == Length * sizeof(WCHAR) && memcmp(Left->Buffer, Right, Left->Length) == 0;
}

static DEVICE_EXTENSION Extension;
static GUID TestGuid = { 0xaabbccdd, 0x1122, 0x3344, { 0x55, 0x66, 0x77, 0x88, 0x99, 0x00, 0xaa, 0xbb } };

/* The link the stable GUID of the device makes the arrival recreate */
static VOID ComputeVolumeLinkName(void)
{
    UNICODE_STRING GuidString;

    RtlInitUnicodeString(&VolumeLinkName, NULL);
    RtlStringFromGUID(&TestGuid, &GuidString);
    wcscpy(VolumeLinkBuffer, L"\\??\\Volume");
    wcscat(VolumeLinkBuffer, GuidString.Buffer);
    RtlFreeUnicodeString(&GuidString);
    RtlInitUnicodeString(&VolumeLinkName, VolumeLinkBuffer);
}

static PSAVED_LINK_INFORMATION MakeSavedLink(PCWSTR LinkText)
{
    PSAVED_LINK_INFORMATION Saved = ExAllocatePoolWithTag(PagedPool, sizeof(*Saved), 'AtnM');
    PSYMLINK_INFORMATION Entry = ExAllocatePoolWithTag(PagedPool, sizeof(*Entry), 'AtnM');
    ULONG Bytes = ((ULONG)wcslen(LinkText) + 1) * sizeof(WCHAR);

    memset(Saved, 0, sizeof(*Saved));
    memset(Entry, 0, sizeof(*Entry));
    InitializeListHead(&Saved->SymbolicLinksListHead);
    Saved->UniqueId = ExAllocatePoolWithTag(PagedPool, sizeof(MOUNTDEV_UNIQUE_ID) + sizeof(TestUniqueIdBytes), 'AtnM');
    Saved->UniqueId->UniqueIdLength = sizeof(TestUniqueIdBytes);
    memcpy(Saved->UniqueId->UniqueId, TestUniqueIdBytes, sizeof(TestUniqueIdBytes));
    Entry->Name.Buffer = ExAllocatePoolWithTag(PagedPool, Bytes, 'AtnM');
    memcpy(Entry->Name.Buffer, LinkText, Bytes);
    Entry->Name.Length = (USHORT)(Bytes - sizeof(WCHAR));
    Entry->Name.MaximumLength = (USHORT)Bytes;
    InsertTailList(&Saved->SymbolicLinksListHead, &Entry->SymbolicLinksListEntry);
    return Saved;
}

static VOID NewExtension(void)
{
    memset(&Extension, 0, sizeof(Extension));
    InitializeListHead(&Extension.DeviceListHead);
    InitializeListHead(&Extension.OfflineDeviceListHead);
    InitializeListHead(&Extension.SavedLinksListHead);
    KeInitializeMutex(&Extension.DeviceLock, 0);
    Extension.AutomaticDriveLetter = FALSE;
    memset(&VolumeDevice, 0, sizeof(VolumeDevice));
    memset(&ForeignDevice, 0, sizeof(ForeignDevice));
    memset(&VolumeFile, 0, sizeof(VolumeFile));
    memset(&ForeignFile, 0, sizeof(ForeignFile));
    VolumeDevice.DriverObject = &VolumeDriver;
    ForeignDevice.DriverObject = &VolumeDriver;
    CreateCalls = DeleteCalls = 0;
    LinkCreatedNotifications = LinkCreatedDeprecatedNotifications = 0;
    OnlineNotifications = UniqueIdNotifications = 0;
    VolumeNameStatus = ForeignNameStatus = STATUS_SUCCESS;
    LinkObjectExists = FALSE;
    LinkTargetDevice = NULL;
    CreateMode = CREATE_ALWAYS;
}

/* Free what the arrival keeps: the device, its name buffers, its unique id and the recorded links. */
static ULONG TeardownDevice(PDEVICE_INFORMATION DeviceInformation)
{
    PLIST_ENTRY Head = &DeviceInformation->SymbolicLinksListHead;
    ULONG Recorded = 0;

    while (!IsListEmpty(Head))
    {
        PLIST_ENTRY Next = RemoveHeadList(Head);
        PSYMLINK_INFORMATION Entry = CONTAINING_RECORD(Next, SYMLINK_INFORMATION, SymbolicLinksListEntry);
        Recorded++;
        ExFreePoolWithTag(Entry->Name.Buffer, 'AtnM');
        ExFreePoolWithTag(Entry, 'AtnM');
    }
    RemoveEntryList(&DeviceInformation->DeviceListEntry);
    ExFreePoolWithTag(DeviceInformation->UniqueId, 'AtnM');
    ExFreePoolWithTag(DeviceInformation->DeviceName.Buffer, 'AtnM');
    ExFreePoolWithTag(DeviceInformation->SymbolicName.Buffer, 'AtnM');
    ExFreePoolWithTag(DeviceInformation, 'AtnM');
    return Recorded;
}

static PDEVICE_INFORMATION OnlyDevice(void)
{
    if (IsListEmpty(&Extension.DeviceListHead))
        return NULL;
    return CONTAINING_RECORD(Extension.DeviceListHead.Flink, DEVICE_INFORMATION, DeviceListEntry);
}

static ULONG CountLinks(PDEVICE_INFORMATION DeviceInformation, PBOOLEAN Online)
{
    PLIST_ENTRY NextEntry;
    ULONG Count = 0;

    *Online = TRUE;
    for (NextEntry = DeviceInformation->SymbolicLinksListHead.Flink;
         NextEntry != &DeviceInformation->SymbolicLinksListHead;
         NextEntry = NextEntry->Flink)
    {
        PSYMLINK_INFORMATION Entry = CONTAINING_RECORD(NextEntry, SYMLINK_INFORMATION, SymbolicLinksListEntry);
        Count++;
        if (!Entry->Online)
            *Online = FALSE;
        HOST_CHECK(EqualUnicodeString(&Entry->Name, VolumeLinkBuffer));
    }
    return Count;
}

static NTSTATUS Arrive(void)
{
    static WCHAR ArrivalNameBuffer[] = L"\\Device\\HarddiskVolume1";
    UNICODE_STRING ArrivalName = { sizeof(ArrivalNameBuffer) - sizeof(WCHAR), sizeof(ArrivalNameBuffer), ArrivalNameBuffer };

    return MountMgrMountedDeviceArrival(&Extension, &ArrivalName, TRUE);
}

int main(void)
{
    NTSTATUS Status;
    PDEVICE_INFORMATION DeviceInformation;
    PSAVED_LINK_INFORMATION Saved;
    BOOLEAN Online;
    ULONG Recorded;
    LONG Balance;

    ComputeVolumeLinkName();

    /* Creation succeeds: the link is recorded and its creation is notified. */
    NewExtension();
    Balance = LiveAllocations;
    Status = Arrive();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "arrival status 0x%lx", (unsigned long)Status);
    DeviceInformation = OnlyDevice();
    HOST_CHECK(DeviceInformation != NULL);
    Recorded = CountLinks(DeviceInformation, &Online);
    HOST_CHECK_MSG(Recorded == 1 && Online, "a created link is not recorded online: %u links", Recorded);
    HOST_CHECK_MSG(LinkCreatedNotifications == 1, "a created link raised %u notifications", LinkCreatedNotifications);
    HOST_CHECK(CreateCalls == 1 && DeleteCalls == 0);
    TeardownDevice(DeviceInformation);
    HOST_CHECK_MSG(LiveAllocations == Balance, "a created link leaks %ld allocations", (long)(LiveAllocations - Balance));

    NewExtension();
    Balance = LiveAllocations;
    Saved = MakeSavedLink(VolumeLinkBuffer);
    InsertTailList(&Extension.SavedLinksListHead, &Saved->SavedLinksListEntry);
    Status = Arrive();
    HOST_CHECK(Status == STATUS_SUCCESS);
    DeviceInformation = OnlyDevice();
    HOST_CHECK(DeviceInformation != NULL);
    Recorded = CountLinks(DeviceInformation, &Online);
    HOST_CHECK(Recorded == 1 && Online);
    HOST_CHECK(LinkCreatedNotifications == 1);
    HOST_CHECK(LinkObjectExists && LinkTargetDevice == &VolumeDevice);
    HOST_CHECK(IsListEmpty(&Extension.SavedLinksListHead));
    TeardownDevice(DeviceInformation);
    HOST_CHECK(LiveAllocations == Balance);

    /* Creation fails, a saved link matches and its recreation succeeds: the redirection is recorded. */
    NewExtension();
    Balance = LiveAllocations;
    Saved = MakeSavedLink(VolumeLinkBuffer);
    InsertTailList(&Extension.SavedLinksListHead, &Saved->SavedLinksListEntry);
    CreateMode = CREATE_FAIL_ONCE;
    Status = Arrive();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "arrival status 0x%lx", (unsigned long)Status);
    DeviceInformation = OnlyDevice();
    HOST_CHECK(DeviceInformation != NULL);
    Recorded = CountLinks(DeviceInformation, &Online);
    HOST_CHECK_MSG(Recorded == 1 && Online, "a redirected link is not recorded online: %u links", Recorded);
    HOST_CHECK_MSG(LinkCreatedNotifications == 1, "a redirected link raised %u notifications", LinkCreatedNotifications);
    HOST_CHECK_MSG(CreateCalls == 2 && DeleteCalls == 1, "redirection made %u creations and %u deletions", CreateCalls, DeleteCalls);
    HOST_CHECK(IsListEmpty(&Extension.SavedLinksListHead));
    TeardownDevice(DeviceInformation);
    HOST_CHECK_MSG(LiveAllocations == Balance, "a redirected link leaks %ld allocations", (long)(LiveAllocations - Balance));

    /* Creation fails, no saved link matches, and the existing link already targets the device: the lookup is recorded. */
    NewExtension();
    Balance = LiveAllocations;
    CreateMode = CREATE_NEVER;
    LinkObjectExists = TRUE;
    LinkTargetDevice = &VolumeDevice;
    Status = Arrive();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "arrival status 0x%lx", (unsigned long)Status);
    DeviceInformation = OnlyDevice();
    HOST_CHECK(DeviceInformation != NULL);
    Recorded = CountLinks(DeviceInformation, &Online);
    HOST_CHECK_MSG(Recorded == 1 && Online, "a link already targeting the device is not recorded online: %u links", Recorded);
    HOST_CHECK(CreateCalls == 1);
    TeardownDevice(DeviceInformation);
    HOST_CHECK_MSG(LiveAllocations == Balance, "a looked-up link leaks %ld allocations", (long)(LiveAllocations - Balance));

    /* Creation fails, no saved link matches, and the existing link targets another device: nothing is recorded. */
    NewExtension();
    Balance = LiveAllocations;
    CreateMode = CREATE_NEVER;
    LinkObjectExists = TRUE;
    LinkTargetDevice = &ForeignDevice;
    Status = Arrive();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "arrival status 0x%lx", (unsigned long)Status);
    DeviceInformation = OnlyDevice();
    HOST_CHECK(DeviceInformation != NULL);
    Recorded = CountLinks(DeviceInformation, &Online);
    HOST_CHECK_MSG(Recorded == 0, "a link targeting another device is recorded: %u links", Recorded);
    HOST_CHECK_MSG(LinkCreatedNotifications == 0, "a foreign link raised %u creation notifications", LinkCreatedNotifications);
    TeardownDevice(DeviceInformation);
    HOST_CHECK_MSG(LiveAllocations == Balance, "a foreign link leaks %ld allocations", (long)(LiveAllocations - Balance));

    /* Creation fails, no saved link matches, and the link cannot even be queried: nothing is recorded. */
    NewExtension();
    Balance = LiveAllocations;
    CreateMode = CREATE_NEVER;
    LinkObjectExists = FALSE;
    Status = Arrive();
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "arrival status 0x%lx", (unsigned long)Status);
    DeviceInformation = OnlyDevice();
    HOST_CHECK(DeviceInformation != NULL);
    Recorded = CountLinks(DeviceInformation, &Online);
    HOST_CHECK_MSG(Recorded == 0, "a link that cannot be queried is recorded: %u links", Recorded);
    HOST_CHECK_MSG(LinkCreatedNotifications == 0, "an unverifiable link raised %u creation notifications", LinkCreatedNotifications);
    TeardownDevice(DeviceInformation);
    HOST_CHECK_MSG(LiveAllocations == Balance, "an unverifiable link leaks %ld allocations", (long)(LiveAllocations - Balance));

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: a device arrival records a link only after creation, redirection or lookup of the intended target");
        return CheckResult;
    }
}
