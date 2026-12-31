/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A write-through request that promotes a resident stream returns the result of its own flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include "drivers/filesystems/ntfs_new/flush.c"
#include <hostrt.h>

#define WRITE_BYTES (2 * PAGE_SIZE)
#define OLD_POSITION 7

static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device;
static FileRecordHeader Header;
static UCHAR Source[WRITE_BYTES], Disk[WRITE_BYTES];
static ULONG Flushes, FirstMove, Moves, Transfers, OrdinaryWrites, MediaFlushes;
static NTSTATUS MediaStatus;
static BOOLEAN CannotPromote;

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *Record) { return &Header; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume DiskVolume) { return FALSE; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume DiskVolume) { return 8; }
BOOLEAN NtfsClustersCoverCacheBlocksKm(ULONGLONG ClusterBytes) { return TRUE; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion, POPLOCK_FS_PREPOST_IRP PostIrp) { return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock V, PFileContextBlock F) { return STATUS_SUCCESS; }
VOID NtfsRefreshFileSizes(PVolumeContextBlock V, PFileContextBlock F, PFILE_OBJECT Target) { }
BOOLEAN NtfsPurgeStreamCache(PFileContextBlock F, PFILE_OBJECT Target, PLARGE_INTEGER Offset, ULONG Length) { return TRUE; }
ULONGLONG NtfsFileRecordGetAllocationSignature(PNtfsFileRecord Record) { return 0; }

NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Target)
{
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    MediaFlushes++;
    return MediaStatus;
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Target)
{
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Flushes++;
    if (Flushes >= FirstMove && Moves)
    {
        Moves--;
        NtfsAcquireMetadata(&Volume);
        ++Volume.MetadataMoveGeneration;
        NtfsReleaseMetadata(&Volume);
    }
    return STATUS_SUCCESS;
}

NTSTATUS NtfsWriteReservedRuns(NtfsVolume *DiskVolume, struct DataRun *Runs, PUCHAR Prefix, ULONG PrefixLength,
                               ULONGLONG Offset, PUCHAR Buffer, ULONG Length, NTFS_WRITE_VOLUME_ROUTINE *Write)
{
    HOST_CHECK(Offset == 0 && Length == WRITE_BYTES);
    Transfers++;
    RtlCopyMemory(Disk, Buffer, Length);
    return STATUS_SUCCESS;
}

/* The fallback of FileRecord::WriteResident: a retry status reads as permission for an ordinary write */
NTSTATUS NtfsFileRecordWriteResident(NtfsFileRecord *Record, PUCHAR Buffer, ULONG Length, ULONGLONG Offset,
                                     NTFS_TRANSFER_RESIDENT_WRITE *Transfer, void *Context, PBOOLEAN Handled)
{
    NTSTATUS Status = CannotPromote ? STATUS_BUFFER_TOO_SMALL : Transfer(Context, NULL, NULL, 0);

    *Handled = TRUE;
    if (Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_RETRY)
    {
        *Handled = FALSE;
        return STATUS_SUCCESS;
    }
    return Status;
}

NTSTATUS NtfsFileRecordWriteFileData(PNtfsFileRecord Record, AttributeType Type, PWSTR Name,
                                     PUCHAR Buffer, PULONG Length, PLARGE_INTEGER Offset)
{
    HOST_CHECK(Offset->QuadPart == 0 && *Length == WRITE_BYTES);
    OrdinaryWrites++;
    RtlCopyMemory(Disk, Buffer, *Length);
    return STATUS_SUCCESS;
}

static VOID Write(ULONG Flags, NTSTATUS Expected)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Completed = HostCompletedIrps;
    NTSTATUS Status;

    Stack->FileObject = &Object;
    Stack->MajorFunction = IRP_MJ_WRITE;
    Stack->Parameters.Write.Length = WRITE_BYTES;
    Irp->UserBuffer = Source;
    Irp->IoStatus.Information = 99;
    Object.Flags = FO_SYNCHRONOUS_IO | Flags;
    Object.CurrentByteOffset.QuadPart = OLD_POSITION;
    Flushes = Transfers = OrdinaryWrites = MediaFlushes = 0;
    RtlZeroMemory(Disk, sizeof(Disk));

    Status = NtfsFsdWrite(&Device, Irp);
    HOST_CHECK_MSG(Status == Expected && Irp->IoStatus.Status == Expected, "the write returned %x and %x, not %x",
                   (unsigned)Status, (unsigned)Irp->IoStatus.Status, (unsigned)Expected);
    HOST_CHECK(Irp->IoStatus.Information == (NT_SUCCESS(Expected) ? WRITE_BYTES : 0));
    HOST_CHECK(Object.CurrentByteOffset.QuadPart == (NT_SUCCESS(Expected) ? WRITE_BYTES : OLD_POSITION));
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK(!NT_SUCCESS(Expected) || RtlCompareMemory(Disk, Source, sizeof(Disk)) == sizeof(Disk));
    HOST_CHECK(!Volume.FileWrites.Count);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    IoFreeIrp(Irp);
}

static VOID Counts(ULONG ExpectedFlushes, ULONG ExpectedTransfers, ULONG ExpectedOrdinary)
{
    HOST_CHECK_MSG(Flushes == ExpectedFlushes, "%u flushes, not %u", (unsigned)Flushes, (unsigned)ExpectedFlushes);
    HOST_CHECK(Transfers == ExpectedTransfers);
    HOST_CHECK_MSG(OrdinaryWrites == ExpectedOrdinary, "%u ordinary writes, not %u", (unsigned)OrdinaryWrites, (unsigned)ExpectedOrdinary);
    HOST_CHECK(MediaFlushes == ExpectedFlushes);
}

int main(void)
{
    static int Record, DiskVolume;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    ExInitializeRundownProtection(&Volume.PagingWrites);
    ExInitializeRundownProtection(&Volume.FileWrites);
    Volume.DiskVolume = (PNtfsVolume)&DiskVolume;
    Volume.StorageDevice = &Device;
    Volume.BytesPerSector = 512;
    Device.DeviceExtension = &Volume;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.StreamCB = &Stream;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_DATA;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    RtlFillMemory(Source, sizeof(Source), 0x5a);

    Write(0, STATUS_SUCCESS);
    Counts(0, 1, 0);
    Write(FO_WRITE_THROUGH, STATUS_SUCCESS);
    Counts(2, 1, 0);

    FirstMove = 1;
    Moves = 2;
    Write(FO_WRITE_THROUGH, STATUS_SUCCESS);
    Counts(4, 1, 0);
    Moves = 3;
    Write(FO_WRITE_THROUGH, STATUS_RETRY);
    Counts(3, 1, 0);
    HOST_CHECK(!Moves);

    FirstMove = 2;
    Moves = 3;
    Write(FO_WRITE_THROUGH, STATUS_RETRY);
    Counts(4, 1, 0);
    HOST_CHECK(!Moves);
    Write(FO_WRITE_THROUGH, STATUS_SUCCESS);
    Counts(2, 1, 0);

    CannotPromote = TRUE;
    Write(FO_WRITE_THROUGH, STATUS_SUCCESS);
    Counts(1, 0, 1);
    MediaStatus = STATUS_IO_DEVICE_ERROR;
    Write(FO_WRITE_THROUGH, STATUS_IO_DEVICE_ERROR);
    Counts(1, 0, 1);
    MediaStatus = STATUS_SUCCESS;
    FirstMove = 1;
    Moves = 3;
    Write(FO_WRITE_THROUGH, STATUS_RETRY);
    Counts(3, 0, 1);
    HOST_CHECK(!Moves);
    Write(FO_WRITE_THROUGH, STATUS_SUCCESS);
    Counts(1, 0, 1);
    Write(0, STATUS_SUCCESS);
    Counts(0, 0, 1);

    return HOST_CHECK_DONE();
}
