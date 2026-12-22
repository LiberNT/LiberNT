/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A cached write counts its times as stamped only once the file record took them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include <hostrt.h>

static PVolumeContextBlock StampedVolume;
static PFileContextBlock StampedFile;
static ULONG Stamps;
static NTSTATUS StampStatus;
static ULONG Flushes, Moves;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
BOOLEAN NTAPI CcCanIWrite(PFILE_OBJECT FileObject, ULONG BytesToWrite, BOOLEAN Wait, BOOLEAN Retrying) { return TRUE; }
BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer) { return TRUE; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume Volume) { return 8; }
NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Device) { return STATUS_SUCCESS; }

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Device)
{
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&StampedVolume->MetadataResource));
    if (++Flushes <= Moves)
    {
        NtfsAcquireMetadata(StampedVolume);
        ++StampedVolume->MetadataMoveGeneration;
        NtfsReleaseMetadata(StampedVolume);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordUpdateAutomaticTimestamps(NtfsFileRecord *FileRecord, UINT32 Fields)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(StampedFile)));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&StampedVolume->MetadataResource));
    Stamps++;
    return StampStatus;
}

static BOOLEAN Write(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObj)
{
    IRP Irp = { 0 };
    LARGE_INTEGER Offset = { 0 };
    UCHAR Byte = 'x';
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    return NtfsCachedWrite(VolCB, FileCB, FileObj, &Irp, &Byte, 1, &Offset, &Status) && Status == STATUS_SUCCESS;
}

int main(void)
{
    static VolumeContextBlock Volume;
    static StreamContextBlock Stream;
    static FileContextBlock File;
    static FILE_OBJECT Object;
    static int Record, CacheMap;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    Stream.CommonFCBHeader.AllocationSize.QuadPart = PAGE_SIZE;
    Stream.CommonFCBHeader.FileSize.QuadPart = PAGE_SIZE;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = PAGE_SIZE;
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.PrivateCacheMap = &CacheMap;
    StampedVolume = &Volume;
    StampedFile = &File;

    StampStatus = STATUS_DISK_FULL;
    HOST_CHECK(Write(&Volume, &File, &Object));
    HOST_CHECK_MSG(Stamps == 1, "the first cached write stamped the times %u times", (unsigned)Stamps);
    HOST_CHECK_MSG(!File.WriteTimesStamped, "a cached write whose time stamp failed counts as stamped");

    StampStatus = STATUS_SUCCESS;
    HOST_CHECK(Write(&Volume, &File, &Object));
    HOST_CHECK_MSG(Stamps == 2, "the write after a failed stamp did not stamp the times again");
    HOST_CHECK(File.WriteTimesStamped);
    HOST_CHECK(File.StampedBasicChanges == Stream.BasicChanges);

    HOST_CHECK(Write(&Volume, &File, &Object));
    HOST_CHECK_MSG(Stamps == 2, "a cached write stamped times that were already current");

    Stream.BasicChanges++;
    HOST_CHECK(Write(&Volume, &File, &Object));
    HOST_CHECK_MSG(Stamps == 3, "a cached write after a change of the basic information did not stamp the times");
    HOST_CHECK(File.StampedBasicChanges == Stream.BasicChanges);

    ExAcquireResourceExclusiveLite(&Stream.MainResource, TRUE);
    ExAcquireResourceExclusiveLite(&Stream.PagingIoResource, TRUE);
    NtfsAcquireMetadata(&Volume);
    Moves = 3;
    HOST_CHECK(NtfsFlushWriteThroughRecord(&Volume, &File, TRUE) == STATUS_RETRY);
    HOST_CHECK(Flushes == 3);
    Flushes = 0;
    Moves = 2;
    HOST_CHECK(NtfsFlushWriteThroughRecord(&Volume, &File, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Flushes == 3);
    NtfsReleaseMetadata(&Volume);
    ExReleaseResourceLite(&Stream.PagingIoResource);
    ExReleaseResourceLite(&Stream.MainResource);

    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    return HOST_CHECK_DONE();
}
