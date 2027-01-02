/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A created mount point is written to the remote database only when it can also be kept in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/device.c"
#include <hostrt.h>

#define SOURCE_VOLUME L"\\??\\C:"
#define TARGET_VOLUME L"\\??\\Volume"

static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;
static DEVICE_INFORMATION Source, Target;
static BOOLEAN FailReplica;
static NTSTATUS WriteStatus;
static LONG Outstanding;
static ULONG Writes, OpenDatabases, OpenAttempts, Waits, Releases;
static NTSTATUS WaitStatus;

NTSTATUS WaitForRemoteDatabaseSemaphore(PDEVICE_EXTENSION Extension)
{
    HOST_CHECK(KeReadStateMutex(&Extension->DeviceLock) == 1);
    Waits++;
    return WaitStatus;
}

VOID ReleaseRemoteDatabaseSemaphore(PDEVICE_EXTENSION Extension)
{
    Releases++;
}

VOID ReconcileThisDatabaseWithMaster(PDEVICE_EXTENSION Extension, PDEVICE_INFORMATION Device) { }

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    if (FailReplica && NumberOfBytes == sizeof(UNIQUE_ID_REPLICATE))
        return NULL;
    Outstanding++;
    return calloc(1, NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    Outstanding--;
    free(P);
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    *FileHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FsInformation, ULONG Length,
                                            FS_INFORMATION_CLASS FsInformationClass)
{
    PFILE_FS_DEVICE_INFORMATION Device = FsInformation;

    Device->DeviceType = FILE_DEVICE_DISK;
    Device->Characteristics = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FileInformation,
                                      ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
{
    PFILE_NAME_INFORMATION Name = FileInformation;

    Name->FileNameLength = 4 * sizeof(WCHAR);
    if (Length < sizeof(*Name) + Name->FileNameLength)
        return STATUS_BUFFER_OVERFLOW;
    memcpy(Name->FileName, L"\\abc", Name->FileNameLength);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    static FILE_OBJECT File;

    *Object = &File;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION Information, ULONG Length, PULONG ReturnLength)
{
    memset(Information, 0, sizeof(*Information));
    return STATUS_SUCCESS;
}

NTSTATUS QueryDeviceInformation(PUNICODE_STRING SymbolicName, PUNICODE_STRING DeviceName, PMOUNTDEV_UNIQUE_ID *UniqueId,
                                PBOOLEAN Removable, PBOOLEAN DriveLetterAllowed, PBOOLEAN HasGuid, LPGUID StableGuid, PBOOLEAN IsFT)
{
    if (DeviceName)
    {
        DeviceName->Length = DeviceName->MaximumLength = 2 * sizeof(WCHAR);
        DeviceName->Buffer = AllocatePool(DeviceName->MaximumLength);
    }
    if (UniqueId)
    {
        *UniqueId = AllocatePool(sizeof(MOUNTDEV_UNIQUE_ID) + 4);
        (*UniqueId)->UniqueIdLength = 4;
    }
    return STATUS_SUCCESS;
}

NTSTATUS FindDeviceInfo(PDEVICE_EXTENSION DeviceExtension, PUNICODE_STRING SymbolicName, BOOLEAN DeviceNameGiven,
                        PDEVICE_INFORMATION *DeviceInformation)
{
    *DeviceInformation = SymbolicName->Length == sizeof(TARGET_VOLUME) - sizeof(WCHAR) ? &Target : &Source;
    return STATUS_SUCCESS;
}

VOID MountMgrNotify(PDEVICE_EXTENSION DeviceExtension) { }
VOID MountMgrNotifyNameChange(PDEVICE_EXTENSION DeviceExtension, PUNICODE_STRING DeviceName, BOOLEAN ValidateVolume) { }

HANDLE OpenRemoteDatabase(PDEVICE_INFORMATION DeviceInformation, BOOLEAN MigrateDatabase)
{
    OpenAttempts++;
    OpenDatabases++;
    return (HANDLE)2;
}

NTSTATUS CloseRemoteDatabase(HANDLE Database)
{
    OpenDatabases--;
    return STATUS_SUCCESS;
}

PDATABASE_ENTRY GetRemoteDatabaseEntry(HANDLE Database, LONG StartingOffset) { return NULL; }

NTSTATUS AddRemoteDatabaseEntry(HANDLE Database, PDATABASE_ENTRY Entry)
{
    Writes++;
    return WriteStatus;
}

static NTSTATUS Dispatch(ULONG Code, NTSTATUS Wait, BOOLEAN NoReplica, NTSTATUS Write)
{
    static DEVICE_EXTENSION Extension;
    static DEVICE_OBJECT Device;
    ULONG Completed = HostCompletedIrps;
    static struct
    {
        MOUNTMGR_VOLUME_MOUNT_POINT Point;
        WCHAR Source[RTL_NUMBER_OF(SOURCE_VOLUME)];
        WCHAR Target[RTL_NUMBER_OF(TARGET_VOLUME)];
    } Input = { .Source = SOURCE_VOLUME, .Target = TARGET_VOLUME };
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Input.Point.SourceVolumeNameOffset = (USHORT)((PUCHAR)Input.Source - (PUCHAR)&Input);
    Input.Point.SourceVolumeNameLength = sizeof(SOURCE_VOLUME) - sizeof(WCHAR);
    Input.Point.TargetVolumeNameOffset = (USHORT)((PUCHAR)Input.Target - (PUCHAR)&Input);
    Input.Point.TargetVolumeNameLength = sizeof(TARGET_VOLUME) - sizeof(WCHAR);
    Irp->AssociatedIrp.SystemBuffer = &Input;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Input);
    Device.DeviceExtension = &Extension;
    KeInitializeMutex(&Extension.DeviceLock, 0);
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    WaitStatus = Wait;
    Waits = Releases = OpenAttempts = 0;
    FailReplica = NoReplica;
    WriteStatus = Write;
    Writes = 0;
    Outstanding = 0;
    Status = MountMgrDeviceControl(&Device, Irp);
    HOST_CHECK(Waits == 1 && Releases == (NT_SUCCESS(Wait) ? 1 : 0));
    HOST_CHECK(KeReadStateMutex(&Extension.DeviceLock) == 1);
    HOST_CHECK(HostCompletedIrps == Completed + 1 && Irp->IoStatus.Status == Status);
    free(Irp);
    return Status;
}

static BOOLEAN Unchanged(VOID)
{
    return !Outstanding && !OpenDatabases && IsListEmpty(&Source.ReplicatedUniqueIdsListHead) && IsListEmpty(&Target.AssociatedDevicesHead);
}

int main(void)
{
    NTSTATUS Status;

    InitializeListHead(&Source.ReplicatedUniqueIdsListHead);
    InitializeListHead(&Source.AssociatedDevicesHead);
    InitializeListHead(&Target.ReplicatedUniqueIdsListHead);
    InitializeListHead(&Target.AssociatedDevicesHead);
    Target.SkipNotifications = TRUE;

    Status = Dispatch(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_DELETED, STATUS_IO_TIMEOUT, FALSE, STATUS_SUCCESS);
    HOST_CHECK(Status == STATUS_IO_TIMEOUT);
    HOST_CHECK(!OpenAttempts);
    HOST_CHECK(!Writes && Unchanged());

    Status = Dispatch(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_CREATED, STATUS_IO_TIMEOUT, FALSE, STATUS_DISK_FULL);
    HOST_CHECK(Status == STATUS_IO_TIMEOUT);
    HOST_CHECK(!OpenAttempts);
    HOST_CHECK(!Writes && Unchanged());

    Status = Dispatch(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_DELETED, STATUS_SUCCESS, FALSE, STATUS_SUCCESS);
    HOST_CHECK(Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK(OpenAttempts == 1 && !Writes && Unchanged());

    Status = Dispatch(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_CREATED, STATUS_SUCCESS, TRUE, STATUS_SUCCESS);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "without memory for the replica: 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!Writes, "the database was written without a replica in memory");
    HOST_CHECK_MSG(Unchanged(), "without memory for the replica: %d blocks left", (int)Outstanding);

    Status = Dispatch(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_CREATED, STATUS_SUCCESS, FALSE, STATUS_DISK_FULL);
    HOST_CHECK_MSG(Status == STATUS_DISK_FULL, "a failed write gave 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(Unchanged(), "a failed write left %d blocks", (int)Outstanding);

    Status = Dispatch(IOCTL_MOUNTMGR_VOLUME_MOUNT_POINT_CREATED, STATUS_SUCCESS, FALSE, STATUS_SUCCESS);
    HOST_CHECK(Status == STATUS_SUCCESS && Writes == 1 && !OpenDatabases);
    HOST_CHECK(!IsListEmpty(&Source.ReplicatedUniqueIdsListHead) && !IsListEmpty(&Target.AssociatedDevicesHead));
    HOST_CHECK_MSG(Outstanding == 4, "a created mount point keeps %d blocks", (int)Outstanding);
    return HOST_CHECK_DONE();
}
