/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify cleanup completion and file context lifetime through close
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/ntfsinit.c"
#include "drivers/filesystems/ntfs_new/close.c"
#include <hostrt.h>

static StreamContextBlock Stream;
static VolumeContextBlock Volume;
static ULONG References, Truncations, Purges, Deletes;
static BOOLEAN Mapped;
static enum { Mounted, BeforeDelete, AfterLookup, DuringPurge } Dismount;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockShared(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK Lock)
{
    if (Dismount == AfterLookup && References)
        WriteBooleanRelease(&Volume.Dismounted, TRUE);
}
VOID NtfsTxfCleanup(PVolumeContextBlock Volume, PFileContextBlock File) { }
VOID NtfsTxfReleaseFileContext(PVolumeContextBlock Volume, PFileContextBlock File) { }
VOID NtfsRemoveOpenLink(PVolumeContextBlock Volume, PFileContextBlock File) { }
VOID NtfsPagingFileClose(PFileContextBlock File) { }

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record)
{
    static FileRecordHeader Header;
    return &Header;
}

PStreamContextBlock NtfsReferenceStreamContext(PVolumeContextBlock VolCB, PNtfsFileRecord Record,
                                               AttributeType Type, PWSTR Name)
{
    HOST_CHECK(VolCB == &Volume && !Name && Type == TypeData);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    References++;
    Stream.ReferenceCount++;
    return &Stream;
}

VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock Item)
{
    HOST_CHECK(VolCB == &Volume && Item == &Stream && Item->ReferenceCount > 1);
    Item->ReferenceCount--;
}

BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Size)
{
    HOST_CHECK(Section == &Stream.SectionObjectPointers && !Size);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    Truncations++;
    return !Mapped;
}

BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Section, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags)
{
    HOST_CHECK(Section == &Stream.SectionObjectPointers && Stream.Deleted);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Purges++;
    if (Dismount == DuringPurge)
        WriteBooleanRelease(&Volume.Dismounted, TRUE);
    return TRUE;
}

PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume Disk) { return (PNtfsMasterFileTable)Disk; }
NTSTATUS NtfsMasterFileTableDeleteUnlinkedFile(PNtfsMasterFileTable Mft, ULONGLONG Reference, PBOOLEAN Deleted)
{
    HOST_CHECK(Mft == (PNtfsMasterFileTable)Volume.DiskVolume && Reference == Stream.FileReference);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    Deletes++;
    *Deleted = TRUE;
    return STATUS_SUCCESS;
}

static VOID CheckFinalDelete(VOID)
{
    static int Record, Disk;
    FILE_OBJECT Object = {0};
    FileContextBlock File = {0};
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    LONG Generation = Volume.DirGeneration;

    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Volume.Dismounted = Dismount == BeforeDelete;
    References = Truncations = Purges = Deletes = 0;
    Stream.Unlinked = TRUE;
    Stream.Deleted = Stream.DeletePending = FALSE;
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.RequestedType = TypeData;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.SectionObjectPointer = &Stream.SectionObjectPointers;
    NtfsFinalizePendingDelete(&Volume, &File, &Object, FALSE);
    HOST_CHECK(Volume.Dismounted == (Dismount != Mounted));
    HOST_CHECK(References == (Dismount != BeforeDelete));
    HOST_CHECK(Truncations == (Dismount == Mounted || Dismount == DuringPurge));
    HOST_CHECK(Purges == (Truncations && !Mapped));
    HOST_CHECK(!Stream.FinalizingDelete);
    HOST_CHECK(Deletes == (Dismount == Mounted && !Mapped));
    HOST_CHECK(Volume.DirGeneration == Generation + Deletes);
    HOST_CHECK(Stream.Deleted == (Dismount == Mounted && !Mapped) && Stream.ReferenceCount == 1);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

static VOID Send(PDEVICE_OBJECT Device, PFILE_OBJECT Object, UCHAR Major)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Stack->MajorFunction = Major;
    Stack->DeviceObject = Device;
    Stack->FileObject = Object;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 23;
    Status = NtfsFsdDispatch(Device, Irp);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Irp->IoStatus.Status == Status);
    HOST_CHECK(Irp->IoStatus.Information == 0);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    IoFreeIrp(Irp);
}

int main(void)
{
    static DEVICE_OBJECT Control, Device;
    static FILE_OBJECT Object;
    static FileContextBlock File;
    PSLIST_ENTRY Idle;
    ULONG Index;

    NtfsDiskFileSystemDeviceObject = &Control;
    NtfsFsdDispatchTable[IRP_MJ_CLEANUP] = NtfsFsdCleanup;
    NtfsFsdDispatchTable[IRP_MJ_CLOSE] = NtfsFsdClose;
    Send(&Control, &Object, IRP_MJ_CLEANUP);
    Send(&Control, &Object, IRP_MJ_CLOSE);

    Device.DeviceExtension = &Volume;
    ExInitializeFastMutex(&Volume.VolumeStateMutex);
    ExInitializeFastMutex(&Volume.OpenLinkMutex);
    ExInitializeResourceLite(&Volume.MetadataResource);
    InitializeSListHead(&Volume.IdleFcbList);
    Volume.OpenHandleCount = 1;
    Object.FsContext = &File;
    Object.FsContext2 = &File;
    Send(&Device, &Object, IRP_MJ_CLEANUP);
    HOST_CHECK(File.CleanupComplete);
    HOST_CHECK(Object.Flags & FO_CLEANUP_COMPLETE);
    HOST_CHECK(Volume.OpenHandleCount == 0);
    HOST_CHECK(NtfsGetFileContext(&Object) == &File);
    HOST_CHECK(ExQueryDepthSList(&Volume.IdleFcbList) == 0);
    Send(&Device, &Object, IRP_MJ_CLOSE);
    HOST_CHECK(!Object.FsContext && !Object.FsContext2);
    Idle = InterlockedPopEntrySList(&Volume.IdleFcbList);
    HOST_CHECK(Idle == &File.IdleLink);
    HOST_CHECK(Volume.OpenHandleCount == 0);
    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExInitializeFastMutex(&Volume.StreamBucketMutex[Index]);
    Stream.FileReference = 42;
    Stream.ReferenceCount = 1;
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    InitializeListHead(&Stream.NativeScb.CcbList);
    InitializeListHead(NtfsStreamHashBucket(&Volume, Stream.FileReference));
    InsertTailList(NtfsStreamHashBucket(&Volume, Stream.FileReference), &Stream.HashEntry);
    Dismount = Mounted;
    Mapped = TRUE;
    CheckFinalDelete();
    Mapped = FALSE;
    CheckFinalDelete();
    Dismount = BeforeDelete;
    CheckFinalDelete();
    Dismount = AfterLookup;
    CheckFinalDelete();
    Dismount = DuringPurge;
    CheckFinalDelete();
    return HOST_CHECK_DONE();
}
