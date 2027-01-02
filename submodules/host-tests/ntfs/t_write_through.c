/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A write-through write of a cached file whose flush fails, or meets another write or a cut in front of the flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include "drivers/filesystems/ntfs_new/flush.c"
#include <hostrt.h>

#define PAGES 16
#define FILE_BYTES (8 * PAGE_SIZE)

static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static FILE_OBJECT Through, Other;
static DEVICE_OBJECT Device;
static SECTION_OBJECT_POINTERS Sections;
static FileRecordHeader RecordHeader;
static union { Attribute Attribute; UCHAR Bytes[256]; } Data;
static UCHAR Cache[PAGES * PAGE_SIZE], Disk[PAGES * PAGE_SIZE];
static BOOLEAN Dirty[PAGES];
static NTSTATUS CacheResult, VolumeResult, MediaResult;
static ULONG Flushes, MediaFlushes, Completions;
static UCHAR RequestFlags;
static BOOLEAN RemoveInFlush;
static VOID (*Race)(VOID);

BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return TRUE; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
BOOLEAN FASTCALL ExfAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExfReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
BOOLEAN FASTCALL ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &RecordHeader; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume Volume) { return FALSE; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume Volume) { return 8; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordUpdateAutomaticTimestamps(NtfsFileRecord *FileRecord, UINT32 Fields) { return STATUS_SUCCESS; }
ULONGLONG NtfsFileRecordGetAllocationSignature(PNtfsFileRecord FileRecord) { return 0; }
PAttribute NtfsFileRecordGetAttribute(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name) { return Type == TypeData ? &Data.Attribute : NULL; }
ULONGLONG NtfsAttributeGetPhysicalAllocationSize(PAttribute Attribute) { return Attribute->NonResident.AllocatedSize; }
NTSTATUS NtfsFileRecordSetWriteSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG DataSize, ULONGLONG Allocation) { Data.Attribute.NonResident.DataSize = DataSize; return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordCheckDurableState(NtfsFileRecord *FileRecord) { return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordSetAutomaticTimestampMask(NtfsFileRecord *FileRecord, UINT32 Fields) { return STATUS_SUCCESS; }
NTSTATUS NtfsSetCacheSizes(PFILE_OBJECT FileObject, PFSRTL_ADVANCED_FCB_HEADER Header) { return STATUS_SUCCESS; }
NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT Storage) { return VolumeResult; }
NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT Storage) { MediaFlushes++; if (RemoveInFlush) Volume.DeviceRemoved = TRUE; return MediaResult; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion, POPLOCK_FS_PREPOST_IRP PostIrp) { return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { Completions++; }
BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status) { return TRUE; }
BOOLEAN NTAPI CcCanIWrite(PFILE_OBJECT FileObject, ULONG BytesToWrite, BOOLEAN Wait, BOOLEAN Retrying) { return TRUE; }

/* What another thread does as soon as the file is free */
VOID FASTCALL ExReleaseResourceLite(PERESOURCE Resource)
{
    VOID (*Routine)(VOID) = Race;

    HOST_CHECK(Resource->ActiveCount);
    if (!--Resource->ActiveCount)
    {
        Resource->Flag &= ~0x80;
        Resource->OwnerEntry.OwnerThread = 0;
        Resource->ActiveEntries = 0;
    }
    if (!Routine || Resource != &Stream.MainResource || Resource->ActiveCount)
        return;
    Race = NULL;
    Routine();
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS SectionObjectPointer, PLARGE_INTEGER FileOffset, ULONG Length, PIO_STATUS_BLOCK IoStatus);

/* Like the cache manager: a write-through file object has its data on the disk when this returns */
BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER FileOffset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    IO_STATUS_BLOCK FlushStatus;
    ULONG Page;

    HOST_CHECK(ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    HOST_CHECK(FileOffset->QuadPart + Length <= Stream.CommonFCBHeader.FileSize.QuadPart);
    memcpy(Cache + FileOffset->QuadPart, Buffer, Length);
    for (Page = (ULONG)(FileOffset->QuadPart / PAGE_SIZE); Page <= (FileOffset->QuadPart + Length - 1) / PAGE_SIZE; Page++)
        Dirty[Page] = TRUE;
    if (FileObject->Flags & FO_WRITE_THROUGH)
    {
        CcFlushCache(&Sections, FileOffset, Length, &FlushStatus);
        if (!NT_SUCCESS(FlushStatus.Status))
            ExRaiseStatus(FlushStatus.Status);
    }
    return TRUE;
}

/* Like the cache manager: the pages of the range that the file still has, and success for a range behind its end */
VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS SectionObjectPointer, PLARGE_INTEGER FileOffset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    LONGLONG Start = FileOffset ? FileOffset->QuadPart : 0;
    LONGLONG End = Stream.CommonFCBHeader.FileSize.QuadPart;
    LONGLONG Page;

    if (FileOffset)
        End = min(Start + Length, End);

    HOST_CHECK(ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    Flushes++;
    IoStatus->Status = CacheResult;
    IoStatus->Information = 0;
    for (Page = Start / PAGE_SIZE; NT_SUCCESS(CacheResult) && Page * PAGE_SIZE < End; Page++)
    {
        if (Dirty[Page])
            memcpy(Disk + Page * PAGE_SIZE, Cache + Page * PAGE_SIZE, PAGE_SIZE);
        Dirty[Page] = FALSE;
    }
}

static NTSTATUS Write(PFILE_OBJECT Object, LONGLONG Offset, ULONG Length, UCHAR Letter, ULONG_PTR *Done)
{
    static UCHAR Buffers[2][4 * PAGE_SIZE];
    static ULONG Depth;
    IRP Irp = { 0 };
    IO_STACK_LOCATION Stack = { 0 };
    ULONG Before = Completions;
    NTSTATUS Status;

    HOST_CHECK(Length <= sizeof(Buffers[0]) && Depth < 2);
    memset(Buffers[Depth], Letter, Length);
    Stack.FileObject = Object;
    Stack.Parameters.Write.ByteOffset.QuadPart = Offset;
    Stack.Parameters.Write.Length = Length;
    Stack.Flags = Object == &Through ? RequestFlags : 0;
    Irp.UserBuffer = Buffers[Depth];
    Irp.IoStatus.Information = 0x55;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;
    Depth++;
    Status = NtfsFsdWrite(&Device, &Irp);
    Depth--;
    HOST_CHECK(Irp.IoStatus.Status == Status);
    HOST_CHECK(Completions > Before);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource));
    *Done = Irp.IoStatus.Information;
    return Status;
}

static VOID Reset(LONGLONG Position)
{
    HOST_CHECK(!Race);
    memset(Cache, 'A', sizeof(Cache));
    memset(Disk, 'A', sizeof(Disk));
    memset(Dirty, 0, sizeof(Dirty));
    Stream.CommonFCBHeader.AllocationSize.QuadPart = sizeof(Disk);
    Stream.CommonFCBHeader.FileSize.QuadPart = FILE_BYTES;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = FILE_BYTES;
    Stream.SizePending = FALSE;
    Data.Attribute.IsNonResident = TRUE;
    Data.Attribute.NonResident.DataSize = FILE_BYTES;
    Data.Attribute.NonResident.InitalizedDataSize = FILE_BYTES;
    Data.Attribute.NonResident.AllocatedSize = sizeof(Disk);
    File.WriteTimesStamped = TRUE;
    Through.CurrentByteOffset.QuadPart = Position;
    CacheResult = VolumeResult = MediaResult = STATUS_SUCCESS;
    Flushes = MediaFlushes = Completions = 0;
    Volume.DeviceRemoved = RemoveInFlush = FALSE;
}

static BOOLEAN All(const UCHAR *Data, ULONG Length, UCHAR Letter)
{
    while (Length && Data[Length - 1] == Letter)
        Length--;
    return !Length;
}

static VOID WriteBetween(VOID)
{
    ULONG_PTR Done;

    HOST_CHECK(Write(&Other, PAGE_SIZE, PAGE_SIZE, 'C', &Done) == STATUS_SUCCESS);
    HOST_CHECK(Done == PAGE_SIZE);
}

static LONGLONG CutAt;

static VOID CutBetween(VOID)
{
    Stream.CommonFCBHeader.FileSize.QuadPart = CutAt;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = CutAt;
    memset(Cache + CutAt, 0, sizeof(Cache) - (SIZE_T)CutAt);
    memset(Dirty + PAGES - (sizeof(Cache) - ROUND_TO_PAGES((ULONG)CutAt)) / PAGE_SIZE, 0,
           (sizeof(Cache) - ROUND_TO_PAGES((ULONG)CutAt)) / PAGE_SIZE);
}

static VOID TestRefused(NTSTATUS *Result, PCSTR Where, LONGLONG Offset)
{
    BOOLEAN Undone = Result == &CacheResult && (Through.Flags & FO_WRITE_THROUGH) && Offset + PAGE_SIZE > FILE_BYTES;
    ULONG_PTR Done;
    NTSTATUS Status;

    Reset(Offset);
    *Result = STATUS_IO_DEVICE_ERROR;
    Status = Write(&Through, Offset, PAGE_SIZE, 'B', &Done);
    HOST_CHECK_MSG(Status == STATUS_IO_DEVICE_ERROR, "%s refused at %llx: status %lx", Where, (unsigned long long)Offset, (unsigned long)Status);
    HOST_CHECK_MSG(Done == 0, "%s refused at %llx: %lu bytes", Where, (unsigned long long)Offset, (unsigned long)Done);
    HOST_CHECK_MSG(Through.CurrentByteOffset.QuadPart == Offset, "%s refused at %llx: the position is %llx", Where,
                   (unsigned long long)Offset, (unsigned long long)Through.CurrentByteOffset.QuadPart);
    HOST_CHECK(All(Cache + Offset, PAGE_SIZE, 'B'));
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == (Undone ? FILE_BYTES : max(FILE_BYTES, Offset + PAGE_SIZE)));

    *Result = STATUS_SUCCESS;
    HOST_CHECK(Write(&Through, Offset, PAGE_SIZE, 'D', &Done) == STATUS_SUCCESS);
    HOST_CHECK(Done == PAGE_SIZE);
    HOST_CHECK(Through.CurrentByteOffset.QuadPart == Offset + PAGE_SIZE);
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == max(FILE_BYTES, Offset + PAGE_SIZE));
    HOST_CHECK(Data.Attribute.NonResident.DataSize == (ULONGLONG)max(FILE_BYTES, Offset + PAGE_SIZE));
    HOST_CHECK(All(Disk + Offset, PAGE_SIZE, 'D'));
}

/* Windows 11 ignores a disk that refuses to empty its cache, but the write fails when the disk is gone */
static VOID TestMediaRefused(LONGLONG Offset, BOOLEAN Remove)
{
    NTSTATUS Expected = Remove ? STATUS_VOLUME_DISMOUNTED : STATUS_SUCCESS;
    ULONG_PTR Done;
    NTSTATUS Status;

    Reset(Offset);
    MediaResult = STATUS_IO_DEVICE_ERROR;
    RemoveInFlush = Remove;
    Status = Write(&Through, Offset, PAGE_SIZE, 'B', &Done);
    HOST_CHECK(MediaFlushes != 0);
    HOST_CHECK_MSG(Status == Expected, "media refused at %llx, removed %u: status %lx", (unsigned long long)Offset, Remove, (unsigned long)Status);
    HOST_CHECK_MSG(Done == (Remove ? 0 : PAGE_SIZE), "media refused at %llx, removed %u: %lu bytes", (unsigned long long)Offset, Remove, (unsigned long)Done);
    HOST_CHECK_MSG(Through.CurrentByteOffset.QuadPart == Offset + (Remove ? 0 : PAGE_SIZE), "media refused at %llx, removed %u: the position is %llx",
                   (unsigned long long)Offset, Remove, (unsigned long long)Through.CurrentByteOffset.QuadPart);
    HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == max(FILE_BYTES, Offset + PAGE_SIZE));
    HOST_CHECK(All(Cache + Offset, PAGE_SIZE, 'B') && All(Disk + Offset, PAGE_SIZE, 'B'));
    Volume.DeviceRemoved = FALSE;
}

int main(void)
{
    static int Record, Section, CacheMap, Storage;
    static const LONGLONG Cuts[] = { 0, PAGE_SIZE, PAGE_SIZE + 100, 2 * PAGE_SIZE };
    static const LONGLONG Offsets[] = { PAGE_SIZE, FILE_BYTES };
    ULONG_PTR Done;
    ULONG i;

    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    Volume.DiskVolume = (PNtfsVolume)&Storage;
    Volume.BytesPerSector = 512;
    Device.DeviceExtension = &Volume;
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Record;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_DATA;
    Sections.SharedCacheMap = &CacheMap;
    Sections.DataSectionObject = &Section;
    Through.FsContext = Other.FsContext = &Stream;
    Through.FsContext2 = Other.FsContext2 = &File;
    Through.SectionObjectPointer = Other.SectionObjectPointer = &Sections;
    Through.PrivateCacheMap = Other.PrivateCacheMap = &CacheMap;

    for (i = 0; i < 2 * ARRAYSIZE(Offsets); i++)
    {
        /* The handle asks for it, or the one request of a driver */
        Through.Flags = FO_SYNCHRONOUS_IO | (i < ARRAYSIZE(Offsets) ? FO_WRITE_THROUGH : 0);
        RequestFlags = i < ARRAYSIZE(Offsets) ? 0 : SL_WRITE_THROUGH;
        TestRefused(&CacheResult, "data", Offsets[i % ARRAYSIZE(Offsets)]);
        TestRefused(&VolumeResult, "record", Offsets[i % ARRAYSIZE(Offsets)]);
        TestMediaRefused(Offsets[i % ARRAYSIZE(Offsets)], FALSE);
        TestMediaRefused(Offsets[i % ARRAYSIZE(Offsets)], TRUE);
    }

    Reset(0);
    Through.Flags = FO_SYNCHRONOUS_IO | FO_WRITE_THROUGH;
    RequestFlags = 0;
    File.ArchivePending = FALSE;
    HOST_CHECK(Write(&Through, 0, PAGE_SIZE, 'W', &Done) == STATUS_SUCCESS);
    HOST_CHECK(Done == PAGE_SIZE && All(Disk, PAGE_SIZE, 'W'));
    HOST_CHECK(File.ArchivePending);
    HOST_CHECK(NtfsFlushFileRange(&Volume, &File, &Through, NULL, 0) == STATUS_SUCCESS);
    HOST_CHECK(!File.ArchivePending);
    Through.Flags = FO_SYNCHRONOUS_IO;
    RequestFlags = SL_WRITE_THROUGH;

    /* The newer data of the other write goes to the disk with this write */
    Reset(PAGE_SIZE);
    Race = WriteBetween;
    HOST_CHECK(Write(&Through, PAGE_SIZE, 2 * PAGE_SIZE, 'B', &Done) == STATUS_SUCCESS);
    HOST_CHECK(!Race && Done == 2 * PAGE_SIZE && Flushes != 0);
    HOST_CHECK(Through.CurrentByteOffset.QuadPart == 3 * PAGE_SIZE);
    HOST_CHECK(All(Disk + PAGE_SIZE, PAGE_SIZE, 'C') && All(Disk + 2 * PAGE_SIZE, PAGE_SIZE, 'B'));
    HOST_CHECK(!memcmp(Disk, Cache, sizeof(Disk)));

    /* As if the cut came after the write: the file stays cut, and nothing behind its end is written */
    for (i = 0; i < ARRAYSIZE(Cuts); i++)
    {
        Reset(PAGE_SIZE);
        CutAt = Cuts[i];
        Race = CutBetween;
        HOST_CHECK(Write(&Through, PAGE_SIZE, 2 * PAGE_SIZE, 'B', &Done) == STATUS_SUCCESS);
        HOST_CHECK(!Race && Done == 2 * PAGE_SIZE && Flushes != 0);
        HOST_CHECK(Through.CurrentByteOffset.QuadPart == 3 * PAGE_SIZE);
        HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == CutAt);
        HOST_CHECK(Stream.CommonFCBHeader.ValidDataLength.QuadPart == CutAt);
        HOST_CHECK(!memcmp(Disk, Cache, (SIZE_T)CutAt));
        HOST_CHECK(All(Disk + ROUND_TO_PAGES((ULONG)CutAt), sizeof(Disk) - ROUND_TO_PAGES((ULONG)CutAt), 'A'));
    }

    return HOST_CHECK_DONE();
}
