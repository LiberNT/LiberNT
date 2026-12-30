/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     POSIX deletion must defer destructive teardown only while live sections use the backing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

typedef int NTSTATUS;
typedef unsigned char BOOLEAN;
typedef unsigned long ULONG;
typedef long LONG;
typedef unsigned short USHORT;
typedef unsigned long long ULONGLONG;
typedef unsigned short WCHAR;
typedef WCHAR *PWCHAR;
typedef void VOID;
typedef size_t SIZE_T;

#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING ((NTSTATUS)0x00000103L)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034L)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106L)
#define STATUS_VOLUME_DISMOUNTED ((NTSTATUS)0xC000026EL)
#define PagedPool 0
#define TAG_NTFS 0x23534E54u
#define FR_IS_DIRECTORY 2u
#define TypeData 0x80u
#define TypeIndexAllocation 0x81u
#define FILE_NOTIFY_CHANGE_DIR_NAME 2u
#define FILE_NOTIFY_CHANGE_FILE_NAME 1u
#define FILE_ACTION_REMOVED 2u
#define USN_REASON_STREAM_CHANGE 0x8000u
#define MAXUSHORT 0xffffu
#define UNICODE_NULL 0
#define NTAPI
#define _In_
#define _Inout_
#define _Out_
#define _In_opt_
#define _Out_opt_
#define _In_reads_(Size)

typedef struct ListEntryShim
{
    struct ListEntryShim *Flink;
    struct ListEntryShim *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

#define CONTAINING_RECORD(Address, Type, Field) ((Type *)((char *)(Address) - offsetof(Type, Field)))

typedef struct ResourceShim { int Unused; } ResourceShim;
typedef struct SectionObjectPointersShim
{
    void *DataSectionObject;
    void *SharedCacheMap;
    void *ImageSectionObject;
} SECTION_OBJECT_POINTERS, *PSECTION_OBJECT_POINTERS;
typedef union LargeIntegerShim
{
    struct
    {
        ULONG LowPart;
        LONG HighPart;
    };
    long long QuadPart;
} LARGE_INTEGER;

typedef struct StreamContextBlockShim
{
    LIST_ENTRY HashEntry;
    BOOLEAN Deleted;
    BOOLEAN Unlinked;
    BOOLEAN DeletePending;
    BOOLEAN FinalizingDelete;
    BOOLEAN SizePending;
    int ReferenceCount;
    ResourceShim MainResource;
    ResourceShim PagingIoResource;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    ULONGLONG FileReference;
    struct
    {
        LIST_ENTRY CcbList;
    } NativeScb;
} StreamContextBlockShim, StreamContextBlock, *PStreamContextBlock;

typedef struct NtfsNativeLcbShim { int Unused; } NTFS_NATIVE_LCB, *PNTFS_NATIVE_LCB;
typedef struct FILE_OBJECT FILE_OBJECT, *PFILE_OBJECT;

typedef struct NTFS_NATIVE_CCB
{
    LIST_ENTRY StreamEntry;
    PFILE_OBJECT FileObject;
    PNTFS_NATIVE_LCB Lcb;
} NTFS_NATIVE_CCB, *PNTFS_NATIVE_CCB;

typedef struct UnicodeStringShim
{
    PWCHAR Buffer;
    USHORT Length;
    USHORT MaximumLength;
} UNICODE_STRING, *PUNICODE_STRING;

typedef struct FileRecordHeaderShim
{
    ULONG Flags;
    USHORT SequenceNumber;
} FileRecordHeaderShim;

typedef struct NtfsFileRecordShim
{
    FileRecordHeaderShim Header;
    ULONGLONG Reference;
    ULONGLONG Number;
    ULONG LinkCount;
} NtfsFileRecordShim, *PNtfsFileRecord;

typedef struct FileContextBlockShim
{
    PNtfsFileRecord FileRec;
    PStreamContextBlock StreamCB;
    ULONG RequestedType;
    PWCHAR RequestedStream;
    UNICODE_STRING FileName;
    NTFS_NATIVE_CCB NativeCcb;
    BOOLEAN PosixDelete;
    BOOLEAN DeletePending;
    LONG OpenGeneration;
    ResourceShim MainResource;
} FileContextBlockShim, FileContextBlock, *PFileContextBlock;

typedef struct VolumeContextBlockShim
{
    ResourceShim MetadataResource;
    BOOLEAN Dismounted;
    LONG DirGeneration;
    void *DiskVolume;
} VolumeContextBlockShim, *PVolumeContextBlock;

struct FILE_OBJECT
{
    PSECTION_OBJECT_POINTERS SectionObjectPointer;
    void *PrivateCacheMap;
    BOOLEAN DeletePending;
};

typedef struct NTFS_TUNNEL_NAME { int Unused; } NTFS_TUNNEL_NAME, *PNTFS_TUNNEL_NAME;

static BOOLEAN MockCanTruncate = TRUE;
static ULONG TruncateProbeCalls;
static ULONG UnlinkCalls;
static ULONG PurgeCalls;
static ULONG DeleteFileCalls;
static ULONG DeleteUnlinkedCalls;
static ULONG StreamDereferenceCalls;
static ULONG FreeWithTagCalls;
static NTSTATUS MockPrepareStatus = STATUS_SUCCESS;
static PStreamContextBlock MockPrepareStreams[2];
static SIZE_T MockPrepareStreamCount;
static PStreamContextBlock MockBaseStream;
static PVolumeContextBlock MockVolCB;
static PFileContextBlock MockFileCB;
static PFILE_OBJECT MockFileObject;
static BOOLEAN MockRecurseInProbe;
static ULONG RecursiveFinalizeCalls;
static ULONG StreamBucketLockCount;
static ULONG UnlockedUnlinkedReads;
static void *MockMft = (void *)1;

VOID NtfsFinalizePendingDelete(PVolumeContextBlock VolCB,
                               PFileContextBlock FileCB,
                               PFILE_OBJECT FileObject,
                               BOOLEAN DeleteLink);

static int Failures;

#define ASSERT(Condition) ((VOID)((Condition) || (AssertFailure(#Condition, __LINE__), 0)))

static int AssertFailure(const char *Condition, int Line)
{
    fprintf(stderr, "FAIL: assertion %s at line %d\n", Condition, Line);
    ++Failures;
    return 0;
}

static VOID InitializeListHead(PLIST_ENTRY Entry)
{
    Entry->Flink = Entry;
    Entry->Blink = Entry;
}

static VOID KeEnterCriticalRegion(VOID)
{
}

static VOID KeLeaveCriticalRegion(VOID)
{
}

static VOID NtfsAcquireMetadata(PVolumeContextBlock VolCB)
{
    (void)VolCB;
}

static VOID NtfsReleaseMetadata(PVolumeContextBlock VolCB)
{
    (void)VolCB;
}

static BOOLEAN ReadBooleanAcquire(BOOLEAN const volatile *Source)
{
    if (StreamBucketLockCount == 0 &&
        (Source == &MockBaseStream->Unlinked || Source == &MockPrepareStreams[1]->Unlinked))
        UnlockedUnlinkedReads++;
    return *Source;
}

static BOOLEAN ExIsResourceAcquiredExclusiveLite(ResourceShim *Resource)
{
    (void)Resource;
    return TRUE;
}

static VOID ExAcquireResourceExclusiveLite(ResourceShim *Resource, BOOLEAN Wait)
{
    (void)Resource;
    (void)Wait;
}

static VOID ExReleaseResourceLite(ResourceShim *Resource)
{
    (void)Resource;
}

static void *ExAllocatePoolWithTag(int PoolType, SIZE_T Size, ULONG Tag)
{
    (void)PoolType;
    (void)Tag;
    return malloc(Size);
}

static VOID ExFreePoolWithTag(void *Pointer, ULONG Tag)
{
    (void)Tag;
    FreeWithTagCalls++;
    free(Pointer);
}

static LONG InterlockedIncrement(LONG volatile *Value)
{
    return ++*Value;
}

static VOID RtlCopyMemory(void *Destination, const void *Source, SIZE_T Length)
{
    memcpy(Destination, Source, Length);
}

#define DPRINT1(...) ((void)0)

static FileRecordHeaderShim *NtfsFileRecordGetHeader(PNtfsFileRecord Record)
{
    return &Record->Header;
}

static PStreamContextBlock NtfsReferenceStreamContext(PVolumeContextBlock VolCB,
                                                       PNtfsFileRecord Record,
                                                       ULONG Type,
                                                       const void *StreamName)
{
    (void)VolCB;
    (void)Record;
    (void)Type;
    (void)StreamName;
    MockBaseStream->ReferenceCount++;
    return MockBaseStream;
}

static VOID NtfsDereferenceStreamContext(PVolumeContextBlock VolCB, PStreamContextBlock Stream)
{
    (void)VolCB;
    StreamDereferenceCalls++;
    Stream->ReferenceCount--;
}

static ResourceShim *NtfsGetMainResource(PFileContextBlock FileCB)
{
    return &FileCB->MainResource;
}

static NTSTATUS NtfsPersistPendingSize(PVolumeContextBlock VolCB, PFileContextBlock FileCB, BOOLEAN LastHandle)
{
    (void)VolCB;
    (void)FileCB;
    (void)LastHandle;
    return STATUS_SUCCESS;
}

static ULONGLONG NtfsFileRecordGetReference(PNtfsFileRecord Record)
{
    return Record->Reference;
}

static ULONGLONG NtfsFileRecordGetNumber(PNtfsFileRecord Record)
{
    return Record->Number;
}

static ULONG NtfsFileRecordGetLinkCount(PNtfsFileRecord Record)
{
    return Record->LinkCount;
}

static void *NtfsVolumeGetMft(void *DiskVolume)
{
    (void)DiskVolume;
    return MockMft;
}

static NTSTATUS NtfsMasterFileTableGetFileRecordFromQueryEx(void *Mft,
                                                            PWCHAR Path,
                                                            ULONG PathLength,
                                                            BOOLEAN Exact,
                                                            ULONG *RemainingLength,
                                                            PNtfsFileRecord *Record)
{
    (void)Mft;
    (void)Path;
    (void)PathLength;
    (void)Exact;
    (void)RemainingLength;
    (void)Record;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static BOOLEAN MmCanFileBeTruncated(PSECTION_OBJECT_POINTERS SectionObjectPointers, void *NewSize)
{
    (void)SectionObjectPointers;
    (void)NewSize;
    TruncateProbeCalls++;
    if (MockRecurseInProbe && RecursiveFinalizeCalls == 0)
    {
        RecursiveFinalizeCalls++;
        NtfsFinalizePendingDelete(MockVolCB, MockFileCB, MockFileObject, FALSE);
    }
    return MockCanTruncate;
}

static NTSTATUS NtfsPrepareFileDeletion(PVolumeContextBlock VolCB,
                                        PStreamContextBlock FileStream,
                                        BOOLEAN WholeFile,
                                        PStreamContextBlock **DeleteStreams,
                                        SIZE_T *DeleteStreamCount)
{
    SIZE_T Index;

    (void)VolCB;
    (void)FileStream;
    (void)WholeFile;
    *DeleteStreams = NULL;
    *DeleteStreamCount = 0;
    if (MockPrepareStatus != STATUS_SUCCESS)
        return MockPrepareStatus;
    *DeleteStreams = ExAllocatePoolWithTag(PagedPool, MockPrepareStreamCount * sizeof(**DeleteStreams), TAG_NTFS);
    if (*DeleteStreams == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    for (Index = 0; Index < MockPrepareStreamCount; Index++)
    {
        MockPrepareStreams[Index]->DeletePending = TRUE;
        MockPrepareStreams[Index]->ReferenceCount++;
        (*DeleteStreams)[Index] = MockPrepareStreams[Index];
    }
    *DeleteStreamCount = MockPrepareStreamCount;
    return STATUS_SUCCESS;
}

static VOID NtfsUnlinkOpenFile(PVolumeContextBlock VolCB,
                               PFileContextBlock FileCB,
                               PStreamContextBlock BaseStream,
                               PWCHAR DeletePath,
                               ULONG DeletePathLength,
                               BOOLEAN IsDirectory)
{
    (void)VolCB;
    (void)FileCB;
    (void)DeletePath;
    (void)DeletePathLength;
    (void)IsDirectory;
    UnlinkCalls++;
    BaseStream->Unlinked = TRUE;
}

static BOOLEAN CcUninitializeCacheMap(PFILE_OBJECT FileObject, void *TruncateSize, void *UninitializeEvent)
{
    (void)FileObject;
    (void)TruncateSize;
    (void)UninitializeEvent;
    return TRUE;
}

static BOOLEAN CcPurgeCacheSection(PSECTION_OBJECT_POINTERS SectionObjectPointers,
                                   void *FileOffset,
                                   ULONG Length,
                                   ULONG Flags)
{
    (void)SectionObjectPointers;
    (void)FileOffset;
    (void)Length;
    (void)Flags;
    PurgeCalls++;
    return TRUE;
}

static NTSTATUS NtfsMasterFileTableGetPathFromFileReference(void *Mft,
                                                            ULONGLONG FileReference,
                                                            PWCHAR Path,
                                                            ULONG Capacity,
                                                            ULONG *Length)
{
    (void)Mft;
    (void)FileReference;
    (void)Path;
    (void)Capacity;
    (void)Length;
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static NTSTATUS NtfsRefreshDirectoryRecord(PVolumeContextBlock VolCB, PFileContextBlock FileCB)
{
    (void)VolCB;
    (void)FileCB;
    return STATUS_SUCCESS;
}

static NTSTATUS NtfsFileRecordDeleteNamedDataStream(PNtfsFileRecord Record, PWCHAR StreamName)
{
    (void)Record;
    (void)StreamName;
    return STATUS_SUCCESS;
}

static VOID NtfsUsnPostChange(PVolumeContextBlock VolCB, PFileContextBlock FileCB, ULONG Reason, void *Data)
{
    (void)VolCB;
    (void)FileCB;
    (void)Reason;
    (void)Data;
}

static NTSTATUS NtfsMasterFileTableDeleteUnlinkedFile(void *Mft,
                                                      ULONGLONG FileReference,
                                                      BOOLEAN *RecordDeleted)
{
    (void)Mft;
    (void)FileReference;
    DeleteUnlinkedCalls++;
    *RecordDeleted = TRUE;
    return STATUS_SUCCESS;
}

static VOID NtfsCaptureTunnelName(PVolumeContextBlock VolCB,
                                  PNtfsFileRecord Record,
                                  UNICODE_STRING *Name,
                                  NTFS_TUNNEL_NAME *Tunnel)
{
    (void)VolCB;
    (void)Record;
    (void)Name;
    (void)Tunnel;
}

static NTSTATUS NtfsMasterFileTableDeleteFileEx(void *Mft,
                                                PWCHAR Path,
                                                ULONG PathLength,
                                                BOOLEAN IsDirectory,
                                                PNtfsFileRecord Record,
                                                BOOLEAN LastLink,
                                                BOOLEAN *RecordDeleted)
{
    (void)Mft;
    (void)Path;
    (void)PathLength;
    (void)IsDirectory;
    (void)Record;
    (void)LastLink;
    DeleteFileCalls++;
    *RecordDeleted = TRUE;
    return STATUS_SUCCESS;
}

static VOID NtfsAddTunnelName(PVolumeContextBlock VolCB, NTFS_TUNNEL_NAME *Tunnel)
{
    (void)VolCB;
    (void)Tunnel;
}

static VOID NtfsEvictCachedRecord(PVolumeContextBlock VolCB, PWCHAR Path, USHORT Length, BOOLEAN RecordDeleted)
{
    (void)VolCB;
    (void)Path;
    (void)Length;
    (void)RecordDeleted;
}

static VOID NtfsEvictCachedRecordsOfFile(PVolumeContextBlock VolCB, ULONGLONG FileReference)
{
    (void)VolCB;
    (void)FileReference;
}

static VOID NtfsRecordNameMissing(PVolumeContextBlock VolCB, PWCHAR Path, USHORT Length)
{
    (void)VolCB;
    (void)Path;
    (void)Length;
}

static VOID NtfsDetachDeletedLink(PNTFS_NATIVE_LCB Lcb)
{
    (void)Lcb;
}

static VOID NtfsUsnNoteDelete(PVolumeContextBlock VolCB, ULONGLONG FileReference, BOOLEAN LastLink)
{
    (void)VolCB;
    (void)FileReference;
    (void)LastLink;
}

static VOID NtfsReportFileChange(PVolumeContextBlock VolCB,
                                 PFileContextBlock FileCB,
                                 ULONG Filter,
                                 ULONG Action)
{
    (void)VolCB;
    (void)FileCB;
    (void)Filter;
    (void)Action;
}

static BOOLEAN NtfsIsLinkDetached(PNTFS_NATIVE_LCB Lcb)
{
    (void)Lcb;
    return FALSE;
}

static VOID NtfsSetLinkDeletePending(PFileContextBlock FileCB, BOOLEAN DeletePending)
{
    FileCB->DeletePending = DeletePending;
}

static VOID NtfsFileRecordDestroy(PNtfsFileRecord Record)
{
    (void)Record;
}

static PLIST_ENTRY NtfsStreamHashBucket(PVolumeContextBlock VolCB, ULONGLONG FileReference)
{
    static LIST_ENTRY Bucket;
    static BOOLEAN Initialized;

    (void)VolCB;
    (void)FileReference;
    if (!Initialized)
    {
        InitializeListHead(&Bucket);
        Initialized = TRUE;
    }
    return &Bucket;
}

static VOID NtfsLockStreamBucket(PVolumeContextBlock VolCB, ULONGLONG FileReference)
{
    (void)VolCB;
    (void)FileReference;
    StreamBucketLockCount++;
}

static VOID NtfsUnlockStreamBucket(PVolumeContextBlock VolCB, ULONGLONG FileReference)
{
    (void)VolCB;
    (void)FileReference;
    if (StreamBucketLockCount != 0)
        StreamBucketLockCount--;
}

#include "finalizer_extracted.inc"

static VOID ExpectTrue(const char *Name, BOOLEAN Condition)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Name);
        ++Failures;
    }
}

typedef struct DeleteFixture
{
    VolumeContextBlockShim VolCB;
    FileContextBlockShim FileCB;
    FILE_OBJECT FileObject;
    NtfsFileRecordShim Record;
    StreamContextBlockShim Stream;
    StreamContextBlockShim Ads;
    WCHAR Name[2];
} DeleteFixture;

static VOID InitializeListHeadInline(PLIST_ENTRY Entry)
{
    Entry->Flink = Entry;
    Entry->Blink = Entry;
}

static VOID ResetFixture(DeleteFixture *Fixture, BOOLEAN Posix, BOOLEAN Unlinked)
{
    memset(Fixture, 0, sizeof(*Fixture));
    Fixture->Name[0] = L'f';
    Fixture->VolCB.DirGeneration = 7;
    Fixture->VolCB.DiskVolume = (void *)1;
    Fixture->Record.Reference = 42;
    Fixture->Record.Number = 42;
    Fixture->Record.LinkCount = 1;
    Fixture->Stream.ReferenceCount = 1;
    Fixture->Stream.FileReference = 42;
    Fixture->Stream.Unlinked = Unlinked;
    Fixture->Ads.ReferenceCount = 1;
    Fixture->Ads.FileReference = 42;
    Fixture->Ads.Unlinked = Unlinked;
    InitializeListHeadInline(&Fixture->Stream.NativeScb.CcbList);
    InitializeListHeadInline(&Fixture->Ads.NativeScb.CcbList);
    Fixture->FileCB.FileRec = &Fixture->Record;
    Fixture->FileCB.StreamCB = &Fixture->Stream;
    Fixture->FileCB.RequestedType = TypeData;
    Fixture->FileCB.FileName.Buffer = Fixture->Name;
    Fixture->FileCB.FileName.Length = sizeof(WCHAR);
    Fixture->FileCB.FileName.MaximumLength = sizeof(Fixture->Name);
    Fixture->FileCB.PosixDelete = Posix;
    Fixture->FileCB.DeletePending = TRUE;
    Fixture->FileCB.OpenGeneration = 7;
    Fixture->FileObject.SectionObjectPointer = &Fixture->Stream.SectionObjectPointers;
    MockVolCB = &Fixture->VolCB;
    MockFileCB = &Fixture->FileCB;
    MockFileObject = &Fixture->FileObject;
    MockRecurseInProbe = FALSE;
    RecursiveFinalizeCalls = 0;
    StreamBucketLockCount = 0;
    UnlockedUnlinkedReads = 0;
    MockBaseStream = &Fixture->Stream;
    MockPrepareStreams[0] = &Fixture->Stream;
    MockPrepareStreams[1] = &Fixture->Ads;
    MockPrepareStreamCount = 1;
    MockPrepareStatus = STATUS_SUCCESS;
    MockCanTruncate = TRUE;
    TruncateProbeCalls = 0;
    UnlinkCalls = 0;
    PurgeCalls = 0;
    DeleteFileCalls = 0;
    DeleteUnlinkedCalls = 0;
    StreamDereferenceCalls = 0;
    FreeWithTagCalls = 0;
}

int main(void)
{
    DeleteFixture Fixture;

    ResetFixture(&Fixture, TRUE, FALSE);
    MockCanTruncate = FALSE;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, TRUE);
    ExpectTrue("posix delete with a live section must unlink rather than purge",
               UnlinkCalls == 1 && PurgeCalls == 0 && DeleteFileCalls == 0);
    ExpectTrue("posix live-section probe must run once for one stream",
               TruncateProbeCalls == 1);
    ExpectTrue("deferral must drop every temporary stream reference and free the array",
               Fixture.Stream.ReferenceCount == 1 && FreeWithTagCalls == 1);
    ExpectTrue("deferral must leave the stream delete-pending",
               Fixture.Stream.DeletePending);

    ResetFixture(&Fixture, TRUE, FALSE);
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, TRUE);
    ExpectTrue("posix delete without live sections keeps the synchronous deletion path",
               UnlinkCalls == 0 && PurgeCalls == 1 && DeleteFileCalls == 1);
    ExpectTrue("successful synchronous deletion releases its temporary stream reference",
               Fixture.Stream.ReferenceCount == 1 && FreeWithTagCalls == 1);

    ResetFixture(&Fixture, FALSE, FALSE);
    MockCanTruncate = FALSE;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, TRUE);
    ExpectTrue("legacy deletion does not use the POSIX section-lifetime deferral",
               TruncateProbeCalls == 0 && PurgeCalls == 1 && DeleteFileCalls == 1);

    ResetFixture(&Fixture, TRUE, FALSE);
    MockPrepareStatus = STATUS_PENDING;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, TRUE);
    ExpectTrue("open-handle deferral still unlinks a POSIX delete without probing sections",
               UnlinkCalls == 1 && TruncateProbeCalls == 0 && PurgeCalls == 0);

    ResetFixture(&Fixture, FALSE, TRUE);
    MockCanTruncate = FALSE;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, FALSE);
    ExpectTrue("close retry of an unlinked file with a live section defers without unlinking again",
               UnlinkCalls == 0 && TruncateProbeCalls == 1 && PurgeCalls == 0 && DeleteUnlinkedCalls == 0);
    MockCanTruncate = TRUE;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, FALSE);
    ExpectTrue("close retry after the section lifetime ends deletes the unlinked record",
               DeleteUnlinkedCalls == 1 && PurgeCalls == 1);

    ResetFixture(&Fixture, FALSE, TRUE);
    MockRecurseInProbe = TRUE;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, FALSE);
    ExpectTrue("the reentrancy fixture must exercise a recursive close-time finalizer",
               RecursiveFinalizeCalls == 1);
    ExpectTrue("a close object destroyed recursively during the probe must not double-delete",
               DeleteUnlinkedCalls == 1 && PurgeCalls == 1);
    ExpectTrue("reentrant finalization must clear its in-progress state",
               !Fixture.Stream.FinalizingDelete);

    ResetFixture(&Fixture, TRUE, FALSE);
    MockPrepareStreamCount = 2;
    MockCanTruncate = FALSE;
    NtfsFinalizePendingDelete(&Fixture.VolCB, &Fixture.FileCB, &Fixture.FileObject, TRUE);
    ExpectTrue("a live section on any stream defers whole-file teardown",
               TruncateProbeCalls == 1 && UnlinkCalls == 1 && PurgeCalls == 0);
    ExpectTrue("multi-stream deferral releases both temporary references",
               Fixture.Stream.ReferenceCount == 1 && Fixture.Ads.ReferenceCount == 1 && FreeWithTagCalls == 1);

    ExpectTrue("the canonical unlinked-state snapshot must be serialized with its multi-stream writer",
               UnlockedUnlinkedReads == 0);

    if (Failures)
    {
        fprintf(stderr, "ntfs_posix_delete_lifetime: %d failure(s)\n", Failures);
        return 1;
    }
    printf("PASS: POSIX deletion unlinks immediately but defers destructive teardown until section lifetime ends\n");
    return 0;
}
