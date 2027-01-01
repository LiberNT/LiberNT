/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every kind of write request, and the same request with each call that can fail failing once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ntfs_new/write.c"
#include <hostrt.h>

#define FILE_BYTES 0x6000
#define ALLOCATED 0x8000
#define SMALL_BYTES 0x100
#define NEVER MAXULONG
#define FAILURE STATUS_IO_DEVICE_ERROR
#define DATA_CALLS "CWDdRr"
#define FLUSH_CALLS "ckmvf"

typedef enum _KIND { Resident, Plain, HalfValid, Compressed, Sparse, KindCount } KIND;
typedef enum _ACCESS_KIND { Cached, NoCache, NoBuffering, Paging, ModeCount } ACCESS_KIND;
typedef enum _SOURCE { LockedBuffer, SystemBuffer, KernelBuffer, UserBuffer, SourceCount } SOURCE;
typedef enum _CACHE { NoSection, OnlySection, OpenCache, CacheCount } CACHE;

typedef struct _REQUEST
{
    KIND Kind;
    ACCESS_KIND Mode;
    SOURCE Source;
    CACHE Cache;
    ULONG Through;      /* 1: the handle, 2: the request */
    BOOLEAN Named;
    BOOLEAN Blocks;     /* clusters hold whole blocks of the library cache */
    LONGLONG Offset;
    ULONG Length;
} REQUEST;

typedef struct _CALL
{
    CHAR Name;
    UCHAR Locks;
    ULONGLONG Offset;
    ULONGLONG Length;
} CALL;

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device, Storage;
static SECTION_OBJECT_POINTERS Sections;
static FileRecordHeader RecordHeader;
static union { Attribute Attribute; UCHAR Bytes[256]; } Data;
static UCHAR Buffer[0x2000] __attribute__((aligned(4096)));
static BOOLEAN Blocks, ReadOnly, Oplock, Locked, OplockAsked;
static CALL Log[64];
static ULONG Calls, Fallible, FailAt, Posted, Completions;
static CHAR Failed;
static int Item;

static VOID Note(CHAR Name, ULONGLONG Offset, ULONGLONG Length)
{
    HOST_CHECK(Calls < ARRAYSIZE(Log));
    Log[Calls].Name = Name;
    Log[Calls].Locks = (UCHAR)((ExIsResourceAcquiredExclusiveLite(&Stream.MainResource) ? 2 : ExIsResourceAcquiredSharedLite(&Stream.MainResource) ? 1 : 0) |
                               (ExIsResourceAcquiredExclusiveLite(&Stream.PagingIoResource) ? 8 : ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource) ? 4 : 0) |
                               (ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource) ? 16 : 0));
    Log[Calls].Offset = Offset;
    Log[Calls++].Length = Length;
}

static BOOLEAN Fails(CHAR Name, ULONGLONG Offset, ULONGLONG Length)
{
    Note(Name, Offset, Length);
    if (Fallible++ != FailAt)
        return FALSE;
    Failed = Name;
    return TRUE;
}

static NTSTATUS Try(CHAR Name, ULONGLONG Offset, ULONGLONG Length)
{
    return Fails(Name, Offset, Length) ? FAILURE : STATUS_SUCCESS;
}

static VOID SetSizes(ULONGLONG Size, ULONGLONG Valid, ULONGLONG Allocation)
{
    if (!Data.Attribute.IsNonResident)
    {
        Data.Attribute.Resident.DataLength = (ULONG)Size;
        return;
    }
    Data.Attribute.NonResident.DataSize = Size;
    Data.Attribute.NonResident.InitalizedDataSize = min(Valid, Size);
    Data.Attribute.NonResident.AllocatedSize = ROUND_TO_PAGES(max(Allocation, Size));
}

static ULONGLONG RecordSize(VOID)
{
    return Data.Attribute.IsNonResident ? Data.Attribute.NonResident.DataSize : Data.Attribute.Resident.DataLength;
}

static NTSTATUS Resize(CHAR Name, ULONGLONG Size, ULONGLONG Allocation)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    if (Fails(Name, Size, Allocation))
        return FAILURE;
    if (!Data.Attribute.IsNonResident && Size > PAGE_SIZE)
        Data.Attribute.IsNonResident = TRUE;
    SetSizes(Size, Data.Attribute.IsNonResident ? Data.Attribute.NonResident.InitalizedDataSize : Size, Allocation);
    return STATUS_SUCCESS;
}

static VOID Extend(ULONGLONG End)
{
    if (!Data.Attribute.IsNonResident && End > PAGE_SIZE)
    {
        Data.Attribute.IsNonResident = TRUE;
        SetSizes(SMALL_BYTES, SMALL_BYTES, SMALL_BYTES);
    }
    if (Data.Attribute.IsNonResident)
        SetSizes(max(End, Data.Attribute.NonResident.DataSize), max(End, Data.Attribute.NonResident.InitalizedDataSize), Data.Attribute.NonResident.AllocatedSize);
    else
        SetSizes(max(End, Data.Attribute.Resident.DataLength), 0, 0);
}

static NTSTATUS Transfer(CHAR Name, PVOID Source, ULONGLONG Offset, ULONG Length)
{
    HOST_CHECK(Source != NULL && Length != 0);
    return Try(Name, Offset, Length);
}

VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { Completions++; }
PIRP NTAPI IoGetTopLevelIrp(VOID) { return NULL; }
BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status) { return Status == FAILURE; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Lock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion, POPLOCK_FS_PREPOST_IRP PostIrp)
{
    OplockAsked = TRUE;
    return Oplock ? STATUS_CANCELLED : Try('o', 0, 0);
}
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return !Locked; }
BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume DiskVolume) { return ReadOnly; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume DiskVolume) { return 8; }
BOOLEAN NtfsClustersCoverCacheBlocksKm(ULONGLONG BytesPerCluster) { HOST_CHECK(BytesPerCluster == PAGE_SIZE); return Blocks; }
BOOLEAN NtfsPagingFileIo(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PIRP Irp, BOOLEAN Write, PNTSTATUS Status) { return FALSE; }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &RecordHeader; }
UINT32 NtfsFileRecordGetNumber(NtfsFileRecord *FileRecord) { return 1000; }
ULONGLONG NtfsAttributeGetPhysicalAllocationSize(PAttribute Attribute) { return Attribute->NonResident.AllocatedSize; }
PAttribute NtfsFileRecordGetAttribute(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name) { return Type == TypeData ? &Data.Attribute : NULL; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return Try('q', 0, 0); }
NTSTATUS NtfsGetAttributeRecordRange(PNtfsFileRecord FileRecord, PAttribute Attribute, PULONGLONG Offset, PULONG Length) { return STATUS_NOT_IMPLEMENTED; }
NTSTATUS NtfsFileRecordSetAutomaticTimestampMask(NtfsFileRecord *FileRecord, UINT32 Fields) { Note('t', Fields, 0); return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordUpdateAutomaticTimestamps(NtfsFileRecord *FileRecord, UINT32 Fields) { return Try('u', Fields, 0); }

NTSTATUS NtfsFileRecordGetDiskRange(NtfsFileRecord *FileRecord, PULONGLONG Offset, PULONG Length)
{
    *Offset = 0x100000;
    *Length = 0x400;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetFileDataSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size) { return Resize('z', Size, 0); }
NTSTATUS NtfsFileRecordSetWriteSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size, ULONGLONG Allocation) { return Resize('s', Size, Allocation); }
NTSTATUS NtfsFileRecordSetFileAllocationSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size) { return Resize('a', min(Size, RecordSize()), Size); }

NTSTATUS NtfsFileRecordSetFileValidDataLength(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Length)
{
    HOST_CHECK(Length <= Data.Attribute.NonResident.DataSize);
    if (Fails('l', Length, 0))
        return FAILURE;
    Data.Attribute.NonResident.InitalizedDataSize = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordQueryRetrievalPointers(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG StartingVcn, PULONGLONG ReturnedStartingVcn, PNtfsRetrievalExtent Extent, PULONG Count)
{
    *ReturnedStartingVcn = 0;
    Extent->NextVcn = Data.Attribute.NonResident.AllocatedSize / PAGE_SIZE;
    Extent->Lcn = 0x100;
    *Count = 1;
    return Try('e', StartingVcn, 0);
}

struct DataRun *NtfsFileRecordSnapshotRuns(NtfsFileRecord *FileRecord, PAttribute Attribute) { return Fails('n', 0, 0) ? NULL : (struct DataRun *)&Item; }

NTSTATUS NtfsWriteAndFreeRunSnapshot(NtfsVolume *DiskVolume, struct DataRun *Runs, ULONGLONG Valid, ULONGLONG Offset, PUCHAR Source, ULONG Length, NTFS_WRITE_VOLUME_ROUTINE *Routine)
{
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    return Transfer('R', Source, Offset, Length);
}

NTSTATUS NtfsWriteReservedRuns(NtfsVolume *DiskVolume, struct DataRun *Runs, PUCHAR Prefix, ULONG PrefixLength, ULONGLONG Offset, PUCHAR Source, ULONG Length, NTFS_WRITE_VOLUME_ROUTINE *Routine)
{
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    return Transfer('r', Source, Offset, Length);
}

NTSTATUS NtfsFileRecordWriteResident(NtfsFileRecord *FileRecord, PUCHAR Source, ULONG Length, ULONGLONG Offset, NTFS_TRANSFER_RESIDENT_WRITE *Routine, void *Context, PBOOLEAN Handled)
{
    NTSTATUS Status;

    *Handled = FALSE;
    if (Fails('p', Offset, Length))
        return FAILURE;
    if (Data.Attribute.IsNonResident)
        return STATUS_SUCCESS;
    *Handled = TRUE;
    Status = Routine(Context, (struct DataRun *)&Item, NULL, 0);
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    if (NT_SUCCESS(Status))
        Extend(Offset + Length);
    return Status;
}

NTSTATUS NtfsFileRecordWriteFileData(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, PUCHAR Source, PULONG Length, PLARGE_INTEGER Offset)
{
    NTSTATUS Status = Transfer('W', Source, Offset->QuadPart, *Length);

    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    if (NT_SUCCESS(Status))
        Extend(Offset->QuadPart + *Length);
    return Status;
}

NTSTATUS NtfsDiskFlushVolumeKm(PDEVICE_OBJECT DeviceObject) { return Try('v', 0, 0); }
NTSTATUS NtfsDiskFlushRangeKm(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, ULONG Length) { return Try('k', Offset, Length); }
NTSTATUS NtfsDiskFlushMediaKm(PDEVICE_OBJECT DeviceObject) { return Try('m', 0, 0); }
NTSTATUS NtfsDiskBeginDirectWriteKm(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, ULONG Length) { return Try('b', Offset, Length); }
VOID NtfsDiskEndDirectWriteKm(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, ULONG Length) { Note('B', Offset, Length); }
NTSTATUS NtfsCommitFileRange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONGLONG Offset, ULONGLONG Length) { return Try('c', Offset, Length); }
NTSTATUS NtfsFlushFileRange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObject, PLARGE_INTEGER Offset, ULONG Length) { return Try('f', Offset->QuadPart, Length); }

NTSTATUS NtfsLockTransferBuffer(PIRP Irp, ULONG Length, LOCK_OPERATION Operation)
{
    HOST_CHECK(Operation == IoReadAccess);
    if (Irp->MdlAddress)
        return STATUS_SUCCESS;
    if (Fails('L', 0, Length))
        return FAILURE;
    MmBuildMdlForNonPagedPool(IoAllocateMdl(Irp->UserBuffer, Length, FALSE, FALSE, Irp));
    return STATUS_SUCCESS;
}

static NTSTATUS SendToDevice(CHAR Name, PIRP Irp, ULONGLONG Offset, ULONG Length)
{
    NTSTATUS Status = Transfer(Name, Irp->MdlAddress, Offset, Length);

    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Length : 0;
    return Status;
}

NTSTATUS NtfsSubmitDirectIo(PVolumeContextBlock VolCB, PIRP Irp, UCHAR MajorFunction, ULONGLONG DiskOffset, ULONG Length) { return SendToDevice('d', Irp, DiskOffset - 0x100 * PAGE_SIZE, Length); }
NTSTATUS NtfsSubmitDirectIoMap(PVolumeContextBlock VolCB, PIRP Irp, UCHAR MajorFunction, PNTFS_DIRECT_IO_MAP Map) { return SendToDevice('D', Irp, Map->Runs[0].DiskOffset, Map->Runs[0].Length); }
NTSTATUS NtfsFlushDirectIoMap(PVolumeContextBlock VolCB, PNTFS_DIRECT_IO_MAP Map) { return Try('g', Map->Runs[0].DiskOffset, Map->Runs[0].Length); }
VOID NtfsDropDirectIoMap(PVolumeContextBlock VolCB, PNTFS_DIRECT_IO_MAP Map) { Note('G', Map->Runs[0].DiskOffset, Map->Runs[0].Length); }

NTSTATUS NtfsMapDirectIo(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PIRP Irp, ULONGLONG Offset, ULONG Length, LOCK_OPERATION Operation, BOOLEAN AllowPastValidData, PNTFS_DIRECT_IO_MAP Map, PBOOLEAN Handled)
{
    ULONGLONG Valid = Data.Attribute.NonResident.InitalizedDataSize;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    *Handled = FALSE;
    if (!Irp->MdlAddress && !Irp->AssociatedIrp.SystemBuffer)
        Status = NtfsLockTransferBuffer(Irp, Length, Operation);
    if (!NT_SUCCESS(Status))
        *Handled = TRUE;
    if (!NT_SUCCESS(Status) || !Irp->MdlAddress || !Data.Attribute.IsNonResident || (Data.Attribute.Flags & ATTR_COMPRESSION_MASK) || (Offset | Length) % 512)
        return Status;
    if (Offset + Length > Valid &&
        (!AllowPastValidData || Data.Attribute.Flags || Offset > Valid || Offset + Length > Data.Attribute.NonResident.DataSize))
    {
        return STATUS_SUCCESS;
    }
    Map->RunCount = 1;
    Map->TransferLength = Map->ValidLength = Map->DataLength = Length;
    Map->Runs[0].DiskOffset = Offset;
    Map->Runs[0].Length = Length;
    *Handled = TRUE;
    return Try('M', Offset, Length);
}

NTSTATUS NtfsSetCacheSizes(PFILE_OBJECT FileObject, PFSRTL_ADVANCED_FCB_HEADER Header) { return Try('S', Header->FileSize.QuadPart, Header->AllocationSize.QuadPart); }

NTSTATUS NtfsRefreshFileSizes(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PFILE_OBJECT FileObject)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = &Stream.CommonFCBHeader;
    LONGLONG Size = Header->FileSize.QuadPart, Valid = Header->ValidDataLength.QuadPart;

    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Header->FileSize.QuadPart = (LONGLONG)RecordSize();
    Header->ValidDataLength.QuadPart = Data.Attribute.IsNonResident ? (LONGLONG)Data.Attribute.NonResident.InitalizedDataSize : Header->FileSize.QuadPart;
    Header->AllocationSize.QuadPart = Data.Attribute.IsNonResident ? NtfsGetCachedAllocation(&Data.Attribute) : Header->FileSize.QuadPart;
    if (Stream.SizePending)
    {
        Header->FileSize.QuadPart = max(Header->FileSize.QuadPart, Size);
        Header->ValidDataLength.QuadPart = max(Header->ValidDataLength.QuadPart, Valid);
    }
    return Object.PrivateCacheMap ? Try('i', Header->FileSize.QuadPart, Header->AllocationSize.QuadPart) : STATUS_SUCCESS;
}

BOOLEAN NtfsPurgeStreamCache(PFileContextBlock FileCB, PFILE_OBJECT FileObject, PLARGE_INTEGER Offset, ULONG Length)
{
    return !Sections.DataSectionObject || !Fails('P', Offset->QuadPart, Length);
}

VOID NtfsInitializeStreamCache(PFileContextBlock FileCB, PFILE_OBJECT FileObject)
{
    if (Fails('I', 0, 0))
        ExRaiseStatus(FAILURE);
    FileObject->PrivateCacheMap = &Item;
}

BOOLEAN NTAPI CcCanIWrite(PFILE_OBJECT FileObject, ULONG Bytes, BOOLEAN Wait, BOOLEAN Retrying) { return !Fails('w', 0, Bytes); }

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Source)
{
    HOST_CHECK(FileObject->PrivateCacheMap != NULL && Wait);
    HOST_CHECK(Offset->QuadPart + Length <= Stream.CommonFCBHeader.FileSize.QuadPart);
    HOST_CHECK(Offset->QuadPart + Length <= Stream.CommonFCBHeader.AllocationSize.QuadPart);
    if (!NT_SUCCESS(Transfer('C', Source, Offset->QuadPart, Length)))
        ExRaiseStatus(FAILURE);
    return TRUE;
}

VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK IoStatus) { IoStatus->Status = Try('F', Offset ? Offset->QuadPart : -1, Length); }

ULONG NtfsUsnWriteReason(PFileContextBlock FileCB, LONGLONG Offset, ULONG Length, LONGLONG OldSize)
{
    return (Offset < OldSize ? USN_REASON_DATA_OVERWRITE : 0) | (Offset + Length > OldSize ? USN_REASON_DATA_EXTEND : 0);
}

VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Reason, PNTFS_USN_LINK Link)
{
    Note('U', Reason, 0);
    HOST_CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource) && !ExIsResourceAcquiredSharedLite(&Volume.MetadataResource));
    Posted++;
}

static VOID Reset(const REQUEST *Request)
{
    PFSRTL_ADVANCED_FCB_HEADER Header = &Stream.CommonFCBHeader;

    RtlZeroMemory(&Data, sizeof(Data));
    Data.Attribute.IsNonResident = Request->Kind != Resident;
    Data.Attribute.Flags = Request->Kind == Compressed ? ATTR_COMPRESSED : Request->Kind == Sparse ? ATTR_SPARSE : 0;
    if (Request->Kind == Resident)
        SetSizes(SMALL_BYTES, SMALL_BYTES, 0);
    else
        SetSizes(FILE_BYTES, Request->Kind == HalfValid ? FILE_BYTES / 2 : FILE_BYTES, ALLOCATED);
    Header->FileSize.QuadPart = (LONGLONG)RecordSize();
    Header->ValidDataLength.QuadPart = Request->Kind == HalfValid ? FILE_BYTES / 2 : Header->FileSize.QuadPart;
    Header->AllocationSize.QuadPart = Request->Kind == Resident ? SMALL_BYTES : NtfsGetCachedAllocation(&Data.Attribute);
    Stream.SizePending = Stream.DirectExtending = FALSE;
    Stream.TrimOnClose = 0;
    File.RequestedStream = Request->Named ? L"s" : NULL;
    File.WriteTimesStamped = FALSE;
    File.ArchivePending = FALSE;
    File.NotifyFilter = 0;
    Sections.DataSectionObject = Request->Cache == NoSection ? NULL : &Item;
    Sections.SharedCacheMap = Request->Cache == OpenCache ? &Item : NULL;
    Object.PrivateCacheMap = Sections.SharedCacheMap;
    Object.CurrentByteOffset.QuadPart = 7;
    Object.Flags = FO_SYNCHRONOUS_IO | (Request->Through == 1 ? FO_WRITE_THROUGH : 0) |
                   (Request->Mode == NoBuffering ? FO_NO_INTERMEDIATE_BUFFERING : 0);
    Blocks = Request->Blocks;
    Volume.DirGeneration = 0;
    Calls = Fallible = Posted = Completions = 0;
    Failed = 0;
    OplockAsked = FALSE;
}

static NTSTATUS Send(const REQUEST *Request, PIO_STATUS_BLOCK Result)
{
    IO_STACK_LOCATION Stack[2] = { { 0 } };
    IRP Irp = { 0 };
    NTSTATUS Status;

    Stack[1].FileObject = &Object;
    Stack[1].Flags = Request->Through == 2 ? SL_WRITE_THROUGH : 0;
    Stack[1].Parameters.Write.ByteOffset.QuadPart = Request->Offset;
    Stack[1].Parameters.Write.Length = Request->Length;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp.Flags = Request->Mode == Paging ? IRP_PAGING_IO | IRP_NOCACHE : Request->Mode == NoCache ? IRP_NOCACHE : 0;
    Irp.RequestorMode = Request->Source == UserBuffer ? UserMode : KernelMode;
    Irp.IoStatus.Information = 0x55;
    if (Request->Source == SystemBuffer)
        Irp.AssociatedIrp.SystemBuffer = Buffer;
    else
        Irp.UserBuffer = Buffer;
    if (Request->Source == LockedBuffer && Request->Length)
        MmBuildMdlForNonPagedPool(IoAllocateMdl(Buffer, Request->Length, FALSE, FALSE, &Irp));

    Status = NtfsFsdWrite(&Device, &Irp);
    HOST_CHECK(Irp.IoStatus.Status == Status);
    if (Irp.MdlAddress)
        IoFreeMdl(Irp.MdlAddress);
    *Result = Irp.IoStatus;
    return Status;
}

static BOOLEAN Done(PCSTR Names)
{
    ULONG i;

    for (i = 0; i < Calls; i++)
        if (strchr(Names, Log[i].Name))
            return TRUE;
    return FALSE;
}

/* Whatever fails: one completion, nothing locked or lost, no bytes and no new size with a failure, all bytes with a success */
static BOOLEAN Check(const REQUEST *Request)
{
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees, Length = Request->Length, i;
    LONGLONG OldSize, Offset, Size;
    IO_STATUS_BLOCK Result;
    CHAR Names[ARRAYSIZE(Log) + 1] = { 0 };
    NTSTATUS Status;

    Reset(Request);
    OldSize = Stream.CommonFCBHeader.FileSize.QuadPart;
    Offset = Request->Offset == -1 ? OldSize : Request->Offset;
    if (Request->Mode == Paging)
        Length = Offset >= OldSize ? 0 : (ULONG)min(Length, OldSize - Offset);
    Status = Send(Request, &Result);
    Size = Stream.CommonFCBHeader.FileSize.QuadPart;
    for (i = 0; i < Calls; i++)
        Names[i] = Log[i].Name;

#define CHECK(Condition) HOST_CHECK_MSG(Condition, "kind %u mode %u source %u cache %u through %u named %u blocks %u, %x bytes at %llx, %s, %u ('%c') failed: %lx, %lx bytes, size %llx, record %llx", \
    Request->Kind, Request->Mode, Request->Source, Request->Cache, (unsigned)Request->Through, Request->Named, Request->Blocks, (unsigned)Request->Length, (long long)Request->Offset, \
    Names, (unsigned)FailAt, Failed ? Failed : '-', (unsigned long)Status, (unsigned long)Result.Information, (long long)Size, (unsigned long long)RecordSize())

    CHECK(Completions == 1);
    CHECK(!ExIsResourceAcquiredSharedLite(&Stream.MainResource) && !ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource));
    CHECK(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource) && !KeAreApcsDisabled());
    CHECK(!Volume.FileWrites.Count && !Volume.PagingWrites.Count && !Stream.DirectExtending);
    CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
    CHECK(Failed || NT_SUCCESS(Status));
    CHECK(Result.Information == (NT_SUCCESS(Status) ? Length : 0));
    CHECK(Object.CurrentByteOffset.QuadPart == (NT_SUCCESS(Status) && Request->Mode != Paging && Length ? Offset + Length : 7));
    CHECK(Posted == (Length && (NT_SUCCESS(Status) || Failed == 'f')));
    CHECK(Stream.SizePending || RecordSize() == (ULONGLONG)Size);
    CHECK(Size >= OldSize);
    if (NT_SUCCESS(Status))
    {
        CHECK(Request->Mode == Paging ? Size == OldSize : !Length || Size == max(OldSize, Offset + (LONGLONG)Length));
        CHECK(!Length || Done(DATA_CALLS));
        CHECK(!Length || (Object.Flags & FO_FILE_MODIFIED));
        CHECK(!Length || Request->Mode == Paging || File.ArchivePending);
    }
    else if (!Failed || !strchr(FLUSH_CALLS, Failed))
    {
        CHECK(Size == OldSize);
    }
    for (i = 0; i < Calls; i++)
        if (strchr(DATA_CALLS, Log[i].Name))
            CHECK(Log[i].Offset == (ULONGLONG)Offset && Log[i].Length == Length);
#undef CHECK
    return Failed != 0;
}

static VOID Every(REQUEST *Request)
{
    ULONG At = NEVER;

    do
        FailAt = ++At - 1;
    while (Check(Request) || !At);
}

static VOID SetUp(VOID)
{
    ExInitializeResourceLite(&Volume.MetadataResource);
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    ExInitializeRundownProtection(&Volume.FileWrites);
    ExInitializeRundownProtection(&Volume.PagingWrites);
    Volume.DiskVolume = (PNtfsVolume)&Item;
    Volume.StorageDevice = &Storage;
    Volume.BytesPerSector = 512;
    Device.DeviceExtension = &Volume;
    File.StreamCB = &Stream;
    File.FileRec = (PNtfsFileRecord)&Item;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_DATA;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.SectionObjectPointer = &Sections;
}

static VOID Refused(PCSTR What, const REQUEST *Request, NTSTATUS Expected)
{
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    FailAt = NEVER;
    Reset(Request);
    Status = Send(Request, &Result);
    HOST_CHECK_MSG(Status == Expected, "%s: %lx", What, (unsigned long)Status);
    HOST_CHECK_MSG(!Result.Information && Completions == 1 && !Done(DATA_CALLS), "%s: something was written", What);
    HOST_CHECK_MSG(!Volume.FileWrites.Count && !Volume.PagingWrites.Count, "%s: the volume still waits for the write", What);
}

static VOID TestRefused(VOID)
{
    REQUEST Write = { Plain, Cached, SystemBuffer, OpenCache, 0, FALSE, FALSE, 0x1000, 0x200 };
    REQUEST Late = Write;
    ACCESS_KIND Mode;

    File.DesiredAccess = FILE_READ_DATA;
    Refused("a handle without write access", &Write, STATUS_ACCESS_DENIED);
    File.DesiredAccess = FILE_WRITE_DATA;
    RecordHeader.Flags = FR_IS_DIRECTORY;
    Refused("a directory", &Write, STATUS_INVALID_DEVICE_REQUEST);
    RecordHeader.Flags = 0;
    ReadOnly = TRUE;
    Refused("a write-protected volume", &Write, STATUS_MEDIA_WRITE_PROTECTED);
    ReadOnly = FALSE;
    Oplock = TRUE;
    Refused("an oplock", &Write, STATUS_CANCELLED);
    Oplock = FALSE;
    Locked = TRUE;
    Refused("a locked range", &Write, STATUS_FILE_LOCK_CONFLICT);
    Locked = FALSE;
    Volume.Dismounted = TRUE;
    Refused("a dismounted volume", &Write, STATUS_VOLUME_DISMOUNTED);
    Volume.Dismounted = FALSE;
    Volume.FileWrites.Count = 1;
    Reset(&Write);
    HOST_CHECK(Send(&Write, &(IO_STATUS_BLOCK) { 0 }) == STATUS_VOLUME_DISMOUNTED && Volume.FileWrites.Count == 1);
    Volume.FileWrites.Count = 0;
    File.FileRec = NULL;
    Refused("a handle without a record", &Write, STATUS_INVALID_PARAMETER);
    File.FileRec = (PNtfsFileRecord)&Item;

    /* The end of the write does not fit into an offset */
    for (Mode = Cached; Mode < Paging; Mode++)
    {
        Late.Mode = Mode;
        Late.Offset = MAXLONGLONG - 0x1FF + 1;
        Refused("a write behind the last offset", &Late, STATUS_INVALID_PARAMETER);
        HOST_CHECK(!OplockAsked && !Calls);
        Late.Offset = MAXLONGLONG;
        Refused("a write at the last offset", &Late, STATUS_INVALID_PARAMETER);
    }
}

static VOID TestAppendOnly(VOID)
{
    REQUEST Write = { Plain, Cached, SystemBuffer, OpenCache, 0, FALSE, FALSE, 0, 0x200 };
    IO_STATUS_BLOCK Result;

    FailAt = NEVER;
    for (Write.Mode = Cached; Write.Mode < Paging; Write.Mode++)
    {
        File.DesiredAccess = FILE_APPEND_DATA;
        Reset(&Write);
        HOST_CHECK(Send(&Write, &Result) == STATUS_SUCCESS && Result.Information == 0x200);
        HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == FILE_BYTES + 0x200 && Object.CurrentByteOffset.QuadPart == FILE_BYTES + 0x200);
        File.DesiredAccess = FILE_APPEND_DATA | FILE_WRITE_DATA;
        Reset(&Write);
        HOST_CHECK(Send(&Write, &Result) == STATUS_SUCCESS && Result.Information == 0x200);
        HOST_CHECK(Stream.CommonFCBHeader.FileSize.QuadPart == FILE_BYTES && Object.CurrentByteOffset.QuadPart == 0x200);
    }
    File.DesiredAccess = FILE_WRITE_DATA;
}

static ULONG Pick(PULONG Rest, ULONG Count)
{
    ULONG Choice = *Rest % Count;

    *Rest /= Count;
    return Choice;
}

int main(void)
{
    static const LONGLONG Offsets[] = { 0, 0x1000, 0x1010, FILE_BYTES - 0x200, FILE_BYTES, 0x9000, -1 };
    static const ULONG Lengths[] = { 0, 100, 0x200, 0x1000 };
    REQUEST Request = { 0 };
    ULONG i;

    SetUp();
    TestRefused();
    TestAppendOnly();
    for (i = 0; i < KindCount * ModeCount * CacheCount * 3 * 2 * ARRAYSIZE(Offsets) * ARRAYSIZE(Lengths); i++)
    {
        ULONG Rest = i;

        Request.Kind = Pick(&Rest, KindCount);
        Request.Mode = Pick(&Rest, ModeCount);
        Request.Cache = Pick(&Rest, CacheCount);
        Request.Through = Pick(&Rest, 3);
        Request.Blocks = (BOOLEAN)Pick(&Rest, 2);
        Request.Offset = Offsets[Pick(&Rest, ARRAYSIZE(Offsets))];
        Request.Length = Lengths[Rest];
        Request.Source = Request.Mode == Paging ? LockedBuffer : (SOURCE)(i % SourceCount);
        Request.Named = (BOOLEAN)(i / SourceCount % 2);
        if (Request.Mode == Paging && Request.Offset < 0)
            continue;
        Every(&Request);
    }
    return HOST_CHECK_DONE();
}
