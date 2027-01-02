/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A change of the file size while the cache cannot drop its pages, cannot grow, or the file is mapped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>

static VOID ReleaseResource(PERESOURCE Resource);

#define ExReleaseResourceLite ReleaseResource
#include "drivers/filesystems/ntfs_new/read.c"
#include "drivers/filesystems/ntfs_new/write.c"
#include "drivers/filesystems/ntfs_new/createaccess.c"
#include "drivers/filesystems/ntfs_new/createlookup.c"
#include "drivers/filesystems/ntfs_new/overwrite.c"
#include "drivers/filesystems/ntfs_new/streamopen.c"
#include "drivers/filesystems/ntfs_new/filesizes.c"
#include "drivers/filesystems/ntfs_new/setinfo.c"
#include "drivers/filesystems/ntfs_new/fsctrl.c"
#undef ExReleaseResourceLite
#include <hostrt.h>

#define FILE_BYTES 0x6000
#define ALLOCATED 0x8000

PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;
static VolumeContextBlock Volume;
static StreamContextBlock Stream;
static FileContextBlock File;
static FILE_OBJECT Object;
static DEVICE_OBJECT Device;
static SECTION_OBJECT_POINTERS Sections;
static FileRecordHeader Header;
static NtfsFileRecord *const Record = (PNtfsFileRecord)&Header;
static union { Attribute Attribute; UCHAR Bytes[256]; } Data;
static ULONG Depth, Changes, Writes;
static struct
{
    LONGLONG FileSize;
    LONGLONG SectionSize;
    BOOLEAN Busy;     /* a transfer still holds pages of the cache */
    BOOLEAN Full;     /* there is no memory for a larger section */
    BOOLEAN Mapped;   /* a program has a view */
    NTSTATUS Copy;
} Cache;

VOID NTAPI KeEnterCriticalRegion(VOID) { Depth++; }
VOID NTAPI KeLeaveCriticalRegion(VOID) { HOST_CHECK(Depth); Depth--; }
BOOLEAN NTAPI KeAreApcsDisabled(VOID) { return Depth != 0; }
VOID FASTCALL ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
VOID FASTCALL ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { }
BOOLEAN FASTCALL ExfAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExfReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
BOOLEAN FASTCALL ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef) { return TRUE; }
VOID FASTCALL ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef) { }
BOOLEAN NTAPI FsRtlIsNtstatusExpected(NTSTATUS Status) { return Status != STATUS_ACCESS_VIOLATION; }
NTSTATUS NTAPI FsRtlCheckOplock(POPLOCK Oplock, PIRP Irp, PVOID Context, POPLOCK_WAIT_COMPLETE_ROUTINE Completion, POPLOCK_FS_PREPOST_IRP PostIrp) { return STATUS_SUCCESS; }
BOOLEAN NTAPI FsRtlCheckLockForReadAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }
BOOLEAN NTAPI FsRtlCheckLockForWriteAccess(PFILE_LOCK FileLock, PIRP Irp) { return TRUE; }

BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume DiskVolume) { return FALSE; }
BOOLEAN NtfsClustersCoverCacheBlocksKm(ULONGLONG BytesPerCluster) { return FALSE; }
UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume DiskVolume) { return 8; }
PNtfsMasterFileTable NtfsVolumeGetMft(PNtfsVolume DiskVolume) { return (PNtfsMasterFileTable)DiskVolume; }
NTSTATUS NtfsQueryVolumeOpenState(PVolumeContextBlock VolCB) { return STATUS_SUCCESS; }
NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB) { return STATUS_SUCCESS; }
VOID NtfsForgetMissingName(PVolumeContextBlock VolCB, PCWSTR Name, USHORT Length) { }
PFileRecordHeader NtfsFileRecordGetHeader(NtfsFileRecord *FileRecord) { return &Header; }
NTSTATUS NtfsFileRecordCheckDurableState(NtfsFileRecord *FileRecord) { return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordRefresh(NtfsFileRecord *FileRecord, NtfsFileRecord *Source) { return STATUS_SUCCESS; }
VOID NtfsFileRecordDestroy(NtfsFileRecord *FileRecord) { }
ULONGLONG NtfsFileRecordGetAllocationSignature(PNtfsFileRecord FileRecord) { return 0; }
NTSTATUS NtfsFileRecordSetAutomaticTimestampMask(NtfsFileRecord *FileRecord, UINT32 Fields) { return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordUpdateAutomaticTimestamps(NtfsFileRecord *FileRecord, UINT32 Fields) { return STATUS_SUCCESS; }
ULONGLONG NtfsAttributeGetPhysicalAllocationSize(PAttribute Attribute) { return Attribute->NonResident.AllocatedSize; }
PAttribute NtfsFileRecordGetAttribute(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name) { return Type == TypeData ? &Data.Attribute : NULL; }

NTSTATUS NtfsMasterFileTableGetFileRecordByReference(PNtfsMasterFileTable Mft, ULONGLONG Reference, PNtfsFileRecord *Fresh)
{
    *Fresh = Record;
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordGetBasicInformation(NtfsFileRecord *FileRecord, PNtfsFileBasicInformation Basic)
{
    RtlZeroMemory(Basic, sizeof(*Basic));
    return STATUS_SUCCESS;
}

static NTSTATUS Resize(ULONGLONG Size, ULONGLONG Allocation)
{
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Stream.MainResource));
    HOST_CHECK(ExIsResourceAcquiredExclusiveLite(&Volume.MetadataResource));
    Changes++;
    Data.Attribute.NonResident.DataSize = Size;
    Data.Attribute.NonResident.AllocatedSize = Allocation;
    Data.Attribute.NonResident.InitalizedDataSize = min(Data.Attribute.NonResident.InitalizedDataSize, Size);
    return STATUS_SUCCESS;
}

NTSTATUS NtfsFileRecordSetFileDataSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size) { return Resize(Size, ROUND_TO_PAGES(Size)); }
NTSTATUS NtfsFileRecordSetWriteSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size, ULONGLONG Allocation) { return Resize(Size, ROUND_TO_PAGES(max(Size, Allocation))); }
NTSTATUS NtfsFileRecordSetFileAllocationSize(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Size) { return Resize(min(Data.Attribute.NonResident.DataSize, Size), ROUND_TO_PAGES(Size)); }
NTSTATUS NtfsFileRecordSetFileValidDataLength(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Length) { Changes++; Data.Attribute.NonResident.InitalizedDataSize = Length; return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordSetSparse(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, BOOLEAN Sparse) { Changes++; return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordSetCompression(NtfsFileRecord *FileRecord, PWSTR Name, BOOLEAN Compressed) { Changes++; return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordSetZeroData(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, ULONGLONG Start, ULONGLONG End) { Changes++; return STATUS_SUCCESS; }
BOOLEAN NtfsFileRecordIsWofBacked(NtfsFileRecord *FileRecord) { return TRUE; }
NTSTATUS NtfsFileRecordGetCompression(NtfsFileRecord *FileRecord, PWSTR Name, PBOOLEAN Compressed) { *Compressed = FALSE; return STATUS_SUCCESS; }
NTSTATUS NtfsFileRecordDeleteExternalBacking(NtfsFileRecord *FileRecord) { Changes++; return STATUS_SUCCESS; }

NTSTATUS NtfsFileRecordWriteFileData(NtfsFileRecord *FileRecord, AttributeType Type, PWSTR Name, PUCHAR Buffer, PULONG Length, PLARGE_INTEGER Offset)
{
    ULONGLONG End = Offset->QuadPart + *Length;

    Writes++;
    Data.Attribute.NonResident.DataSize = max(Data.Attribute.NonResident.DataSize, End);
    Data.Attribute.NonResident.InitalizedDataSize = max(Data.Attribute.NonResident.InitalizedDataSize, End);
    Data.Attribute.NonResident.AllocatedSize = max(Data.Attribute.NonResident.AllocatedSize, ROUND_TO_PAGES(End));
    return STATUS_SUCCESS;
}

BOOLEAN NtfsPagingFileIo(PVolumeContextBlock VolCB, PFileContextBlock FileCB, PIRP Irp, BOOLEAN Write, PNTSTATUS Status) { return FALSE; }
PIRP NTAPI IoGetTopLevelIrp(VOID) { return NULL; }
VOID NTAPI IoSetTopLevelIrp(PIRP Irp) { }
BOOLEAN NTAPI MmFlushImageSection(PSECTION_OBJECT_POINTERS Pointers, MMFLUSH_TYPE Type) { return TRUE; }
BOOLEAN NTAPI MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Size)
{
    HOST_CHECK(Pointers == &Sections || Pointers == &Stream.SectionObjectPointers);
    return !Cache.Mapped;
}

/* The cache manager raises when it cannot grow, and reports pages that it cannot drop: the old call by raising as well */
NTSTATUS NTAPI CcSetFileSizesEx(PFILE_OBJECT FileObject, PCC_FILE_SIZES Sizes)
{
    if (max(Sizes->AllocationSize.QuadPart, Sizes->FileSize.QuadPart) > Cache.SectionSize)
    {
        if (Cache.Full)
            ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
        Cache.SectionSize = max(Sizes->AllocationSize.QuadPart, Sizes->FileSize.QuadPart);
    }
    if (Sizes->FileSize.QuadPart < Cache.FileSize && Cache.Busy)
        return STATUS_PURGE_FAILED;
    Cache.FileSize = Sizes->FileSize.QuadPart;
    return STATUS_SUCCESS;
}

VOID NTAPI CcSetFileSizes(PFILE_OBJECT FileObject, PCC_FILE_SIZES Sizes)
{
    NTSTATUS Status = CcSetFileSizesEx(FileObject, Sizes);

    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);
}

VOID NTAPI CcInitializeCacheMap(PFILE_OBJECT FileObject, PCC_FILE_SIZES Sizes, BOOLEAN PinAccess, PCACHE_MANAGER_CALLBACKS Callbacks, PVOID Context) { FileObject->PrivateCacheMap = &Cache; }
VOID NTAPI CcSetReadAheadGranularity(PFILE_OBJECT FileObject, ULONG Granularity) { }
BOOLEAN NTAPI CcCanIWrite(PFILE_OBJECT FileObject, ULONG Bytes, BOOLEAN Wait, BOOLEAN Retrying) { return TRUE; }
BOOLEAN NTAPI CcPurgeCacheSection(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, ULONG Flags) { return !Cache.Busy || Offset; }
VOID NTAPI CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK IoStatus) { IoStatus->Status = STATUS_SUCCESS; }

BOOLEAN NTAPI CcCopyWrite(PFILE_OBJECT FileObject, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Buffer)
{
    HOST_CHECK(Offset->QuadPart + Length <= Cache.SectionSize);
    if (!NT_SUCCESS(Cache.Copy))
        ExRaiseStatus(Cache.Copy);
    return TRUE;
}

BOOLEAN NTAPI CcCopyRead(PFILE_OBJECT FileObject, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Buffer, PIO_STATUS_BLOCK IoStatus)
{
    HOST_CHECK(Offset->QuadPart + Length <= Cache.SectionSize);
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = Length;
    return TRUE;
}

static VOID Reset(VOID)
{
    RtlZeroMemory(&Stream.MainResource, sizeof(Stream.MainResource));
    RtlZeroMemory(&Stream.PagingIoResource, sizeof(Stream.PagingIoResource));
    RtlZeroMemory(&Volume.MetadataResource, sizeof(Volume.MetadataResource));
    ExInitializeResourceLite(&Stream.MainResource);
    ExInitializeResourceLite(&Stream.PagingIoResource);
    ExInitializeResourceLite(&Volume.MetadataResource);
    Depth = Changes = Writes = 0;
    Data.Attribute.IsNonResident = TRUE;
    Data.Attribute.NonResident.DataSize = FILE_BYTES;
    Data.Attribute.NonResident.InitalizedDataSize = FILE_BYTES;
    Data.Attribute.NonResident.AllocatedSize = ALLOCATED;
    Stream.CommonFCBHeader.FileSize.QuadPart = FILE_BYTES;
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = FILE_BYTES;
    Stream.CommonFCBHeader.AllocationSize.QuadPart = ALLOCATED;
    Stream.SizePending = FALSE;
    File.RequestedStream = NULL;
    File.WriteTimesStamped = TRUE;
    Object.PrivateCacheMap = &Cache;
    RtlZeroMemory(&Cache, sizeof(Cache));
    Cache.FileSize = FILE_BYTES;
    Cache.SectionSize = ALLOCATED;
}

typedef NTSTATUS (*REQUEST)(VOID);

/* Whatever happens, no exception leaves the driver, nothing stays locked, and the record has the size in memory or gets it later */
static VOID Run(PCSTR What, REQUEST Request, NTSTATUS Expected, LONGLONG Size)
{
    volatile NTSTATUS Status = STATUS_UNSUCCESSFUL, Raised = STATUS_SUCCESS;

    _SEH2_TRY
    {
        Status = Request();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    HOST_CHECK_MSG(Raised == STATUS_SUCCESS, "%s: exception %lx leaves the driver", What, (unsigned long)Raised);
    HOST_CHECK_MSG(Raised != STATUS_SUCCESS || Status == Expected, "%s: status %lx", What, (unsigned long)Status);
    HOST_CHECK_MSG(!ExIsResourceAcquiredSharedLite(&Stream.MainResource), "%s: the file stays locked", What);
    HOST_CHECK_MSG(!ExIsResourceAcquiredSharedLite(&Stream.PagingIoResource), "%s: the pages of the file stay locked", What);
    HOST_CHECK_MSG(!ExIsResourceAcquiredSharedLite(&Volume.MetadataResource), "%s: the volume stays locked", What);
    HOST_CHECK_MSG(!Depth, "%s: %u critical regions stay open", What, (unsigned)Depth);
    HOST_CHECK_MSG(Stream.CommonFCBHeader.FileSize.QuadPart == Size, "%s: %llx bytes in memory", What,
                   (unsigned long long)Stream.CommonFCBHeader.FileSize.QuadPart);
    HOST_CHECK_MSG(Stream.SizePending || Data.Attribute.NonResident.DataSize == (ULONGLONG)Size, "%s: %llx bytes in the record", What,
                   (unsigned long long)Data.Attribute.NonResident.DataSize);
}

static PIRP NewRequest(PIO_STACK_LOCATION Stack, PIRP Irp, PVOID Buffer)
{
    RtlZeroMemory(Irp, sizeof(*Irp));
    Stack->FileObject = &Object;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->UserBuffer = Buffer;
    Irp->Tail.Overlay.CurrentStackLocation = Stack;
    return Irp;
}

static NTSTATUS SetSize(FILE_INFORMATION_CLASS Class, LONGLONG Size)
{
    LARGE_INTEGER Information = { .QuadPart = Size };
    IO_STACK_LOCATION Stack = { 0 };
    IRP Irp;

    Stack.Parameters.SetFile.FileInformationClass = Class;
    Stack.Parameters.SetFile.Length = sizeof(Information);
    return NtfsFsdSetInformation(&Device, NewRequest(&Stack, &Irp, &Information));
}

static NTSTATUS CutFile(VOID) { return SetSize(FileEndOfFileInformation, 0x1000); }
static NTSTATUS GrowFile(VOID) { return SetSize(FileEndOfFileInformation, 0x20000); }
static NTSTATUS CutAllocation(VOID) { return SetSize(FileAllocationInformation, 0x1000); }
static NTSTATUS GrowAllocation(VOID) { return SetSize(FileAllocationInformation, 0x20000); }
static NTSTATUS SetValidData(VOID) { return SetSize(FileValidDataLengthInformation, FILE_BYTES); }

static NTSTATUS Transfer(BOOLEAN Write, ULONG Flags, LONGLONG Offset)
{
    static UCHAR Buffer[PAGE_SIZE];
    IO_STACK_LOCATION Stack = { 0 };
    IRP Irp;

    NewRequest(&Stack, &Irp, Buffer)->Flags = Flags;
    if (Write)
    {
        Stack.Parameters.Write.Length = 100;
        Stack.Parameters.Write.ByteOffset.QuadPart = Offset;
        return NtfsFsdWrite(&Device, &Irp);
    }
    Stack.Parameters.Read.Length = 100;
    Stack.Parameters.Read.ByteOffset.QuadPart = Offset;
    return NtfsFsdRead(&Device, &Irp);
}

static NTSTATUS FirstRead(VOID) { Object.PrivateCacheMap = NULL; return Transfer(FALSE, 0, 0); }
static NTSTATUS Append(VOID) { return Transfer(TRUE, 0, ALLOCATED); }
static NTSTATUS DirectWrite(VOID) { return Transfer(TRUE, IRP_NOCACHE, 100); }
static NTSTATUS DirectAppend(VOID) { return Transfer(TRUE, IRP_NOCACHE, ALLOCATED); }

static NTSTATUS Control(ULONG Code, PVOID Input, ULONG Length)
{
    IO_STACK_LOCATION Stack = { .MinorFunction = IRP_MN_USER_FS_REQUEST };
    IRP Irp;

    Stack.Parameters.FileSystemControl.FsControlCode = Code;
    Stack.Parameters.FileSystemControl.InputBufferLength = Length;
    return NtfsFsdFileSystemControl(&Device, NewRequest(&Stack, &Irp, Input));
}

static NTSTATUS DropBacking(VOID) { return Control(FSCTL_DELETE_EXTERNAL_BACKING, NULL, 0); }
static NTSTATUS MakeSparse(VOID) { return Control(FSCTL_SET_SPARSE, NULL, 0); }
static NTSTATUS Compress(VOID) { USHORT Format = COMPRESSION_FORMAT_LZNT1; return Control(FSCTL_SET_COMPRESSION, &Format, sizeof(Format)); }

static NTSTATUS Overwrite(VOID)
{
    IO_SECURITY_CONTEXT Security = { 0 };
    NTFS_CREATE Create = {.VolCB = &Volume, .FileCB = &File, .FileObject = &Object, .Security = &Security,
                          .Disposition = FILE_OVERWRITE, .Replaces = TRUE, .AccessMode = KernelMode};

    File.RequestedStream = L"s";
    return NtfsOpenNamedDataStream(&Create);
}

/* A changed page of the file waits for its lock and is written as soon as the lock is free */
static BOOLEAN PageWaits;

static VOID ReleaseResource(PERESOURCE Resource)
{
    ExReleaseResourceLite(Resource);
    if (PageWaits && Resource == &Stream.PagingIoResource)
    {
        PageWaits = FALSE;
        HOST_CHECK(Transfer(TRUE, IRP_PAGING_IO | IRP_NOCACHE, 0) == STATUS_SUCCESS);
    }
}

static NTSTATUS OverwriteChanged(VOID)
{
    PageWaits = TRUE;
    return Overwrite();
}

static NTSTATUS Recheck(VOID)
{
    NTSTATUS Status;

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(&Stream.MainResource, TRUE);
    ExAcquireResourceExclusiveLite(&Stream.PagingIoResource, TRUE);
    NtfsAcquireMetadata(&Volume);
    Status = NtfsRecheckOverwrittenFile(&Volume, &File, 0);
    NtfsReleaseMetadata(&Volume);
    ExReleaseResourceLite(&Stream.PagingIoResource);
    ExReleaseResourceLite(&Stream.MainResource);
    KeLeaveCriticalRegion();
    return Status;
}

int main(void)
{
    static const struct { PCSTR What; REQUEST Request; NTSTATUS Status; LONGLONG Size; } Busy[] =
    {
        { "a cut", CutFile, STATUS_SUCCESS, 0x1000 },
        { "a cut of the allocation", CutAllocation, STATUS_SUCCESS, 0x1000 },
        { "an overwritten stream", Overwrite, STATUS_SUCCESS, 0 },
        { "a first cached read", FirstRead, STATUS_SUCCESS, FILE_BYTES },
        { "an uncached write", DirectWrite, STATUS_SUCCESS, FILE_BYTES },
        { "a cached append", Append, STATUS_SUCCESS, ALLOCATED + 100 },
        { "the valid data length", SetValidData, STATUS_SUCCESS, FILE_BYTES },
        { "no external backing", DropBacking, STATUS_SUCCESS, FILE_BYTES },
        { "a sparse file", MakeSparse, STATUS_SUCCESS, FILE_BYTES },
        { "a compressed file", Compress, STATUS_SUCCESS, FILE_BYTES },
    };
    static int Disk;
    ULONG i;

    Volume.DiskVolume = (PNtfsVolume)&Disk;
    Volume.BytesPerSector = 512;
    Device.DeviceExtension = &Volume;
    Stream.FileReference = 42;
    InitializeListHead(&Stream.NativeScb.CcbList);
    ExInitializeFastMutex(NtfsStreamBucketLock(&Volume, Stream.FileReference));
    InitializeListHead(NtfsStreamHashBucket(&Volume, Stream.FileReference));
    File.StreamCB = &Stream;
    File.FileRec = Record;
    File.RequestedType = TypeData;
    File.DesiredAccess = FILE_WRITE_DATA | FILE_READ_DATA | FILE_WRITE_ATTRIBUTES;
    File.ManageVolumeAccess = TRUE;
    Sections.SharedCacheMap = Sections.DataSectionObject = &Cache;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.SectionObjectPointer = &Sections;

    /* The cache still holds pages behind the new end, or from a cut before this request */
    for (i = 0; i < ARRAYSIZE(Busy); i++)
    {
        Reset();
        Cache.Busy = TRUE;
        Cache.FileSize = Cache.SectionSize = 0x40000;
        Run(Busy[i].What, Busy[i].Request, Busy[i].Status, Busy[i].Size);
    }

    Reset();
    Run("an overwritten stream with a changed page", OverwriteChanged, STATUS_SUCCESS, 0);
    HOST_CHECK(!PageWaits && !Writes);

    /* A failed append leaves the old size, with the data on the disk or not */
    Reset();
    Cache.Busy = TRUE;
    Cache.Copy = STATUS_DISK_FULL;
    Run("a failed append", Append, STATUS_DISK_FULL, FILE_BYTES);

    Reset();
    Cache.Full = TRUE;
    Run("a growth without memory", GrowFile, STATUS_INSUFFICIENT_RESOURCES, FILE_BYTES);
    Reset();
    Cache.Full = TRUE;
    Run("a growth of the allocation without memory", GrowAllocation, STATUS_SUCCESS, FILE_BYTES);
    Reset();
    Cache.Full = TRUE;
    Run("an append without memory", Append, STATUS_INSUFFICIENT_RESOURCES, FILE_BYTES);
    HOST_CHECK(Writes == 0);
    Cache.Full = FALSE;
    Run("the append again", Append, STATUS_SUCCESS, ALLOCATED + 100);
    Reset();
    Cache.Full = TRUE;
    Run("an uncached append without memory", DirectAppend, STATUS_INSUFFICIENT_RESOURCES, FILE_BYTES);
    HOST_CHECK(Writes == 1);
    HOST_CHECK(Data.Attribute.NonResident.AllocatedSize == ALLOCATED);
    Cache.Full = FALSE;
    Run("the uncached append again", DirectAppend, STATUS_SUCCESS, ALLOCATED + 100);
    Reset();
    Cache.Full = TRUE;
    Stream.SizePending = TRUE;
    Data.Attribute.NonResident.DataSize = Data.Attribute.NonResident.InitalizedDataSize = FILE_BYTES / 2;
    Run("an uncached append without memory, the size not written yet", DirectAppend, STATUS_INSUFFICIENT_RESOURCES, FILE_BYTES);

    /* A view that came after the first check keeps the data */
    Reset();
    Run("the last check of a file", Recheck, STATUS_SUCCESS, FILE_BYTES);
    Cache.Mapped = TRUE;
    Run("the last check of a mapped file", Recheck, STATUS_USER_MAPPED_FILE, FILE_BYTES);
    Run("a cut of a mapped file", CutFile, STATUS_USER_MAPPED_FILE, FILE_BYTES);
    Run("a mapped stream", Overwrite, STATUS_USER_MAPPED_FILE, FILE_BYTES);
    HOST_CHECK(!Changes);

    return HOST_CHECK_DONE();
}
