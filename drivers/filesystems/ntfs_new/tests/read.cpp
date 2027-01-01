/*
 * PROJECT:     LiberNT NTFS tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Exercise read dispatch with a poisoned file record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ntfs_linux.h>

#define _NTFSPROCS_
#define _Function_class_(x)
#define NTAPI
#define IO_DISK_INCREMENT 1
#define IRP_NOCACHE 0x2
#define IRP_PAGING_IO 0x4
#define IRP_SYNCHRONOUS_PAGING_IO 0x8
#define IRP_MJ_READ 3
#define IRP_MJ_WRITE 4
#define IRP_MN_NORMAL 0
#define IRP_MN_COMPLETE 1
#define SL_OVERRIDE_VERIFY_VOLUME 0x1
#define SL_WRITE_THROUGH 0x2
#define FO_NO_INTERMEDIATE_BUFFERING 0x1
#define FO_WRITE_THROUGH 0x2
#define FO_CACHE_SUPPORTED 0x4
#define FO_FILE_MODIFIED 0x8
#define FO_SYNCHRONOUS_IO 0x10
#define IO_NO_INCREMENT 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define Executive 0
#define KernelMode 0
#define NotificationEvent 0
#define DelayedWorkQueue 0
#define NonPagedPoolNx 0
#define TAG_NTFS 0x4e544653u
#define MdlMappingNoExecute 0
#define NormalPagePriority 0
#define HighPagePriority 1
#define FSRTL_CACHE_TOP_LEVEL_IRP 1
#define NTFS_DIRECT_IO_RUNS 8
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define STATUS_DATA_ERROR ((NTSTATUS)0xC000003E)
#define STATUS_CONTINUE_COMPLETION STATUS_SUCCESS
#define STATUS_INVALID_USER_BUFFER ((NTSTATUS)0xC00000E8)
#define STATUS_CANT_WAIT ((NTSTATUS)0xC00000D8)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_FILE_LOCK_CONFLICT ((NTSTATUS)0xC0000054)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_VOLUME_DISMOUNTED ((NTSTATUS)0xC000026E)
#define EXCEPTION_EXECUTE_HANDLER 1
#define EXCEPTION_CONTINUE_SEARCH 0
#define ASSERT(x) ((void)0)
#define NT_ASSERT(x) ((void)0)
#define DPRINT1(...) ((void)0)
#define BooleanFlagOn(F, SF) ((F) & (SF))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define GetBuffer(Irp) ((Irp)->AssociatedIrp.SystemBuffer)
#define _SEH2_TRY if (true) {
#define _SEH2_EXCEPT(x) } else {
#define _SEH2_END }
#define _Inexpressible_(x)

using VOID = void;
using KIRQL = unsigned char;
using KPROCESSOR_MODE = int;
using EVENT_TYPE = int;
using LOCK_OPERATION = int;
using ERESOURCE_THREAD = ULONG_PTR;
using PIO_WORKITEM = void*;
using PETHREAD = void*;
constexpr LOCK_OPERATION IoReadAccess = 0;
constexpr LOCK_OPERATION IoWriteAccess = 1;

struct ERESOURCE { unsigned Acquisitions; };
using PERESOURCE = ERESOURCE*;
struct KEVENT { int Unused; };
struct IO_STATUS_BLOCK { NTSTATUS Status; ULONG_PTR Information; };
using PIO_STATUS_BLOCK = IO_STATUS_BLOCK*;
struct MDL
{
    MDL *Next;
    ULONG ByteCount;
    void *VirtualAddress;
};
using PMDL = MDL*;
struct CC_FILE_SIZES
{
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER FileSize;
    LARGE_INTEGER ValidDataLength;
};
using PCC_FILE_SIZES = CC_FILE_SIZES*;
struct CACHE_MANAGER_CALLBACKS
{
    BOOLEAN (*AcquireForLazyWrite)(void*, BOOLEAN);
    VOID (*ReleaseFromLazyWrite)(void*);
    BOOLEAN (*AcquireForReadAhead)(void*, BOOLEAN);
    VOID (*ReleaseFromReadAhead)(void*);
};
struct SECTION_OBJECT_POINTERS { void *DataSectionObject; };
struct FILE_OBJECT
{
    void *FsContext;
    void *FsContext2;
    SECTION_OBJECT_POINTERS *SectionObjectPointer;
    void *PrivateCacheMap;
    ULONG Flags;
    LARGE_INTEGER CurrentByteOffset;
};
using PFILE_OBJECT = FILE_OBJECT*;
struct IRP;
using PIRP = IRP*;
struct DEVICE_OBJECT
{
    void *DeviceExtension;
    int StackSize;
    ULONG AlignmentRequirement;
};
using PDEVICE_OBJECT = DEVICE_OBJECT*;
using IO_COMPLETION_ROUTINE = NTSTATUS(PDEVICE_OBJECT, PIRP, PVOID);
using PIO_COMPLETION_ROUTINE = IO_COMPLETION_ROUTINE*;
using IO_WORKITEM_ROUTINE = VOID(PDEVICE_OBJECT, PVOID);
using PIO_WORKITEM_ROUTINE = IO_WORKITEM_ROUTINE*;
struct IO_STACK_LOCATION
{
    UCHAR MajorFunction;
    UCHAR MinorFunction;
    UCHAR Flags;
    UCHAR Control;
    PFILE_OBJECT FileObject;
    union
    {
        struct { ULONG Length; ULONG Key; LARGE_INTEGER ByteOffset; } Read;
        struct { ULONG Length; ULONG Key; LARGE_INTEGER ByteOffset; } Write;
    } Parameters;
};
using PIO_STACK_LOCATION = IO_STACK_LOCATION*;
struct IRP
{
    ULONG Flags;
    ULONG Completions;
    bool Pending;
    PMDL MdlAddress;
    void *UserBuffer;
    union { void *SystemBuffer; } AssociatedIrp;
    IO_STATUS_BLOCK IoStatus;
    int RequestorMode;
    IO_STACK_LOCATION Current;
    struct
    {
        struct
        {
            void *DriverContext[2];
            PETHREAD Thread;
        } Overlay;
    } Tail;
};
using PIRP = IRP*;
struct FILE_LOCK { int Unused; };
using PFILE_LOCK = FILE_LOCK*;
struct FSRTL_ADVANCED_FCB_HEADER
{
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER FileSize;
    LARGE_INTEGER ValidDataLength;
};
struct StreamContextBlock
{
    FSRTL_ADVANCED_FCB_HEADER CommonFCBHeader;
    ERESOURCE MainResource;
    ERESOURCE PagingIoResource;
    FILE_LOCK FileLock;
    ULONGLONG FileReference;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    BOOLEAN Deleted;
};
using PStreamContextBlock = StreamContextBlock*;
struct FileContextBlock
{
    PNtfsFileRecord FileRec;
    BOOLEAN IsVolumeOpen;
    AttributeType RequestedType;
    PWSTR RequestedStream;
    PStreamContextBlock StreamCB;
    BOOLEAN LastAccessStampPending;
};
using PFileContextBlock = FileContextBlock*;
struct VolumeContextBlock
{
    BOOLEAN Dismounted;
    BOOLEAN Dismounting;
    ULONG BytesPerSector;
    PNtfsVolume DiskVolume;
    PDEVICE_OBJECT StorageDevice;
    LONG DirGeneration;
};
using PVolumeContextBlock = VolumeContextBlock*;
struct NTFS_DIRECT_IO_RUN
{
    ULONGLONG DiskOffset;
    ULONG Length;
};
using PNTFS_DIRECT_IO_RUN = NTFS_DIRECT_IO_RUN*;
struct NTFS_DIRECT_IO_MAP
{
    ULONG RunCount;
    ULONG TransferLength;
    ULONG ValidLength;
    ULONG DataLength;
    NTFS_DIRECT_IO_RUN Runs[NTFS_DIRECT_IO_RUNS];
};
using PNTFS_DIRECT_IO_MAP = NTFS_DIRECT_IO_MAP*;

enum class ReadChange
{
    None,
    DismountOnAcquire,
    RangeLockOnAcquire,
    Stamp,
    StampByOtherReader,
    DismountingBeforeStamp,
    DismountBeforeStamp,
    DismountBeforeMap,
    DismountAfterPost,
    SizeNotWritten
};

static BOOLEAN *PendingStamp;
static BOOLEAN *ChangeOnAcquire;
static BOOLEAN *ChangeOnMetadata;
static BOOLEAN RangeLocked;
static int TimestampCalls;
static int RefreshCalls;
static int CopyReadCalls;
static int GetAttributeCalls;
static NTSTATUS DurableStatus = STATUS_SUCCESS;
static int PersistSizeCalls;
static NTSTATUS PersistSizeStatus = STATUS_SUCCESS;
static PDEVICE_OBJECT WorkDevice;
static PIO_WORKITEM_ROUTINE WorkRoutine;
static PVOID WorkContext;
static PIO_WORKITEM WorkItem;
static FileRecordHeader RecordHeader = {};
static Attribute DataAttribute = {};
static PDEVICE_OBJECT NtfsDiskFileSystemDeviceObject;

static BOOLEAN NtfsAcqLazyWrite(void*, BOOLEAN) { return TRUE; }
static VOID NtfsRelLazyWrite(void*) {}
static BOOLEAN NtfsAcqReadAhead(void*, BOOLEAN) { return TRUE; }
static VOID NtfsRelReadAhead(void*) {}
static NTSTATUS NtfsFsdRead(PDEVICE_OBJECT, PIRP);

static PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) { return &Irp->Current; }
static PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP Irp) { return &Irp->Current; }
static PFileContextBlock NtfsGetFileContext(PFILE_OBJECT FileObject)
{
    return static_cast<PFileContextBlock>(FileObject->FsContext2 ? FileObject->FsContext2 : FileObject->FsContext);
}
static FSRTL_ADVANCED_FCB_HEADER *NtfsGetCommonFcbHeader(PFileContextBlock FileCB)
{
    return &FileCB->StreamCB->CommonFCBHeader;
}
static PERESOURCE NtfsGetMainResource(PFileContextBlock FileCB) { return &FileCB->StreamCB->MainResource; }
static PERESOURCE NtfsGetPagingIoResource(PFileContextBlock FileCB) { return &FileCB->StreamCB->PagingIoResource; }
static BOOLEAN ReadBooleanAcquire(BOOLEAN const volatile *Source) { return *Source; }
[[maybe_unused]] static void WriteBooleanRelease(BOOLEAN volatile *Target, BOOLEAN Value) { *Target = Value; }
static void ChangeState(BOOLEAN *&Flag)
{
    if (Flag)
    {
        *Flag = TRUE;
        Flag = nullptr;
    }
}
static void NtfsAcquireMetadata(PVolumeContextBlock) { ChangeState(ChangeOnMetadata); }
static void NtfsReleaseMetadata(PVolumeContextBlock) {}
static void KeEnterCriticalRegion() {}
static void KeLeaveCriticalRegion() {}
static BOOLEAN ExAcquireResourceSharedLite(PERESOURCE Resource, BOOLEAN)
{
    ChangeState(ChangeOnAcquire);
    ++Resource->Acquisitions;
    return TRUE;
}
static BOOLEAN ExAcquireResourceExclusiveLite(PERESOURCE Resource, BOOLEAN)
{
    if (PendingStamp)
    {
        *PendingStamp = FALSE;
        PendingStamp = nullptr;
    }
    ++Resource->Acquisitions;
    return TRUE;
}
static void ExReleaseResourceLite(PERESOURCE Resource) { --Resource->Acquisitions; }
static void ExReleaseResourceForThreadLite(PERESOURCE Resource, ERESOURCE_THREAD) { --Resource->Acquisitions; }
[[maybe_unused]] static BOOLEAN ExIsResourceAcquiredSharedLite(PERESOURCE Resource) { return Resource->Acquisitions != 0; }
static void ExSetResourceOwnerPointer(PERESOURCE, void*) {}
static void *ExAllocatePoolUninitialized(int, SIZE_T Size, ULONG) { return std::malloc(Size); }
static void ExFreePoolWithTag(void *Block, ULONG) { std::free(Block); }
static void KeInitializeEvent(KEVENT*, int, BOOLEAN) {}
static void KeSetEvent(KEVENT*, int, BOOLEAN) {}
static void KeWaitForSingleObject(KEVENT*, int, int, BOOLEAN, void*) {}
[[maybe_unused]] static KIRQL KeGetCurrentIrql() { return 0; }
static void KeQuerySystemTime(PLARGE_INTEGER Time) { Time->QuadPart = 0; }
static PETHREAD PsGetCurrentThread() { return nullptr; }
static void IoSetCompletionRoutine(PIRP, PIO_COMPLETION_ROUTINE, void*, BOOLEAN, BOOLEAN, BOOLEAN) {}
static NTSTATUS IoCallDriver(PDEVICE_OBJECT, PIRP Irp)
{
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}
static PIRP IoAllocateIrp(int, BOOLEAN) { return static_cast<PIRP>(std::calloc(1, sizeof(IRP))); }
static void IoFreeIrp(PIRP Irp) { std::free(Irp); }
static PMDL IoAllocateMdl(void *VirtualAddress, ULONG Length, BOOLEAN, BOOLEAN, PIRP Irp)
{
    PMDL Mdl = static_cast<PMDL>(std::calloc(1, sizeof(MDL)));
    if (Mdl)
    {
        Mdl->VirtualAddress = VirtualAddress;
        Mdl->ByteCount = Length;
        if (Irp)
            Irp->MdlAddress = Mdl;
    }
    return Mdl;
}
static void IoFreeMdl(PMDL Mdl) { std::free(Mdl); }
static void IoBuildPartialMdl(PMDL, PMDL, void*, ULONG) {}
static ULONG MmGetMdlByteCount(PMDL Mdl) { return Mdl ? Mdl->ByteCount : 0; }
static void *MmGetMdlVirtualAddress(PMDL Mdl) { return Mdl ? Mdl->VirtualAddress : nullptr; }
static PUCHAR MmGetSystemAddressForMdlSafe(PMDL Mdl, int) { return static_cast<PUCHAR>(MmGetMdlVirtualAddress(Mdl)); }
static void MmProbeAndLockPages(PMDL, int, LOCK_OPERATION) {}
static void MmPrepareMdlForReuse(PMDL) {}
static PIO_WORKITEM IoAllocateWorkItem(PDEVICE_OBJECT Device)
{
    WorkDevice = Device;
    return std::malloc(1);
}
static void IoFreeWorkItem(PIO_WORKITEM Item)
{
    std::free(Item);
    WorkItem = nullptr;
    WorkDevice = nullptr;
    WorkContext = nullptr;
    WorkRoutine = nullptr;
}
static void IoQueueWorkItem(PIO_WORKITEM Item, PIO_WORKITEM_ROUTINE Routine, int, void *Context)
{
    WorkItem = Item;
    WorkRoutine = Routine;
    WorkContext = Context;
}
static void IoMarkIrpPending(PIRP Irp) { Irp->Pending = true; }
static BOOLEAN IoIsOperationSynchronous(PIRP Irp) { return BooleanFlagOn(Irp->Current.FileObject->Flags, FO_SYNCHRONOUS_IO) != 0; }
static void IoCompleteRequest(PIRP Irp, int)
{
    ++Irp->Completions;
    while (Irp->MdlAddress)
    {
        PMDL Mdl = Irp->MdlAddress;
        Irp->MdlAddress = Mdl->Next;
        IoFreeMdl(Mdl);
    }
}
static void InterlockedOr(volatile LONG *Target, LONG Value) { *Target |= Value; }
static void InterlockedIncrement(volatile LONG *Target) { ++*Target; }
static BOOLEAN FsRtlIsNtstatusExpected(NTSTATUS) { return TRUE; }
static NTSTATUS _SEH2_GetExceptionCode() { return STATUS_SUCCESS; }
static BOOLEAN FsRtlCheckLockForReadAccess(PFILE_LOCK, PIRP) { return !RangeLocked; }
static void RtlZeroMemory(void *Buffer, SIZE_T Length) { std::memset(Buffer, 0, Length); }
static void RtlCopyMemory(void *Dest, const void *Source, SIZE_T Length) { std::memcpy(Dest, Source, Length); }
static void CcInitializeCacheMap(PFILE_OBJECT, PCC_FILE_SIZES, BOOLEAN, CACHE_MANAGER_CALLBACKS*, void*) {}
static void CcSetFileSizes(PFILE_OBJECT, PCC_FILE_SIZES) {}
static void CcSetReadAheadGranularity(PFILE_OBJECT, ULONG) {}
static void CcFlushCache(SECTION_OBJECT_POINTERS*, PLARGE_INTEGER, ULONG, PIO_STATUS_BLOCK IoStatus)
{
    IoStatus->Status = STATUS_SUCCESS;
}
static BOOLEAN CcCopyRead(PFILE_OBJECT, PLARGE_INTEGER, ULONG Length, BOOLEAN, void*, PIO_STATUS_BLOCK IoStatus)
{
    ++CopyReadCalls;
    IoStatus->Status = STATUS_SUCCESS;
    IoStatus->Information = Length;
    return TRUE;
}
static NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock, PFileContextBlock)
{
    ++RefreshCalls;
    return STATUS_SUCCESS;
}
static NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock, PFileContextBlock, BOOLEAN)
{
    ++PersistSizeCalls;
    return PersistSizeStatus;
}
static NTSTATUS NtfsForwardVolumeIo(PVolumeContextBlock, PFileContextBlock, PIRP, BOOLEAN) { return STATUS_INVALID_DEVICE_REQUEST; }
static BOOLEAN NtfsPagingFileIo(PVolumeContextBlock, PFileContextBlock, PIRP, BOOLEAN, NTSTATUS*) { return FALSE; }
static NTSTATUS NtfsDiskFlushRangeKm(PDEVICE_OBJECT, ULONGLONG, ULONG) { return STATUS_SUCCESS; }
static void NtfsDiskDropCleanRangeKm(PDEVICE_OBJECT, ULONGLONG, ULONG) {}
extern "C" UINT8 NtfsVolumeGetSectorsPerCluster(PNtfsVolume) { return 1; }
extern "C" BOOLEAN NtfsVolumeIsReadOnly(PNtfsVolume) { return FALSE; }

extern "C" NTSTATUS NtfsFileRecordCheckDurableState(PNtfsFileRecord)
{
    return DurableStatus;
}
extern "C" NTSTATUS NtfsFileRecordGetBasicInformation(PNtfsFileRecord, PNtfsFileBasicInformation Information)
{
    Information->LastAccessTime = 0;
    return STATUS_SUCCESS;
}
extern "C" PFileRecordHeader NtfsFileRecordGetHeader(PNtfsFileRecord)
{
    return &RecordHeader;
}
extern "C" BOOLEAN NtfsFileRecordIsWofBacked(PNtfsFileRecord)
{
    return FALSE;
}
extern "C" PAttribute NtfsFileRecordGetAttribute(PNtfsFileRecord, AttributeType, PWSTR)
{
    ++GetAttributeCalls;
    return &DataAttribute;
}
extern "C" NTSTATUS NtfsFileRecordQueryRetrievalPointers(PNtfsFileRecord, AttributeType, PWSTR, ULONGLONG,
                                                         PULONGLONG, PNtfsRetrievalExtent, PULONG)
{
    return STATUS_FILE_CORRUPT_ERROR;
}
extern "C" NTSTATUS NtfsFileRecordCopyData(PNtfsFileRecord, AttributeType, PWSTR, PUCHAR, PULONG Length, ULONGLONG)
{
    *Length = 0;
    return STATUS_END_OF_FILE;
}
extern "C" NTSTATUS NtfsFileRecordUpdateAutomaticTimestamps(PNtfsFileRecord, UINT32)
{
    ++TimestampCalls;
    return STATUS_SUCCESS;
}

#include "../read.c"

static int Failures;

static void Check(bool Condition, const char *Message)
{
    if (!Condition)
    {
        std::fprintf(stderr, "%s\n", Message);
        ++Failures;
    }
}

static void RunRead(NTSTATUS ExpectedStatus, int ExpectedCopyCalls, ULONG_PTR ExpectedInformation,
                    BOOLEAN Dismounted = FALSE, ULONG Length = 4, ULONG Offset = 0,
                    ReadChange Change = ReadChange::None)
{
    VolumeContextBlock Volume = {};
    DEVICE_OBJECT Storage = {};
    DEVICE_OBJECT Device = {};
    StreamContextBlock Stream = {};
    FileContextBlock File = {};
    FILE_OBJECT Object = {};
    IRP Irp = {};
    UCHAR Buffer[8] = {};
    int RecordOwner = 0;

    CopyReadCalls = 0;
    Volume.BytesPerSector = 512;
    Volume.DiskVolume = reinterpret_cast<PNtfsVolume>(&RecordOwner);
    Volume.StorageDevice = &Storage;
    Volume.Dismounted = Dismounted;
    Device.DeviceExtension = &Volume;
    Stream.CommonFCBHeader.FileSize.QuadPart = sizeof(Buffer);
    Stream.CommonFCBHeader.AllocationSize.QuadPart = sizeof(Buffer);
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = sizeof(Buffer);
    File.FileRec = reinterpret_cast<PNtfsFileRecord>(&RecordOwner);
    File.RequestedType = TypeData;
    File.StreamCB = &Stream;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.Flags = FO_SYNCHRONOUS_IO;
    Object.CurrentByteOffset.QuadPart = 3;
    Object.SectionObjectPointer = &Stream.SectionObjectPointers;
    Object.PrivateCacheMap = &Object;
    Irp.AssociatedIrp.SystemBuffer = Buffer;
    Irp.Current.FileObject = &Object;
    Irp.Current.MajorFunction = IRP_MJ_READ;
    Irp.Current.MinorFunction = IRP_MN_NORMAL;
    Irp.Current.Parameters.Read.Length = Length;
    Irp.Current.Parameters.Read.ByteOffset.QuadPart = Offset;

    RangeLocked = FALSE;
    TimestampCalls = RefreshCalls = 0;
    if (Change == ReadChange::DismountOnAcquire)
        ChangeOnAcquire = &Volume.Dismounted;
    if (Change == ReadChange::RangeLockOnAcquire)
        ChangeOnAcquire = &RangeLocked;
    if (Change == ReadChange::DismountingBeforeStamp)
        ChangeOnMetadata = &Volume.Dismounting;
    if (Change == ReadChange::DismountBeforeStamp)
        ChangeOnMetadata = &Volume.Dismounted;
    if (Change == ReadChange::StampByOtherReader)
        PendingStamp = &File.LastAccessStampPending;
    File.LastAccessStampPending = ChangeOnMetadata || PendingStamp || Change == ReadChange::Stamp;

    const NTSTATUS Status = NtfsFsdRead(&Device, &Irp);
    Check(!ChangeOnAcquire && !ChangeOnMetadata, "cached read did not reach the transition");
    ChangeOnAcquire = ChangeOnMetadata = nullptr;
    RangeLocked = FALSE;
    if (Change == ReadChange::DismountBeforeStamp || Change == ReadChange::DismountingBeforeStamp)
        Check(!TimestampCalls && !RefreshCalls, "read stamped the file during dismount");
    if (Change == ReadChange::StampByOtherReader)
    {
        Check(!PendingStamp && !TimestampCalls && !RefreshCalls, "duplicate access stamp after another reader");
        PendingStamp = nullptr;
    }
    if (Change == ReadChange::DismountingBeforeStamp)
        Check(File.LastAccessStampPending, "dismount in progress lost the pending stamp");
    if (Change == ReadChange::Stamp)
        Check(TimestampCalls == 1 && RefreshCalls == 1 && !File.LastAccessStampPending, "missing access stamp");
    Check(CopyReadCalls == ExpectedCopyCalls,
          "cached read dispatch uses the warm cache incorrectly");
    Check(Status == ExpectedStatus && Irp.IoStatus.Status == ExpectedStatus,
          "cached read dispatch returns the wrong status");
    Check(Irp.IoStatus.Information == ExpectedInformation,
          "cached read dispatch returns the wrong byte count");
    Check(Irp.Completions == 1 && !Irp.MdlAddress,
          "cached read did not complete exactly once with its buffers released");
    Check(Object.CurrentByteOffset.QuadPart == (ExpectedInformation ? Offset + static_cast<LONGLONG>(ExpectedInformation) : 3),
          "cached read dispatch returns the wrong synchronous file position");
    Check(Stream.MainResource.Acquisitions == 0 && Stream.PagingIoResource.Acquisitions == 0,
          "cached read dispatch leaks its stream resources");
}

static void RunDirectCompletion(NTSTATUS LowerStatus, ULONG Bytes, NTSTATUS ExpectedStatus)
{
    ERESOURCE Resource = {};
    IRP Irp = {};
    Irp.Current.MajorFunction = IRP_MJ_READ;
    Irp.Current.Parameters.Read.Length = 512;
    Irp.IoStatus.Status = LowerStatus;
    Irp.IoStatus.Information = Bytes;
    ExAcquireResourceSharedLite(&Resource, TRUE);
    const NTSTATUS Status = NtfsAsyncDirectReadCompletion(nullptr, &Irp, &Resource);
    Check(Status == STATUS_SUCCESS, "direct read did not resume completion");
    Check(Irp.IoStatus.Status == ExpectedStatus, "wrong direct read status");
    Check(Irp.IoStatus.Information == (NT_SUCCESS(ExpectedStatus) ? Bytes : 0), "wrong direct read size");
    Check(Resource.Acquisitions == 0, "direct read did not release its stream resource");
}

static void RunFailedDirectRead(ReadChange Change)
{
    VolumeContextBlock Volume = {};
    DEVICE_OBJECT Storage = {};
    DEVICE_OBJECT Device = {};
    StreamContextBlock Stream = {};
    FileContextBlock File = {};
    FILE_OBJECT Object = {};
    IRP Irp = {};
    UCHAR Buffer[512] = {};
    int RecordOwner = 0;

    CopyReadCalls = 0;
    GetAttributeCalls = 0;
    Volume.BytesPerSector = sizeof(Buffer);
    Volume.DiskVolume = reinterpret_cast<PNtfsVolume>(&RecordOwner);
    Volume.StorageDevice = &Storage;
    Device.DeviceExtension = &Volume;
    Stream.CommonFCBHeader.FileSize.QuadPart = sizeof(Buffer);
    Stream.CommonFCBHeader.AllocationSize.QuadPart = sizeof(Buffer);
    Stream.CommonFCBHeader.ValidDataLength.QuadPart = sizeof(Buffer);
    File.FileRec = reinterpret_cast<PNtfsFileRecord>(&RecordOwner);
    File.RequestedType = TypeData;
    File.StreamCB = &Stream;
    Object.FsContext = &Stream;
    Object.FsContext2 = &File;
    Object.Flags = FO_NO_INTERMEDIATE_BUFFERING;
    Object.SectionObjectPointer = &Stream.SectionObjectPointers;
    Object.PrivateCacheMap = &Object;
    Irp.Flags = IRP_NOCACHE;
    Irp.UserBuffer = Buffer;
    Irp.Current.FileObject = &Object;
    Irp.Current.MajorFunction = IRP_MJ_READ;
    Irp.Current.MinorFunction = IRP_MN_NORMAL;
    Irp.Current.Parameters.Read.Length = sizeof(Buffer);
    Irp.Current.Parameters.Read.ByteOffset.QuadPart = 0;

    RefreshCalls = 0;
    PersistSizeCalls = 0;
    if (Change == ReadChange::SizeNotWritten)
    {
        Object.Flags |= FO_SYNCHRONOUS_IO;
        PersistSizeStatus = STATUS_DATA_ERROR;
    }
    if (Change == ReadChange::DismountBeforeMap)
        ChangeOnMetadata = &Volume.Dismounted;
    if (Change == ReadChange::DismountOnAcquire)
        ChangeOnAcquire = &Volume.Dismounted;
    const NTSTATUS Status = NtfsFsdRead(&Device, &Irp);
    if (Change == ReadChange::DismountOnAcquire || Change == ReadChange::DismountBeforeMap)
    {
        Check(!ChangeOnAcquire && !ChangeOnMetadata && Volume.Dismounted, "direct read missed the transition");
        ChangeOnAcquire = ChangeOnMetadata = nullptr;
        Check(!RefreshCalls && !GetAttributeCalls, "direct read accessed metadata after dismount");
        Check(!Irp.Pending && Status == STATUS_VOLUME_DISMOUNTED && Irp.IoStatus.Status == Status,
              "direct read posted after dismount");
        if (Irp.Pending && WorkRoutine && WorkItem)
            WorkRoutine(WorkDevice, WorkContext);
    }
    else if (Change == ReadChange::DismountAfterPost)
    {
        Check(Status == STATUS_PENDING && Irp.Pending && !Irp.Completions && Irp.MdlAddress,
              "direct read did not stay pending");
        Check(WorkDevice == &Device && WorkRoutine && WorkContext == &Irp &&
              WorkItem && WorkItem == Irp.Tail.Overlay.DriverContext[1],
              "pending read lost its work item");
        const int Calls = GetAttributeCalls;
        Volume.Dismounted = TRUE;
        if (Irp.Pending && WorkItem && WorkRoutine && WorkContext == &Irp)
            WorkRoutine(WorkDevice, WorkContext);
        Check(!WorkItem && GetAttributeCalls == Calls && Irp.IoStatus.Status == STATUS_VOLUME_DISMOUNTED,
              "posted read did not stop on dismount");
    }
    else if (Change == ReadChange::SizeNotWritten)
    {
        PersistSizeStatus = STATUS_SUCCESS;
        Check(PersistSizeCalls == 1 && !GetAttributeCalls, "direct read went on without the size on the disk");
        Check(!Irp.Pending && Status == STATUS_DATA_ERROR && Irp.IoStatus.Status == Status,
              "direct read lost the error of the size");
    }
    else
    {
        Check(GetAttributeCalls == 0,
              "poisoned direct read consumes stale retrieval state");
        Check(!Irp.Pending && Status == STATUS_FILE_CORRUPT_ERROR && Irp.IoStatus.Status == STATUS_FILE_CORRUPT_ERROR,
              "poisoned direct read returns the wrong status");
    }
    Check(CopyReadCalls == 0,
          "failed direct read unexpectedly uses the cache");
    Check(Irp.Completions == 1 && !Irp.IoStatus.Information && !Irp.MdlAddress && !Irp.Tail.Overlay.DriverContext[1],
          "failed direct read retained its transfer buffer or work item");
    Check(Stream.MainResource.Acquisitions == 0 && Stream.PagingIoResource.Acquisitions == 0,
          "failed direct read leaks its stream resources");
}

int main()
{
    RecordHeader.Flags = 0;
    RunRead(STATUS_SUCCESS, 1, 4);
    RunRead(STATUS_SUCCESS, 0, 0, FALSE, 0, 1);
    RunRead(STATUS_SUCCESS, 0, 0, FALSE, 0, 6);
    RunRead(STATUS_SUCCESS, 0, 0, FALSE, 0, 12);
    RunRead(STATUS_SUCCESS, 1, 4, FALSE, 4, 1);
    RunRead(STATUS_SUCCESS, 1, 2, FALSE, 4, 6);
    RunRead(STATUS_END_OF_FILE, 0, 0, FALSE, 4, 12);
    RunRead(STATUS_VOLUME_DISMOUNTED, 0, 0, TRUE);
    RunRead(STATUS_VOLUME_DISMOUNTED, 0, 0, FALSE, 4, 1, ReadChange::DismountOnAcquire);
    RunRead(STATUS_FILE_LOCK_CONFLICT, 0, 0, FALSE, 4, 1, ReadChange::RangeLockOnAcquire);
    RunRead(STATUS_SUCCESS, 1, 4, FALSE, 4, 1, ReadChange::Stamp);
    RunRead(STATUS_SUCCESS, 1, 4, FALSE, 4, 1, ReadChange::StampByOtherReader);
    RunRead(STATUS_SUCCESS, 1, 4, FALSE, 4, 1, ReadChange::DismountBeforeStamp);
    RunRead(STATUS_SUCCESS, 1, 4, FALSE, 4, 1, ReadChange::DismountingBeforeStamp);
    RunDirectCompletion(STATUS_SUCCESS, 512, STATUS_SUCCESS);
    RunDirectCompletion(STATUS_SUCCESS, 256, STATUS_DATA_ERROR);
    RunDirectCompletion(STATUS_UNSUCCESSFUL, 256, STATUS_UNSUCCESSFUL);
    RunFailedDirectRead(ReadChange::DismountOnAcquire);
    RunFailedDirectRead(ReadChange::DismountBeforeMap);
    RunFailedDirectRead(ReadChange::DismountAfterPost);
    RunFailedDirectRead(ReadChange::SizeNotWritten);
    DurableStatus = STATUS_FILE_CORRUPT_ERROR;
    RunRead(STATUS_FILE_CORRUPT_ERROR, 0, 0);
    RunFailedDirectRead(ReadChange::None);
    return Failures ? 1 : 0;
}
