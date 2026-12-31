/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cached write timestamps and Fast I/O eligibility and completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include <hostrt.h>

static PVolumeContextBlock StampedVolume;
static PFileContextBlock StampedFile;
static ULONG Stamps;
static NTSTATUS StampStatus, DurableStatus;
static BOOLEAN ReadOnly, OplockBlocked, Throttled, CopyFailed, RaiseFault, RemoveDuringWait;
static ULONG Copies;
static PIRP TopLevel;
static UCHAR Data[PAGE_SIZE];

PIRP NTAPI IoGetTopLevelIrp(VOID) { return TopLevel; }
VOID NTAPI IoSetTopLevelIrp(PIRP Irp) { TopLevel = Irp; }

PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord Record) { return (PFileRecordHeader)Record; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Volume) { return ReadOnly; }
NTSTATUS NtfsFileRecordCheckDurableState(PNtfsFileRecord Record) { return DurableStatus; }
BOOLEAN NTAPI FsRtlCurrentOplock(POPLOCK Lock) { return OplockBlocked; }
BOOLEAN NTAPI FsRtlAreThereCurrentOrInProgressFileLocks(PFILE_LOCK Lock)
{
    return Lock->FastIoIsQuestionable || Lock->LockRequestsInProgress;
}

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status) { return Status == STATUS_INVALID_USER_BUFFER; }
BOOLEAN NTAPI CcCanIWrite(PFILE_OBJECT FileObject, ULONG BytesToWrite, BOOLEAN Wait, BOOLEAN Retrying)
{
    if (RemoveDuringWait)
    {
        ASSERT(Wait);
        WriteBooleanRelease(&StampedVolume->Dismounted, TRUE);
    }
    return !Throttled;
}

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    ASSERT(Wait);
    if (StampedVolume->FileWrites.Count)
    {
        HOST_CHECK(TopLevel == (PIRP)FSRTL_FAST_IO_TOP_LEVEL_IRP);
        HOST_CHECK(StampedVolume->FileWrites.Count == 2);
    }
    ASSERT(ExIsResourceAcquiredSharedLite(NtfsGetMainResource(StampedFile)));
    ASSERT(Buffer != NULL);
    ASSERT(Length <= PAGE_SIZE);
    ASSERT(FileOffset->QuadPart >= 0);
    ASSERT(FileOffset->QuadPart <= PAGE_SIZE - Length);
    if (RaiseFault)
        ExRaiseStatus(STATUS_INVALID_USER_BUFFER);
    if (CopyFailed)
        return FALSE;
    RtlCopyMemory(Data + FileOffset->QuadPart, Buffer, Length);
    ++Copies;
    return TRUE;
}
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }

NTSTATUS NtfsFileRecordUpdateAutomaticTimestamps(NtfsFileRecord *FileRecord, UINT32 Fields)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(StampedFile)));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&StampedVolume->MetadataResource));
    Stamps++;
    return StampStatus;
}

static BOOLEAN Write(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObj)
{
    IO_STATUS_BLOCK IoStatus = { 0 };
    LARGE_INTEGER Offset = { 0 };
    UCHAR Byte = 'x';

    return NtfsCachedWrite(VolCB, FileCB, FileObj, FALSE, &Byte, 1, &Offset, &IoStatus) &&
           IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == 1;
}

static void CheckFastWrite(PFILE_OBJECT Object, LONGLONG Position, ULONG Length, BOOLEAN Wait, BOOLEAN Expected)
{
    static DEVICE_OBJECT Device;
    LARGE_INTEGER Offset;
    UCHAR Bytes[2] = { 42, 43 };
    IO_STATUS_BLOCK IoStatus = { 0 };
    PIRP InitialTop = TopLevel;
    ULONG Before = Copies;
    LARGE_INTEGER Previous = Object->CurrentByteOffset;
    ULONG_PTR Count = StampedVolume->FileWrites.Count;
    Device.DeviceExtension = StampedVolume;
    Offset.QuadPart = Position;
    BOOLEAN Handled = NtfsFastIoWrite(Object, &Offset, Length, Wait, 0, Bytes, &IoStatus, &Device);
    HOST_CHECK(Offset.QuadPart == Position);
    HOST_CHECK(TopLevel == InitialTop);
    HOST_CHECK(Handled == Expected);
    HOST_CHECK(Copies == Before + Expected);
    HOST_CHECK(StampedVolume->FileWrites.Count == Count);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(NtfsGetMainResource(StampedFile)));
    HOST_CHECK(Object->CurrentByteOffset.QuadPart == (Expected ? Position + Length : Previous.QuadPart));
    if (Expected)
    {
        HOST_CHECK(IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == Length);
        ASSERT(Length == sizeof(Bytes));
        ASSERT(Position >= 0);
        ASSERT(Position <= (LONGLONG)(PAGE_SIZE - sizeof(Bytes)));
        HOST_CHECK(Data[Position] == 42 && Data[Position + 1] == 43);
    }
}

int main(void)
{
    static VolumeContextBlock Volume;
    static StreamContextBlock Stream;
    static FileContextBlock File;
    static FILE_OBJECT Object;
    static FileRecordHeader Record;
    static int CacheMap;
    static SECTION_OBJECT_POINTERS Sections;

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

    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Volume.DiskVolume = (PNtfsVolume)&Volume;
    File.DesiredAccess = FILE_WRITE_DATA;
    File.RequestedType = TypeData;
    Object.SectionObjectPointer = &Sections;
    Object.Flags = FO_SYNCHRONOUS_IO | FO_CACHE_SUPPORTED;
    Stream.BasicChanges++;
    File.NotifyFilter = 0;
    File.ArchivePending = 0;
    CheckFastWrite(&Object, PAGE_SIZE - 2, 2, TRUE, TRUE);
    HOST_CHECK(Stamps == 4 && File.StampedBasicChanges == Stream.BasicChanges);
    HOST_CHECK(File.ArchivePending && (File.NotifyFilter & FILE_NOTIFY_CHANGE_LAST_WRITE));
    HOST_CHECK(Object.Flags & FO_FILE_MODIFIED);
    HOST_CHECK(Stream.CommonFCBHeader.ValidDataLength.QuadPart == PAGE_SIZE);
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == PAGE_SIZE);
    CheckFastWrite(&Object, 0, 2, FALSE, FALSE);
    CheckFastWrite(&Object, -1, 2, TRUE, FALSE);
    CheckFastWrite(&Object, MAXLONGLONG, 2, TRUE, FALSE);
    CheckFastWrite(&Object, 0, 0, TRUE, FALSE);
    CheckFastWrite(&Object, PAGE_SIZE - 1, 2, TRUE, FALSE);
    Stream.CommonFCBHeader.AllocationSize.QuadPart = 2LL * PAGE_SIZE;
    Stream.CommonFCBHeader.FileSize.QuadPart = 2LL * PAGE_SIZE;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = 2LL * PAGE_SIZE;
    CheckFastWrite(&Object, PAGE_SIZE - 1, 2, TRUE, FALSE);
    Stream.CommonFCBHeader.FileSize.QuadPart = PAGE_SIZE;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = 1;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = PAGE_SIZE;
    File.DesiredAccess = FILE_APPEND_DATA;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    File.DesiredAccess = FILE_WRITE_DATA;
    Object.PrivateCacheMap = NULL;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Object.PrivateCacheMap = &CacheMap;
    ULONG Flags[] = { FO_NO_INTERMEDIATE_BUFFERING, FO_WRITE_THROUGH, FO_CLEANUP_COMPLETE };
    for (ULONG i = 0; i < RTL_NUMBER_OF(Flags); ++i)
    {
        Object.Flags |= Flags[i];
        CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
        Object.Flags &= ~Flags[i];
    }
    BOOLEAN *Reject[] = { &ReadOnly, &OplockBlocked, &Throttled, &CopyFailed, &RaiseFault,
                          &File.IsVolumeOpen,
                          &File.PagingFileOpen, &Stream.PagingFile,
                          &Stream.Deleted, &Stream.DirectExtending, &Stream.FileLock.FastIoIsQuestionable,
                          &Volume.Dismounted, &Volume.Dismounting };
    for (ULONG i = 0; i < RTL_NUMBER_OF(Reject); ++i)
    {
        *Reject[i] = TRUE;
        CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
        *Reject[i] = FALSE;
    }
    TopLevel = (PIRP)FSRTL_CACHE_TOP_LEVEL_IRP;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    TopLevel = NULL;
    Object.Flags &= ~FO_CACHE_SUPPORTED;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Object.Flags |= FO_CACHE_SUPPORTED;
    Object.Flags &= ~FO_SYNCHRONOUS_IO;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Object.Flags |= FO_SYNCHRONOUS_IO;
    Stream.FileLock.LockRequestsInProgress = 1;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Stream.FileLock.LockRequestsInProgress = 0;
    File.Txf = (struct _NTFS_TXF_TRANSACTION *)&File;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    File.Txf = NULL;
    File.RequestedStream = L"stream";
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    File.RequestedStream = NULL;
    Volume.VolumeLockOwner = &Object;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Volume.VolumeLockOwner = NULL;
    Volume.FileWrites.Count = 1;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Volume.FileWrites.Count = 0;
    Record.Flags = FR_IS_DIRECTORY;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    Record.Flags = 0;
    DurableStatus = STATUS_FILE_CORRUPT_ERROR;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    DurableStatus = STATUS_SUCCESS;
    RemoveDuringWait = TRUE;
    CheckFastWrite(&Object, 0, 2, TRUE, FALSE);
    HOST_CHECK(Volume.Dismounted);
    RemoveDuringWait = FALSE;
    WriteBooleanRelease(&Volume.Dismounted, FALSE);
    HOST_CHECK(Data[0] == 'x' && Data[1] == 0);
    CheckFastWrite(&Object, 0, 2, TRUE, TRUE);
    static DEVICE_OBJECT Device;
    static UCHAR Page[PAGE_SIZE];
    LARGE_INTEGER Offset = { 0 };
    ULONG Accepted = 0, Before = Copies;
    Device.DeviceExtension = &Volume;
    for (ULONG i = 0; i < 4096; ++i)
    {
        IO_STATUS_BLOCK Status = { 0 };
        Page[i % PAGE_SIZE] ^= 1;
        if (NtfsFastIoWrite(&Object, &Offset, PAGE_SIZE, TRUE, 0, Page, &Status, &Device))
        {
            ++Accepted;
            HOST_CHECK(Status.Status == STATUS_SUCCESS && Status.Information == PAGE_SIZE);
            HOST_CHECK(RtlCompareMemory(Data, Page, PAGE_SIZE) == PAGE_SIZE);
        }
    }
    printf("cached overwrites accepted=%u/4096 copies=%u\n", (unsigned)Accepted, (unsigned)(Copies - Before));
    HOST_CHECK(Accepted == 4096 && Copies == Before + Accepted);
    HOST_CHECK(Object.CurrentByteOffset.QuadPart == PAGE_SIZE);
    HOST_CHECK(!Volume.FileWrites.Count);
    HOST_CHECK(!TopLevel);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(Stamps == 4);
    return HOST_CHECK_DONE();
}
