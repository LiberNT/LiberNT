/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A basic information change that cannot mark the file for backup changes nothing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/setinfo.c"
#include <hostrt.h>

static ULONG ArchiveMarks, BasicSets;
static NTSTATUS ArchiveStatus;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume DiskVolume) { return FALSE; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordSetAutomaticTimestampMask(NtfsFileRecord *FileRecord, UINT32 Fields) { return STATUS_SUCCESS; }

NTSTATUS NtfsFileRecordSetBasicInformation(NtfsFileRecord *FileRecord, const NtfsFileBasicInformation *Information)
{
    BasicSets++;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsApplyPendingArchive(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    if (!InterlockedExchange(&FileCB->ArchivePending, FALSE))
        return STATUS_SUCCESS;
    ArchiveMarks++;
    if (!NT_SUCCESS(ArchiveStatus))
        InterlockedExchange(&FileCB->ArchivePending, TRUE);
    return ArchiveStatus;
}

NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord *FileRecord, NtfsFileBasicInformation *Information)
{
    RtlZeroMemory(Information, sizeof(*Information));
    return STATUS_SUCCESS;
}

static NTSTATUS SetLastWriteTime(PVolumeContextBlock VolCB, PFILE_OBJECT FileObj)
{
    static struct
    {
        IRP Irp;
        IO_STACK_LOCATION Stack[2];
    } Packet;
    DEVICE_OBJECT Device = { 0 };
    FILE_BASIC_INFORMATION Basic = { 0 };
    PIO_STACK_LOCATION IrpSp;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Irp.StackCount = 2;
    Packet.Irp.CurrentLocation = 1;
    Packet.Irp.Tail.Overlay.CurrentStackLocation = &Packet.Stack[0];
    Packet.Irp.AssociatedIrp.SystemBuffer = &Basic;
    IrpSp = IoGetCurrentIrpStackLocation(&Packet.Irp);
    IrpSp->MajorFunction = IRP_MJ_SET_INFORMATION;
    IrpSp->FileObject = FileObj;
    IrpSp->Parameters.SetFile.Length = sizeof(Basic);
    IrpSp->Parameters.SetFile.FileInformationClass = FileBasicInformation;
    Device.DeviceExtension = VolCB;
    Basic.LastWriteTime.QuadPart = 0x1000;
    return NtfsFsdSetInformation(&Device, &Packet.Irp);
}

int main(void)
{
    static VolumeContextBlock Volume;
    static StreamContextBlock Stream;
    static FileContextBlock File;
    static FILE_OBJECT Object;
    static int Disk, Record;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Volume.StreamHash); Index++)
        InitializeListHead(&Volume.StreamHash[Index]);
    for (Index = 0; Index < RTL_NUMBER_OF(Volume.StreamBucketMutex); Index++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Index]);
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Stream.FileReference = 1;
    InitializeListHead(&Stream.HashEntry);
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.DesiredAccess = FILE_WRITE_ATTRIBUTES;
    File.ArchivePending = TRUE;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;

    ArchiveStatus = STATUS_DISK_FULL;
    Status = SetLastWriteTime(&Volume, &Object);
    HOST_CHECK_MSG(Status == STATUS_DISK_FULL, "a time change that could not mark the file returned 0x%x", (unsigned)Status);
    HOST_CHECK(ArchiveMarks == 1);
    HOST_CHECK_MSG(BasicSets == 0, "a time change that failed on its archive mark was still written");
    HOST_CHECK(File.ArchivePending);
    HOST_CHECK_MSG(File.NotifyFilter == 0, "a time change that failed left notification 0x%x", (unsigned)File.NotifyFilter);
    HOST_CHECK(!(Object.Flags & FO_FILE_MODIFIED));

    ArchiveStatus = STATUS_SUCCESS;
    Status = SetLastWriteTime(&Volume, &Object);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the time change after the failure returned 0x%x", (unsigned)Status);
    HOST_CHECK(ArchiveMarks == 2);
    HOST_CHECK_MSG(BasicSets == 1, "the time change after the failure was written %u times", (unsigned)BasicSets);
    HOST_CHECK(!File.ArchivePending);
    HOST_CHECK(File.NotifyFilter & FILE_NOTIFY_CHANGE_LAST_WRITE);

    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    return HOST_CHECK_DONE();
}
