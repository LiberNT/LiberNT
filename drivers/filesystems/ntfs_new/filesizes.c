/*
 * PROJECT:     LiberNT NTFS File System Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the sizes and the pages that the cache manager holds of a stream true
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfspch.h"

NTSTATUS
NtfsSetCacheSizes(_In_ PFILE_OBJECT FileObject,
                  _In_ PFSRTL_ADVANCED_FCB_HEADER Header)
{
    NTSTATUS Result;

    _SEH2_TRY
    {
        Result = CcSetFileSizesEx(FileObject, (PCC_FILE_SIZES)&Header->AllocationSize);
    }
    _SEH2_EXCEPT(FsRtlIsNtstatusExpected(_SEH2_GetExceptionCode()) ?
                 EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        Result = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    /* FIXME: pages behind the new end that are still in use stay in the cache until the next change of the size */
    return Result == STATUS_PURGE_FAILED ? STATUS_SUCCESS : Result;
}

static
VOID
NtfsReadSizes(_In_ PFileContextBlock FileCB,
              _Out_ PCC_FILE_SIZES Sizes)
{
    PAttribute Stream = NtfsFileRecordGetAttribute(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream);

    RtlZeroMemory(Sizes, sizeof(*Sizes));
    if (Stream && Stream->IsNonResident)
    {
        Sizes->AllocationSize.QuadPart = NtfsGetCachedAllocation(Stream);
        Sizes->FileSize.QuadPart = Stream->NonResident.DataSize;
        Sizes->ValidDataLength.QuadPart = Stream->NonResident.InitalizedDataSize;
    }
    else if (Stream)
    {
        Sizes->FileSize.QuadPart = Stream->Resident.DataLength;
        Sizes->ValidDataLength = Sizes->FileSize;
        Sizes->AllocationSize = Sizes->FileSize;
    }
}

NTSTATUS
NtfsRefreshFileSizes(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _In_ PFILE_OBJECT FileObject)
{
    PFSRTL_ADVANCED_FCB_HEADER Header;
    CC_FILE_SIZES Sizes;
    NTSTATUS Result = STATUS_SUCCESS;

    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    NtfsReadSizes(FileCB, &Sizes);
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    Header = NtfsGetCommonFcbHeader(FileCB);
    if (FileCB->StreamCB && FileCB->StreamCB->SizePending)
    {
        /* Cached writes grew the stream and the record does not have it yet */
        Sizes.FileSize.QuadPart = max(Sizes.FileSize.QuadPart, Header->FileSize.QuadPart);
        Sizes.ValidDataLength.QuadPart = max(Sizes.ValidDataLength.QuadPart, Header->ValidDataLength.QuadPart);
    }
    Header->AllocationSize = Sizes.AllocationSize;
    Header->FileSize = Sizes.FileSize;
    Header->ValidDataLength = Sizes.ValidDataLength;
    if (CcIsFileCached(FileObject))
        Result = NtfsSetCacheSizes(FileObject, Header);

    /* The cache manager takes for granted that the allocation covers the data */
    Header->AllocationSize.QuadPart = max(Sizes.AllocationSize.QuadPart, Sizes.FileSize.QuadPart);
    return Result;
}

/* For changes that go around the cache manager: whoever reads the range next has to fault in the new bytes */
BOOLEAN
NtfsPurgeStreamCache(_In_ PFileContextBlock FileCB,
                     _In_ PFILE_OBJECT FileObject,
                     _In_opt_ PLARGE_INTEGER Offset,
                     _In_ ULONG Length)
{
    PERESOURCE Paging = NtfsGetPagingIoResource(FileCB);
    BOOLEAN Purged = TRUE;

    if (FileObject->SectionObjectPointer)
    {
        KeEnterCriticalRegion();
        ExAcquireResourceExclusiveLite(Paging, TRUE);
        Purged = CcPurgeCacheSection(FileObject->SectionObjectPointer, Offset, Length, FALSE);
        ExReleaseResourceLite(Paging);
        KeLeaveCriticalRegion();
    }
    return Purged;
}
