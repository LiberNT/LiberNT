/*
 * PROJECT:     LiberNT NTFS file system driver
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     The context that all opens of one stream share
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"
#include "include/create.h"

C_ASSERT(FIELD_OFFSET(StreamContextBlock, PagingIoResource) ==
         FIELD_OFFSET(StreamContextBlock, MainResource) + sizeof(ERESOURCE));
C_ASSERT(FIELD_OFFSET(StreamContextBlock, HeaderMutex) ==
         FIELD_OFFSET(StreamContextBlock, PagingIoResource) + sizeof(ERESOURCE));

VOID
NtfsSetupHeader(
    _Out_ PFSRTL_ADVANCED_FCB_HEADER Header,
    _Out_ PFAST_MUTEX Mutex,
    _In_ PERESOURCE Resource,
    _In_ PERESOURCE PagingIoResource,
    _In_ FAST_IO_POSSIBLE FastIo)
{
    ExInitializeFastMutex(Mutex);
    FsRtlSetupAdvancedHeader(Header, Mutex);
    Header->Resource = Resource;
    Header->PagingIoResource = PagingIoResource;
    Header->IsFastIoPossible = (UCHAR)FastIo;
}

/* Contexts on the lookaside list keep their two resources initialized */
PVOID
NTAPI
NtfsAllocateStreamContext(
    _In_ POOL_TYPE PoolType,
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Tag)
{
    PStreamContextBlock StreamCB;

    ASSERT(NumberOfBytes == sizeof(StreamContextBlock));
    StreamCB = ExAllocatePoolZero(PoolType, NumberOfBytes, Tag);
    if (!StreamCB)
        return NULL;
    if (!NT_SUCCESS(ExInitializeResourceLite(&StreamCB->MainResource)))
    {
        ExFreePoolWithTag(StreamCB, Tag);
        return NULL;
    }
    if (!NT_SUCCESS(ExInitializeResourceLite(&StreamCB->PagingIoResource)))
    {
        ExDeleteResourceLite(&StreamCB->MainResource);
        ExFreePoolWithTag(StreamCB, Tag);
        return NULL;
    }
    return StreamCB;
}

VOID
NTAPI
NtfsFreeStreamContext(
    _In_ PVOID Buffer)
{
    PStreamContextBlock StreamCB = Buffer;

    ExDeleteResourceLite(&StreamCB->MainResource);
    ExDeleteResourceLite(&StreamCB->PagingIoResource);
    ExFreePool(StreamCB);
}

static
VOID
NtfsResetStreamContext(
    _Out_ PStreamContextBlock StreamCB)
{
    ASSERT(!ExIsResourceAcquiredSharedLite(&StreamCB->MainResource));
    ASSERT(!ExIsResourceAcquiredSharedLite(&StreamCB->PagingIoResource));
    RtlZeroMemory(StreamCB, FIELD_OFFSET(StreamContextBlock, MainResource));
    RtlZeroMemory(&StreamCB->HeaderMutex, sizeof(*StreamCB) - FIELD_OFFSET(StreamContextBlock, HeaderMutex));
    ExReinitializeResourceLite(&StreamCB->MainResource);
    ExReinitializeResourceLite(&StreamCB->PagingIoResource);
}

static
BOOLEAN
NtfsIsStream(
    _In_ PStreamContextBlock StreamCB,
    _In_ ULONGLONG FileReference,
    _In_ AttributeType Type,
    _In_ PCUNICODE_STRING Name)
{
    return StreamCB->RequestedType == Type && StreamCB->FileReference == FileReference &&
           RtlEqualUnicodeString(&StreamCB->RequestedStream, Name, TRUE);
}

/* The caller holds the stripe of the file */
static
PStreamContextBlock
NtfsFindStreamLocked(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG FileReference,
    _In_ AttributeType Type,
    _In_opt_ PCWSTR Stream)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PLIST_ENTRY Link = Bucket;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Stream);
    while ((Link = Link->Flink) != Bucket)
    {
        PStreamContextBlock Candidate = CONTAINING_RECORD(Link, StreamContextBlock, HashEntry);

        if (NtfsIsStream(Candidate, FileReference, Type, &Name))
        {
            ASSERT(Candidate->ReferenceCount > 0);
            return Candidate;
        }
    }
    return NULL;
}

PStreamContextBlock
NtfsFindStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ ULONGLONG FileReference,
    _In_ AttributeType RequestedType,
    _In_opt_ PCWSTR RequestedStream)
{
    PStreamContextBlock StreamCB;

    NtfsLockStreamBucket(VolCB, FileReference);
    StreamCB = NtfsFindStreamLocked(VolCB, FileReference, RequestedType, RequestedStream);
    if (StreamCB)
        StreamCB->ReferenceCount++;
    NtfsUnlockStreamBucket(VolCB, FileReference);
    return StreamCB;
}

static
VOID
NtfsDestroyStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock StreamCB)
{
    ASSERT(StreamCB->ReferenceCount == 0);
    ASSERT(IsListEmpty(&StreamCB->NativeScb.CcbList));
    ASSERT(IsListEmpty(&StreamCB->NativeScb.ChildLcbList));
    FsRtlUninitializeOplock(&StreamCB->Oplock);
    FsRtlUninitializeFileLock(&StreamCB->FileLock);
    if (StreamCB->RequestedStream.Buffer)
        ExFreePoolWithTag(StreamCB->RequestedStream.Buffer, TAG_NTFS);
    ExFreeToNPagedLookasideList(&VolCB->StreamLookaside, StreamCB);
}

static
VOID
NtfsSetInitialSizes(
    _Out_ PFSRTL_ADVANCED_FCB_HEADER Header,
    _In_opt_ PAttribute Attribute)
{
    if (!Attribute)
        return;
    if (Attribute->IsNonResident)
    {
        Header->AllocationSize.QuadPart = NtfsGetCachedAllocation(Attribute);
        Header->FileSize.QuadPart = Attribute->NonResident.DataSize;
        Header->ValidDataLength.QuadPart = Attribute->NonResident.InitalizedDataSize;
        return;
    }
    Header->AllocationSize.QuadPart = Attribute->Resident.DataLength;
    Header->FileSize.QuadPart = Attribute->Resident.DataLength;
    Header->ValidDataLength.QuadPart = Attribute->Resident.DataLength;
}

static
PStreamContextBlock
NtfsCreateStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ AttributeType Type,
    _In_opt_ PWSTR Stream)
{
    PStreamContextBlock StreamCB;
    UNICODE_STRING Name;

    StreamCB = ExAllocateFromNPagedLookasideList(&VolCB->StreamLookaside);
    if (!StreamCB)
        return NULL;
    NtfsResetStreamContext(StreamCB);
    RtlInitUnicodeString(&Name, Stream);
    if (Name.Length != 0)
    {
        StreamCB->RequestedStream.Buffer = ExAllocatePoolWithTag(PagedPool, Name.Length + sizeof(WCHAR), TAG_NTFS);
        if (!StreamCB->RequestedStream.Buffer)
        {
            ExFreeToNPagedLookasideList(&VolCB->StreamLookaside, StreamCB);
            return NULL;
        }
        StreamCB->RequestedStream.MaximumLength = Name.Length + sizeof(WCHAR);
        RtlCopyUnicodeString(&StreamCB->RequestedStream, &Name);
    }
    StreamCB->FileReference = NtfsFileRecordGetReference(File);
    StreamCB->RequestedType = Type;
    InitializeListHead(&StreamCB->NativeScb.CcbList);
    InitializeListHead(&StreamCB->NativeScb.ChildLcbList);
    KeInitializeEvent(&StreamCB->DirectExtendDone, NotificationEvent, TRUE);

    NtfsSetupHeader(&StreamCB->CommonFCBHeader, &StreamCB->HeaderMutex, &StreamCB->MainResource,
                    &StreamCB->PagingIoResource, FastIoIsPossible);
    NtfsSetInitialSizes(&StreamCB->CommonFCBHeader, NtfsFileRecordGetAttribute(File, Type, Stream));
    FsRtlInitializeFileLock(&StreamCB->FileLock, NULL, NULL);
    FsRtlInitializeOplock(&StreamCB->Oplock);
    return StreamCB;
}

/* The new context was made without the stripe: if another open was faster, its context is the one to use */
static
PStreamContextBlock
NtfsInsertStream(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock New,
    _In_ BOOLEAN Directory)
{
    const ULONGLONG FileReference = New->FileReference;
    PStreamContextBlock Used;
    PStreamContextBlock Base;

    NtfsLockStreamBucket(VolCB, FileReference);
    Used = NtfsFindStreamLocked(VolCB, FileReference, New->RequestedType, New->RequestedStream.Buffer);
    if (!Used)
    {
        /* A stream of a file that goes away goes with it */
        Base = NtfsFindStreamLocked(VolCB, FileReference, Directory ? TypeIndexAllocation : TypeData,
                                    Directory ? L"$I30" : NULL);
        if (Base)
        {
            New->DeletePending = Base->DeletePending;
            New->Deleted = Base->Deleted;
        }
        InsertTailList(NtfsStreamHashBucket(VolCB, FileReference), &New->HashEntry);
        Used = New;
    }
    Used->ReferenceCount++;
    NtfsUnlockStreamBucket(VolCB, FileReference);
    return Used;
}

/* Fails for a record without a sequence number, which no open can refer to */
PStreamContextBlock
NtfsReferenceStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ PNtfsFileRecord File,
    _In_ AttributeType RequestedType,
    _In_opt_ PWSTR RequestedStream)
{
    const ULONGLONG FileReference = NtfsFileRecordGetReference(File);
    PStreamContextBlock Used;
    PStreamContextBlock New;

    if (FileReference >> 48 == 0)
        return NULL;
    Used = NtfsFindStreamContext(VolCB, FileReference, RequestedType, RequestedStream);
    if (Used)
        return Used;
    New = NtfsCreateStreamContext(VolCB, File, RequestedType, RequestedStream);
    if (!New)
        return NULL;
    Used = NtfsInsertStream(VolCB, New, NtfsIsDirectoryRecord(File));
    if (Used != New)
        NtfsDestroyStreamContext(VolCB, New);
    return Used;
}

VOID
NtfsDereferenceStreamContext(
    _In_ PVolumeContextBlock VolCB,
    _In_ PStreamContextBlock StreamCB)
{
    const ULONGLONG FileReference = StreamCB->FileReference;
    LONG Left;

    NtfsLockStreamBucket(VolCB, FileReference);
    Left = --StreamCB->ReferenceCount;
    ASSERT(Left >= 0);
    if (!Left)
        RemoveEntryList(&StreamCB->HashEntry);
    NtfsUnlockStreamBucket(VolCB, FileReference);
    if (!Left)
        NtfsDestroyStreamContext(VolCB, StreamCB);
}
