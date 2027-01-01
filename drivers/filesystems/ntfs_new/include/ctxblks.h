/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include <ntifs.h>

// attributes.h needs to be included before this one.
#pragma pack(push, 1)
#pragma pack(pop)

#define GetDisposition(x) ((x >> 24) & 0xFF)
#define GetCreateOptions(x) (x & 0xFFFFFF)

typedef struct NtfsVolume NtfsVolume;
typedef NtfsVolume* PNtfsVolume;

typedef struct NtfsFileRecord NtfsFileRecord;
typedef NtfsFileRecord* PNtfsFileRecord;

typedef struct NtfsDirectory NtfsDirectory;
typedef NtfsDirectory* PNtfsDirectory;

#define NTFS_STREAM_BUCKET_LOCKS 64

typedef struct _VolumeContextBlock
{
    PNtfsVolume DiskVolume;
    PDEVICE_OBJECT StorageDevice;
    PFILE_OBJECT StreamFileObject;
    ERESOURCE MetadataResource;
    EX_PUSH_LOCK MetadataGate;
    ULONGLONG MetadataMoveGeneration;
    EX_RUNDOWN_REF FileWrites;
    EX_RUNDOWN_REF PagingWrites;
    EX_RUNDOWN_REF ShutdownFlushes;
    FAST_MUTEX VolumeStateMutex;
    SHARE_ACCESS VolumeShareAccess;
    LONG OpenHandleCount;
    LONG VolumeHandleCount;
    LONG UnlockedVolumeHandleCount;
    PFILE_OBJECT VolumeLockOwner;
    PVPB DismountVpb;
    PFILE_OBJECT ShrinkOwner;
    ULONGLONG ShrinkVolumeSectors;
    BOOLEAN Dismounting;
    BOOLEAN Dismounted;
    BOOLEAN DeviceRemoved;
    BOOLEAN VolumeLockPending;
    /* Each stripe guards the hash buckets of its index modulo the stripe count and the streams in them */
    FAST_MUTEX StreamBucketMutex[NTFS_STREAM_BUCKET_LOCKS];
    NPAGED_LOOKASIDE_LIST StreamLookaside;
    LIST_ENTRY StreamHash[256];
    LIST_ENTRY LinkHash[256];
    /* Open links change under the exclusive metadata lock, or under the shared one while this is held */
    FAST_MUTEX OpenLinkMutex;
    LIST_ENTRY IdOpens;
    struct
    {
        LIST_ENTRY Active;
        ULONGLONG Reference;
        ULONGLONG Parent;
    } OpenParents[256];
    PNOTIFY_SYNC NotifySync;
    LIST_ENTRY NotifyList;
    FAST_MUTEX UsnMutex;
    struct _NTFS_USN_JOURNAL* UsnJournal;
    ULONGLONG UsnLastJournalId;
    IO_CSQ UsnWaitQueue;
    KSPIN_LOCK UsnWaitLock;
    LIST_ENTRY UsnWaiters;
    TUNNEL Tunnel;
    ULONG BytesPerSector;

    /* Paths already known not to exist, most recently used first. */
    FAST_MUTEX MissingNameMutex;
    LIST_ENTRY MissingNameList;
    LIST_ENTRY MissingNameHash[256];
    LIST_ENTRY MissingNameLeafHash[256];
    ULONG MissingNameCount;

    /* Parsed file records kept past their last handle, most recent first. */
    FAST_MUTEX RecordCacheMutex;
    LIST_ENTRY RecordCacheList;
    LIST_ENTRY RecordCacheHash[256];
    LIST_ENTRY RecordIdentityHash[256];
    ULONG RecordCacheCount;

    /* One stable parent record for repeated leaf lookups in a directory. */
    PNtfsFileRecord CachedLookupParent;
    LONG CachedLookupParentGeneration;
    USHORT CachedLookupParentPathLength;
    WCHAR CachedLookupParentPath[128];

    /*
     * One loaded directory tree kept for reuse. Building the in-memory
     * B-tree is nearly the whole cost of listing a directory, and the tree
     * only goes stale when something in the volume changes; the generation
     * number says when.
     */
    FAST_MUTEX DirCacheMutex;
    PNtfsDirectory CachedDir;
    LONG CachedDirGeneration;
    USHORT CachedDirPathLength;
    BOOLEAN CachedDirBusy;
    WCHAR CachedDirPath[128];
    LONG DirGeneration;

    /* Context blocks kept with their resources still initialized. */
    SLIST_HEADER IdleFcbList;

    FAST_MUTEX TxfMutex;
    LIST_ENTRY TxfTransactions;
    LONG TxfActiveCount;
    ULONG TxfNextId;
    EX_PUSH_LOCK TxfStagingLock;
    BOOLEAN TxfStagingReady;
    UNICODE_STRING TxfDeviceName;
    LONG TxfRecoveryPending;
    PETHREAD TxfRecoveryThread;
} VolumeContextBlock, *PVolumeContextBlock;

#define NTFS_MAX_MISSING_NAMES 256
#define NTFS_MISSING_NAME_BUCKETS RTL_NUMBER_OF_FIELD(VolumeContextBlock, MissingNameHash)
#define NTFS_MAX_CACHED_RECORDS 512
#define NTFS_RECORD_CACHE_BUCKETS RTL_NUMBER_OF_FIELD(VolumeContextBlock, RecordCacheHash)
#define NTFS_STREAM_HASH_BUCKETS RTL_NUMBER_OF_FIELD(VolumeContextBlock, StreamHash)
#define NTFS_LINK_HASH_BUCKETS RTL_NUMBER_OF_FIELD(VolumeContextBlock, LinkHash)
#define NTFS_MAX_IDLE_FCBS 64
#define NTFS_INLINE_FILE_NAME_CHARS 128

/* Everything from FileRec onwards describes one open and is reset on reuse;
 * the header, resources and mutex above it stay initialized. */
#define NTFS_FCB_PER_OPEN_OFFSET FIELD_OFFSET(FileContextBlock, FileRec)

typedef struct _NtfsCachedRecord
{
    LIST_ENTRY Link;
    LIST_ENTRY HashLink;
    LIST_ENTRY IdentityLink;
    ULONGLONG FileReference;
    ULONG Hash;
    USHORT Length;
    LONG InUse;
    BOOLEAN Evicted;
    PNtfsFileRecord Record;
    WCHAR Name[1];
} NtfsCachedRecord, *PNtfsCachedRecord;

typedef struct _NtfsMissingName
{
    LIST_ENTRY Link;
    LIST_ENTRY HashLink;
    LIST_ENTRY LeafLink;
    ULONG Hash;
    ULONG LeafHash;
    USHORT Length;
    USHORT LeafStart;
    WCHAR Name[1];
} NtfsMissingName, *PNtfsMissingName;

/* Case-insensitive, matching the default NTFS name comparison. */
FORCEINLINE
ULONG
NtfsHashName(_In_reads_(Length) PCWSTR Name, _In_ USHORT Length)
{
    ULONG Hash = 2166136261u;
    USHORT Index;

    for (Index = 0; Index < Length; Index++)
    {
        Hash ^= (ULONG)RtlUpcaseUnicodeChar(Name[Index]);
        Hash *= 16777619u;
    }
    return Hash;
}

BOOLEAN
NtfsIsNameKnownMissing(_In_ PVolumeContextBlock VolCB,
                       _In_reads_(Length) PCWSTR Name,
                       _In_ USHORT Length);

VOID
NtfsRecordNameMissing(_In_ PVolumeContextBlock VolCB,
                      _In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length);

VOID
NtfsForgetMissingName(_In_ PVolumeContextBlock VolCB,
                      _In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length);

VOID
NtfsForgetAllMissingNames(_In_ PVolumeContextBlock VolCB);

NTSTATUS
NtfsUpdateUseTracking(_In_ PVolumeContextBlock VolCB);

NTSTATUS
NtfsSettleVolume(_In_ PVolumeContextBlock VolCB);

NTSTATUS
NtfsFlushVolume(_In_ PVolumeContextBlock VolCB,
                _In_ BOOLEAN Purge);

VOID
NtfsReleaseDismountedVolume(_In_ PDEVICE_OBJECT VolumeDeviceObject);

NTSTATUS
NtfsLockOrUnlockVolume(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                       _In_ PIO_STACK_LOCATION IrpSp,
                       _In_ BOOLEAN Lock);

PNtfsCachedRecord
NtfsAcquireCachedRecord(_In_ PVolumeContextBlock VolCB,
                        _In_reads_(Length) PCWSTR Name,
                        _In_ USHORT Length);

PNtfsCachedRecord
NtfsCacheRecord(_In_ PVolumeContextBlock VolCB,
                _In_reads_(Length) PCWSTR Name,
                _In_ USHORT Length,
                _In_ PNtfsFileRecord Record);

VOID
NtfsReleaseCachedRecord(_In_ PVolumeContextBlock VolCB,
                        _In_ PNtfsCachedRecord Entry);

VOID
NtfsEvictCachedRecord(_In_ PVolumeContextBlock VolCB,
                      _In_reads_(Length) PCWSTR Name,
                      _In_ USHORT Length,
                      _In_ BOOLEAN RecordAlreadyFreed);

VOID
NtfsEvictAllCachedRecords(_In_ PVolumeContextBlock VolCB);

PWCHAR
NtfsCopyCachedRecordName(_In_ PVolumeContextBlock VolCB,
                         _In_ ULONGLONG FileReference,
                         _Out_ PUSHORT Length);

VOID
NtfsEvictCachedRecordsOfFile(_In_ PVolumeContextBlock VolCB,
                             _In_ ULONGLONG FileReference);

typedef struct _NTFS_NATIVE_SCB
{
    UCHAR Unused0[sizeof(PVOID) == 8 ? 0x1e0 : 0x148];
    LIST_ENTRY CcbList;
    UCHAR Unused1[(sizeof(PVOID) == 8 ? 0x280 : 0x1b0) -
                  (sizeof(PVOID) == 8 ? 0x1e0 : 0x148) - sizeof(LIST_ENTRY)];
    LIST_ENTRY ChildLcbList;
    UCHAR Unused2[(sizeof(PVOID) == 8 ? 0x308 : 0x1fc) -
                  (sizeof(PVOID) == 8 ? 0x280 : 0x1b0) - sizeof(LIST_ENTRY)];
} NTFS_NATIVE_SCB, *PNTFS_NATIVE_SCB;

typedef struct _NTFS_NATIVE_LCB
{
    UCHAR Unused0[8];
    LIST_ENTRY ParentEntry;
    PNTFS_NATIVE_SCB ParentScb;
    UCHAR Unused1[(sizeof(PVOID) == 8 ? 0x48 : 0x30) -
                  8 - sizeof(LIST_ENTRY) - sizeof(PVOID)];
    UNICODE_STRING FileName;
    UCHAR Unused2[(sizeof(PVOID) == 8 ? 0x78 : 0x48) -
                  (sizeof(PVOID) == 8 ? 0x48 : 0x30) - sizeof(UNICODE_STRING)];
    LIST_ENTRY CcbList;
    UCHAR Unused3[(sizeof(PVOID) == 8 ? 0xbc : 0x84) -
                  (sizeof(PVOID) == 8 ? 0x78 : 0x48) - sizeof(LIST_ENTRY)];
    ULONG CleanupCount;
    UCHAR Unused4[(sizeof(PVOID) == 8 ? 0xd8 : 0xa0) -
                  (sizeof(PVOID) == 8 ? 0xbc : 0x84) - sizeof(ULONG)];
} NTFS_NATIVE_LCB, *PNTFS_NATIVE_LCB;

typedef struct _NTFS_NATIVE_CCB
{
    UCHAR Unused0[sizeof(PVOID) == 8 ? 0x10 : 0x0c];
    UNICODE_STRING FileName;
    UCHAR Unused1[8];
    LIST_ENTRY StreamEntry;
    LIST_ENTRY LcbEntry;
    PNTFS_NATIVE_LCB Lcb;
    UCHAR Unused2[(sizeof(PVOID) == 8 ? 0x70 : 0x48) -
                  (sizeof(PVOID) == 8 ? 0x48 : 0x2c) - sizeof(PVOID)];
    PFILE_OBJECT FileObject;
    UCHAR Unused3[(sizeof(PVOID) == 8 ? 0x88 : 0x58) -
                  (sizeof(PVOID) == 8 ? 0x70 : 0x48) - sizeof(PVOID)];
} NTFS_NATIVE_CCB, *PNTFS_NATIVE_CCB;

C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_SCB, CcbList) == (sizeof(PVOID) == 8 ? 0x1e0 : 0x148));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_SCB, ChildLcbList) == (sizeof(PVOID) == 8 ? 0x280 : 0x1b0));
C_ASSERT(sizeof(NTFS_NATIVE_SCB) == (sizeof(PVOID) == 8 ? 0x308 : 0x1fc));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_LCB, ParentEntry) == 8);
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_LCB, ParentScb) == (sizeof(PVOID) == 8 ? 0x18 : 0x10));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_LCB, FileName) == (sizeof(PVOID) == 8 ? 0x48 : 0x30));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_LCB, CcbList) == (sizeof(PVOID) == 8 ? 0x78 : 0x48));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_LCB, CleanupCount) == (sizeof(PVOID) == 8 ? 0xbc : 0x84));
C_ASSERT(sizeof(NTFS_NATIVE_LCB) == (sizeof(PVOID) == 8 ? 0xd8 : 0xa0));

typedef struct _NTFS_LCB_ENTRY
{
    NTFS_NATIVE_LCB Lcb;
    LIST_ENTRY HashEntry;
    struct _NTFS_OPEN_PARENT *OpenParent;
} NTFS_LCB_ENTRY, *PNTFS_LCB_ENTRY;

/* A link whose name was removed while handles stay open is in no parent or hash list. */
FORCEINLINE
BOOLEAN
NtfsIsLinkDetached(_In_ PNTFS_NATIVE_LCB Lcb)
{
    return IsListEmpty(&Lcb->ParentEntry);
}

FORCEINLINE
PLIST_ENTRY
NtfsLinkHashBucket(_In_ PVolumeContextBlock VolCB,
                   _In_ PNTFS_NATIVE_SCB ParentScb,
                   _In_ PCUNICODE_STRING Name)
{
    ULONG Hash = NtfsHashName(Name->Buffer, Name->Length / sizeof(WCHAR)) ^
                 (ULONG)((ULONG_PTR)ParentScb >> 4);

    return &VolCB->LinkHash[Hash & (NTFS_LINK_HASH_BUCKETS - 1)];
}
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_CCB, FileName) == (sizeof(PVOID) == 8 ? 0x10 : 0x0c));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_CCB, StreamEntry) == (sizeof(PVOID) == 8 ? 0x28 : 0x1c));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_CCB, LcbEntry) == (sizeof(PVOID) == 8 ? 0x38 : 0x24));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_CCB, Lcb) == (sizeof(PVOID) == 8 ? 0x48 : 0x2c));
C_ASSERT(FIELD_OFFSET(NTFS_NATIVE_CCB, FileObject) == (sizeof(PVOID) == 8 ? 0x70 : 0x48));
C_ASSERT(sizeof(NTFS_NATIVE_CCB) == (sizeof(PVOID) == 8 ? 0x88 : 0x58));

typedef struct _SCB
{
    /*
     * FsContext is the shared stream identity and is consumed directly as an
     * FSRTL common header by Mm, Cc and FsRtl.  Per-open state lives in the
     * FileContextBlock published through FsContext2.
     */
    FSRTL_ADVANCED_FCB_HEADER CommonFCBHeader;
    ERESOURCE MainResource;
    ERESOURCE PagingIoResource;
    FAST_MUTEX HeaderMutex;
    LIST_ENTRY HashEntry;
    ULONGLONG FileReference;
    AttributeType RequestedType;
    UNICODE_STRING RequestedStream;
    LONG ReferenceCount;
    FILE_LOCK FileLock;
    OPLOCK Oplock;
    SHARE_ACCESS ShareAccess;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    BOOLEAN SizePending;
    LONG BasicChanges;
    LONG TrimOnClose;
    BOOLEAN Deleted;
    BOOLEAN DeletePending;
    BOOLEAN FinalizingDelete;
    BOOLEAN Unlinked;
    BOOLEAN PagingFile;
    LONG UncleanCount;
    BOOLEAN DirectExtending;
    KEVENT DirectExtendDone;
    NTFS_NATIVE_SCB NativeScb;
} StreamContextBlock, *PStreamContextBlock;

FORCEINLINE
PLIST_ENTRY
NtfsStreamHashBucket(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG FileReference)
{
    return &VolCB->StreamHash[(ULONG)FileReference & (NTFS_STREAM_HASH_BUCKETS - 1)];
}

C_ASSERT((NTFS_STREAM_HASH_BUCKETS & (NTFS_STREAM_HASH_BUCKETS - 1)) == 0);
C_ASSERT((NTFS_STREAM_BUCKET_LOCKS & (NTFS_STREAM_BUCKET_LOCKS - 1)) == 0);
C_ASSERT(NTFS_STREAM_BUCKET_LOCKS <= NTFS_STREAM_HASH_BUCKETS);

FORCEINLINE
PFAST_MUTEX
NtfsStreamBucketLock(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG FileReference)
{
    return &VolCB->StreamBucketMutex[(ULONG)FileReference & (NTFS_STREAM_BUCKET_LOCKS - 1)];
}

FORCEINLINE
VOID
NtfsLockStreamBucket(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG FileReference)
{
    ExAcquireFastMutex(NtfsStreamBucketLock(VolCB, FileReference));
}

FORCEINLINE
VOID
NtfsUnlockStreamBucket(_In_ PVolumeContextBlock VolCB,
                       _In_ ULONGLONG FileReference)
{
    PFAST_MUTEX Lock = NtfsStreamBucketLock(VolCB, FileReference);

    ASSERT(Lock->Owner == KeGetCurrentThread());
    ExReleaseFastMutex(Lock);
}

/* Volume-wide walks take every stripe in index order */
FORCEINLINE
VOID
NtfsLockAllStreamBuckets(_In_ PVolumeContextBlock VolCB)
{
    ULONG Index;

    for (Index = 0; Index < NTFS_STREAM_BUCKET_LOCKS; Index++)
        ExAcquireFastMutex(&VolCB->StreamBucketMutex[Index]);
}

FORCEINLINE
VOID
NtfsUnlockAllStreamBuckets(_In_ PVolumeContextBlock VolCB)
{
    ULONG Index = NTFS_STREAM_BUCKET_LOCKS;

    while (Index-- != 0)
    {
        ASSERT(VolCB->StreamBucketMutex[Index].Owner == KeGetCurrentThread());
        ExReleaseFastMutex(&VolCB->StreamBucketMutex[Index]);
    }
}

typedef struct _FCB
{
    /*
     * FsContext is cast directly to PFSRTL_COMMON_FCB_HEADER by MM and FsRtl.
     * Keep the advanced header first and allocate its full layout.
     */
    FSRTL_ADVANCED_FCB_HEADER CommonFCBHeader;
    ERESOURCE MainResource;
    ERESOURCE PagingIoResource;
    FAST_MUTEX HeaderMutex;
    WCHAR InlineFileName[NTFS_INLINE_FILE_NAME_CHARS];

    PNtfsFileRecord FileRec;
    BOOLEAN IsVolumeOpen;
    BOOLEAN CleanupComplete;
    BOOLEAN ManageVolumeAccess;
    BOOLEAN RestoreAccess;
    BOOLEAN DismountedVolume;
    BOOLEAN VolumeUnlocked;
    ULONG CreateOptions;
    ACCESS_MASK DesiredAccess;
    ACCESS_MASK MaximumAccess;
    ULONG AutomaticTimestampMask;

    // Used for file name information;
    UNICODE_STRING FileName;

    // Used for Alternate Data Streams (ADS)
    AttributeType RequestedType;
    PWSTR RequestedStream;

    // Used for query directory requests
    PNtfsDirectory FileDir;

    // One-based index used to resume IRP_MJ_QUERY_EA enumeration.
    ULONG EaIndex;

    // Consider moving, multiple files can point to the same stream in NTFS.
    PStreamContextBlock StreamCB;

    /* Set through FileDispositionInformation or FILE_DELETE_ON_CLOSE;
     * the name is removed when the handle goes away. */
    BOOLEAN DeletePending;
    BOOLEAN PosixDelete;
    BOOLEAN WriteTimesStamped;
    LONG StampedBasicChanges;
    LONG ArchivePending;
    BOOLEAN ShareAccessSet;
    BOOLEAN PagingFileOpen;

    BOOLEAN RecordFlushArmed;
    ULONGLONG FlushedAllocation;

    /* Decided once at open: whether the first data read still owes a
     * last-access refresh. Checking the record on every read cost more
     * than the read. */
    BOOLEAN LastAccessStampPending;

    /* FileDir is on loan from the volume's directory cache. */
    BOOLEAN FileDirBorrowed;
    /* FileDir streams INDX entries and borrows FileRec for its lifetime. */
    BOOLEAN FileDirDirect;
    /* First QueryDirectory on this handle must start at the beginning. */
    BOOLEAN DirScanStarted;
    /* NTFS does not store dot entries; expose them before the real index. */
    UCHAR DirDotIndex;
    BOOLEAN DirRealScanStarted;
    BOOLEAN DirRecordCurrent;
    LONG DirRecordGeneration;
    /* DirGeneration at which this open resolved FileRec by its name. */
    LONG OpenGeneration;

    /* The search pattern belongs to the handle: it is supplied once and
     * every later query without a name reuses it. */
    UNICODE_STRING DirSearchPattern;
    BOOLEAN ReparseScanStarted;
    ULONG ReparseScanTag;
    ULONGLONG ReparseScanReference;

    UNICODE_STRING NotifyName;
    ULONG NotifyFilter;

    /* Non-NULL when FileRec is on loan from the volume's record cache. */
    struct _NtfsCachedRecord* CachedRecord;

    struct _NTFS_PAGING_FILE* PagingFile;

    struct _NTFS_TXF_TRANSACTION* Txf;
    UNICODE_STRING TxfLogicalName;
    ULONGLONG TxfReaderReference;
    PVOID TxfDeleteChange;
    ULONG TxfInjectIndex;
    BOOLEAN TxfPhysicalDone;

    /* Links this block into the volume's idle list while it is not in use. */
    DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) SLIST_ENTRY IdleLink;

    NTFS_NATIVE_CCB NativeCcb;

} FileContextBlock, *PFileContextBlock;

FORCEINLINE
PFileContextBlock
NtfsGetFileContext(_In_opt_ PFILE_OBJECT FileObject)
{
    if (!FileObject)
        return NULL;

    return (PFileContextBlock)(FileObject->FsContext2 ? FileObject->FsContext2 : FileObject->FsContext);
}

FORCEINLINE
NTSTATUS
NtfsVolumeHandleStatus(_In_ PVolumeContextBlock VolCB,
                       _In_ PFILE_OBJECT FileObject,
                       _In_ NTSTATUS LockedStatus,
                       _In_ BOOLEAN Modify)
{
    PFileContextBlock FileCB = NtfsGetFileContext(FileObject);
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(VolCB != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!NT_SUCCESS(LockedStatus));
    if (!FileCB)
        return STATUS_INVALID_PARAMETER;
    ExAcquireFastMutex(&VolCB->VolumeStateMutex);
    if (Modify && FileCB->CleanupComplete)
        Status = STATUS_FILE_CLOSED;
    else if (VolCB->Dismounted || FileCB->DismountedVolume || FileCB->VolumeUnlocked ||
             (Modify && VolCB->Dismounting))
        Status = STATUS_VOLUME_DISMOUNTED;
    else if (VolCB->VolumeLockOwner == FileObject && !VolCB->VolumeLockPending)
        Status = LockedStatus;
    ExReleaseFastMutex(&VolCB->VolumeStateMutex);
    return Status;
}

FORCEINLINE
NTSTATUS
NtfsIsVolumeMounted(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                    _In_ PIO_STACK_LOCATION IrpSp)
{
    PVolumeContextBlock VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;

    return NtfsVolumeHandleStatus(VolCB, IrpSp->FileObject, STATUS_VOLUME_DISMOUNTED, FALSE);
}

FORCEINLINE
NTSTATUS
NtfsVolumeChangeStatus(_In_ PVolumeContextBlock VolCB,
                       _In_ PFILE_OBJECT FileObject)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    return NtfsVolumeHandleStatus(VolCB, FileObject, STATUS_VOLUME_DISMOUNTED, TRUE);
}

FORCEINLINE
PFSRTL_ADVANCED_FCB_HEADER
NtfsGetCommonFcbHeader(_In_ PFileContextBlock FileCB)
{
    return FileCB->StreamCB ? &FileCB->StreamCB->CommonFCBHeader : &FileCB->CommonFCBHeader;
}

FORCEINLINE
PERESOURCE
NtfsGetMainResource(_In_ PFileContextBlock FileCB)
{
    return FileCB->StreamCB ? &FileCB->StreamCB->MainResource : &FileCB->MainResource;
}

FORCEINLINE
PERESOURCE
NtfsGetPagingIoResource(_In_ PFileContextBlock FileCB)
{
    return FileCB->StreamCB ? &FileCB->StreamCB->PagingIoResource : &FileCB->PagingIoResource;
}

NTSTATUS
NtfsCheckRecordAccess(
    _In_ PNtfsFileRecord File,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ACCESS_MASK PreviouslyGrantedAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PACCESS_MASK GrantedAccess,
    _Out_ PPRIVILEGE_SET* Privileges);

NTSTATUS
NtfsCheckCachedRecordAccess(
    _In_ PNtfsFileRecord File,
    _In_ PSECURITY_SUBJECT_CONTEXT SubjectContext,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ ACCESS_MASK PreviouslyGrantedAccess,
    _In_ KPROCESSOR_MODE AccessMode,
    _Out_ PACCESS_MASK GrantedAccess,
    _Out_ PPRIVILEGE_SET* Privileges);

NTSTATUS
NtfsReadRecordSecurityDescriptor(
    _In_ PNtfsFileRecord File,
    _Outptr_ PSECURITY_DESCRIPTOR *Descriptor);

NTSTATUS
NtfsSetInternalFileSecurity(_In_ PVolumeContextBlock VolCB,
                            _In_ HANDLE FileHandle,
                            _In_ SECURITY_INFORMATION SecurityInformation,
                            _In_ PSECURITY_DESCRIPTOR SecurityDescriptor);

BOOLEAN
NtfsSplitParentName(
    _In_ PUNICODE_STRING Name,
    _Out_ PUSHORT ParentLength,
    _Out_ PWCHAR* LeafName,
    _Out_ PUSHORT LeafLength);

NTSTATUS
NtfsForwardVolumeIo(_In_ PVolumeContextBlock VolCB,
                    _In_ PFileContextBlock FileCB,
                    _Inout_ PIRP Irp,
                    _In_ BOOLEAN Write);

BOOLEAN
NtfsPagingFileIo(_In_ PVolumeContextBlock VolCB,
                 _In_ PFileContextBlock FileCB,
                 _Inout_ PIRP Irp,
                 _In_ BOOLEAN Write,
                 _Out_ PNTSTATUS Status);

VOID
NtfsPagingFileRefresh(_In_ PVolumeContextBlock VolCB,
                      _Inout_ PFileContextBlock FileCB);

VOID
NtfsPagingFileClose(_Inout_ PFileContextBlock FileCB);

PStreamContextBlock
NtfsReferenceStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ AttributeType RequestedType,
    _In_opt_ PWSTR RequestedStream);

PVOID
NTAPI
NtfsAllocateStreamContext(
    _In_ POOL_TYPE PoolType,
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Tag);

VOID
NTAPI
NtfsFreeStreamContext(
    _In_ PVOID Buffer);

VOID
NtfsDereferenceStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock StreamCB);

NTSTATUS
NtfsReferenceNameParent(
    _In_ PVolumeContextBlock VolCB,
    _In_ PUNICODE_STRING Name,
    _Out_ PStreamContextBlock* ParentStream,
    _Out_ PUNICODE_STRING LeafName);

typedef struct _NTFS_TUNNEL_NAME
{
    ULONGLONG ParentReference;
    ULONGLONG CreationTime;
    UNICODE_STRING LongName;
    UNICODE_STRING ShortName;
    WCHAR ShortBuffer[13];
    BOOLEAN Valid;
} NTFS_TUNNEL_NAME, *PNTFS_TUNNEL_NAME;

VOID
NtfsCaptureTunnelName(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ PUNICODE_STRING Name,
    _Out_ PNTFS_TUNNEL_NAME Tunnel);

VOID
NtfsAddTunnelName(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNTFS_TUNNEL_NAME Tunnel);

BOOLEAN
NtfsFindTunnelName(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING LeafName,
    _In_ BOOLEAN IsDirectory,
    _Out_ PNTFS_TUNNEL_NAME Tunnel);

VOID
NtfsApplyTunnelTime(
    _In_ PNtfsFileRecord File,
    _In_ PNTFS_TUNNEL_NAME Tunnel);

NTSTATUS
NtfsFindOpenLink(_In_ PVolumeContextBlock VolCB,
                 _In_ PFileContextBlock FileCB,
                 _Out_ PNTFS_NATIVE_LCB* Link);

VOID
NtfsSetLinkDeletePending(_In_ PFileContextBlock FileCB,
                         _In_ BOOLEAN DeletePending);

VOID
NtfsCleanupFailedCreate(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_ PFILE_OBJECT FileObject);

VOID
NtfsFinalizePendingDelete(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_ PFILE_OBJECT FileObject,
                          _In_ BOOLEAN DeleteLink);

VOID
NtfsRemoveOpenLink(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB);

NTSTATUS
NtfsCheckDirectoryOpenChildren(_In_ PVolumeContextBlock VolCB,
                               _In_ ULONGLONG DirectoryReference);

VOID
NtfsCancelShrink(_In_ PVolumeContextBlock VolCB,
                 _In_ PFILE_OBJECT FileObject);

/*
 * Work out which volume offset backs a range of a stream, and transfer it.
 * The mapping needs the volume metadata lock; the transfer must not hold it,
 * so the two are separate calls. The caller keeps the file's own resource for
 * the whole request, which is what stops the mapping moving in between.
 */
#define NTFS_DIRECT_IO_RUNS 16

typedef struct _NTFS_DIRECT_IO_RUN
{
    ULONGLONG DiskOffset;
    ULONG Length;
} NTFS_DIRECT_IO_RUN, *PNTFS_DIRECT_IO_RUN;

/* A read that runs past the valid data length transfers only TransferLength bytes; the caller zeroes from ValidLength and reports DataLength */
typedef struct _NTFS_DIRECT_IO_MAP
{
    ULONG RunCount;
    ULONG TransferLength;
    ULONG ValidLength;
    ULONG DataLength;
    NTFS_DIRECT_IO_RUN Runs[NTFS_DIRECT_IO_RUNS];
} NTFS_DIRECT_IO_MAP, *PNTFS_DIRECT_IO_MAP;

NTSTATUS
NtfsMapDirectIo(_In_ PVolumeContextBlock VolCB,
                _In_ PFileContextBlock FileCB,
                _Inout_ PIRP Irp,
                _In_ ULONGLONG FileOffset,
                _In_ ULONG Length,
                _In_ LOCK_OPERATION Operation,
                _In_ BOOLEAN AllowPastValidData,
                _Out_ PNTFS_DIRECT_IO_MAP Map,
                _Out_ PBOOLEAN Handled);

NTSTATUS
NtfsSubmitDirectIo(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PIRP Irp,
                   _In_ UCHAR MajorFunction,
                   _In_ ULONGLONG DiskOffset,
                   _In_ ULONG Length);

NTSTATUS
NtfsFlushDirectIoMap(_In_ PVolumeContextBlock VolCB,
                     _In_ PNTFS_DIRECT_IO_MAP Map);

VOID
NtfsDropDirectIoMap(_In_ PVolumeContextBlock VolCB,
                    _In_ PNTFS_DIRECT_IO_MAP Map);

NTSTATUS
NtfsSubmitDirectIoMap(_In_ PVolumeContextBlock VolCB,
                      _Inout_ PIRP Irp,
                      _In_ UCHAR MajorFunction,
                      _In_ PNTFS_DIRECT_IO_MAP Map);

NTSTATUS
NtfsLockTransferBuffer(_Inout_ PIRP Irp,
                       _In_ ULONG Length,
                       _In_ LOCK_OPERATION Operation);

NTSTATUS
NtfsRefreshDirectoryRecord(_In_ PVolumeContextBlock VolCB,
                            _In_ PFileContextBlock FileCB);

VOID
NtfsReportNameChange(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG ParentReference,
                     _In_ PCUNICODE_STRING LeafName,
                     _In_ ULONG FilterMatch,
                     _In_ ULONG Action);

VOID
NtfsReportFileChange(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _In_ ULONG FilterMatch,
                     _In_ ULONG Action);

NTSTATUS
NtfsQueryLxMetadata(_In_ PFileContextBlock FileCB,
                    _Inout_ PFILE_STAT_LX_INFORMATION Stat);

FORCEINLINE
BOOLEAN
NtfsVolumeDismountStarted(_In_ PVolumeContextBlock VolCB)
{
    return ReadBooleanAcquire(&VolCB->Dismounting) || ReadBooleanAcquire(&VolCB->Dismounted);
}

/* A new handle and a volume lock each publish their own side with a full barrier before reading the other's. */
FORCEINLINE
NTSTATUS
NtfsQueryVolumeOpenState(_In_ PVolumeContextBlock VolCB)
{
    if (NtfsVolumeDismountStarted(VolCB))
        return STATUS_VOLUME_DISMOUNTED;
    if (ReadPointerAcquire((PVOID volatile *)&VolCB->VolumeLockOwner) != NULL)
        return STATUS_ACCESS_DENIED;
    return STATUS_SUCCESS;
}

FORCEINLINE
VOID
NtfsRemoveOpenHandle(_In_ PVolumeContextBlock VolCB)
{
    LONG Count = ReadAcquire(&VolCB->OpenHandleCount);
    LONG Previous;

    for (;;)
    {
        ASSERT(Count > 0);
        if (Count <= 0)
            return;
        Previous = InterlockedCompareExchange(&VolCB->OpenHandleCount, Count - 1, Count);
        if (Previous == Count)
            return;
        Count = Previous;
    }
}

FORCEINLINE
NTSTATUS
NtfsAddOpenHandle(_In_ PVolumeContextBlock VolCB)
{
    LONG Count = InterlockedIncrement(&VolCB->OpenHandleCount);
    NTSTATUS Status;

    ASSERT(Count > 0);
    Status = NtfsQueryVolumeOpenState(VolCB);
    if (!NT_SUCCESS(Status))
        NtfsRemoveOpenHandle(VolCB);
    return Status;
}

/* Handles is how many open handles the new owner itself accounts for */
FORCEINLINE
BOOLEAN
NtfsClaimVolumeLock(_In_ PVolumeContextBlock VolCB,
                    _In_ PFILE_OBJECT Owner,
                    _In_ LONG Handles)
{
    PVOID Previous;

    ASSERT(VolCB->VolumeStateMutex.Owner == KeGetCurrentThread());
    ASSERT(Owner != NULL);
    Previous = InterlockedCompareExchangePointer((PVOID volatile *)&VolCB->VolumeLockOwner, Owner, NULL);
    if (Previous != NULL)
        return FALSE;
    if (ReadAcquire(&VolCB->OpenHandleCount) == Handles)
        return TRUE;
    Previous = InterlockedExchangePointer((PVOID volatile *)&VolCB->VolumeLockOwner, NULL);
    ASSERT(Previous == Owner);
    return FALSE;
}

FORCEINLINE
VOID
NtfsDropVolumeLock(_In_ PVolumeContextBlock VolCB)
{
    PVOID Previous;

    ASSERT(VolCB->VolumeStateMutex.Owner == KeGetCurrentThread());
    VolCB->VolumeLockPending = FALSE;
    Previous = InterlockedExchangePointer((PVOID volatile *)&VolCB->VolumeLockOwner, NULL);

    ASSERT(Previous != NULL);
    UNREFERENCED_PARAMETER(Previous);
}

static inline
VOID
NtfsAcquireMetadata(_In_ PVolumeContextBlock VolCB)
{
    ASSERT(KeAreApcsDisabled());
    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource) ||
           !ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    if (!ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
        ExfAcquirePushLockExclusive(&VolCB->MetadataGate);
    ExAcquireResourceExclusiveLite(&VolCB->MetadataResource, TRUE);
}

static inline
VOID
NtfsReleaseMetadataShared(_In_ PVolumeContextBlock VolCB);

static inline
VOID
NtfsReleaseMetadata(_In_ PVolumeContextBlock VolCB)
{
    BOOLEAN Last;

    if (!ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
    {
        NtfsReleaseMetadataShared(VolCB);
        return;
    }

    Last = ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) == 1;
    ExReleaseResourceLite(&VolCB->MetadataResource);
    if (Last)
        ExfReleasePushLockExclusive(&VolCB->MetadataGate);
}

static inline
BOOLEAN
NtfsReadAheadMetadata(_In_ PVolumeContextBlock VolCB, _In_ ULONGLONG Offset, _In_ ULONG Length)
{
    NTFS_BLOCK_READ *Read;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    if (ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) != 1)
        return FALSE;
    Read = NtfsPrepareBlockReadKm(VolCB->StorageDevice, Offset, Length);
    if (!Read)
        return FALSE;

    NtfsReleaseMetadata(VolCB);
    NtfsFetchBlockKm(Read);
    NtfsAcquireMetadata(VolCB);
    return TRUE;
}

static inline
VOID
NtfsAcquireMetadataShared(_In_ PVolumeContextBlock VolCB)
{
    ASSERT(KeAreApcsDisabled());
    ASSERT(!ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    ExfAcquirePushLockShared(&VolCB->MetadataGate);
    ExAcquireResourceSharedLite(&VolCB->MetadataResource, TRUE);
}

static inline
VOID
NtfsReleaseMetadataShared(_In_ PVolumeContextBlock VolCB)
{
    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) == 1);
    ASSERT(!ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ExReleaseResourceLite(&VolCB->MetadataResource);
    ExfReleasePushLockShared(&VolCB->MetadataGate);
}

static inline
VOID
NtfsAcquireCreateMetadata(_In_ PVolumeContextBlock VolCB,
                          _In_ BOOLEAN Shared)
{
    if (Shared)
        NtfsAcquireMetadataShared(VolCB);
    else
        NtfsAcquireMetadata(VolCB);
}

static inline
VOID
NtfsUpgradeCreateMetadata(_In_ PVolumeContextBlock VolCB,
                          _Inout_ PBOOLEAN Shared)
{
    if (!*Shared)
        return;
    NtfsReleaseMetadataShared(VolCB);
    NtfsAcquireMetadata(VolCB);
    *Shared = FALSE;
}

static inline
BOOLEAN
NtfsAcquireMetadataSharedUnlessHeld(_In_ PVolumeContextBlock VolCB)
{
    if (ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource))
        return FALSE;
    NtfsAcquireMetadataShared(VolCB);
    return TRUE;
}

static inline
BOOLEAN
NtfsLockOpenLinks(_In_ PVolumeContextBlock VolCB)
{
    if (ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource))
        return FALSE;
    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource));
    ExAcquireFastMutex(&VolCB->OpenLinkMutex);
    return TRUE;
}

static inline
VOID
NtfsUnlockOpenLinks(_In_ PVolumeContextBlock VolCB,
                    _In_ BOOLEAN Locked)
{
    if (Locked)
        ExReleaseFastMutex(&VolCB->OpenLinkMutex);
}

typedef struct _NTFS_TXF_OPEN
{
    struct _NTFS_TXF_TRANSACTION* Txf;
    struct _NTFS_TXF_CHANGE* Change;
    struct _NTFS_TXF_TRANSACTION* ChangeOwner;
    UNICODE_STRING LogicalName;
    BOOLEAN Recorded;
    BOOLEAN Reader;
    BOOLEAN Staged;
    BOOLEAN Absent;
} NTFS_TXF_OPEN, *PNTFS_TXF_OPEN;

VOID
NtfsTxfInitializeVolume(_Inout_ PVolumeContextBlock VolCB);

BOOLEAN
NtfsTxfVolumeSupported(_In_ PVolumeContextBlock VolCB);

NTSTATUS
NtfsTxfPrepareCreate(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                     _In_ PIRP Irp,
                     _Inout_ PNTFS_TXF_OPEN Open);

NTSTATUS
NtfsTxfCheckOpen(_In_ PVolumeContextBlock VolCB,
                 _Inout_ PFileContextBlock FileCB,
                 _In_ PIO_STACK_LOCATION IrpSp,
                 _Inout_ PNTFS_TXF_OPEN Open);

NTSTATUS
NtfsTxfCheckOutsideOpen(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_ PIO_STACK_LOCATION IrpSp);

VOID
NtfsTxfReleaseOpen(_In_ PVolumeContextBlock VolCB,
                   _Inout_ PNTFS_TXF_OPEN Open,
                   _In_ BOOLEAN Opened);

NTSTATUS
NtfsCheckTransactedOpen(_In_ PVolumeContextBlock VolCB,
                        _In_ PIRP Irp,
                        _In_ PCUNICODE_STRING Name,
                        _In_ ULONGLONG FileReference,
                        _Out_ PACCESS_MASK Access,
                        _Out_ PBOOLEAN StreamExisted);

NTSTATUS
NtfsCheckTransactedCreate(_In_ PVolumeContextBlock VolCB,
                          _In_ PIRP Irp,
                          _In_ PUNICODE_STRING Name);

VOID
NtfsTxfReleaseFileContext(_In_ PVolumeContextBlock VolCB,
                          _Inout_ PFileContextBlock FileCB);

VOID
NtfsTxfCleanup(_In_ PVolumeContextBlock VolCB,
               _Inout_ PFileContextBlock FileCB);

NTSTATUS
NtfsTxfSetDisposition(_In_ PVolumeContextBlock VolCB,
                      _Inout_ PFileContextBlock FileCB,
                      _In_ ULONG Flags,
                      _Out_ PBOOLEAN Handled);

NTSTATUS
NtfsTxfResolveParent(_In_ PFileContextBlock FileCB,
                     _Out_ PUNICODE_STRING Physical);

NTSTATUS
NtfsTxfRename(_In_ PVolumeContextBlock VolCB,
              _Inout_ PFileContextBlock FileCB,
              _In_opt_ PFileContextBlock TargetFileCB,
              _In_ PUNICODE_STRING ParentName,
              _In_ PCUNICODE_STRING LeafName,
              _In_ ULONG RenameFlags,
              _In_ KPROCESSOR_MODE AccessMode,
              _In_ BOOLEAN Link);

NTSTATUS
NtfsCheckReplacedName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _In_ PUNICODE_STRING ParentName,
                      _In_ PCUNICODE_STRING ReplacedName,
                      _In_ ULONG RenameFlags,
                      _In_ BOOLEAN Link,
                      _In_ KPROCESSOR_MODE AccessMode);

NTSTATUS
NtfsTxfCheckNewName(_In_ PVolumeContextBlock VolCB,
                    _In_ PCUNICODE_STRING NewName);

PCUNICODE_STRING
NtfsTxfDisplayName(_In_ PFileContextBlock FileCB);

NTSTATUS
NtfsTxfNormalizedName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB,
                      _Out_writes_(Capacity) PWCHAR Path,
                      _In_ ULONG Capacity,
                      _Out_ PULONG PathLength);

BOOLEAN
NtfsTxfKeepDirectoryEntry(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_reads_(NameLength) PCWSTR Name,
                          _In_ USHORT NameLength);

NTSTATUS
NtfsTxfNextDirectoryEntry(_In_ PVolumeContextBlock VolCB,
                          _Inout_ PFileContextBlock FileCB,
                          _In_opt_ PUNICODE_STRING FileNameFilter,
                          _In_ FILE_INFORMATION_CLASS InformationClass,
                          _Out_writes_bytes_(*Length) PVOID Buffer,
                          _Inout_ PULONG Length,
                          _Out_ PULONG EntrySize);

/* A cached write may use up the allocation of a stream. Each write to a compressed one needs new clusters, so what is
 * reserved behind its end is not for the cache. */
FORCEINLINE
LONGLONG
NtfsGetCachedAllocation(_In_ PAttribute Attribute)
{
    ASSERT(Attribute->IsNonResident);
    return (LONGLONG)((Attribute->Flags & ATTR_COMPRESSION_MASK) ? Attribute->NonResident.DataSize
                                                                 : NtfsAttributeGetPhysicalAllocationSize(Attribute));
}
