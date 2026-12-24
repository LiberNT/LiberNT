/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Source file for the ntfs_new file information
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfspch.h"

 static
 NTSTATUS
 GetFileBasicInformation(_In_ PFileContextBlock FileCB,
                         _Out_ PFILE_BASIC_INFORMATION Buffer,
                         _Inout_ PULONG Length)
 {
    NTSTATUS Status;
    NtfsFileBasicInformation Information;

    if (!FileCB)
        return STATUS_INVALID_PARAMETER;

    if (*Length < sizeof(FILE_BASIC_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Status = NtfsFileRecordGetBasicInformation(
        FileCB->FileRec,
        &Information);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->CreationTime.QuadPart =
        Information.CreationTime;
    Buffer->LastAccessTime.QuadPart =
        Information.LastAccessTime;
    Buffer->LastWriteTime.QuadPart =
        Information.LastWriteTime;
    Buffer->ChangeTime.QuadPart =
        Information.ChangeTime;
    Buffer->FileAttributes =
        Information.FileAttributes;

    *Length -= sizeof(FILE_BASIC_INFORMATION);

    return STATUS_SUCCESS;
 }

 static
 PAttribute
 NtfsGetHandleDataAttribute(_In_ PFileContextBlock FileCB)
 {
     BOOLEAN NamedStream = FileCB->RequestedType == TypeData &&
                           FileCB->RequestedStream && FileCB->RequestedStream[0];

     if ((NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY) && !NamedStream)
         return NtfsFileRecordGetAttribute(FileCB->FileRec, TypeIndexAllocation, (PWSTR)L"$I30");
     return NtfsFileRecordGetAttribute(FileCB->FileRec,
                                       FileCB->RequestedType,
                                       FileCB->RequestedStream);
 }

 static
 ULONG
 NtfsCountDeletePendingLinks(_In_ PVolumeContextBlock VolCB,
                             _In_ PFileContextBlock FileCB)
 {
     PLIST_ENTRY StreamEntry;
     PLIST_ENTRY Bucket;
     ULONG Count = 0;

     if (!FileCB->StreamCB)
         return 0;

     ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
     NtfsLockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
     Bucket = NtfsStreamHashBucket(VolCB, FileCB->StreamCB->FileReference);
     for (StreamEntry = Bucket->Flink;
          StreamEntry != Bucket;
          StreamEntry = StreamEntry->Flink)
     {
         PStreamContextBlock Stream = CONTAINING_RECORD(StreamEntry, StreamContextBlock, HashEntry);
         PLIST_ENTRY CcbEntry;

         if (Stream->FileReference != FileCB->StreamCB->FileReference)
             continue;
         for (CcbEntry = Stream->NativeScb.CcbList.Flink;
              CcbEntry != &Stream->NativeScb.CcbList;
              CcbEntry = CcbEntry->Flink)
         {
             PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry);
             PFileContextBlock Other = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);

             if (Other->DeletePending && Ccb->Lcb && !NtfsIsLinkDetached(Ccb->Lcb) &&
                 Ccb->Lcb->CcbList.Flink == &Ccb->LcbEntry)
             {
                 Count++;
             }
         }
     }
     NtfsUnlockStreamBucket(VolCB, FileCB->StreamCB->FileReference);
     return Count;
 }

 static
 NTSTATUS
 GetFileStandardInformation(_In_ PVolumeContextBlock VolCB,
                            _In_ PFileContextBlock FileCB,
                            _Out_ PFILE_STANDARD_INFORMATION Buffer,
                            _Inout_ PULONG Length)
 {
     PNtfsFileRecord File;
     PAttribute DataAttribute;
     size_t FileInfoSize = sizeof(FILE_STANDARD_INFORMATION);
     ULONG Links;
     ULONG PendingLinks;
     NTSTATUS Status;

     if (*Length < FileInfoSize)
         return STATUS_BUFFER_TOO_SMALL;

     if (!FileCB)
         return STATUS_NOT_FOUND;

     File = FileCB->FileRec;
     Status = NtfsFileRecordCheckDurableState(File);
     if (!NT_SUCCESS(Status))
         return Status;

     // Information from the stream represented by this file object.
     DataAttribute = NtfsGetHandleDataAttribute(FileCB);

     if (DataAttribute && FileCB->StreamCB && FileCB->StreamCB->SizePending)
     {
         Buffer->EndOfFile = NtfsGetCommonFcbHeader(FileCB)->FileSize;
         Buffer->AllocationSize = NtfsGetCommonFcbHeader(FileCB)->AllocationSize;
     }
     else if (DataAttribute)
     {
         if (DataAttribute->IsNonResident)
         {
             Buffer->EndOfFile.QuadPart = DataAttribute->NonResident.DataSize;
             Buffer->AllocationSize.QuadPart =
                 NtfsAttributeGetPhysicalAllocationSize(
                     DataAttribute);
         }

         else
         {
             Buffer->EndOfFile.QuadPart = DataAttribute->Resident.DataLength;
             Buffer->AllocationSize.QuadPart = 0;
         }
     }

     else
     {
         Buffer->EndOfFile.QuadPart = 0;
         Buffer->AllocationSize.QuadPart = 0;
     }

     // Information from file header
     Buffer->Directory = !!(NtfsFileRecordGetHeader(File)->Flags & FR_IS_DIRECTORY) &&
                         !(FileCB->RequestedType == TypeData &&
                           FileCB->RequestedStream && FileCB->RequestedStream[0]);
     Links = NtfsFileRecordGetLinkCount(File);
     PendingLinks = NtfsCountDeletePendingLinks(VolCB, FileCB);
     Buffer->NumberOfLinks = Links > PendingLinks ? Links - PendingLinks : 0;

     // Information from file context block
     Buffer->DeletePending = FileCB->DeletePending ||
                             (FileCB->StreamCB && FileCB->StreamCB->DeletePending);

     *Length -= FileInfoSize;

     return STATUS_SUCCESS;
 }

 static
 NTSTATUS
 GetFileNameInformation(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _Out_ PFILE_NAME_INFORMATION Buffer,
                        _Inout_ PULONG Length)
 {
     PCUNICODE_STRING Name = NtfsTxfDisplayName(FileCB);
     ULONG HeaderSize;
     ULONG AvailableBytes;
     ULONG BytesToCopy;

     HeaderSize = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
     if (*Length < HeaderSize)
         return STATUS_INFO_LENGTH_MISMATCH;

     KeEnterCriticalRegion();
     NtfsAcquireMetadata(VolCB);
     Buffer->FileNameLength = Name->Length;
     AvailableBytes = *Length - HeaderSize;
     BytesToCopy = min(AvailableBytes, Buffer->FileNameLength);
     BytesToCopy &= ~(sizeof(WCHAR) - 1);
     if (BytesToCopy)
         RtlCopyMemory(Buffer->FileName, Name->Buffer, BytesToCopy);
     NtfsReleaseMetadata(VolCB);
     KeLeaveCriticalRegion();
     *Length -= HeaderSize + BytesToCopy;

     return BytesToCopy < Buffer->FileNameLength
         ? STATUS_BUFFER_OVERFLOW
         : STATUS_SUCCESS;
 }

static
NTSTATUS
GetFileAlternateNameInformation(_In_ PVolumeContextBlock VolCB,
                                _In_ PFileContextBlock FileCB,
                                _Out_ PFILE_NAME_INFORMATION Buffer,
                                _Inout_ PULONG Length)
{
    PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
    PStreamContextBlock ParentStream;
    UNICODE_STRING ShortName;
    ULONG HeaderSize = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
    ULONG AvailableBytes;
    ULONG BytesToCopy;
    NTSTATUS Status;

    if (FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID)
        return STATUS_INVALID_PARAMETER;
    if (!FileCB->RequestedStream && NtfsFileRecordGetNumber(FileCB->FileRec) == _Root)
    {
        RtlInitUnicodeString(&ShortName, L"\\");
    }
    else
    {
        if (!Lcb || !Lcb->ParentScb)
            return STATUS_OBJECT_NAME_NOT_FOUND;

        ParentStream = CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb);
        Status = NtfsMasterFileTableGetLinkShortName(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                     FileCB->FileRec,
                                                     ParentStream->FileReference,
                                                     &Lcb->FileName,
                                                     &ShortName);
        if (!NT_SUCCESS(Status))
            return Status;
        if (ShortName.Length == 0)
            return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    if (*Length < HeaderSize + sizeof(WCHAR))
    {
        if (*Length >= sizeof(ULONG))
            Buffer->FileNameLength = 0;
        return STATUS_BUFFER_OVERFLOW;
    }

    AvailableBytes = *Length - HeaderSize;
    BytesToCopy = min(AvailableBytes, (ULONG)ShortName.Length);
    Buffer->FileNameLength = BytesToCopy;
    if (BytesToCopy)
        RtlCopyMemory(Buffer->FileName, ShortName.Buffer, BytesToCopy);
    if (BytesToCopy < ShortName.Length)
    {
        *Length = 0;
        return STATUS_BUFFER_OVERFLOW;
    }

    *Length -= HeaderSize + BytesToCopy;
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileNormalizedNameInformation(_In_ PVolumeContextBlock VolCB,
                                 _In_ PFileContextBlock FileCB,
                                 _Out_ PFILE_NAME_INFORMATION Buffer,
                                 _Inout_ PULONG Length)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PStreamContextBlock ParentStream;
    UNICODE_STRING LeafName;
    UNICODE_STRING LinkName;
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR);
    ULONG HeaderSize;
    ULONG PathLength;
    ULONG BytesToCopy;
    PWCHAR Path;
    NTSTATUS Status;

    if (FileCB->IsVolumeOpen || FileCB->RequestedStream ||
        (FileCB->CreateOptions & FILE_OPEN_BY_FILE_ID) ||
        FileCB->FileName.Length <= sizeof(WCHAR))
    {
        return GetFileNameInformation(VolCB, FileCB, Buffer, Length);
    }

    HeaderSize = FIELD_OFFSET(FILE_NAME_INFORMATION, FileName);
    if (*Length < HeaderSize)
        return STATUS_INFO_LENGTH_MISMATCH;

    Path = ExAllocatePoolWithTag(PagedPool, Capacity * sizeof(WCHAR), TAG_NTFS);
    if (!Path)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (FileCB->Txf)
        Status = NtfsTxfNormalizedName(VolCB, FileCB, Path, Capacity, &PathLength);
    else
        Status = NtfsReferenceNameParent(VolCB, &FileCB->FileName, &ParentStream, &LeafName);
    if (NT_SUCCESS(Status) && !FileCB->Txf)
    {
        Status = NtfsMasterFileTableGetPathFromFileReference(Mft, ParentStream->FileReference,
                                                            Path, Capacity, &PathLength);
        if (NT_SUCCESS(Status))
            Status = NtfsMasterFileTableGetLinkName(Mft, FileCB->FileRec, ParentStream->FileReference,
                                                   &LeafName, &LinkName);
        if (NT_SUCCESS(Status))
        {
            if (PathLength != 1)
                Path[PathLength++] = L'\\';
            if (PathLength + LinkName.Length / sizeof(WCHAR) > Capacity)
                Status = STATUS_NAME_TOO_LONG;
            else
            {
                RtlCopyMemory(&Path[PathLength], LinkName.Buffer, LinkName.Length);
                PathLength += LinkName.Length / sizeof(WCHAR);
            }
        }
        NtfsDereferenceStreamContext(VolCB, ParentStream);
    }

    if (NT_SUCCESS(Status))
    {
        Buffer->FileNameLength = PathLength * sizeof(WCHAR);
        BytesToCopy = min(*Length - HeaderSize, Buffer->FileNameLength);
        BytesToCopy &= ~(sizeof(WCHAR) - 1);
        if (BytesToCopy)
            RtlCopyMemory(Buffer->FileName, Path, BytesToCopy);
        *Length -= HeaderSize + BytesToCopy;
        if (BytesToCopy < Buffer->FileNameLength)
            Status = STATUS_BUFFER_OVERFLOW;
    }

    ExFreePoolWithTag(Path, TAG_NTFS);
    return Status;
}

static
NTSTATUS
GetFileInternalInformation(_In_ PFileContextBlock FileCB,
                            _Out_ PFILE_INTERNAL_INFORMATION Buffer,
                            _Inout_ PULONG Length)
 {

     /* From Microsoft Learn:
      * The FILE_INTERNAL_INFORMATION structure is used to query for the file
      * system's 8-byte file reference number for a file.
      */

     if (*Length < sizeof(FILE_INTERNAL_INFORMATION))
         return STATUS_BUFFER_TOO_SMALL;

     Buffer->IndexNumber.QuadPart =
         NtfsFileRecordGetReference(FileCB->FileRec);

     *Length -= sizeof(FILE_INTERNAL_INFORMATION);

     return STATUS_SUCCESS;
 }

static
NTSTATUS
GetFileReparseTag(_In_ PFileContextBlock FileCB,
                  _In_ ULONG FileAttributes,
                  _Out_ PULONG ReparseTag)
{
    PReparsePointEx ReparseData;
    ULONG ReparseLength = 0;
    NTSTATUS Status;

    *ReparseTag = 0;
    if (!(FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return STATUS_SUCCESS;

    Status = NtfsFileRecordReadReparsePoint(FileCB->FileRec, NULL, &ReparseLength);
    if (Status != STATUS_BUFFER_TOO_SMALL)
        return NT_SUCCESS(Status) ? STATUS_FILE_CORRUPT_ERROR : Status;
    ReparseData = ExAllocatePoolWithTag(PagedPool, ReparseLength, TAG_NTFS);
    if (!ReparseData)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsFileRecordReadReparsePoint(FileCB->FileRec, (PUCHAR)ReparseData, &ReparseLength);
    if (NT_SUCCESS(Status))
        *ReparseTag = ReparseData->ReparseType;
    ExFreePoolWithTag(ReparseData, TAG_NTFS);
    return Status;
}

static
NTSTATUS
GetFileStatInformation(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB,
                       _In_ BOOLEAN Lx,
                       _Out_ PFILE_STAT_LX_INFORMATION Buffer,
                       _Inout_ PULONG Length)
{
    ULONG Size = Lx ? sizeof(FILE_STAT_LX_INFORMATION) : sizeof(FILE_STAT_INFORMATION);
    FILE_BASIC_INFORMATION Basic;
    FILE_STANDARD_INFORMATION Standard;
    ULONG BasicLength = sizeof(Basic), StandardLength = sizeof(Standard);
    NTSTATUS Status;

    if (*Length < Size)
        return STATUS_BUFFER_TOO_SMALL;

    Status = GetFileBasicInformation(FileCB, &Basic, &BasicLength);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = GetFileStandardInformation(VolCB, FileCB, &Standard, &StandardLength);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->FileId.QuadPart = NtfsFileRecordGetReference(FileCB->FileRec);
    Buffer->CreationTime = Basic.CreationTime;
    Buffer->LastAccessTime = Basic.LastAccessTime;
    Buffer->LastWriteTime = Basic.LastWriteTime;
    Buffer->ChangeTime = Basic.ChangeTime;
    Buffer->AllocationSize = Standard.AllocationSize;
    Buffer->EndOfFile = Standard.EndOfFile;
    Buffer->FileAttributes = Basic.FileAttributes;
    Buffer->NumberOfLinks = Standard.NumberOfLinks;
    Buffer->EffectiveAccess = FileCB->MaximumAccess;
    Status = GetFileReparseTag(FileCB, Basic.FileAttributes, &Buffer->ReparseTag);
    if (NT_SUCCESS(Status) && Lx)
        Status = NtfsQueryLxMetadata(FileCB, Buffer);
    /* Windows 11 reports no effective access for a file that carries a Linux mode */
    if (NT_SUCCESS(Status) && Lx && (Buffer->LxFlags & LX_FILE_METADATA_HAS_MODE))
        Buffer->EffectiveAccess = 0;
    if (NT_SUCCESS(Status))
        *Length -= Size;
    return Status;
}

static
NTSTATUS
GetFileIdInformation(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _Out_ PFILE_ID_INFORMATION Buffer,
                     _Inout_ PULONG Length)
{
    NtfsVolumeInformation Information;
    ULONGLONG Reference;
    NTSTATUS Status;

    if (*Length < sizeof(FILE_ID_INFORMATION))
        return STATUS_BUFFER_TOO_SMALL;

    Status = NtfsVolumeQueryInformation(VolCB->DiskVolume, &Information);
    if (!NT_SUCCESS(Status))
        return Status;

    Reference = NtfsFileRecordGetReference(FileCB->FileRec);
    RtlZeroMemory(Buffer, sizeof(*Buffer));
    Buffer->VolumeSerialNumber = Information.VolumeSerialNumber;
    RtlCopyMemory(Buffer->FileId.Identifier, &Reference, sizeof(Reference));

    *Length -= sizeof(FILE_ID_INFORMATION);

    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileEaInformation(_In_ PFileContextBlock FileCB,
                     _Out_ PFILE_EA_INFORMATION Buffer,
                     _Inout_ PULONG Length)
{
    EAInformationEx EaInformation;
    ULONG EaLength = 0;
    NTSTATUS Status;

    if (!FileCB || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;
    if (*Length < sizeof(*Buffer))
        return STATUS_BUFFER_TOO_SMALL;

    Status = NtfsFileRecordReadExtendedAttributes(FileCB->FileRec,
                                                   NULL,
                                                   &EaLength,
                                                   &EaInformation);
    if (Status == STATUS_NO_EAS_ON_FILE)
    {
        Buffer->EaSize = 0;
    }
    else if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Buffer->EaSize = EaInformation.UnpackedEASize;
    }
    else
    {
        return Status;
    }

    *Length -= sizeof(*Buffer);
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileNetworkOpenInformation(_In_ PFileContextBlock FileCB,
                              _Out_ PFILE_NETWORK_OPEN_INFORMATION Buffer,
                              _Inout_ PULONG Length)
{
    NTSTATUS Status;
    NtfsFileBasicInformation Information;
    PAttribute DataAttribute;
    PNtfsFileRecord File;

    ASSERT(Buffer);
    ASSERT(FileCB);

    File = FileCB->FileRec;
    Status = NtfsFileRecordCheckDurableState(File);
    if (!NT_SUCCESS(Status))
        return Status;

    // Information from the stream represented by this file object.
    DataAttribute = NtfsGetHandleDataAttribute(FileCB);

    if (DataAttribute && FileCB->StreamCB && FileCB->StreamCB->SizePending)
    {
        Buffer->EndOfFile = NtfsGetCommonFcbHeader(FileCB)->FileSize;
        Buffer->AllocationSize = NtfsGetCommonFcbHeader(FileCB)->AllocationSize;
    }
    else if (DataAttribute)
    {
        if (DataAttribute->IsNonResident)
        {
            Buffer->EndOfFile.QuadPart = DataAttribute->NonResident.DataSize;
            Buffer->AllocationSize.QuadPart =
                NtfsAttributeGetPhysicalAllocationSize(
                    DataAttribute);
        }

        else
        {
            Buffer->EndOfFile.QuadPart = DataAttribute->Resident.DataLength;
            Buffer->AllocationSize.QuadPart = 0;
        }
    }

    else
    {
        Buffer->EndOfFile.QuadPart = 0;
        Buffer->AllocationSize.QuadPart = 0;
    }

    File = FileCB->FileRec;

    Status = NtfsFileRecordGetBasicInformation(
        File,
        &Information);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer->CreationTime.QuadPart =
        Information.CreationTime;
    Buffer->LastAccessTime.QuadPart =
        Information.LastAccessTime;
    Buffer->LastWriteTime.QuadPart =
        Information.LastWriteTime;
    Buffer->ChangeTime.QuadPart =
        Information.ChangeTime;
    Buffer->FileAttributes =
        Information.FileAttributes;

    *Length -= sizeof(FILE_NETWORK_OPEN_INFORMATION);

    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileHardLinkInformation(
    _In_ PVolumeContextBlock VolCB,
    _In_ PFileContextBlock FileCB,
    _Out_ PFILE_LINKS_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    PFILE_LINK_ENTRY_INFORMATION Previous = NULL;
    PFILE_LINK_ENTRY_INFORMATION Entry;
    UNICODE_STRING LinkName;
    ULONGLONG ParentReference;
    ULONG Context = 0;
    ULONG BytesNeeded = FIELD_OFFSET(FILE_LINKS_INFORMATION, Entry);
    ULONG BytesWritten = FIELD_OFFSET(FILE_LINKS_INFORMATION, Entry);
    ULONG EntriesReturned = 0;
    ULONG EntryLength;
    BOOLEAN Overflow = FALSE;
    NTSTATUS Status;

    if (*Length < sizeof(FILE_LINKS_INFORMATION))
        return STATUS_INFO_LENGTH_MISMATCH;

    for (;;)
    {
        Status = NtfsMasterFileTableEnumerateLinks(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                   FileCB->FileRec,
                                                   &Context,
                                                   &ParentReference,
                                                   &LinkName);
        if (Status == STATUS_NO_MORE_ENTRIES)
            break;
        if (!NT_SUCCESS(Status))
            return Status;

        EntryLength = ALIGN_UP_BY(FIELD_OFFSET(FILE_LINK_ENTRY_INFORMATION, FileName) + LinkName.Length,
                                  sizeof(LONGLONG));
        BytesNeeded += EntryLength;
        if (Overflow || EntryLength > *Length - BytesWritten)
        {
            Overflow = TRUE;
            continue;
        }

        Entry = (PFILE_LINK_ENTRY_INFORMATION)((PUCHAR)Buffer + BytesWritten);
        RtlZeroMemory(Entry, EntryLength);
        Entry->ParentFileId = (LONGLONG)ParentReference;
        Entry->FileNameLength = LinkName.Length / sizeof(WCHAR);
        RtlCopyMemory(Entry->FileName, LinkName.Buffer, LinkName.Length);
        if (Previous)
            Previous->NextEntryOffset = (ULONG)((PUCHAR)Entry - (PUCHAR)Previous);
        Previous = Entry;
        BytesWritten += EntryLength;
        EntriesReturned++;
    }

    Buffer->BytesNeeded = BytesNeeded;
    Buffer->EntriesReturned = EntriesReturned;
    *Length -= BytesWritten;
    return Overflow ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

static
NTSTATUS
GetFileStreamInformation(
    _In_ PFileContextBlock FileCB,
    _Out_ PFILE_STREAM_INFORMATION Buffer,
    _Inout_ PULONG Length)
{
    static const WCHAR DataSuffix[] = L":$DATA";
    PNtfsDataStreamInformation Streams = NULL;
    PFILE_STREAM_INFORMATION Current;
    PFILE_STREAM_INFORMATION Last = NULL;
    ULONG Available;
    ULONG Capacity = 4;
    ULONG Count;
    ULONG BytesWritten = 0;
    ULONG LastOffset = 0;
    ULONG LastSize = 0;
    ULONG HeaderSize;
    ULONG Index;
    NTSTATUS Status;

    if (!FileCB || !FileCB->FileRec ||
        !Length)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Available = *Length;
    if (Available < sizeof(FILE_STREAM_INFORMATION))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (!Buffer)
        return STATUS_INVALID_USER_BUFFER;

    for (;;)
    {
        if (Capacity >
            MAXULONG / sizeof(*Streams))
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        Streams = (PNtfsDataStreamInformation)
            ExAllocatePoolWithTag(
                PagedPool,
                Capacity * sizeof(*Streams),
                TAG_NTFS);
        if (!Streams)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }

        Count = Capacity;
        Status = NtfsFileRecordQueryDataStreams(
            FileCB->FileRec,
            Streams,
            &Count);
        if (Status != STATUS_BUFFER_TOO_SMALL &&
            Status != STATUS_BUFFER_OVERFLOW)
        {
            break;
        }

        ExFreePoolWithTag(Streams, TAG_NTFS);
        Streams = NULL;
        if (Capacity > MAXULONG / 2)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        Capacity *= 2;
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    HeaderSize = FIELD_OFFSET(
        FILE_STREAM_INFORMATION,
        StreamName);
    for (Index = 0; Index < Count; Index++)
    {
        ULONG NameBytes;
        ULONG ThisSize;
        ULONG EntrySize;
        BOOLEAN TruncateAfter;

        if (Streams[Index].DataSize >
                MAXLONGLONG ||
            Streams[Index].AllocationSize >
                MAXLONGLONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }

        NameBytes =
            (Streams[Index].NameLength + 7) *
            sizeof(WCHAR);
        ThisSize = HeaderSize + NameBytes;
        EntrySize = Index + 1 == Count
            ? ThisSize
            : ALIGN_UP_BY(ThisSize,
                          sizeof(ULONGLONG));
        if (BytesWritten > Available ||
            ThisSize >
                Available - BytesWritten)
        {
            if (Last)
            {
                Last->NextEntryOffset = 0;
                BytesWritten =
                    LastOffset + LastSize;
            }
            Status = STATUS_BUFFER_OVERFLOW;
            goto Done;
        }

        /* A stride past the buffer end makes this the terminal entry, and no padding follows it */
        TruncateAfter = EntrySize > Available - BytesWritten;
        if (TruncateAfter)
            EntrySize = ThisSize;

        Current = (PFILE_STREAM_INFORMATION)
            ((PUCHAR)Buffer + BytesWritten);
        RtlZeroMemory(Current, EntrySize);
        Current->NextEntryOffset =
            (Index + 1 == Count || TruncateAfter) ? 0 : EntrySize;
        Current->StreamNameLength = NameBytes;
        Current->StreamSize.QuadPart =
            (LONGLONG)Streams[Index].DataSize;
        Current->StreamAllocationSize.QuadPart =
            (LONGLONG)
                Streams[Index].AllocationSize;
        Current->StreamName[0] = L':';
        if (Streams[Index].NameLength != 0)
        {
            RtlCopyMemory(
                Current->StreamName + 1,
                Streams[Index].Name,
                Streams[Index].NameLength *
                    sizeof(WCHAR));
        }
        RtlCopyMemory(
            Current->StreamName + 1 +
                Streams[Index].NameLength,
            DataSuffix,
            (RTL_NUMBER_OF(DataSuffix) - 1) *
                sizeof(WCHAR));

        Last = Current;
        LastOffset = BytesWritten;
        LastSize = ThisSize;
        BytesWritten += EntrySize;
        if (TruncateAfter)
        {
            Status = STATUS_BUFFER_OVERFLOW;
            goto Done;
        }
    }
    Status = STATUS_SUCCESS;

Done:
    if (Streams)
        ExFreePoolWithTag(Streams, TAG_NTFS);
    *Length = Available - BytesWritten;
    return Status;
}

static
inline
BOOLEAN
ContainsWildcard(PUNICODE_STRING String)
{
    USHORT charCount = (USHORT)(String->Length / sizeof(WCHAR));
    for (USHORT i = 0; i < charCount; i++)
    {
        if (String->Buffer[i] == L'*'    ||
            String->Buffer[i] == L'?'    ||
            String->Buffer[i] == DOS_DOT ||
            String->Buffer[i] == DOS_QM  ||
            String->Buffer[i] == DOS_STAR)
            return TRUE;
    }
    return FALSE;
}

/*
 * A directory search pattern is given once, on the query that starts the
 * scan. Every later query leaves it out and means "the same pattern", so the
 * handle has to remember it; forgetting it turns a single-name search into a
 * full enumeration and hands the caller files it never asked for.
 */
static
PUNICODE_STRING
NtfsCaptureDirSearchPattern(_In_ PFileContextBlock FileCB,
                            _In_opt_ PUNICODE_STRING FileNameFilter)
{
    PWCHAR PatternBuffer;

    if (FileNameFilter && FileNameFilter->Length != 0)
    {
        PatternBuffer = (PWCHAR)ExAllocatePoolUninitialized(PagedPool, FileNameFilter->Length, TAG_NTFS);
        if (!PatternBuffer)
            return FileNameFilter;

        RtlCopyMemory(PatternBuffer, FileNameFilter->Buffer, FileNameFilter->Length);
        if (FileCB->DirSearchPattern.Buffer)
            ExFreePoolWithTag(FileCB->DirSearchPattern.Buffer, TAG_NTFS);
        FileCB->DirSearchPattern.Buffer = PatternBuffer;
        FileCB->DirSearchPattern.Length = FileNameFilter->Length;
        FileCB->DirSearchPattern.MaximumLength = FileNameFilter->Length;
    }

    if (!FileCB->DirSearchPattern.Buffer)
        return NULL;

    return &FileCB->DirSearchPattern;
}

static
BOOLEAN
NtfsDirectoryNameMatches(_In_opt_ PUNICODE_STRING FileNameFilter,
                         _In_reads_(NameLength) PCWSTR Name,
                         _In_ USHORT NameLength)
{
    UNICODE_STRING NameString;

    if (!FileNameFilter)
        return TRUE;

    NameString.Buffer = (PWSTR)Name;
    NameString.Length = NameLength * sizeof(WCHAR);
    NameString.MaximumLength = NameString.Length;
    return FsRtlIsNameInExpression(FileNameFilter, &NameString, TRUE, NULL);
}

static
NTSTATUS
NtfsAppendDotDirectoryEntry(_In_ PFileContextBlock FileCB,
                            _In_reads_(NameLength) PCWSTR Name,
                            _In_ USHORT NameLength,
                            _In_ FILE_INFORMATION_CLASS InformationClass,
                            _Out_ PVOID Buffer,
                            _Inout_ PULONG Length,
                            _Out_ PULONG EntrySize)
{
    NtfsFileBasicInformation Information;
    FILE_ID_BOTH_DIR_INFORMATION Info;
    PFSRTL_ADVANCED_FCB_HEADER Header;
    NTSTATUS Status;

    Status = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    Header = NtfsGetCommonFcbHeader(FileCB);

    RtlZeroMemory(&Info, sizeof(Info));
    Info.CreationTime.QuadPart = Information.CreationTime;
    Info.LastAccessTime.QuadPart = Information.LastAccessTime;
    Info.LastWriteTime.QuadPart = Information.LastWriteTime;
    Info.ChangeTime.QuadPart = Information.ChangeTime;
    Info.EndOfFile = Header->FileSize;
    Info.AllocationSize = Header->AllocationSize;
    Info.FileAttributes = Information.FileAttributes | FILE_ATTRIBUTE_DIRECTORY;
    if (NameLength == 1)
        Info.FileId.QuadPart = NtfsFileRecordGetReference(FileCB->FileRec);
    return NtfsDirectoryStoreInfo(InformationClass, &Info, Name, NameLength * sizeof(WCHAR), Buffer, Length, EntrySize);
}

static
ULONG
NtfsDirectoryNameOffset(_In_ FILE_INFORMATION_CLASS InformationClass);

static
ULONG
NtfsDirectoryNameLength(_In_ FILE_INFORMATION_CLASS InformationClass,
                        _In_ PVOID Entry);

static
ULONG
NtfsFilterTransactedEntries(_In_ PVolumeContextBlock VolCB,
                            _In_ PFileContextBlock FileCB,
                            _In_ FILE_INFORMATION_CLASS InformationClass,
                            _Inout_updates_bytes_(Written) PUCHAR Buffer,
                            _In_ ULONG Written)
{
    ULONG NameOffset = NtfsDirectoryNameOffset(InformationClass);
    PFILE_NAMES_INFORMATION Previous = NULL;
    ULONG Offset = 0;
    ULONG Kept = 0;
    ULONG Next;

    if (!NameOffset)
        return Written;
    for (;;)
    {
        PUCHAR Entry = Buffer + Offset;
        ULONG NameLength = NtfsDirectoryNameLength(InformationClass, Entry);

        Next = ((PFILE_NAMES_INFORMATION)Entry)->NextEntryOffset;
        if (NtfsTxfKeepDirectoryEntry(VolCB, FileCB, (PCWSTR)(Entry + NameOffset), (USHORT)(NameLength / sizeof(WCHAR))))
        {
            if (Kept != Offset)
                RtlMoveMemory(Buffer + Kept, Entry, Next ? Next : Written - Offset);
            if (Previous)
                Previous->NextEntryOffset = (ULONG)((Buffer + Kept) - (PUCHAR)Previous);
            Previous = (PFILE_NAMES_INFORMATION)(Buffer + Kept);
            Previous->NextEntryOffset = 0;
            Kept += Next ? Next : Written - Offset;
        }
        if (!Next || Offset + Next >= Written)
            break;
        Offset += Next;
    }
    if (!Previous)
        return 0;
    return (ULONG)((PUCHAR)Previous - Buffer) + NameOffset +
           NtfsDirectoryNameLength(InformationClass, Previous);
}

static
NTSTATUS
NtfsQueryTransactedDirectory(_In_ PVolumeContextBlock VolCB,
                             _Inout_ PFileContextBlock FileCB,
                             _In_ PNtfsDirectory FileDir,
                             _In_ BOOLEAN ReturnSingleEntry,
                             _In_ BOOLEAN RestartScan,
                             _In_opt_ PUNICODE_STRING FileNameFilter,
                             _In_ FILE_INFORMATION_CLASS InformationClass,
                             _Out_writes_bytes_(*Length) PUCHAR Buffer,
                             _Inout_ PULONG Length)
{
    PFILE_NAMES_INFORMATION Previous = NULL;
    ULONG Total = *Length;
    ULONG Written = 0;
    ULONG Remaining;
    ULONG EntrySize;
    NTSTATUS Status;

    if (RestartScan)
    {
        FileCB->TxfInjectIndex = 0;
        FileCB->TxfPhysicalDone = FALSE;
    }
    while (!FileCB->TxfPhysicalDone)
    {
        Remaining = Total;
        Status = NtfsDirectoryGetFileBothDirInfo(FileDir, ReturnSingleEntry, RestartScan, FileNameFilter,
                                                 InformationClass, Buffer, &Remaining);
        RestartScan = FALSE;
        if (Status == STATUS_NO_MORE_FILES || Status == STATUS_NO_SUCH_FILE)
        {
            FileCB->TxfPhysicalDone = TRUE;
            break;
        }
        if (!NT_SUCCESS(Status))
            return Status;
        Written = NtfsFilterTransactedEntries(VolCB, FileCB, InformationClass, Buffer, Total - Remaining);
        if (Written)
        {
            *Length = Total - Written;
            return STATUS_SUCCESS;
        }
    }

    Written = 0;
    for (;;)
    {
        Remaining = Total - Written;
        Status = NtfsTxfNextDirectoryEntry(VolCB, FileCB, FileNameFilter, InformationClass,
                                           Buffer + Written, &Remaining, &EntrySize);
        if (!NT_SUCCESS(Status))
        {
            if (Written)
                break;
            return Status;
        }
        if (Previous)
            Previous->NextEntryOffset = (ULONG)((Buffer + Written) - (PUCHAR)Previous);
        Previous = (PFILE_NAMES_INFORMATION)(Buffer + Written);
        Previous->NextEntryOffset = 0;
        Written += ALIGN_UP_BY(EntrySize, sizeof(LONGLONG));
        if (ReturnSingleEntry || Written >= Total)
            break;
    }
    if (!Previous)
        return STATUS_NO_MORE_FILES;
    *Length = Total - min(Written, Total);
    return STATUS_SUCCESS;
}

static
NTSTATUS
GetFileBothDirectoryInformation(_In_    PVolumeContextBlock VolCB,
                                _In_    PFileContextBlock FileCB,
                                _In_    UCHAR IrpFlags,
                                _In_    PUNICODE_STRING FileNameFilter,
                                _In_    FILE_INFORMATION_CLASS InformationClass,
                                _Out_   PVOID Buffer,
                                _Inout_ PULONG Length)
{
    static const WCHAR DotNames[2][3] = { L".", L".." };
    PUCHAR Current;
    PFILE_NAMES_INFORMATION Previous = NULL;
    PNtfsDirectory FileDir;
    ULONG EntrySize;
    ULONG RealLength;
    NTSTATUS Status;
    BOOLEAN ReturnSingleEntry, RestartScan, InitialQuery;

    if (!FileCB)
        return STATUS_INVALID_PARAMETER;

    FileDir = FileCB->FileDir;
    InitialQuery = !FileCB->DirScanStarted;
    RestartScan = !!(IrpFlags & SL_RESTART_SCAN);
    /* A fresh handle starts at the beginning even without the flag; the
     * shared directory tree may hold another handle's cursor. */
    if (InitialQuery)
    {
        RestartScan = TRUE;
        FileCB->DirScanStarted = TRUE;
    }

    if (!FileDir)
        return STATUS_NOT_FOUND;

    FileNameFilter = NtfsCaptureDirSearchPattern(FileCB, InitialQuery ? FileNameFilter : NULL);

    if (RestartScan)
    {
        FileCB->DirDotIndex = NtfsFileRecordGetNumber(FileCB->FileRec) == _Root ? 2 : 0;
        FileCB->DirRealScanStarted = FALSE;
    }

    /* If there's no wild cards and a file name filter
     * is specified, we will only return one entry.
     */
    if (FileNameFilter &&
        !ContainsWildcard(FileNameFilter))
        ReturnSingleEntry = TRUE;
    else
        ReturnSingleEntry = !!(IrpFlags & SL_RETURN_SINGLE_ENTRY);

    Current = Buffer;
    while (FileCB->DirDotIndex < RTL_NUMBER_OF(DotNames))
    {
        UCHAR DotIndex = FileCB->DirDotIndex;
        USHORT NameLength = DotIndex + 1;

        if (!NtfsDirectoryNameMatches(FileNameFilter, DotNames[0], 1) &&
            !(FileNameFilter && !ContainsWildcard(FileNameFilter) &&
              NtfsDirectoryNameMatches(FileNameFilter, DotNames[DotIndex], NameLength)))
        {
            FileCB->DirDotIndex++;
            continue;
        }

        Status = NtfsAppendDotDirectoryEntry(FileCB, DotNames[DotIndex], NameLength, InformationClass, Current, Length, &EntrySize);
        if (!NT_SUCCESS(Status))
        {
            if (!Previous)
                return Status;
            Previous->NextEntryOffset = 0;
            return STATUS_SUCCESS;
        }

        FileCB->DirDotIndex++;
        Previous = (PFILE_NAMES_INFORMATION)Current;
        Current += EntrySize;
        if (ReturnSingleEntry)
        {
            Previous->NextEntryOffset = 0;
            return STATUS_SUCCESS;
        }
    }

    RealLength = *Length;
    RestartScan = !FileCB->DirRealScanStarted;
    FileCB->DirRealScanStarted = TRUE;
    if (FileCB->Txf)
        Status = NtfsQueryTransactedDirectory(VolCB, FileCB, FileDir, ReturnSingleEntry, RestartScan, FileNameFilter,
                                              InformationClass, Current, Length);
    else
        Status = NtfsDirectoryGetFileBothDirInfo(FileDir, ReturnSingleEntry, RestartScan, FileNameFilter, InformationClass, Current, Length);
    if (Previous && (Status == STATUS_NO_MORE_FILES || Status == STATUS_BUFFER_OVERFLOW || RealLength == *Length))
    {
        Previous->NextEntryOffset = 0;
        return STATUS_SUCCESS;
    }
    /* An empty first query is different from exhausting an existing scan.
     * FindFirstFile maps this status to ERROR_FILE_NOT_FOUND; callers such
     * as SetupCopyOEMInf use it to start a new OEM INF namespace. */
    if (InitialQuery && Status == STATUS_NO_MORE_FILES)
        return STATUS_NO_SUCH_FILE;
    return Status;
 }

VOID
NtfsRefreshFileSizes(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _In_opt_ PFILE_OBJECT FileObject)
{
    PAttribute DataAttribute;
    PFSRTL_ADVANCED_FCB_HEADER Header;
    BOOLEAN SizePending;
    LONGLONG FileSize;
    LONGLONG ValidDataLength;

    if (!FileCB || !FileCB->FileRec)
        return;
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    Header = NtfsGetCommonFcbHeader(FileCB);
    SizePending = FileCB->StreamCB && FileCB->StreamCB->SizePending;
    FileSize = Header->FileSize.QuadPart;
    ValidDataLength = Header->ValidDataLength.QuadPart;

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    DataAttribute = NtfsFileRecordGetAttribute(
        FileCB->FileRec,
        FileCB->RequestedType,
        FileCB->RequestedStream);
    if (DataAttribute)
    {
        if (DataAttribute->IsNonResident)
        {
            Header->AllocationSize.QuadPart =
                NtfsAttributeGetPhysicalAllocationSize(
                    DataAttribute);
            Header->FileSize.QuadPart =
                DataAttribute->NonResident.DataSize;
            Header->ValidDataLength.QuadPart =
                DataAttribute->NonResident.InitalizedDataSize;
        }
        else
        {
            Header->AllocationSize.QuadPart =
                DataAttribute->Resident.DataLength;
            Header->FileSize.QuadPart =
                DataAttribute->Resident.DataLength;
            Header->ValidDataLength.QuadPart =
                DataAttribute->Resident.DataLength;
        }
    }
    else
    {
        Header->AllocationSize.QuadPart = 0;
        Header->FileSize.QuadPart = 0;
        Header->ValidDataLength.QuadPart = 0;
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    if (SizePending)
    {
        if (Header->FileSize.QuadPart < FileSize)
            Header->FileSize.QuadPart = FileSize;
        if (Header->ValidDataLength.QuadPart < ValidDataLength)
            Header->ValidDataLength.QuadPart = ValidDataLength;
    }

    if (FileObject && CcIsFileCached(FileObject))
    {
        CcSetFileSizes(FileObject, (PCC_FILE_SIZES)&Header->AllocationSize);
    }
    /* Cc dereferences its map assuming allocation covers the data. */
    if (Header->AllocationSize.QuadPart < Header->FileSize.QuadPart)
    {
        Header->AllocationSize.QuadPart = Header->FileSize.QuadPart;
    }

}

/*
 * This driver writes data straight into the volume, never through the cache
 * manager, so pages Mm already holds for a stream keep the old contents after
 * any size change or overwrite. Every mutation that bypasses Cc drops the
 * affected range here so a later mapped or cached reader faults in the new
 * bytes. Purging synchronizes against paging I/O; callers hold MainResource
 * at most, so acquiring PagingIoResource here preserves lock order.
 */
BOOLEAN
NtfsPurgeStreamCache(_In_ PFileContextBlock FileCB,
                     _In_ PFILE_OBJECT FileObject,
                     _In_opt_ PLARGE_INTEGER Offset,
                     _In_ ULONG Length)
{
    LARGE_INTEGER PageOffset;
    ULONG PageLength = 0;
    BOOLEAN Purged;

    if (!FileObject->SectionObjectPointer)
        return TRUE;

    if (Offset)
    {
        PageOffset.QuadPart = Offset->QuadPart & ~((LONGLONG)PAGE_SIZE - 1);
        if (Length != 0)
            PageLength = (ULONG)ROUND_TO_PAGES(Offset->QuadPart - PageOffset.QuadPart + Length);
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    Purged = CcPurgeCacheSection(FileObject->SectionObjectPointer, Offset ? &PageOffset : NULL, PageLength, FALSE);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    KeLeaveCriticalRegion();
    return Purged;
}

static
BOOLEAN
NtfsIsFileRecordOpen(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG RecordNumber)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, RecordNumber);
    BOOLEAN Open = FALSE;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    NtfsLockStreamBucket(VolCB, RecordNumber);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if ((StreamCB->FileReference & 0x0000FFFFFFFFFFFFULL) != RecordNumber)
            continue;
        if (ReadAcquire(&StreamCB->UncleanCount) || StreamCB->ShareAccess.OpenCount || StreamCB->DirectExtending ||
            ExIsResourceAcquiredSharedLite(&StreamCB->PagingIoResource) ||
            !ExAcquireResourceExclusiveLite(&StreamCB->PagingIoResource, FALSE))
        {
            Open = TRUE;
            break;
        }
        ExReleaseResourceLite(&StreamCB->PagingIoResource);
    }
    NtfsUnlockStreamBucket(VolCB, RecordNumber);
    return Open;
}

static
VOID
NtfsCountBasicChange(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG FileReference)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    NtfsLockStreamBucket(VolCB, FileReference);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference)
            InterlockedIncrement(&StreamCB->BasicChanges);
    }
    NtfsUnlockStreamBucket(VolCB, FileReference);
}

static
VOID
NtfsMarkFileRecordStreamsDeleted(_In_ PVolumeContextBlock VolCB,
                                 _In_ ULONGLONG RecordNumber)
{
    PLIST_ENTRY Entry;
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, RecordNumber);

    NtfsLockStreamBucket(VolCB, RecordNumber);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if ((StreamCB->FileReference & 0x0000FFFFFFFFFFFFULL) == RecordNumber)
        {
            StreamCB->Deleted = TRUE;
            StreamCB->SizePending = FALSE;
        }
    }
    NtfsUnlockStreamBucket(VolCB, RecordNumber);
}

static
NTSTATUS
NtfsCheckNamespaceAccess(
    _In_ PVolumeContextBlock VolCB,
    _In_ PUNICODE_STRING ParentName,
    _In_opt_ PFILE_OBJECT ParentObject,
    _In_opt_ PNtfsFileRecord ReplacedFile,
    _In_ ACCESS_MASK ParentAccess,
    _In_ KPROCESSOR_MODE AccessMode)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    PPRIVILEGE_SET Privileges = NULL;
    PNtfsFileRecord Parent = NULL;
    PFileContextBlock ParentFileCB;
    ACCESS_MASK GrantedAccess;
    ULONG RemainingNameLength = 0;
    NTSTATUS Status;

    if (AccessMode == KernelMode)
        return STATUS_SUCCESS;
    if (ParentObject && !ReplacedFile)
    {
        ParentFileCB = NtfsGetFileContext(ParentObject);
        return ParentFileCB &&
               (ParentFileCB->DesiredAccess & ParentAccess) == ParentAccess
            ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    }

    SeCaptureSubjectContext(&SubjectContext);
    if (ReplacedFile)
    {
        Status = NtfsCheckRecordAccess(ReplacedFile, &SubjectContext,
                                       DELETE, 0, AccessMode,
                                       &GrantedAccess, &Privileges);
        if (Privileges)
        {
            SeFreePrivileges(Privileges);
            Privileges = NULL;
        }
        if (Status != STATUS_ACCESS_DENIED)
            goto Done;
    }

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(
        NtfsVolumeGetMft(VolCB->DiskVolume), ParentName->Buffer,
        ParentName->Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &Parent);
    if (NT_SUCCESS(Status) &&
        (RemainingNameLength != 0 || !Parent ||
         !(NtfsFileRecordGetHeader(Parent)->Flags & FR_IS_DIRECTORY)))
    {
        Status = STATUS_OBJECT_PATH_NOT_FOUND;
    }
    if (NT_SUCCESS(Status))
        Status = NtfsCheckRecordAccess(Parent, &SubjectContext,
                                       ParentAccess, 0, AccessMode,
                                       &GrantedAccess, &Privileges);

Done:
    if (Privileges)
        SeFreePrivileges(Privileges);
    if (Parent)
        NtfsFileRecordDestroy(Parent);
    SeReleaseSubjectContext(&SubjectContext);
    return Status;
}

static
VOID
NtfsTargetLeaf(_Inout_ PUNICODE_STRING Name)
{
    USHORT End, Start;

    ASSERT(Name->Buffer != NULL);
    ASSERT(Name->Length != 0);
    ASSERT(Name->Length % sizeof(WCHAR) == 0);
    ASSERT(Name->Length <= Name->MaximumLength);

    End = Name->Length / sizeof(WCHAR);
    if (Name->Buffer[End - 1] == L'\\')
        --End;
    Start = End;
    while (Start && Name->Buffer[Start - 1] != L'\\')
        --Start;
    Name->Buffer += Start;
    Name->Length = Name->MaximumLength = (End - Start) * sizeof(WCHAR);
}

static
NTSTATUS
NtfsSetLinkInformation(_In_ PVolumeContextBlock VolCB,
                       _In_ PFileContextBlock FileCB,
                       _In_ PIO_STACK_LOCATION IrpSp,
                       _In_ PFILE_LINK_INFORMATION LinkInfo,
                       _In_ ULONG BufferLength,
                       _In_ KPROCESSOR_MODE AccessMode)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PFILE_OBJECT TargetFileObject;
    PFileContextBlock TargetFileCB = NULL;
    PNtfsFileRecord ExistingRecord = NULL;
    PNtfsFileRecord RefreshedRecord = NULL;
    UNICODE_STRING ParentName;
    UNICODE_STRING LeafName;
    UNICODE_STRING NewName;
    ULONGLONG ExistingRecordNumber;
    ULONGLONG ReplacedReference = 0;
    ULONGLONG ReplacedParentReference = 0;
    ULONG ReplacedAttributes = 0;
    BOOLEAN ReplacedLastLink = FALSE;
    UNICODE_STRING ReplacedName;
    ULONG RemainingNameLength = 0;
    USHORT PrefixLength;
    USHORT Index;
    NTSTATUS Status;
    BOOLEAN RootParent;
    BOOLEAN ReplaceIfExists;
    BOOLEAN ExistingIsDirectory;
    BOOLEAN RecordDeleted = FALSE;
    ULONG LinkAttributes = 0;

    if (BufferLength < FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) || LinkInfo->FileNameLength == 0 ||
        (LinkInfo->FileNameLength & (sizeof(WCHAR) - 1)) != 0 ||
        BufferLength - FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) < LinkInfo->FileNameLength)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (LinkInfo->FileNameLength > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    if (FileCB->IsVolumeOpen || FileCB->FileName.Length <= sizeof(WCHAR) || FileCB->RequestedStream || !FileCB->FileRec)
        return STATUS_INVALID_PARAMETER;
    if (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
        return STATUS_FILE_IS_A_DIRECTORY;
    if (FileCB->DeletePending)
        return STATUS_DELETE_PENDING;
    ReplaceIfExists = IrpSp->Parameters.SetFile.ReplaceIfExists || LinkInfo->ReplaceIfExists;

    LeafName.Buffer = LinkInfo->FileName;
    LeafName.Length = LeafName.MaximumLength = (USHORT)LinkInfo->FileNameLength;
    TargetFileObject = IrpSp->Parameters.SetFile.FileObject;
    if (TargetFileObject)
    {
        TargetFileCB = NtfsGetFileContext(TargetFileObject);
        if (!TargetFileCB || !TargetFileCB->FileRec ||
            !(NtfsFileRecordGetHeader(TargetFileCB->FileRec)->Flags & FR_IS_DIRECTORY))
        {
            return STATUS_INVALID_PARAMETER;
        }
        ParentName = TargetFileCB->FileName;
        NtfsTargetLeaf(&LeafName);
    }
    else
    {
        PWCHAR OldLeafName;
        USHORT OldLeafLength;
        USHORT ParentLength;

        if (!NtfsSplitParentName(&FileCB->FileName, &ParentLength, &OldLeafName, &OldLeafLength))
            return STATUS_OBJECT_PATH_INVALID;
        ParentName.Buffer = FileCB->FileName.Buffer;
        ParentName.Length = ParentLength * sizeof(WCHAR);
    }
    ParentName.MaximumLength = ParentName.Length;

    if (LeafName.Length == 0 || ParentName.Length == 0)
        return STATUS_OBJECT_NAME_INVALID;
    for (Index = 0; Index < LeafName.Length / sizeof(WCHAR); Index++)
    {
        if (LeafName.Buffer[Index] == L'\\' || LeafName.Buffer[Index] == L'/' ||
            (!TargetFileObject && LeafName.Buffer[Index] == L':'))
        {
            return STATUS_OBJECT_NAME_INVALID;
        }
    }

    Status = NtfsCheckNamespaceAccess(VolCB, &ParentName, TargetFileObject,
                                      NULL, FILE_ADD_FILE, AccessMode);
    if (!NT_SUCCESS(Status))
        return Status;
    if (FileCB->Txf)
        return NtfsTxfRename(VolCB, FileCB, TargetFileObject ? TargetFileCB : NULL, &LeafName, ReplaceIfExists, TRUE);

    RootParent = ParentName.Length == sizeof(WCHAR) && ParentName.Buffer[0] == L'\\';
    if ((ULONG)ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    NewName.Length = ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length;
    NewName.MaximumLength = NewName.Length;
    NewName.Buffer = ExAllocatePoolWithTag(PagedPool, NewName.Length, TAG_NTFS);
    if (!NewName.Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    PrefixLength = RootParent ? 0 : ParentName.Length;
    if (PrefixLength)
        RtlCopyMemory(NewName.Buffer, ParentName.Buffer, PrefixLength);
    NewName.Buffer[PrefixLength / sizeof(WCHAR)] = L'\\';
    RtlCopyMemory((PUCHAR)NewName.Buffer + PrefixLength + sizeof(WCHAR), LeafName.Buffer, LeafName.Length);
    Status = NtfsTxfCheckNewName(VolCB, &NewName);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
        return Status;
    }

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, NewName.Buffer, NewName.Length / sizeof(WCHAR), TRUE,
                                                         &RemainingNameLength, &ExistingRecord);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0 && ExistingRecord)
    {
        NtfsFileBasicInformation ReplacedBasic;

        ExistingRecordNumber = NtfsFileRecordGetNumber(ExistingRecord);
        ExistingIsDirectory = !!(NtfsFileRecordGetHeader(ExistingRecord)->Flags & FR_IS_DIRECTORY);
        ReplacedReference = NtfsFileRecordGetReference(ExistingRecord);
        ReplacedLastLink = NtfsFileRecordGetLinkCount(ExistingRecord) <= 1;
        RtlZeroMemory(&ReplacedBasic, sizeof(ReplacedBasic));
        if (NT_SUCCESS(NtfsFileRecordGetBasicInformation(ExistingRecord, &ReplacedBasic)))
            ReplacedAttributes = ReplacedBasic.FileAttributes;
        ReplacedName = LeafName;
        ReplacedParentReference = TargetFileCB ? NtfsFileRecordGetReference(TargetFileCB->FileRec) :
                                 FileCB->NativeCcb.Lcb && FileCB->NativeCcb.Lcb->ParentScb ?
                                     CONTAINING_RECORD(FileCB->NativeCcb.Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference : 0;
        if (ReplaceIfExists &&
            ExistingRecordNumber != NtfsFileRecordGetNumber(FileCB->FileRec) &&
            !ExistingIsDirectory)
        {
            Status = NtfsCheckNamespaceAccess(VolCB, &ParentName, NULL,
                                              ExistingRecord, FILE_DELETE_CHILD, AccessMode);
            if (!NT_SUCCESS(Status))
            {
                NtfsFileRecordDestroy(ExistingRecord);
                ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
                return Status;
            }
        }
        NtfsFileRecordDestroy(ExistingRecord);
        ExistingRecord = NULL;

        if (!ReplaceIfExists)
        {
            ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
            return STATUS_OBJECT_NAME_COLLISION;
        }
        if (ExistingRecordNumber == NtfsFileRecordGetNumber(FileCB->FileRec))
        {
            Status = NtfsMasterFileTableRenameFile(Mft, NewName.Buffer, NewName.Length / sizeof(WCHAR),
                                                   NewName.Buffer, NewName.Length / sizeof(WCHAR));
            if (NT_SUCCESS(Status))
            {
                NtfsEvictCachedRecord(VolCB, NewName.Buffer, NewName.Length / sizeof(WCHAR), FALSE);
            }
            goto RefreshRecord;
        }
        if (ExistingIsDirectory || NtfsIsFileRecordOpen(VolCB, ExistingRecordNumber))
        {
            ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
            return STATUS_ACCESS_DENIED;
        }

        Status = NtfsMasterFileTableDeleteFileEx(Mft, NewName.Buffer, NewName.Length / sizeof(WCHAR), FALSE,
                                                NULL, TRUE, &RecordDeleted);
        if (RecordDeleted)
            NtfsMarkFileRecordStreamsDeleted(VolCB, ExistingRecordNumber);
        NtfsEvictCachedRecord(VolCB, NewName.Buffer, (USHORT)(NewName.Length / sizeof(WCHAR)), RecordDeleted);
        NtfsEvictCachedRecordsOfFile(VolCB, ExistingRecordNumber);
        InterlockedIncrement(&VolCB->DirGeneration);
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
            return Status;
        }
        NtfsUsnCloseDeletedFile(VolCB, ReplacedReference, ReplacedParentReference, &ReplacedName,
                                ReplacedAttributes, ReplacedLastLink);
    }
    else if (ExistingRecord)
    {
        NtfsFileRecordDestroy(ExistingRecord);
    }

    if (NtfsUsnActive(VolCB))
    {
        NtfsFileBasicInformation LinkBasic;

        if (NT_SUCCESS(NtfsFileRecordGetBasicInformation(FileCB->FileRec, &LinkBasic)))
            LinkAttributes = LinkBasic.FileAttributes;
    }
    Status = NtfsMasterFileTableCreateHardLink(Mft, FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR),
                                               NewName.Buffer, NewName.Length / sizeof(WCHAR));
    if (NT_SUCCESS(Status) && NtfsUsnActive(VolCB))
    {
        PNTFS_NATIVE_LCB Lcb = FileCB->NativeCcb.Lcb;
        NTFS_USN_LINK Link;

        Link.ParentReference = TargetFileCB ? NtfsFileRecordGetReference(TargetFileCB->FileRec) :
                               Lcb && Lcb->ParentScb ?
                                   CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference : 0;
        Link.Name = &LeafName;
        Link.FileAttributes = LinkAttributes;
        NtfsUsnPostChange(VolCB, FileCB, USN_REASON_HARD_LINK_CHANGE, Link.ParentReference ? &Link : NULL);
    }
RefreshRecord:
    if (NT_SUCCESS(Status))
    {
        NtfsEvictCachedRecord(VolCB, FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR), FALSE);
        NtfsForgetMissingName(VolCB, NewName.Buffer, NewName.Length / sizeof(WCHAR));
        InterlockedIncrement(&VolCB->DirGeneration);

        RemainingNameLength = 0;
        if (NT_SUCCESS(NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, FileCB->FileName.Buffer,
                                                                   FileCB->FileName.Length / sizeof(WCHAR), TRUE,
                                                                   &RemainingNameLength, &RefreshedRecord)) &&
            RemainingNameLength == 0)
        {
            Status = NtfsFileRecordRefresh(FileCB->FileRec, RefreshedRecord);
        }
        if (RefreshedRecord)
            NtfsFileRecordDestroy(RefreshedRecord);
    }

    ExFreePoolWithTag(NewName.Buffer, TAG_NTFS);
    return Status;
}

static
VOID
NtfsFreeRenameNames(_In_opt_ PFileContextBlock* Files,
                     _In_opt_ PUNICODE_STRING Names,
                     _In_ SIZE_T Count)
{
    SIZE_T Index;

    if (Names)
    {
        for (Index = 0; Index < Count; Index++)
        {
            if (Names[Index].Buffer)
                ExFreePoolWithTag(Names[Index].Buffer, TAG_NTFS);
        }
        ExFreePoolWithTag(Names, TAG_NTFS);
    }
    if (Files)
        ExFreePoolWithTag(Files, TAG_NTFS);
}

static
BOOLEAN
NtfsIsBelowRenamedName(_In_ PFileContextBlock Other,
                       _In_ PCUNICODE_STRING OldName)
{
    UNICODE_STRING Head;
    WCHAR Next;

    if (!(Other->CreateOptions & FILE_OPEN_BY_FILE_ID) || Other->NativeCcb.Lcb ||
        OldName->Length == 0 || Other->FileName.Length < OldName->Length)
    {
        return FALSE;
    }
    Head.Buffer = Other->FileName.Buffer;
    Head.Length = Head.MaximumLength = OldName->Length;
    if (!RtlEqualUnicodeString(&Head, OldName, TRUE))
        return FALSE;
    if (Other->FileName.Length == OldName->Length)
        return TRUE;
    Next = Other->FileName.Buffer[OldName->Length / sizeof(WCHAR)];
    return Next == L'\\' || Next == L':';
}

static
SIZE_T
NtfsCollectOpenByIdBelow(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB,
                         _Out_writes_opt_(Capacity) PFileContextBlock* Files,
                         _In_ SIZE_T Capacity)
{
    PLIST_ENTRY StreamEntry;
    ULONG Bucket;
    SIZE_T Found = 0;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    /* Only opens without a link can be named below another file, and none come or go under the exclusive lock */
    if (ReadAcquire(&VolCB->LinklessOpenCount) == 0)
        return 0;
    NtfsLockAllStreamBuckets(VolCB);
    for (Bucket = 0; Bucket < NTFS_STREAM_HASH_BUCKETS; Bucket++)
    {
        for (StreamEntry = VolCB->StreamHash[Bucket].Flink;
             StreamEntry != &VolCB->StreamHash[Bucket];
             StreamEntry = StreamEntry->Flink)
        {
            PStreamContextBlock Stream = CONTAINING_RECORD(StreamEntry, StreamContextBlock, HashEntry);
            PLIST_ENTRY CcbEntry;

            for (CcbEntry = Stream->NativeScb.CcbList.Flink;
                 CcbEntry != &Stream->NativeScb.CcbList;
                 CcbEntry = CcbEntry->Flink)
            {
                PFileContextBlock Other =
                    CONTAINING_RECORD(CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry),
                                      FileContextBlock,
                                      NativeCcb);

                if (Other == FileCB || !NtfsIsBelowRenamedName(Other, &FileCB->FileName))
                    continue;
                if (Files && Found < Capacity)
                    Files[Found] = Other;
                Found++;
            }
        }
    }
    NtfsUnlockAllStreamBuckets(VolCB);
    return Files ? min(Found, Capacity) : Found;
}

static
NTSTATUS
NtfsPrepareRenameNames(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB,
                        _In_opt_ PNTFS_NATIVE_LCB Lcb,
                        _In_ PUNICODE_STRING NewName,
                        _Out_ PFileContextBlock** Files,
                        _Out_ PUNICODE_STRING* Names,
                        _Out_ PSIZE_T Count)
{
    PLIST_ENTRY Entry;
    SIZE_T Index = 1, LinkCount, ById;
    NTSTATUS Status = STATUS_SUCCESS;

    *Files = NULL;
    *Names = NULL;
    *Count = 1;
    if (Lcb)
    {
        for (Entry = Lcb->CcbList.Flink; Entry != &Lcb->CcbList; Entry = Entry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, LcbEntry);

            if (Ccb != &FileCB->NativeCcb)
                (*Count)++;
        }
    }
    LinkCount = *Count;
    ById = NtfsCollectOpenByIdBelow(VolCB, FileCB, NULL, 0);
    if (ById > MAXULONG_PTR / sizeof(**Files) - *Count)
        return STATUS_INSUFFICIENT_RESOURCES;
    *Count += ById;
    if (*Count > MAXULONG_PTR / sizeof(**Files) ||
        *Count > MAXULONG_PTR / sizeof(**Names))
        return STATUS_INSUFFICIENT_RESOURCES;
    *Files = ExAllocatePoolWithTag(PagedPool, *Count * sizeof(**Files), TAG_NTFS);
    *Names = ExAllocatePoolZero(PagedPool, *Count * sizeof(**Names), TAG_NTFS);
    if (!*Files || !*Names)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Failure;
    }
    (*Files)[0] = FileCB;
    if (Lcb)
    {
        for (Entry = Lcb->CcbList.Flink; Entry != &Lcb->CcbList; Entry = Entry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, LcbEntry);

            if (Ccb != &FileCB->NativeCcb)
                (*Files)[Index++] = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb);
        }
    }
    *Count = LinkCount + NtfsCollectOpenByIdBelow(VolCB, FileCB, *Files + LinkCount, ById);
    for (Index = 0; Index < *Count; Index++)
    {
        PFileContextBlock Other = (*Files)[Index];
        ULONG Offset;
        ULONG SuffixLength;
        ULONG Length;

        if (Index >= LinkCount)
        {
            Offset = FileCB->FileName.Length / sizeof(WCHAR);
        }
        else
        {
            for (Offset = 0; Offset < Other->FileName.Length / sizeof(WCHAR); Offset++)
            {
                if (Other->FileName.Buffer[Offset] == L':')
                    break;
            }
        }
        SuffixLength = Other->FileName.Length - Offset * sizeof(WCHAR);
        Length = NewName->Length + SuffixLength;
        if (Length > MAXUSHORT)
        {
            Status = STATUS_NAME_TOO_LONG;
            goto Failure;
        }
        (*Names)[Index].Buffer = ExAllocatePoolWithTag(PagedPool, Length, TAG_NTFS);
        if (!(*Names)[Index].Buffer)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Failure;
        }
        RtlCopyMemory((*Names)[Index].Buffer, NewName->Buffer, NewName->Length);
        RtlCopyMemory((PUCHAR)(*Names)[Index].Buffer + NewName->Length,
                      Other->FileName.Buffer + Offset, SuffixLength);
        (*Names)[Index].Length = (*Names)[Index].MaximumLength = (USHORT)Length;
    }
    return STATUS_SUCCESS;

Failure:
    NtfsFreeRenameNames(*Files, *Names, *Count);
    *Files = NULL;
    *Names = NULL;
    *Count = 0;
    return Status;
}

static
NTSTATUS
NtfsCaptureNotifyName(_In_ PVolumeContextBlock VolCB,
                      _In_ PFileContextBlock FileCB)
{
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR) - 1;
    ULONG Length = 0;
    PWCHAR Buffer;
    PWCHAR Name;
    PWCHAR OldName;
    NTSTATUS Status;

    Buffer = ExAllocatePoolWithTag(PagedPool, MAXUSHORT, TAG_NTFS);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsMasterFileTableGetPathFromFileReference(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                         FileCB->StreamCB->FileReference,
                                                         Buffer,
                                                         Capacity,
                                                         &Length);
    if (NT_SUCCESS(Status) && Length == 0)
        Status = STATUS_OBJECT_PATH_INVALID;
    if (NT_SUCCESS(Status))
    {
        Name = ExAllocatePoolWithTag(PagedPool, Length * sizeof(WCHAR), TAG_NTFS);
        if (!Name)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        else
        {
            RtlCopyMemory(Name, Buffer, Length * sizeof(WCHAR));
            OldName = FileCB->NotifyName.Buffer;
            FileCB->NotifyName.Buffer = Name;
            FileCB->NotifyName.Length = (USHORT)(Length * sizeof(WCHAR));
            FileCB->NotifyName.MaximumLength = FileCB->NotifyName.Length;
            if (OldName)
                ExFreePoolWithTag(OldName, TAG_NTFS);
        }
    }
    ExFreePoolWithTag(Buffer, TAG_NTFS);
    return Status;
}

VOID
NtfsReportNameChange(_In_ PVolumeContextBlock VolCB,
                     _In_ ULONGLONG ParentReference,
                     _In_ PCUNICODE_STRING LeafName,
                     _In_ ULONG FilterMatch,
                     _In_ ULONG Action)
{
    ULONG Capacity = MAXUSHORT / sizeof(WCHAR) - 1;
    ULONG Length = 0;
    UNICODE_STRING FullName;
    PWCHAR Buffer;

    if (!VolCB->NotifySync || !VolCB->DiskVolume || LeafName->Length == 0 ||
        IsListEmpty(&VolCB->NotifyList))
    {
        return;
    }
    Buffer = ExAllocatePoolWithTag(PagedPool, MAXUSHORT, TAG_NTFS);
    if (!Buffer)
        return;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (NT_SUCCESS(NtfsMasterFileTableGetPathFromFileReference(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                               ParentReference,
                                                               Buffer,
                                                               Capacity,
                                                               &Length)) &&
        Length != 0 &&
        Length + 1 + LeafName->Length / sizeof(WCHAR) <= Capacity)
    {
        if (Length != 1)
            Buffer[Length++] = L'\\';
        RtlCopyMemory(&Buffer[Length], LeafName->Buffer, LeafName->Length);
        FullName.Buffer = Buffer;
        FullName.Length = (USHORT)(Length * sizeof(WCHAR) + LeafName->Length);
        FullName.MaximumLength = FullName.Length;
        FsRtlNotifyFullReportChange(VolCB->NotifySync,
                                    &VolCB->NotifyList,
                                    (PSTRING)&FullName,
                                    (USHORT)(Length * sizeof(WCHAR)),
                                    NULL,
                                    NULL,
                                    FilterMatch,
                                    Action,
                                    NULL);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
    ExFreePoolWithTag(Buffer, TAG_NTFS);
}

VOID
NtfsReportFileChange(_In_ PVolumeContextBlock VolCB,
                     _In_ PFileContextBlock FileCB,
                     _In_ ULONG FilterMatch,
                     _In_ ULONG Action)
{
    PNTFS_NATIVE_LCB Lcb;

    if (!VolCB->NotifySync || IsListEmpty(&VolCB->NotifyList))
        return;
    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    Lcb = FileCB->NativeCcb.Lcb;
    if (Lcb)
    {
        NtfsReportNameChange(VolCB,
                             CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference,
                             &Lcb->FileName,
                             FilterMatch,
                             Action);
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();
}

static
NTSTATUS
NtfsCheckReplacedReadOnly(_In_ PNtfsFileRecord ReplacedFile,
                          _In_ ULONG RenameFlags,
                          _In_ KPROCESSOR_MODE AccessMode)
{
    SECURITY_SUBJECT_CONTEXT SubjectContext;
    NtfsFileBasicInformation Basic;
    PPRIVILEGE_SET Privileges = NULL;
    ACCESS_MASK GrantedAccess;
    NTSTATUS Status;

    Status = NtfsFileRecordGetBasicInformation(ReplacedFile, &Basic);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(Basic.FileAttributes & FILE_ATTRIBUTE_READONLY))
        return STATUS_SUCCESS;
    if (!(RenameFlags & FILE_RENAME_IGNORE_READONLY_ATTRIBUTE))
        return STATUS_ACCESS_DENIED;
    if (AccessMode == KernelMode)
        return STATUS_SUCCESS;

    SeCaptureSubjectContext(&SubjectContext);
    Status = NtfsCheckRecordAccess(ReplacedFile, &SubjectContext, FILE_WRITE_ATTRIBUTES, 0,
                                   AccessMode, &GrantedAccess, &Privileges);
    if (Privileges)
        SeFreePrivileges(Privileges);
    SeReleaseSubjectContext(&SubjectContext);
    return Status;
}

typedef struct _NTFS_STREAM_RENAME
{
    PFileContextBlock File;
    UNICODE_STRING FileName;
    PWSTR StreamName;
} NTFS_STREAM_RENAME, *PNTFS_STREAM_RENAME;

static
BOOLEAN
NtfsIsValidStreamComponent(_In_reads_(Length) PCWSTR Name,
                           _In_ USHORT Length)
{
    USHORT Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Name[Index] == L'\\' || Name[Index] == L'/' || Name[Index] == L':' || Name[Index] == UNICODE_NULL)
            return FALSE;
    }
    return TRUE;
}

static
PStreamContextBlock
NtfsFindDataStreamContext(_In_ PVolumeContextBlock VolCB,
                          _In_ ULONGLONG FileReference,
                          _In_ PCUNICODE_STRING StreamName)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, FileReference);
    PLIST_ENTRY Entry;

    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

        if (StreamCB->FileReference == FileReference && StreamCB->RequestedType == TypeData &&
            RtlEqualUnicodeString(&StreamCB->RequestedStream, StreamName, TRUE))
        {
            return StreamCB;
        }
    }
    return NULL;
}

static
VOID
NtfsFreeStreamRenames(_In_opt_ PNTFS_STREAM_RENAME Renames,
                      _In_ SIZE_T Count)
{
    SIZE_T Index;

    if (!Renames)
        return;
    for (Index = 0; Index < Count; Index++)
    {
        if (Renames[Index].FileName.Buffer)
            ExFreePoolWithTag(Renames[Index].FileName.Buffer, TAG_NTFS);
        if (Renames[Index].StreamName)
            ExFreePoolWithTag(Renames[Index].StreamName, TAG_NTFS);
    }
    ExFreePoolWithTag(Renames, TAG_NTFS);
}

static
NTSTATUS
NtfsPrepareStreamRenames(_In_ PStreamContextBlock StreamCB,
                         _In_ PCUNICODE_STRING NewStream,
                         _Out_ PNTFS_STREAM_RENAME* Renames,
                         _Out_ PSIZE_T Count)
{
    PNTFS_STREAM_RENAME List;
    PLIST_ENTRY Entry;
    SIZE_T Total = 0;
    SIZE_T Index = 0;

    *Renames = NULL;
    *Count = 0;
    for (Entry = StreamCB->NativeScb.CcbList.Flink; Entry != &StreamCB->NativeScb.CcbList; Entry = Entry->Flink)
        Total++;
    if (!Total)
        return STATUS_SUCCESS;
    if (Total > MAXULONG_PTR / sizeof(*List))
        return STATUS_INSUFFICIENT_RESOURCES;
    List = ExAllocatePoolZero(PagedPool, Total * sizeof(*List), TAG_NTFS);
    if (!List)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (Entry = StreamCB->NativeScb.CcbList.Flink;
         Entry != &StreamCB->NativeScb.CcbList && Index < Total;
         Entry = Entry->Flink, Index++)
    {
        PFileContextBlock Other =
            CONTAINING_RECORD(CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry), FileContextBlock, NativeCcb);
        USHORT Base = 0;
        ULONG Length;

        List[Index].File = Other;
        while (Base < Other->FileName.Length / sizeof(WCHAR) && Other->FileName.Buffer[Base] != L':')
            Base++;
        Length = Base * sizeof(WCHAR) + (NewStream->Length ? sizeof(WCHAR) + NewStream->Length : 0);
        if (Length > MAXUSHORT)
        {
            NtfsFreeStreamRenames(List, Total);
            return STATUS_NAME_TOO_LONG;
        }
        List[Index].FileName.Buffer = ExAllocatePoolWithTag(PagedPool, max(Length, sizeof(WCHAR)), TAG_NTFS);
        if (NewStream->Length)
            List[Index].StreamName = ExAllocatePoolWithTag(PagedPool, NewStream->Length + sizeof(WCHAR), TAG_NTFS);
        if (!List[Index].FileName.Buffer || (NewStream->Length && !List[Index].StreamName))
        {
            NtfsFreeStreamRenames(List, Total);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlCopyMemory(List[Index].FileName.Buffer, Other->FileName.Buffer, Base * sizeof(WCHAR));
        if (NewStream->Length)
        {
            List[Index].FileName.Buffer[Base] = L':';
            RtlCopyMemory(List[Index].FileName.Buffer + Base + 1, NewStream->Buffer, NewStream->Length);
            RtlCopyMemory(List[Index].StreamName, NewStream->Buffer, NewStream->Length);
            List[Index].StreamName[NewStream->Length / sizeof(WCHAR)] = UNICODE_NULL;
        }
        List[Index].FileName.Length = List[Index].FileName.MaximumLength = (USHORT)Length;
    }

    *Renames = List;
    *Count = Index;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsRenameStream(_In_ PVolumeContextBlock VolCB,
                 _In_ PFileContextBlock FileCB,
                 _In_ PFILE_OBJECT FileObject,
                 _In_ PCUNICODE_STRING NewStreamName,
                 _In_ BOOLEAN ReplaceIfExists)
{
    static const UNICODE_STRING DataType = RTL_CONSTANT_STRING(L"$DATA");
    static const UNICODE_STRING IndexType = RTL_CONSTANT_STRING(L"$INDEX_ALLOCATION");
    UNICODE_STRING StreamName;
    UNICODE_STRING TypeName;
    UNICODE_STRING OldStream;
    PNTFS_STREAM_RENAME Renames = NULL;
    PStreamContextBlock StreamCB = FileCB->StreamCB;
    PStreamContextBlock TargetCB;
    PWSTR NewName = NULL;
    SIZE_T RenameCount = 0;
    SIZE_T Index;
    USHORT Characters = NewStreamName->Length / sizeof(WCHAR);
    USHORT Colons = 0;
    USHORT Split;
    BOOLEAN IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    BOOLEAN DirectoryStream;
    NTSTATUS Status;

    for (Index = 0; Index < Characters; Index++)
    {
        if (NewStreamName->Buffer[Index] == L':')
            Colons++;
    }
    Split = 1;
    while (Split < Characters && NewStreamName->Buffer[Split] != L':')
        Split++;
    StreamName.Buffer = NewStreamName->Buffer + 1;
    StreamName.Length = StreamName.MaximumLength = (USHORT)((Split - 1) * sizeof(WCHAR));
    TypeName.Buffer = NewStreamName->Buffer + min(Split + 1, Characters);
    TypeName.Length = TypeName.MaximumLength =
        (USHORT)((Characters > Split ? Characters - Split - 1 : 0) * sizeof(WCHAR));

    if (NewStreamName->Buffer[Characters - 1] == L':' || Colons > 3 ||
        !NtfsIsValidStreamComponent(StreamName.Buffer, StreamName.Length / sizeof(WCHAR)) ||
        !NtfsIsValidStreamComponent(TypeName.Buffer, TypeName.Length / sizeof(WCHAR)) ||
        (!StreamName.Length && !TypeName.Length) ||
        StreamName.Length > 255 * sizeof(WCHAR) ||
        (!StreamName.Length && IsDirectory))
    {
        return STATUS_INVALID_PARAMETER;
    }

    DirectoryStream = IsDirectory && !(FileCB->RequestedStream && FileCB->RequestedStream[0]);
    if (TypeName.Length &&
        !RtlEqualUnicodeString(&TypeName, DirectoryStream ? &IndexType : &DataType, TRUE))
    {
        return STATUS_OBJECT_TYPE_MISMATCH;
    }
    if (DirectoryStream || FileCB->RequestedType != TypeData || !StreamCB)
        return STATUS_INVALID_PARAMETER;

    RtlInitUnicodeString(&OldStream, FileCB->RequestedStream && FileCB->RequestedStream[0] ? FileCB->RequestedStream : NULL);
    if (RtlEqualUnicodeString(&StreamName, &OldStream, TRUE))
        return STATUS_SUCCESS;

    NtfsLockStreamBucket(VolCB, StreamCB->FileReference);
    TargetCB = NtfsFindDataStreamContext(VolCB, StreamCB->FileReference, &StreamName);
    Status = (ReplaceIfExists && TargetCB && TargetCB->UncleanCount) ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
    NtfsUnlockStreamBucket(VolCB, StreamCB->FileReference);
    if (!NT_SUCCESS(Status))
        return Status;

    if (StreamName.Length)
    {
        NewName = ExAllocatePoolWithTag(PagedPool, StreamName.Length + sizeof(WCHAR), TAG_NTFS);
        if (!NewName)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(NewName, StreamName.Buffer, StreamName.Length);
        NewName[StreamName.Length / sizeof(WCHAR)] = UNICODE_NULL;
    }
    Status = NtfsPrepareStreamRenames(StreamCB, &StreamName, &Renames, &RenameCount);
    if (NT_SUCCESS(Status))
        Status = NtfsFileRecordRenameDataStream(FileCB->FileRec, OldStream.Length ? FileCB->RequestedStream : NULL,
                                                NewName, ReplaceIfExists);
    if (!NT_SUCCESS(Status))
    {
        NtfsFreeStreamRenames(Renames, RenameCount);
        if (NewName)
            ExFreePoolWithTag(NewName, TAG_NTFS);
        return Status;
    }

    for (Index = 0; Index < RenameCount; Index++)
    {
        PFileContextBlock Other = Renames[Index].File;

        NtfsEvictCachedRecord(VolCB, Other->FileName.Buffer, Other->FileName.Length / sizeof(WCHAR), FALSE);
        if (Other->FileName.Buffer != Other->InlineFileName)
            ExFreePoolWithTag(Other->FileName.Buffer, TAG_NTFS);
        Other->FileName = Renames[Index].FileName;
        Other->NativeCcb.FileName = Other->FileName;
        Renames[Index].FileName.Buffer = NULL;
        if (Other->RequestedStream)
            ExFreePool(Other->RequestedStream);
        Other->RequestedStream = Renames[Index].StreamName;
        Renames[Index].StreamName = NULL;
    }
    NtfsFreeStreamRenames(Renames, RenameCount);

    NtfsLockStreamBucket(VolCB, StreamCB->FileReference);
    TargetCB = NtfsFindDataStreamContext(VolCB, StreamCB->FileReference, &StreamName);
    if (TargetCB && TargetCB != StreamCB)
    {
        TargetCB->Deleted = TRUE;
        TargetCB->RequestedType = TypeAttributeEndMarker;
    }
    if (StreamCB->RequestedStream.Buffer)
        ExFreePool(StreamCB->RequestedStream.Buffer);
    StreamCB->RequestedStream.Buffer = NewName;
    StreamCB->RequestedStream.Length = StreamName.Length;
    StreamCB->RequestedStream.MaximumLength = NewName ? StreamName.Length + sizeof(WCHAR) : 0;
    NtfsUnlockStreamBucket(VolCB, StreamCB->FileReference);

    InterlockedIncrement(&VolCB->DirGeneration);
    InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
    return STATUS_SUCCESS;
}

static
BOOLEAN
NtfsCollectReplacementRecordsLocked(_In_ PVolumeContextBlock VolCB,
                                    _In_ ULONGLONG TargetReference,
                                    _Inout_updates_(Capacity) PNtfsFileRecord *Records,
                                    _In_ SIZE_T Capacity,
                                    _Out_ PNtfsFileRecord *Canonical,
                                    _Out_ PStreamContextBlock *ImageStream)
{
    PLIST_ENTRY Bucket = NtfsStreamHashBucket(VolCB, TargetReference);
    PLIST_ENTRY Entry;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(NtfsStreamBucketLock(VolCB, TargetReference)->Owner == KeGetCurrentThread());
    ASSERT(Capacity && !(Capacity & (Capacity - 1)));
    *Canonical = NULL;
    *ImageStream = NULL;
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
    {
        PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);
        PLIST_ENTRY CcbEntry;

        if (StreamCB->FileReference != TargetReference)
            continue;
        if (!*ImageStream && StreamCB->RequestedType == TypeData && !StreamCB->RequestedStream.Length)
            *ImageStream = StreamCB;
        for (CcbEntry = StreamCB->NativeScb.CcbList.Flink;
             CcbEntry != &StreamCB->NativeScb.CcbList;
             CcbEntry = CcbEntry->Flink)
        {
            PNTFS_NATIVE_CCB Ccb = CONTAINING_RECORD(CcbEntry, NTFS_NATIVE_CCB, StreamEntry);
            PNtfsFileRecord Record = CONTAINING_RECORD(Ccb, FileContextBlock, NativeCcb)->FileRec;
            SIZE_T Start, Slot;

            if (!Record)
                continue;
            if (!*Canonical)
                *Canonical = Record;
            Start = Slot = ((ULONG_PTR)Record >> 4) & (Capacity - 1);
            while (Records[Slot] && Records[Slot] != Record)
            {
                Slot = (Slot + 1) & (Capacity - 1);
                if (Slot == Start)
                    return FALSE;
            }
            Records[Slot] = Record;
        }
    }
    if (*ImageStream)
        (*ImageStream)->ReferenceCount++;
    return TRUE;
}

static
NTSTATUS
NtfsUnlinkReplacedTarget(_In_ PVolumeContextBlock VolCB,
                         _In_ PUNICODE_STRING Name,
                         _In_ ULONGLONG RecordNumber,
                         _In_ BOOLEAN IsDirectory,
                         _In_ PStreamContextBlock Parent,
                         _In_ PCUNICODE_STRING Leaf)
{
    PNtfsMasterFileTable Mft = NtfsVolumeGetMft(VolCB->DiskVolume);
    PStreamContextBlock ImageStream = NULL;
    PNtfsFileRecord Target = NULL;
    PNtfsFileRecord LocalRecords[8] = {0};
    PNtfsFileRecord *Records = LocalRecords;
    PNtfsFileRecord Canonical;
    SIZE_T Capacity = RTL_NUMBER_OF(LocalRecords);
    SIZE_T Index;
    PLIST_ENTRY Bucket;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    ULONGLONG TargetReference;
    ULONG RemainingNameLength = 0;
    BOOLEAN RecordDeleted = FALSE;
    BOOLEAN LastLink;
    NTSTATUS Status;

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), TRUE,
                                                         &RemainingNameLength, &Target);
    if (NT_SUCCESS(Status) && (RemainingNameLength || !Target || NtfsFileRecordGetNumber(Target) != RecordNumber))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!NT_SUCCESS(Status))
    {
        if (Target)
            NtfsFileRecordDestroy(Target);
        return Status;
    }
    LastLink = NtfsFileRecordGetLinkCount(Target) <= 1;
    ASSERT(IsDirectory == !!(NtfsFileRecordGetHeader(Target)->Flags & FR_IS_DIRECTORY));
    ASSERT(!IsDirectory || LastLink);
    TargetReference = NtfsFileRecordGetReference(Target);
    ASSERT((TargetReference & 0x0000FFFFFFFFFFFFULL) == RecordNumber);

    Bucket = NtfsStreamHashBucket(VolCB, TargetReference);
    for (;;)
    {
        BOOLEAN Collected;

        NtfsLockStreamBucket(VolCB, TargetReference);
        Collected = NtfsCollectReplacementRecordsLocked(VolCB, TargetReference, Records, Capacity,
                                                        &Canonical, &ImageStream);
        NtfsUnlockStreamBucket(VolCB, TargetReference);
        if (Collected)
            break;
        if (Records != LocalRecords)
            ExFreePoolWithTag(Records, TAG_NTFS);
        if (Capacity > MAXULONG_PTR / 2 / sizeof(*Records))
        {
            NtfsFileRecordDestroy(Target);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Capacity *= 2;
        Records = ExAllocatePoolZero(PagedPool, Capacity * sizeof(*Records), TAG_NTFS);
        if (!Records)
        {
            NtfsFileRecordDestroy(Target);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    if (ImageStream)
    {
        if (LastLink && !MmFlushImageSection(&ImageStream->SectionObjectPointers, MmFlushForDelete))
            Status = STATUS_ACCESS_DENIED;
        NtfsDereferenceStreamContext(VolCB, ImageStream);
    }

    if (NT_SUCCESS(Status))
    {
        Status = LastLink
            ? NtfsMasterFileTableUnlinkFile(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), IsDirectory,
                                            Canonical)
            : NtfsMasterFileTableDeleteFileEx(Mft, Name->Buffer, Name->Length / sizeof(WCHAR), FALSE,
                                              Canonical, FALSE, &RecordDeleted);
        for (Index = 0; NT_SUCCESS(Status) && Index < Capacity; Index++)
        {
            if (Records[Index] && Records[Index] != Canonical)
                (void)NtfsFileRecordRefresh(Records[Index], Canonical);
        }
    }
    if (Records != LocalRecords)
        ExFreePoolWithTag(Records, TAG_NTFS);
    NtfsFileRecordDestroy(Target);
    NtfsEvictCachedRecord(VolCB, Name->Buffer, (USHORT)(Name->Length / sizeof(WCHAR)), FALSE);
    NtfsEvictCachedRecordsOfFile(VolCB, TargetReference);
    InterlockedIncrement(&VolCB->DirGeneration);
    if (!NT_SUCCESS(Status))
        return Status;

    if (LastLink)
    {
        NtfsLockStreamBucket(VolCB, TargetReference);
        for (Entry = Bucket->Flink; Entry != Bucket; Entry = Entry->Flink)
        {
            PStreamContextBlock StreamCB = CONTAINING_RECORD(Entry, StreamContextBlock, HashEntry);

            if (StreamCB->FileReference == TargetReference)
            {
                StreamCB->DeletePending = TRUE;
                WriteBooleanRelease(&StreamCB->Unlinked, TRUE);
            }
        }
        NtfsUnlockStreamBucket(VolCB, TargetReference);
    }

    Bucket = NtfsLinkHashBucket(VolCB, &Parent->NativeScb, Leaf);
    for (Entry = Bucket->Flink; Entry != Bucket; Entry = Next)
    {
        PNTFS_LCB_ENTRY LinkEntry = CONTAINING_RECORD(Entry, NTFS_LCB_ENTRY, HashEntry);

        Next = Entry->Flink;
        if (LinkEntry->Lcb.ParentScb == &Parent->NativeScb &&
            RtlEqualUnicodeString(&LinkEntry->Lcb.FileName, Leaf, TRUE))
        {
            RemoveEntryList(&LinkEntry->Lcb.ParentEntry);
            InitializeListHead(&LinkEntry->Lcb.ParentEntry);
            RemoveEntryList(&LinkEntry->HashEntry);
            InitializeListHead(&LinkEntry->HashEntry);
        }
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSetRenameInformation(_In_ PVolumeContextBlock VolCB,
                         _In_ PFileContextBlock FileCB,
                         _In_ PFILE_OBJECT FileObject,
                         _In_ PIO_STACK_LOCATION IrpSp,
                         _In_ PFILE_RENAME_INFORMATION RenameInfo,
                         _In_ ULONG BufferLength,
                         _In_ KPROCESSOR_MODE AccessMode)
{
    PFILE_OBJECT TargetFileObject;
    PFileContextBlock TargetFileCB = NULL;
    PNtfsFileRecord RefreshedRecord = NULL;
    PNtfsFileRecord ExistingRecord = NULL;
    UNICODE_STRING ParentName;
    UNICODE_STRING LeafName;
    UNICODE_STRING NewName;
    PWCHAR NameBuffer;
    PNTFS_NATIVE_LCB Lcb = NULL;
    PStreamContextBlock NewParent = NULL;
    UNICODE_STRING NewLeaf;
    NTFS_TUNNEL_NAME OldTunnel;
    NTFS_TUNNEL_NAME NewTunnel;
    PWCHAR NewLeafBuffer = NULL;
    PFileContextBlock* RenamedFiles = NULL;
    PUNICODE_STRING RenamedNames = NULL;
    SIZE_T RenamedCount = 0;
    SIZE_T NameIndex;
    ULONGLONG ExistingRecordNumber;
    ULONGLONG ReplacedReference = 0;
    ULONG ReplacedAttributes = 0;
    BOOLEAN ReplacedLastLink = FALSE;
    ULONG RemainingNameLength = 0;
    USHORT PrefixLength;
    NTSTATUS Status;
    BOOLEAN RootParent;
    BOOLEAN ReplaceIfExists;
    BOOLEAN ExistingIsDirectory;
    BOOLEAN RecordDeleted = FALSE;
    BOOLEAN IsDirectory;
    BOOLEAN SameParent = FALSE;
    ULONG NameFilter;
    ULONG RenameFlags;

    if (BufferLength < FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) || RenameInfo->FileNameLength == 0 || (RenameInfo->FileNameLength & (sizeof(WCHAR) - 1)) != 0 || BufferLength - FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) < RenameInfo->FileNameLength)
        return STATUS_INVALID_PARAMETER;
    if (RenameInfo->FileNameLength > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    if (!(FileCB->DesiredAccess & DELETE))
        return STATUS_ACCESS_DENIED;
    if (!IrpSp->Parameters.SetFile.FileObject && RenameInfo->FileName[0] == L':')
    {
        UNICODE_STRING NewStreamName;

        if (IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformationEx)
        {
            if (RenameInfo->Flags & ~(FILE_RENAME_REPLACE_IF_EXISTS | FILE_RENAME_POSIX_SEMANTICS |
                                      FILE_RENAME_SUPPRESS_PIN_STATE_INHERITANCE |
                                      FILE_RENAME_SUPPRESS_STORAGE_RESERVE_INHERITANCE |
                                      FILE_RENAME_PRESERVE_AVAILABLE_SPACE |
                                      FILE_RENAME_IGNORE_READONLY_ATTRIBUTE | FILE_RENAME_FORCE_RESIZE_SR))
            {
                return STATUS_INVALID_PARAMETER;
            }
            ReplaceIfExists = BooleanFlagOn(RenameInfo->Flags, FILE_RENAME_REPLACE_IF_EXISTS);
        }
        else
        {
            ReplaceIfExists = IrpSp->Parameters.SetFile.ReplaceIfExists || RenameInfo->ReplaceIfExists;
        }
        if (FileCB->IsVolumeOpen)
            return STATUS_INVALID_PARAMETER;
        if (FileCB->Txf)
            return STATUS_OPERATION_NOT_SUPPORTED_IN_TRANSACTION;
        NewStreamName.Buffer = RenameInfo->FileName;
        NewStreamName.Length = NewStreamName.MaximumLength = (USHORT)RenameInfo->FileNameLength;
        Status = NtfsRenameStream(VolCB, FileCB, FileObject, &NewStreamName, ReplaceIfExists);
        if (NT_SUCCESS(Status))
            NtfsUsnPostChange(VolCB, FileCB, USN_REASON_STREAM_CHANGE, NULL);
        return Status;
    }
    if (FileCB->DeletePending)
        return STATUS_DELETE_PENDING;
    if (FileCB->IsVolumeOpen || FileCB->FileName.Length <= sizeof(WCHAR) || FileCB->RequestedStream)
        return STATUS_INVALID_PARAMETER;
    if (IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformationEx)
    {
        RenameFlags = RenameInfo->Flags;
        if (RenameFlags & ~(FILE_RENAME_REPLACE_IF_EXISTS | FILE_RENAME_POSIX_SEMANTICS |
                            FILE_RENAME_SUPPRESS_PIN_STATE_INHERITANCE |
                            FILE_RENAME_SUPPRESS_STORAGE_RESERVE_INHERITANCE |
                            FILE_RENAME_PRESERVE_AVAILABLE_SPACE |
                            FILE_RENAME_IGNORE_READONLY_ATTRIBUTE | FILE_RENAME_FORCE_RESIZE_SR))
        {
            return STATUS_INVALID_PARAMETER;
        }
        /* TODO: storage reserve areas, and the manage-volume access their rename flags require, are not implemented */
    }
    else
    {
        RenameFlags = (IrpSp->Parameters.SetFile.ReplaceIfExists || RenameInfo->ReplaceIfExists)
                          ? FILE_RENAME_REPLACE_IF_EXISTS : 0;
    }
    ReplaceIfExists = BooleanFlagOn(RenameFlags, FILE_RENAME_REPLACE_IF_EXISTS);

    TargetFileObject = IrpSp->Parameters.SetFile.FileObject;
    if (TargetFileObject)
    {
        TargetFileCB = NtfsGetFileContext(TargetFileObject);
        if (!TargetFileCB || !TargetFileCB->FileRec || !(NtfsFileRecordGetHeader(TargetFileCB->FileRec)->Flags & FR_IS_DIRECTORY))
            return STATUS_INVALID_PARAMETER;
        ParentName = TargetFileCB->FileName;
        /* The target object describes the opened parent directory. The
         * destination's final component remains in the rename request. */
        LeafName.Buffer = RenameInfo->FileName;
        LeafName.Length = LeafName.MaximumLength = (USHORT)RenameInfo->FileNameLength;
        NtfsTargetLeaf(&LeafName);
    }
    else
    {
        PWCHAR OldLeafName;
        USHORT OldLeafLength;
        USHORT ParentLength;

        if (!NtfsSplitParentName(&FileCB->FileName, &ParentLength, &OldLeafName, &OldLeafLength))
            return STATUS_OBJECT_PATH_INVALID;
        ParentName.Buffer = FileCB->FileName.Buffer;
        ParentName.Length = ParentLength * sizeof(WCHAR);
        ParentName.MaximumLength = ParentName.Length;
        LeafName.Buffer = RenameInfo->FileName;
        LeafName.Length = (USHORT)RenameInfo->FileNameLength;
        LeafName.MaximumLength = LeafName.Length;
    }

    if (LeafName.Length == 0 || ParentName.Length == 0)
        return STATUS_OBJECT_NAME_INVALID;
    for (PrefixLength = 0; PrefixLength < LeafName.Length / sizeof(WCHAR); PrefixLength++)
    {
        if (LeafName.Buffer[PrefixLength] == L'\\' || LeafName.Buffer[PrefixLength] == L'/' ||
            (!TargetFileObject && LeafName.Buffer[PrefixLength] == L':'))
        {
            return STATUS_OBJECT_NAME_INVALID;
        }
    }

    /* The target directory's open is a file open inside a directory moved into itself, which [MS-FSA] refuses */
    if ((NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY) &&
        RtlPrefixUnicodeString(&FileCB->FileName, &ParentName,
                               !(IrpSp->FileObject->Flags & FO_OPENED_CASE_SENSITIVE)) &&
        (ParentName.Length == FileCB->FileName.Length ||
         ParentName.Buffer[FileCB->FileName.Length / sizeof(WCHAR)] == L'\\'))
    {
        return STATUS_ACCESS_DENIED;
    }

    Status = NtfsCheckNamespaceAccess(VolCB, &ParentName, TargetFileObject,
                                      NULL,
                                      (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
                                          ? FILE_ADD_SUBDIRECTORY : FILE_ADD_FILE,
                                      AccessMode);
    if (!NT_SUCCESS(Status))
        return Status;
    if (FileCB->Txf)
        return NtfsTxfRename(VolCB, FileCB, TargetFileObject ? TargetFileCB : NULL, &LeafName, ReplaceIfExists, FALSE);

    RootParent = ParentName.Length == sizeof(WCHAR) && ParentName.Buffer[0] == L'\\';
    if ((ULONG)ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    NewName.Length = ParentName.Length + (RootParent ? 0 : sizeof(WCHAR)) + LeafName.Length;
    NewName.MaximumLength = NewName.Length;
    NameBuffer = ExAllocatePoolWithTag(PagedPool, NewName.Length, TAG_NTFS);
    if (!NameBuffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    NewName.Buffer = NameBuffer;
    PrefixLength = RootParent ? 0 : ParentName.Length;
    if (PrefixLength)
        RtlCopyMemory(NewName.Buffer, ParentName.Buffer, PrefixLength);
    NewName.Buffer[PrefixLength / sizeof(WCHAR)] = L'\\';
    RtlCopyMemory((PUCHAR)NewName.Buffer + PrefixLength + sizeof(WCHAR), LeafName.Buffer, LeafName.Length);
    Status = NtfsTxfCheckNewName(VolCB, &NewName);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NameBuffer, TAG_NTFS);
        return Status;
    }

    if (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
    {
        Status = NtfsCheckDirectoryOpenChildren(VolCB, FileCB->StreamCB->FileReference);
        if (!NT_SUCCESS(Status))
            goto Finish;
    }
    if (NewName.Length == FileCB->FileName.Length &&
        RtlCompareMemory(NewName.Buffer, FileCB->FileName.Buffer, NewName.Length) == NewName.Length)
    {
        Status = STATUS_SUCCESS;
        goto Finish;
    }
    Status = NtfsFindOpenLink(VolCB, FileCB, &Lcb);
    if (!NT_SUCCESS(Status))
        goto Finish;
    Status = NtfsReferenceNameParent(VolCB, &NewName, &NewParent, &NewLeaf);
    if (!NT_SUCCESS(Status))
        goto Finish;
    if (Lcb)
    {
        NewLeafBuffer = ExAllocatePoolWithTag(PagedPool, NewLeaf.Length, TAG_NTFS);
        if (!NewLeafBuffer)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            goto Finish;
        }
        RtlCopyMemory(NewLeafBuffer, NewLeaf.Buffer, NewLeaf.Length);
    }
    Status = NtfsPrepareRenameNames(VolCB, FileCB, Lcb, &NewName,
                                   &RenamedFiles, &RenamedNames, &RenamedCount);
    if (!NT_SUCCESS(Status))
        goto Finish;

    /*
     * A destination that already exists is only overwritten when the caller
     * asked for it, and a directory only by an empty directory under POSIX
     * semantics. Renaming a file onto its own name is a no-op, so it must not
     * reach the delete below.
     */
    IsDirectory = !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY);
    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), NewName.Buffer, NewName.Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &ExistingRecord);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0 && ExistingRecord)
    {
        NtfsFileBasicInformation ReplacedBasic;

        ExistingRecordNumber = NtfsFileRecordGetNumber(ExistingRecord);
        ExistingIsDirectory = !!(NtfsFileRecordGetHeader(ExistingRecord)->Flags & FR_IS_DIRECTORY);
        ReplacedReference = NtfsFileRecordGetReference(ExistingRecord);
        ReplacedLastLink = NtfsFileRecordGetLinkCount(ExistingRecord) <= 1;
        RtlZeroMemory(&ReplacedBasic, sizeof(ReplacedBasic));
        if (NT_SUCCESS(NtfsFileRecordGetBasicInformation(ExistingRecord, &ReplacedBasic)))
            ReplacedAttributes = ReplacedBasic.FileAttributes;
        if (ReplaceIfExists &&
            ExistingRecordNumber != NtfsFileRecordGetNumber(FileCB->FileRec) &&
            (!ExistingIsDirectory || (IsDirectory && (RenameFlags & FILE_RENAME_POSIX_SEMANTICS))))
        {
            Status = FileCB->RestoreAccess && (FileCB->CreateOptions & FILE_OPEN_FOR_BACKUP_INTENT)
                ? STATUS_SUCCESS
                : NtfsCheckNamespaceAccess(VolCB, &ParentName, NULL, ExistingRecord, FILE_DELETE_CHILD, AccessMode);
            if (NT_SUCCESS(Status))
                Status = NtfsCheckReplacedReadOnly(ExistingRecord, RenameFlags, AccessMode);
            if (!NT_SUCCESS(Status))
            {
                NtfsFileRecordDestroy(ExistingRecord);
                ExistingRecord = NULL;
                goto Finish;
            }
        }
        NtfsFileRecordDestroy(ExistingRecord);
        ExistingRecord = NULL;

        if (ExistingRecordNumber == NtfsFileRecordGetNumber(FileCB->FileRec))
        {
            if (NewName.Length == FileCB->FileName.Length &&
                RtlCompareMemory(NewName.Buffer, FileCB->FileName.Buffer, NewName.Length) == NewName.Length)
            {
                Status = STATUS_SUCCESS;
                goto Finish;
            }
        }
        else if (!ReplaceIfExists)
        {
            Status = STATUS_OBJECT_NAME_COLLISION;
            goto Finish;
        }
        else if ((RenameFlags & FILE_RENAME_POSIX_SEMANTICS) && ExistingIsDirectory != IsDirectory)
        {
            Status = ExistingIsDirectory ? STATUS_FILE_IS_A_DIRECTORY : STATUS_NOT_A_DIRECTORY;
            goto Finish;
        }
        else if (ExistingIsDirectory && !(RenameFlags & FILE_RENAME_POSIX_SEMANTICS))
        {
            Status = STATUS_ACCESS_DENIED;
            goto Finish;
        }
        else if (NtfsIsFileRecordOpen(VolCB, ExistingRecordNumber))
        {
            Status = (RenameFlags & FILE_RENAME_POSIX_SEMANTICS)
                ? NtfsUnlinkReplacedTarget(VolCB, &NewName, ExistingRecordNumber, ExistingIsDirectory, NewParent, &NewLeaf)
                : STATUS_ACCESS_DENIED;
            if (!NT_SUCCESS(Status))
                goto Finish;
            NtfsUsnNoteDelete(VolCB, ReplacedReference, 0, ReplacedLastLink);
        }
        else
        {
            ASSERT(!ExistingIsDirectory || (IsDirectory && (RenameFlags & FILE_RENAME_POSIX_SEMANTICS)));
            Status = NtfsMasterFileTableDeleteFileEx(NtfsVolumeGetMft(VolCB->DiskVolume), NewName.Buffer,
                                                    NewName.Length / sizeof(WCHAR), ExistingIsDirectory, NULL, TRUE, &RecordDeleted);
            if (RecordDeleted)
                NtfsMarkFileRecordStreamsDeleted(VolCB, ExistingRecordNumber);
            NtfsEvictCachedRecord(VolCB, NewName.Buffer, (USHORT)(NewName.Length / sizeof(WCHAR)), RecordDeleted);
            NtfsEvictCachedRecordsOfFile(VolCB, ExistingRecordNumber);
            InterlockedIncrement(&VolCB->DirGeneration);
            if (!NT_SUCCESS(Status))
            {
                goto Finish;
            }
            NtfsUsnCloseDeletedFile(VolCB, ReplacedReference, NewParent->FileReference, &NewLeaf,
                                    ReplacedAttributes, ReplacedLastLink);
        }
    }
    else if (ExistingRecord)
    {
        NtfsFileRecordDestroy(ExistingRecord);
        ExistingRecord = NULL;
    }

    RemainingNameLength = 0;
    NtfsCaptureTunnelName(VolCB, FileCB->FileRec, &FileCB->FileName, &OldTunnel);
    NtfsFindTunnelName(VolCB, NewParent->FileReference, &NewLeaf, IsDirectory, &NewTunnel);
    Status = NtfsMasterFileTableRenameFileEx(NtfsVolumeGetMft(VolCB->DiskVolume), FileCB->FileName.Buffer, FileCB->FileName.Length / sizeof(WCHAR), NewName.Buffer, NewName.Length / sizeof(WCHAR),
                                             NewTunnel.Valid ? NewTunnel.ShortBuffer : NULL, NewTunnel.ShortName.Length / sizeof(WCHAR));
    if (!NT_SUCCESS(Status))
    {
        goto Finish;
    }
    NtfsAddTunnelName(VolCB, &OldTunnel);

    ASSERT(IsDirectory == !!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY));
    NameFilter = IsDirectory ? FILE_NOTIFY_CHANGE_DIR_NAME : FILE_NOTIFY_CHANGE_FILE_NAME;
    NtfsUsnPostChange(VolCB, FileCB, USN_REASON_RENAME_OLD_NAME, NULL);
    if (Lcb)
    {
        SameParent = Lcb->ParentScb == &NewParent->NativeScb;
        NtfsReportNameChange(VolCB,
                             CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference,
                             &Lcb->FileName,
                             NameFilter,
                             SameParent ? FILE_ACTION_RENAMED_OLD_NAME : FILE_ACTION_REMOVED);
    }

    if (IsDirectory)
        NtfsEvictAllCachedRecords(VolCB);
    for (NameIndex = 0; NameIndex < RenamedCount; NameIndex++)
    {
        PFileContextBlock Other = RenamedFiles[NameIndex];
        PWCHAR OldBuffer = Other->FileName.Buffer;

        NtfsEvictCachedRecord(VolCB, OldBuffer, Other->FileName.Length / sizeof(WCHAR), FALSE);
        NtfsRecordNameMissing(VolCB, OldBuffer, Other->FileName.Length / sizeof(WCHAR));
        Other->FileName = RenamedNames[NameIndex];
        Other->NativeCcb.FileName = Other->FileName;
        RenamedNames[NameIndex].Buffer = NULL;
        if (OldBuffer != Other->InlineFileName)
            ExFreePoolWithTag(OldBuffer, TAG_NTFS);
    }
    if (Lcb)
    {
        PStreamContextBlock OldParent =
            CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb);

        RemoveEntryList(&Lcb->ParentEntry);
        RemoveEntryList(&CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb)->HashEntry);
        Lcb->ParentScb = &NewParent->NativeScb;
        InsertTailList(&NewParent->NativeScb.ChildLcbList, &Lcb->ParentEntry);
        ExFreePoolWithTag(Lcb->FileName.Buffer, TAG_NTFS);
        Lcb->FileName.Buffer = NewLeafBuffer;
        Lcb->FileName.Length = Lcb->FileName.MaximumLength = NewLeaf.Length;
        InsertTailList(NtfsLinkHashBucket(VolCB, Lcb->ParentScb, &Lcb->FileName),
                       &CONTAINING_RECORD(Lcb, NTFS_LCB_ENTRY, Lcb)->HashEntry);
        NewLeafBuffer = NULL;
        NewParent = NULL;
        NtfsDereferenceStreamContext(VolCB, OldParent);
        NtfsReportNameChange(VolCB,
                             CONTAINING_RECORD(Lcb->ParentScb, StreamContextBlock, NativeScb)->FileReference,
                             &Lcb->FileName,
                             NameFilter,
                             SameParent ? FILE_ACTION_RENAMED_NEW_NAME : FILE_ACTION_ADDED);
    }
    if (IsDirectory && FileCB->StreamCB)
    {
        PLIST_ENTRY Entry;

        for (Entry = FileCB->StreamCB->NativeScb.CcbList.Flink;
             Entry != &FileCB->StreamCB->NativeScb.CcbList;
             Entry = Entry->Flink)
        {
            PFileContextBlock Other =
                CONTAINING_RECORD(CONTAINING_RECORD(Entry, NTFS_NATIVE_CCB, StreamEntry),
                                  FileContextBlock,
                                  NativeCcb);

            if (Other->NotifyName.Buffer)
                (void)NtfsCaptureNotifyName(VolCB, Other);
        }
    }
    if (IsDirectory)
        NtfsForgetAllMissingNames(VolCB);
    else
        NtfsForgetMissingName(VolCB, NewName.Buffer, NewName.Length / sizeof(WCHAR));
    InterlockedIncrement(&VolCB->DirGeneration);
    InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume), NewName.Buffer, NewName.Length / sizeof(WCHAR), TRUE, &RemainingNameLength, &RefreshedRecord);
    if (NT_SUCCESS(Status) && RemainingNameLength == 0)
    {
        Status = NtfsFileRecordRefresh(FileCB->FileRec, RefreshedRecord);
        NtfsFileRecordDestroy(RefreshedRecord);
        if (!NT_SUCCESS(Status))
        {
            goto Finish;
        }
        NtfsApplyTunnelTime(FileCB->FileRec, &NewTunnel);
    }
    else
    {
        if (RefreshedRecord)
            NtfsFileRecordDestroy(RefreshedRecord);
        DPRINT1("NtfsSetRenameInformation: renamed file but failed to refresh its record (0x%08lx, remaining %lu)\n", Status, RemainingNameLength);
    }
    NtfsUsnPostChange(VolCB, FileCB, USN_REASON_RENAME_NEW_NAME, NULL);

    Status = STATUS_SUCCESS;

Finish:
    NtfsFreeRenameNames(RenamedFiles, RenamedNames, RenamedCount);
    if (NewLeafBuffer)
        ExFreePoolWithTag(NewLeafBuffer, TAG_NTFS);
    if (NewParent)
        NtfsDereferenceStreamContext(VolCB, NewParent);
    ExFreePoolWithTag(NameBuffer, TAG_NTFS);
    return Status;
}

/* GLOBALS *****************************************************************/

#ifdef ALLOC_PRAGMA
#pragma alloc_text(PAGE, NtfsFsdQueryInformation)
#pragma alloc_text(PAGE, NtfsFsdSetInformation)
#pragma alloc_text(PAGE, NtfsFsdDirectoryControl)
#endif

/* FUNCTIONS ****************************************************************/

_Function_class_(IRP_MJ_QUERY_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdQueryInformation(_In_    PDEVICE_OBJECT VolumeDeviceObject,
                        _Inout_ PIRP Irp)
{

    /* Overview:
     * Determine if file information request is appropriate.
     * If it is, fulfill it. If it isn't, return STATUS_INVALID_DEVICE_REQUEST.
     *
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/irp-mj-query-information
     */

    PIO_STACK_LOCATION IoStack;
    FILE_INFORMATION_CLASS FileInfoRequest;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    NTSTATUS Status;
    PVOID SystemBuffer;
    PFILE_OBJECT FileObject;
    ULONG BufferLength;
    BOOLEAN ResourceAcquired = FALSE;

    IoStack = IoGetCurrentIrpStackLocation(Irp);
    FileInfoRequest = IoStack->Parameters.QueryFile.FileInformationClass;
    FileObject = IoStack->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = (PVolumeContextBlock)VolumeDeviceObject->DeviceExtension;
    if (!FileCB)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Done;
    }

    if (VolCB && FileInfoRequest != FilePositionInformation && NtfsVolumeDismountStarted(VolCB))
    {
        Status = STATUS_VOLUME_DISMOUNTED;
        goto Done;
    }

    if (FileCB->StreamCB)
    {
        FileObject->SectionObjectPointer =
            &FileCB->StreamCB->SectionObjectPointers;
    }
    SystemBuffer = GetBuffer(Irp);
    BufferLength = IoStack->Parameters.QueryFile.Length;

    switch (FileInfoRequest)
    {
        case FileBasicInformation:
        case FileStandardInformation:
        case FileEaInformation:
        case FileNetworkOpenInformation:
        case FileStreamInformation:
        case FileAttributeTagInformation:
        case FileCompressionInformation:
        case FileAllInformation:
        case FileNormalizedNameInformation:
        case FileAlternateNameInformation:
        case FileIdInformation:
        case FileCaseSensitiveInformation:
        case FileStatInformation:
        case FileStatLxInformation:
        case FileHardLinkInformation:
            if (!FileCB->FileRec || !VolCB || !VolCB->DiskVolume)
            {
                Status = STATUS_INVALID_PARAMETER;
                goto Done;
            }
            KeEnterCriticalRegion();
            ExAcquireResourceSharedLite(NtfsGetMainResource(FileCB), TRUE);
            NtfsAcquireMetadata(VolCB);
            ResourceAcquired = TRUE;
            Status = NtfsVolumeDismountStarted(VolCB) ? STATUS_VOLUME_DISMOUNTED :
                     NtfsRefreshDirectoryRecord(VolCB, FileCB);
            if (!NT_SUCCESS(Status))
                goto Done;
            break;
        default:
            break;
    }

    switch (FileInfoRequest)
    {
        case FileBasicInformation:
            Status = GetFileBasicInformation(FileCB,
                                             (PFILE_BASIC_INFORMATION)SystemBuffer,
                                             &BufferLength);
            break;
        case FileStandardInformation:
            Status = GetFileStandardInformation(VolCB, FileCB,
                                                (PFILE_STANDARD_INFORMATION)SystemBuffer,
                                                &BufferLength);
            break;
        case FileInternalInformation:
            Status = GetFileInternalInformation(FileCB,
                                                (PFILE_INTERNAL_INFORMATION)SystemBuffer,
                                                &BufferLength);
            break;
        case FileEaInformation:
            Status = GetFileEaInformation(FileCB,
                                          (PFILE_EA_INFORMATION)SystemBuffer,
                                          &BufferLength);
            break;
        case FileNameInformation:
            Status = GetFileNameInformation(VolumeDeviceObject->DeviceExtension, FileCB,
                                            (PFILE_NAME_INFORMATION)SystemBuffer,
                                            &BufferLength);
            break;
        case FileNormalizedNameInformation:
            Status = GetFileNormalizedNameInformation(VolumeDeviceObject->DeviceExtension, FileCB,
                                                      (PFILE_NAME_INFORMATION)SystemBuffer,
                                                      &BufferLength);
            break;
        case FileAlternateNameInformation:
            Status = GetFileAlternateNameInformation(VolumeDeviceObject->DeviceExtension, FileCB,
                                                     (PFILE_NAME_INFORMATION)SystemBuffer,
                                                     &BufferLength);
            break;
        case FileIdInformation:
            Status = GetFileIdInformation(VolumeDeviceObject->DeviceExtension, FileCB,
                                          (PFILE_ID_INFORMATION)SystemBuffer,
                                          &BufferLength);
            break;
        case FileStatInformation:
        case FileStatLxInformation:
            Status = GetFileStatInformation(VolCB, FileCB, FileInfoRequest == FileStatLxInformation,
                                            (PFILE_STAT_LX_INFORMATION)SystemBuffer, &BufferLength);
            break;
        case FileNetworkOpenInformation:
            Status = GetFileNetworkOpenInformation(FileCB,
                                                   (PFILE_NETWORK_OPEN_INFORMATION)SystemBuffer,
                                                   &BufferLength);
            break;
        case FileStreamInformation:
            Status = GetFileStreamInformation(
                FileCB,
                (PFILE_STREAM_INFORMATION)SystemBuffer,
                &BufferLength);
            break;
        case FileHardLinkInformation:
            Status = GetFileHardLinkInformation(VolCB, FileCB,
                                                (PFILE_LINKS_INFORMATION)SystemBuffer,
                                                &BufferLength);
            break;
        case FilePositionInformation:
        {
            PFILE_POSITION_INFORMATION Position = (PFILE_POSITION_INFORMATION)SystemBuffer;

            if (BufferLength < sizeof(FILE_POSITION_INFORMATION))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Position->CurrentByteOffset = FileObject->CurrentByteOffset;
            BufferLength -= sizeof(FILE_POSITION_INFORMATION);
            Status = STATUS_SUCCESS;
            break;
        }
        case FileCompressionInformation:
        {
            PFILE_COMPRESSION_INFORMATION Compression = (PFILE_COMPRESSION_INFORMATION)SystemBuffer;
            FILE_STANDARD_INFORMATION Standard;
            FILE_BASIC_INFORMATION Basic;
            ULONG StandardLength = sizeof(Standard);
            ULONG BasicLength = sizeof(Basic);
            ULONGLONG ClusterSize;
            BOOLEAN Compressed = FALSE;
            UCHAR ClusterShift = 0;

            if (BufferLength < sizeof(FILE_COMPRESSION_INFORMATION))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            Status = GetFileStandardInformation(VolCB, FileCB, &Standard, &StandardLength);
            if (!NT_SUCCESS(Status))
                break;
            Status = GetFileBasicInformation(FileCB, &Basic, &BasicLength);
            if (!NT_SUCCESS(Status))
                break;
            Status = NtfsFileRecordGetCompression(FileCB->FileRec,
                                                  FileCB->RequestedStream,
                                                  &Compressed);
            if (!NT_SUCCESS(Status))
                break;

            RtlZeroMemory(Compression, sizeof(*Compression));
            Compression->CompressedFileSize =
                ((Compressed || (Basic.FileAttributes & FILE_ATTRIBUTE_SPARSE_FILE)) &&
                 Standard.AllocationSize.QuadPart != 0)
                    ? Standard.AllocationSize
                    : Standard.EndOfFile;
            if (Compressed)
            {
                ClusterSize = (ULONGLONG)VolCB->BytesPerSector *
                              NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
                while (ClusterSize > 1)
                {
                    ClusterShift++;
                    ClusterSize >>= 1;
                }
                Compression->CompressionFormat = COMPRESSION_FORMAT_LZNT1;
                Compression->CompressionUnitShift = ClusterShift + 4;
                Compression->ChunkShift = 12;
                Compression->ClusterShift = ClusterShift;
            }
            BufferLength -= sizeof(FILE_COMPRESSION_INFORMATION);
            break;
        }
        case FileAttributeTagInformation:
        {
            PFILE_ATTRIBUTE_TAG_INFORMATION Tag = (PFILE_ATTRIBUTE_TAG_INFORMATION)SystemBuffer;
            FILE_BASIC_INFORMATION Basic;
            ULONG BasicLength = sizeof(Basic);

            if (BufferLength < sizeof(FILE_ATTRIBUTE_TAG_INFORMATION))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }

            Status = GetFileBasicInformation(FileCB, &Basic, &BasicLength);
            if (!NT_SUCCESS(Status))
                break;

            Tag->FileAttributes = Basic.FileAttributes ? Basic.FileAttributes
                                                       : FILE_ATTRIBUTE_NORMAL;
            Status = GetFileReparseTag(FileCB, Basic.FileAttributes, &Tag->ReparseTag);
            if (!NT_SUCCESS(Status))
                break;
            BufferLength -= sizeof(FILE_ATTRIBUTE_TAG_INFORMATION);
            break;
        }
        case FileCaseSensitiveInformation:
        {
            PFILE_CASE_SENSITIVE_INFORMATION CaseSensitive = (PFILE_CASE_SENSITIVE_INFORMATION)SystemBuffer;

            if (BufferLength < sizeof(FILE_CASE_SENSITIVE_INFORMATION))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            CaseSensitive->Flags = NtfsFileRecordIsCaseSensitiveDirectory(FileCB->FileRec)
                                       ? FILE_CS_FLAG_CASE_SENSITIVE_DIR
                                       : 0;
            BufferLength -= sizeof(FILE_CASE_SENSITIVE_INFORMATION);
            Status = STATUS_SUCCESS;
            break;
        }
        case FileAllInformation:
        {
            PFILE_ALL_INFORMATION All = (PFILE_ALL_INFORMATION)SystemBuffer;
            ULONG FixedLength = FIELD_OFFSET(FILE_ALL_INFORMATION, NameInformation);
            ULONG PartLength;
            ULONG NameLength;

            /* A buffer with no room for the structure, first name character included, is the wrong size */
            if (BufferLength < sizeof(FILE_ALL_INFORMATION))
            {
                Status = STATUS_INFO_LENGTH_MISMATCH;
                break;
            }

            RtlZeroMemory(All, FixedLength);

            PartLength = sizeof(FILE_BASIC_INFORMATION);
            Status = GetFileBasicInformation(FileCB, &All->BasicInformation, &PartLength);
            if (!NT_SUCCESS(Status))
                break;

            PartLength = sizeof(FILE_STANDARD_INFORMATION);
            Status = GetFileStandardInformation(VolCB, FileCB, &All->StandardInformation, &PartLength);
            if (!NT_SUCCESS(Status))
                break;

            PartLength = sizeof(FILE_INTERNAL_INFORMATION);
            Status = GetFileInternalInformation(FileCB, &All->InternalInformation, &PartLength);
            if (!NT_SUCCESS(Status))
                break;

            PartLength = sizeof(FILE_EA_INFORMATION);
            Status = GetFileEaInformation(FileCB, &All->EaInformation, &PartLength);
            if (!NT_SUCCESS(Status))
                break;

            All->AccessInformation.AccessFlags = FileCB->DesiredAccess;
            All->PositionInformation.CurrentByteOffset = FileObject->CurrentByteOffset;
            All->ModeInformation.Mode = 0;
            All->AlignmentInformation.AlignmentRequirement = FILE_BYTE_ALIGNMENT;

            NameLength = BufferLength - FixedLength;
            Status = GetFileNameInformation(VolumeDeviceObject->DeviceExtension, FileCB,
                                            &All->NameInformation, &NameLength);
            if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
            {
                BufferLength = NameLength;
                break;
            }
            break;
        }
        default:
            Status = STATUS_INVALID_PARAMETER;
            break;
    }

Done:
    if (ResourceAcquired)
    {
        NtfsReleaseMetadata(VolCB);
        ExReleaseResourceLite(NtfsGetMainResource(FileCB));
        KeLeaveCriticalRegion();
    }
    Irp->IoStatus.Status = Status;
    if (NT_SUCCESS(Status) ||
        Status == STATUS_BUFFER_OVERFLOW)
    {
        Irp->IoStatus.Information =
            IoStack->Parameters.QueryFile.Length -
            BufferLength;
    }
    else
    {
        Irp->IoStatus.Information = 0;
    }

    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

static
NTSTATUS
NtfsCheckDirectoryEmpty(_In_ PVolumeContextBlock VolCB,
                        _In_ PFileContextBlock FileCB)
{
    NtfsDirectoryEntry Entry;
    PNtfsDirectory Directory;
    PNtfsFileRecord CurrentRecord = NULL;
    ULONG RemainingNameLength = 0;
    NTSTATUS Status;

    if (!(NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY))
        return STATUS_SUCCESS;

    Directory = NtfsDirectoryCreate(VolCB->DiskVolume);
    if (!Directory)
        return STATUS_INSUFFICIENT_RESOURCES;

    Status = NtfsMasterFileTableGetFileRecordFromQueryEx(NtfsVolumeGetMft(VolCB->DiskVolume),
                                                         FileCB->FileName.Buffer,
                                                         FileCB->FileName.Length / sizeof(WCHAR),
                                                         TRUE,
                                                         &RemainingNameLength,
                                                         &CurrentRecord);
    if (NT_SUCCESS(Status) && (RemainingNameLength != 0 || !CurrentRecord))
        Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (NT_SUCCESS(Status))
        Status = NtfsDirectoryLoadDirectory(Directory, CurrentRecord);
    if (NT_SUCCESS(Status))
        Status = NtfsDirectoryReadNext(Directory, TRUE, &Entry);
    NtfsDirectoryDestroy(Directory);
    if (CurrentRecord)
        NtfsFileRecordDestroy(CurrentRecord);

    if (NT_SUCCESS(Status))
        return STATUS_DIRECTORY_NOT_EMPTY;
    if (Status == STATUS_NO_MORE_FILES)
        return STATUS_SUCCESS;
    return Status;
}

static
NTSTATUS
NtfsSetDisposition(_In_ PVolumeContextBlock VolCB,
                   _In_ PFileContextBlock FileCB,
                   _In_ PFILE_OBJECT FileObject,
                   _In_ ULONG Flags)
{
    BOOLEAN Delete = !!(Flags & FILE_DISPOSITION_DELETE);
    NTSTATUS Status;

    if (Flags & ~(FILE_DISPOSITION_DELETE | FILE_DISPOSITION_POSIX_SEMANTICS |
                  FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK | FILE_DISPOSITION_ON_CLOSE |
                  FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!(FileCB->DesiredAccess & DELETE))
        return STATUS_ACCESS_DENIED;
    if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (FileCB->NativeCcb.Lcb && NtfsIsLinkDetached(FileCB->NativeCcb.Lcb))
        return STATUS_DELETE_PENDING;

    if (Flags & FILE_DISPOSITION_ON_CLOSE)
    {
        if (Delete)
            FileCB->CreateOptions |= FILE_DELETE_ON_CLOSE;
        else
            FileCB->CreateOptions &= ~FILE_DELETE_ON_CLOSE;
        return STATUS_SUCCESS;
    }

    if (Delete)
    {
        NtfsFileBasicInformation DispositionBasic;

        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = NtfsFileRecordGetBasicInformation(FileCB->FileRec, &DispositionBasic);
        if (!NT_SUCCESS(Status))
            return Status;
        if ((DispositionBasic.FileAttributes & FILE_ATTRIBUTE_READONLY) &&
            !(Flags & FILE_DISPOSITION_IGNORE_READONLY_ATTRIBUTE))
        {
            return STATUS_CANNOT_DELETE;
        }
        Status = NtfsCheckDirectoryEmpty(VolCB, FileCB);
        if (!NT_SUCCESS(Status))
            return Status;
        if (FileCB->StreamCB)
        {
            /* MS-FSCC 2.4.12: a POSIX delete ignores data views and, without FORCE_IMAGE_SECTION_CHECK, image sections */
            BOOLEAN Posix = (Flags & FILE_DISPOSITION_POSIX_SEMANTICS) != 0;
            BOOLEAN CheckImage = !Posix || (Flags & FILE_DISPOSITION_FORCE_IMAGE_SECTION_CHECK) != 0;

            if ((CheckImage &&
                 !MmFlushImageSection(&FileCB->StreamCB->SectionObjectPointers, MmFlushForDelete)) ||
                (!Posix &&
                 !MmCanFileBeTruncated(&FileCB->StreamCB->SectionObjectPointers, NULL)))
            {
                return STATUS_CANNOT_DELETE;
            }
        }
    }

    if (FileCB->NativeCcb.Lcb &&
        !(FileCB->RequestedType == TypeData &&
          FileCB->RequestedStream && FileCB->RequestedStream[0]))
    {
        NtfsSetLinkDeletePending(FileCB, Delete);
        FileCB->PosixDelete = Delete && (Flags & FILE_DISPOSITION_POSIX_SEMANTICS);
    }
    else
    {
        if (!FileCB->NativeCcb.Lcb)
            FileCB->DeletePending = Delete;
        if (FileCB->StreamCB)
            FileCB->StreamCB->DeletePending = Delete;
        FileObject->DeletePending = FileCB->DeletePending || Delete;
    }
    if (Delete && FileCB->FileDir && VolCB->NotifySync)
    {
        FsRtlNotifyFullChangeDirectory(VolCB->NotifySync,
                                       &VolCB->NotifyList,
                                       FileObject->FsContext,
                                       NULL,
                                       FALSE,
                                       FALSE,
                                       0,
                                       NULL,
                                       NULL,
                                       NULL);
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsSetDispositionInformation(_In_ PVolumeContextBlock VolCB,
                              _In_ PFileContextBlock FileCB,
                              _In_ PFILE_OBJECT FileObject,
                              _In_ FILE_INFORMATION_CLASS InformationClass,
                              _In_ PVOID Buffer,
                              _In_ ULONG BufferLength)
{
    ULONG Flags;
    NTSTATUS Status;
    BOOLEAN Handled;

    if (InformationClass == FileDispositionInformation)
    {
        if (BufferLength < sizeof(FILE_DISPOSITION_INFORMATION))
            return STATUS_INFO_LENGTH_MISMATCH;
        Flags = ((PFILE_DISPOSITION_INFORMATION)Buffer)->DeleteFile ? FILE_DISPOSITION_DELETE : 0;
    }
    else
    {
        if (BufferLength < sizeof(FILE_DISPOSITION_INFORMATION_EX))
            return STATUS_INFO_LENGTH_MISMATCH;
        Flags = ((PFILE_DISPOSITION_INFORMATION_EX)Buffer)->Flags;
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    else
    {
        Status = NtfsTxfSetDisposition(VolCB, FileCB, Flags, &Handled);
        if (!Handled)
            Status = NtfsSetDisposition(VolCB, FileCB, FileObject, Flags);
    }
    NtfsReleaseMetadata(VolCB);
    ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    ExReleaseResourceLite(NtfsGetMainResource(FileCB));
    KeLeaveCriticalRegion();
    return Status;
}

_Function_class_(IRP_MJ_SET_INFORMATION)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdSetInformation(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                      _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp;
    PFILE_OBJECT FileObject;
    PFileContextBlock FileCB;
    PVolumeContextBlock VolCB;
    PVOID SystemBuffer;
    LARGE_INTEGER RequestedSize;
    NtfsFileBasicInformation BasicInformation;
    PFILE_BASIC_INFORMATION RequestedBasic;
    ULONG NewTimestampMask;
    ULONG OldTimestampMask;
    ULONG BufferLength;
    NTSTATUS Status;
    BOOLEAN SameSize;
    BOOLEAN AllocationRequest = FALSE;
    LONGLONG UsnOldSize;
    ULONG UsnReason = 0;
    BOOLEAN ResourceAcquired = FALSE;
    BOOLEAN PagingResourceAcquired = FALSE;
    BOOLEAN MetadataResourceAcquired = FALSE;
    BOOLEAN PagingMapStale = FALSE;

    IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FileObject = IrpSp->FileObject;
    FileCB = NtfsGetFileContext(FileObject);
    VolCB = VolumeDeviceObject
        ? (PVolumeContextBlock)
            VolumeDeviceObject->DeviceExtension
        : NULL;
    SystemBuffer = GetBuffer(Irp);
    BufferLength =
        IrpSp->Parameters.SetFile.Length;

    if (!FileObject || !FileCB || !FileCB->FileRec ||
        !VolCB || !VolCB->DiskVolume)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Complete;
    }
    if (IrpSp->Parameters.SetFile.FileInformationClass != FilePositionInformation)
    {
        if (NtfsVolumeDismountStarted(VolCB))
        {
            Status = STATUS_VOLUME_DISMOUNTED;
            goto Complete;
        }
        if (NtfsVolumeIsReadOnly(VolCB->DiskVolume))
        {
            Status = STATUS_MEDIA_WRITE_PROTECTED;
            goto Complete;
        }
    }
    if (!SystemBuffer)
    {
        Status = STATUS_INVALID_USER_BUFFER;
        goto Complete;
    }
    if (IrpSp->Parameters.SetFile.FileInformationClass == FileDispositionInformation ||
        IrpSp->Parameters.SetFile.FileInformationClass == FileDispositionInformationEx)
    {
        Status = NtfsSetDispositionInformation(VolCB, FileCB, FileObject,
                                               IrpSp->Parameters.SetFile.FileInformationClass,
                                               SystemBuffer, BufferLength);
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_DISK_INCREMENT);
        return Status;
    }

    if ((IrpSp->Parameters.SetFile.FileInformationClass == FileEndOfFileInformation ||
         IrpSp->Parameters.SetFile.FileInformationClass == FileAllocationInformation) &&
        FileCB->StreamCB)
    {
        Status = FsRtlCheckOplock(&FileCB->StreamCB->Oplock, Irp, NULL, NULL, NULL);
        ASSERT(Status != STATUS_PENDING);
        if (Status != STATUS_SUCCESS)
            goto Complete;
    }

    KeEnterCriticalRegion();
    ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
    ResourceAcquired = TRUE;
    if (IrpSp->Parameters.SetFile.FileInformationClass == FilePositionInformation)
    {
        PFILE_POSITION_INFORMATION Position = (PFILE_POSITION_INFORMATION)SystemBuffer;
        ULONG BytesPerSector = VolCB->BytesPerSector;

        if (BufferLength < sizeof(FILE_POSITION_INFORMATION))
        {
            Status = STATUS_INFO_LENGTH_MISMATCH;
            goto Complete;
        }
        if ((FileObject->Flags & FO_NO_INTERMEDIATE_BUFFERING) &&
            BytesPerSector &&
            (Position->CurrentByteOffset.QuadPart & (BytesPerSector - 1)))
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Complete;
        }
        FileObject->CurrentByteOffset = Position->CurrentByteOffset;
        Status = STATUS_SUCCESS;
        goto Complete;
    }

    if (NtfsVolumeDismountStarted(VolCB))
    {
        Status = STATUS_VOLUME_DISMOUNTED;
        goto Complete;
    }
    if (IrpSp->Parameters.SetFile.FileInformationClass == FileEndOfFileInformation ||
        IrpSp->Parameters.SetFile.FileInformationClass == FileAllocationInformation ||
        IrpSp->Parameters.SetFile.FileInformationClass == FileValidDataLengthInformation ||
        IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformation ||
        IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformationEx ||
        IrpSp->Parameters.SetFile.FileInformationClass == FileLinkInformation)
    {
        BOOLEAN FlushBeforeMetadata =
            IrpSp->Parameters.SetFile.FileInformationClass != FileRenameInformation &&
            IrpSp->Parameters.SetFile.FileInformationClass != FileRenameInformationEx &&
            IrpSp->Parameters.SetFile.FileInformationClass != FileLinkInformation;

        if (!FlushBeforeMetadata &&
            (IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformation ||
             IrpSp->Parameters.SetFile.FileInformationClass == FileRenameInformationEx) &&
            !IrpSp->Parameters.SetFile.FileObject &&
            SystemBuffer != NULL &&
            BufferLength >= FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + sizeof(WCHAR))
        {
            PFILE_RENAME_INFORMATION RenameInfo = SystemBuffer;

            if (RenameInfo->FileNameLength >= sizeof(WCHAR) &&
                RenameInfo->FileName[0] == L':')
            {
                FlushBeforeMetadata = TRUE;
            }
        }

        if (FlushBeforeMetadata &&
            FileObject->SectionObjectPointer != NULL &&
            (FileObject->SectionObjectPointer->SharedCacheMap != NULL ||
             FileObject->SectionObjectPointer->DataSectionObject != NULL))
        {
            IO_STATUS_BLOCK FlushStatus;

            CcFlushCache(FileObject->SectionObjectPointer, NULL, 0, &FlushStatus);
            Status = FlushStatus.Status;
            if (!NT_SUCCESS(Status))
                goto Complete;
        }
        Status = NtfsPersistPendingSize(VolCB, FileCB, FALSE);
        if (!NT_SUCCESS(Status))
            goto Complete;
    }
    ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB), TRUE);
    PagingResourceAcquired = TRUE;
    NtfsAcquireMetadata(VolCB);
    MetadataResourceAcquired = TRUE;
    if (NtfsVolumeDismountStarted(VolCB))
    {
        Status = STATUS_VOLUME_DISMOUNTED;
        goto Complete;
    }

    switch (IrpSp->Parameters.SetFile.
                FileInformationClass)
    {
        case FileBasicInformation:
            if (BufferLength <
                sizeof(FILE_BASIC_INFORMATION))
            {
                Status = STATUS_INFO_LENGTH_MISMATCH;
                goto Complete;
            }
            if (!(FileCB->DesiredAccess &
                  FILE_WRITE_ATTRIBUTES))
            {
                Status = STATUS_ACCESS_DENIED;
                goto Complete;
            }

            RequestedBasic =
                (PFILE_BASIC_INFORMATION)SystemBuffer;
            RtlZeroMemory(&BasicInformation,
                          sizeof(BasicInformation));
            OldTimestampMask =
                FileCB->AutomaticTimestampMask;
            NewTimestampMask = OldTimestampMask;

#define SET_BASIC_TIME(Member, Mask, AutomaticMask) \
    do { \
        if (RequestedBasic->Member.QuadPart > 0) \
        { \
            BasicInformation.Fields |= (Mask); \
            BasicInformation.Member = \
                (ULONGLONG)RequestedBasic->Member.QuadPart; \
            NewTimestampMask &= ~(AutomaticMask); \
        } \
        else if (RequestedBasic->Member.QuadPart == -1) \
        { \
            NewTimestampMask &= ~(AutomaticMask); \
        } \
        else if (RequestedBasic->Member.QuadPart == -2) \
        { \
            NewTimestampMask |= (AutomaticMask); \
        } \
        else if (RequestedBasic->Member.QuadPart != 0) \
        { \
            Status = STATUS_INVALID_PARAMETER; \
            goto Complete; \
        } \
    } while (0)

            SET_BASIC_TIME(
                CreationTime,
                NTFS_BASIC_INFO_CREATION_TIME,
                0);
            SET_BASIC_TIME(
                LastAccessTime,
                NTFS_BASIC_INFO_LAST_ACCESS_TIME,
                NTFS_BASIC_INFO_LAST_ACCESS_TIME);
            SET_BASIC_TIME(
                LastWriteTime,
                NTFS_BASIC_INFO_LAST_WRITE_TIME,
                NTFS_BASIC_INFO_LAST_WRITE_TIME);
            SET_BASIC_TIME(
                ChangeTime,
                NTFS_BASIC_INFO_CHANGE_TIME,
                NTFS_BASIC_INFO_CHANGE_TIME);
#undef SET_BASIC_TIME

            if (RequestedBasic->FileAttributes != 0)
            {
                BasicInformation.Fields |=
                    NTFS_BASIC_INFO_FILE_ATTRIBUTES;
                BasicInformation.FileAttributes =
                    RequestedBasic->FileAttributes;
            }

            Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
            if (!NT_SUCCESS(Status))
                goto Complete;

            if (FileCB->StreamCB && BasicInformation.Fields != 0 &&
                !(BasicInformation.Fields & NTFS_BASIC_INFO_FILE_ATTRIBUTES))
            {
                Status = NtfsApplyPendingArchive(VolCB, FileCB);
                if (!NT_SUCCESS(Status))
                    goto Complete;
            }

            Status =
                NtfsFileRecordSetAutomaticTimestampMask(
                    FileCB->FileRec,
                    NewTimestampMask);
            if (!NT_SUCCESS(Status))
                goto Complete;

            Status =
                NtfsFileRecordSetBasicInformation(
                    FileCB->FileRec,
                    &BasicInformation);
            if (NT_SUCCESS(Status))
            {
                FileCB->AutomaticTimestampMask =
                    NewTimestampMask;
                if (FileCB->StreamCB && BasicInformation.Fields != 0)
                {
                    NtfsCountBasicChange(VolCB, FileCB->StreamCB->FileReference);
                    if (BasicInformation.Fields & NTFS_BASIC_INFO_FILE_ATTRIBUTES)
                        InterlockedExchange(&FileCB->ArchivePending, FALSE);
                }
            }
            else
            {
                (void)
                    NtfsFileRecordSetAutomaticTimestampMask(
                        FileCB->FileRec,
                        OldTimestampMask);
            }
            if (NT_SUCCESS(Status) &&
                BasicInformation.Fields != 0)
            {
                UsnReason = USN_REASON_BASIC_INFO_CHANGE;
                if (BasicInformation.Fields & NTFS_BASIC_INFO_FILE_ATTRIBUTES)
                    FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_ATTRIBUTES;
                if (BasicInformation.Fields & NTFS_BASIC_INFO_CREATION_TIME)
                    FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_CREATION;
                if (BasicInformation.Fields & NTFS_BASIC_INFO_LAST_ACCESS_TIME)
                    FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_LAST_ACCESS;
                if (BasicInformation.Fields & NTFS_BASIC_INFO_LAST_WRITE_TIME)
                    FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_LAST_WRITE;
                InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
                InterlockedIncrement(&VolCB->DirGeneration);
            }
            goto Complete;

        case FileCaseSensitiveInformation:
        {
            PFILE_CASE_SENSITIVE_INFORMATION CaseSensitive =
                (PFILE_CASE_SENSITIVE_INFORMATION)SystemBuffer;

            if (BufferLength < sizeof(FILE_CASE_SENSITIVE_INFORMATION))
            {
                Status = STATUS_INFO_LENGTH_MISMATCH;
                goto Complete;
            }
            if (!(FileCB->DesiredAccess & FILE_WRITE_ATTRIBUTES))
            {
                Status = STATUS_ACCESS_DENIED;
                goto Complete;
            }
            Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
            if (!NT_SUCCESS(Status))
                goto Complete;
            Status = NtfsFileRecordSetCaseSensitiveDirectory(
                FileCB->FileRec,
                (CaseSensitive->Flags & FILE_CS_FLAG_CASE_SENSITIVE_DIR) != 0);
            if (NT_SUCCESS(Status))
                InterlockedIncrement(&VolCB->DirGeneration);
            goto Complete;
        }

        case FileRenameInformation:
        case FileRenameInformationEx:
            Status = NtfsSetRenameInformation(VolCB, FileCB, FileObject, IrpSp, (PFILE_RENAME_INFORMATION)SystemBuffer, BufferLength, Irp->RequestorMode);
            goto Complete;

        case FileLinkInformation:
            Status = NtfsSetLinkInformation(VolCB, FileCB, IrpSp, (PFILE_LINK_INFORMATION)SystemBuffer, BufferLength, Irp->RequestorMode);
            goto Complete;

        case FileEndOfFileInformation:
            if (BufferLength <
                sizeof(FILE_END_OF_FILE_INFORMATION))
            {
                Status = STATUS_INFO_LENGTH_MISMATCH;
                goto Complete;
            }
            if (IrpSp->Parameters.SetFile.AdvanceOnly)
            {
                Status = STATUS_NOT_IMPLEMENTED;
                goto Complete;
            }
            RequestedSize =
                ((PFILE_END_OF_FILE_INFORMATION)
                    SystemBuffer)->EndOfFile;
            break;

        case FileValidDataLengthInformation:
            if (BufferLength < sizeof(FILE_VALID_DATA_LENGTH_INFORMATION))
            {
                Status = STATUS_INFO_LENGTH_MISMATCH;
                goto Complete;
            }
            if (!(FileCB->DesiredAccess & FILE_WRITE_DATA))
            {
                Status = STATUS_ACCESS_DENIED;
                goto Complete;
            }
            if (!FileCB->ManageVolumeAccess)
            {
                Status = STATUS_PRIVILEGE_NOT_HELD;
                goto Complete;
            }

            RequestedSize = ((PFILE_VALID_DATA_LENGTH_INFORMATION)SystemBuffer)->ValidDataLength;
            if (RequestedSize.QuadPart < 0)
            {
                Status = STATUS_INVALID_PARAMETER;
                goto Complete;
            }
            Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
            if (!NT_SUCCESS(Status))
                goto Complete;

            Status = NtfsFileRecordSetFileValidDataLength(FileCB->FileRec, FileCB->RequestedType, FileCB->RequestedStream, (ULONGLONG)RequestedSize.QuadPart);
            if (NT_SUCCESS(Status))
            {
                if (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY)
                    InterlockedIncrement(&VolCB->DirGeneration);
                NtfsRefreshFileSizes(VolCB, FileCB, FileObject);
                InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED);
            }
            goto Complete;

        case FileAllocationInformation:
            if (BufferLength <
                sizeof(FILE_ALLOCATION_INFORMATION))
            {
                Status = STATUS_INFO_LENGTH_MISMATCH;
                goto Complete;
            }
            RequestedSize =
                ((PFILE_ALLOCATION_INFORMATION)
                    SystemBuffer)->AllocationSize;
            AllocationRequest = TRUE;
            break;

        default:
            Status = STATUS_NOT_IMPLEMENTED;
            goto Complete;
    }

    if (!(FileCB->DesiredAccess & FILE_WRITE_DATA))
    {
        Status = STATUS_ACCESS_DENIED;
        goto Complete;
    }
    if ((NtfsFileRecordGetHeader(FileCB->FileRec)->
             Flags & FR_IS_DIRECTORY) &&
        !(FileCB->RequestedType == TypeData &&
          FileCB->RequestedStream && FileCB->RequestedStream[0]))
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Complete;
    }
    if (RequestedSize.QuadPart < 0)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Complete;
    }
    Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
    if (!NT_SUCCESS(Status))
        goto Complete;

    /* A stream with no section pointer has nothing mapped over it, so there is
     * nobody for a shrink to invalidate. */
    if (RequestedSize.QuadPart < NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart &&
        FileObject->SectionObjectPointer != NULL &&
        !MmCanFileBeTruncated(
            FileObject->SectionObjectPointer,
            &RequestedSize))
    {
        Status = STATUS_USER_MAPPED_FILE;
        goto Complete;
    }

    SameSize = !AllocationRequest && RequestedSize.QuadPart == NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart;
    UsnOldSize = NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart;
    Status = AllocationRequest
        ? NtfsFileRecordSetFileAllocationSize(
            FileCB->FileRec,
            FileCB->RequestedType,
            FileCB->RequestedStream,
            (ULONGLONG)RequestedSize.QuadPart)
        : NtfsFileRecordSetFileDataSize(
            FileCB->FileRec,
            FileCB->RequestedType,
            FileCB->RequestedStream,
            (ULONGLONG)RequestedSize.QuadPart);
    if (NT_SUCCESS(Status) && SameSize)
        Status = NtfsFileRecordUpdateAutomaticTimestamps(FileCB->FileRec, NTFS_BASIC_INFO_FILE_ATTRIBUTES);
    if (NT_SUCCESS(Status))
    {
        /* Size changes also rewrite the parent index's duplicated metadata. */
        if ((FileCB->RequestedType == TypeData && !FileCB->RequestedStream) ||
            (NtfsFileRecordGetHeader(FileCB->FileRec)->Flags & FR_IS_DIRECTORY))
            InterlockedIncrement(&VolCB->DirGeneration);

        NtfsRefreshFileSizes(VolCB,
                             FileCB,
                             FileObject);
        if (AllocationRequest && FileCB->StreamCB && FileCB->RequestedType == TypeData)
        {
            InterlockedExchange(&FileCB->StreamCB->TrimOnClose,
                                RequestedSize.QuadPart > NtfsGetCommonFcbHeader(FileCB)->FileSize.QuadPart);
        }
        NtfsPurgeStreamCache(FileCB, FileObject, NULL, 0);
        InterlockedOr((volatile LONG *)&FileObject->Flags, FO_FILE_MODIFIED | FO_FILE_SIZE_CHANGED);
        FileCB->NotifyFilter |= FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
        PagingMapStale = FileCB->PagingFileOpen;
        if (!AllocationRequest || RequestedSize.QuadPart < UsnOldSize)
            UsnReason = NtfsUsnSizeReason(FileCB, RequestedSize.QuadPart, UsnOldSize);
    }

Complete:
    if (MetadataResourceAcquired)
    {
        NtfsReleaseMetadata(VolCB);
    }
    if (PagingResourceAcquired)
        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB));
    if (ResourceAcquired)
    {
        ExReleaseResourceLite(NtfsGetMainResource(FileCB));
        KeLeaveCriticalRegion();
    }
    if (PagingMapStale)
        NtfsPagingFileRefresh(VolCB, FileCB);
    if (NT_SUCCESS(Status) && UsnReason)
        NtfsUsnPostChange(VolCB, FileCB, UsnReason, NULL);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

static
ULONG
NtfsDirectoryNameOffset(_In_ FILE_INFORMATION_CLASS InformationClass)
{
    switch (InformationClass)
    {
        case FileDirectoryInformation:
            return FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName);
        case FileFullDirectoryInformation:
            return FIELD_OFFSET(FILE_FULL_DIR_INFORMATION, FileName);
        case FileBothDirectoryInformation:
            return FIELD_OFFSET(FILE_BOTH_DIR_INFORMATION, FileName);
        case FileNamesInformation:
            return FIELD_OFFSET(FILE_NAMES_INFORMATION, FileName);
        case FileIdBothDirectoryInformation:
            return FIELD_OFFSET(FILE_ID_BOTH_DIR_INFORMATION, FileName);
        case FileIdFullDirectoryInformation:
            return FIELD_OFFSET(FILE_ID_FULL_DIR_INFORMATION, FileName);
        default:
            return 0;
    }
}

static
ULONG
NtfsDirectoryNameLength(_In_ FILE_INFORMATION_CLASS InformationClass,
                        _In_ PVOID Entry)
{
    if (InformationClass == FileNamesInformation)
        return ((PFILE_NAMES_INFORMATION)Entry)->FileNameLength;
    return ((PFILE_DIRECTORY_INFORMATION)Entry)->FileNameLength;
}

static
ULONG
NtfsDirectoryBytesUsed(_In_ FILE_INFORMATION_CLASS InformationClass,
                       _In_reads_bytes_(Written) PVOID Buffer,
                       _In_ ULONG Written)
{
    ULONG NameOffset = NtfsDirectoryNameOffset(InformationClass);
    ULONG Offset = 0;
    ULONG Next;
    ULONG Used;

    if (!NameOffset || Written < NameOffset)
        return Written;
    for (;;)
    {
        Next = ((PFILE_NAMES_INFORMATION)((PUCHAR)Buffer + Offset))->NextEntryOffset;
        if (!Next || Next > Written - Offset || Written - Offset - Next < NameOffset)
            break;
        Offset += Next;
    }
    Used = Offset + NameOffset + NtfsDirectoryNameLength(InformationClass, (PUCHAR)Buffer + Offset);
    return min(Used, Written);
}

static
NTSTATUS
NtfsStoreTruncatedDirectoryEntry(_In_ PFileContextBlock FileCB,
                                 _In_ FILE_INFORMATION_CLASS InformationClass,
                                 _Out_ PVOID Buffer,
                                 _Inout_ PULONG Length)
{
    ULONG NameOffset = NtfsDirectoryNameOffset(InformationClass);
    ULONG Capacity = ALIGN_UP_BY(FIELD_OFFSET(FILE_ID_BOTH_DIR_INFORMATION, FileName) +
                                     NTFS_MAX_FILE_NAME_LENGTH * sizeof(WCHAR),
                                 sizeof(ULONGLONG));
    ULONG Remaining = Capacity;
    ULONG EntryLength;
    ULONG Copied;
    PVOID Entry;
    NTSTATUS Status;

    if (!NameOffset || *Length < NameOffset)
        return STATUS_BUFFER_OVERFLOW;
    Entry = ExAllocatePoolZero(PagedPool, Capacity, TAG_NTFS);
    if (!Entry)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = NtfsDirectoryGetFileBothDirInfo(FileCB->FileDir,
                                             TRUE,
                                             FALSE,
                                             FileCB->DirSearchPattern.Buffer ? &FileCB->DirSearchPattern : NULL,
                                             InformationClass,
                                             Entry,
                                             &Remaining);
    if (NT_SUCCESS(Status) && Remaining == Capacity)
        Status = STATUS_BUFFER_OVERFLOW;
    else if (NT_SUCCESS(Status))
    {
        EntryLength = NameOffset + NtfsDirectoryNameLength(InformationClass, Entry);
        Copied = min(*Length, EntryLength);
        ((PFILE_NAMES_INFORMATION)Entry)->NextEntryOffset = 0;
        RtlCopyMemory(Buffer, Entry, Copied);
        *Length -= Copied;
        if (Copied != EntryLength)
            Status = STATUS_BUFFER_OVERFLOW;
    }
    ExFreePoolWithTag(Entry, TAG_NTFS);
    return Status;
}

static
NTSTATUS
NtfsQueryReparsePoints(_In_ PVolumeContextBlock VolCB,
                       _Inout_ PFileContextBlock FileCB,
                       _In_ PIO_STACK_LOCATION IrpSp,
                       _Out_writes_bytes_(*Length) PVOID Buffer,
                       _Inout_ PULONG Length)
{
    PFILE_REPARSE_POINT_INFORMATION Entry = (PFILE_REPARSE_POINT_INFORMATION)Buffer;
    PUNICODE_STRING Start = IrpSp->Parameters.QueryDirectory.FileName;
    BOOLEAN Restart = BooleanFlagOn(IrpSp->Flags, SL_RESTART_SCAN) || !FileCB->ReparseScanStarted;
    BOOLEAN Inclusive = Restart;
    ULONG Tag = 0;
    ULONGLONG Reference = 0;
    ULONG Returned = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!VolCB->DiskVolume)
        return STATUS_VOLUME_DISMOUNTED;
    if (*Length < sizeof(*Entry))
        return STATUS_INFO_LENGTH_MISMATCH;

    if (Restart)
    {
        if (Start && Start->Buffer && Start->Length >= sizeof(ULONG))
        {
            RtlCopyMemory(&Tag, Start->Buffer, sizeof(ULONG));
            if (Start->Length >= sizeof(ULONG) + sizeof(ULONGLONG))
                RtlCopyMemory(&Reference, (PUCHAR)Start->Buffer + sizeof(ULONG), sizeof(ULONGLONG));
        }
    }
    else
    {
        Tag = FileCB->ReparseScanTag;
        Reference = FileCB->ReparseScanReference;
    }

    KeEnterCriticalRegion();
    NtfsAcquireMetadata(VolCB);
    if (NtfsVolumeDismountStarted(VolCB))
        Status = STATUS_VOLUME_DISMOUNTED;
    while (NT_SUCCESS(Status) && *Length >= sizeof(*Entry))
    {
        Status = NtfsVolumeNextReparsePoint(VolCB->DiskVolume, Tag, Reference, Inclusive, &Tag, &Reference);
        if (!NT_SUCCESS(Status))
            break;
        Inclusive = FALSE;
        Entry->FileReference = (LONGLONG)Reference;
        Entry->Tag = Tag;
        Entry++;
        *Length -= sizeof(*Entry);
        Returned++;
        FileCB->ReparseScanStarted = TRUE;
        FileCB->ReparseScanTag = Tag;
        FileCB->ReparseScanReference = Reference;
        if (IrpSp->Flags & SL_RETURN_SINGLE_ENTRY)
            break;
    }
    NtfsReleaseMetadata(VolCB);
    KeLeaveCriticalRegion();

    if (Returned)
        return STATUS_SUCCESS;
    if (Status == STATUS_NO_MORE_FILES && Restart)
        return STATUS_NO_SUCH_FILE;
    return Status;
}

#define NTFS_DIRECTORY_PREFETCH_BLOCKS 128
#define NTFS_DIRECTORY_PREFETCH_RANGES 16

typedef struct _NTFS_PREFETCH_RANGE
{
    ULONGLONG Offset;
    ULONGLONG Length;
} NTFS_PREFETCH_RANGE;

static
VOID
NtfsCollectPrefetchRanges(_In_ PVolumeContextBlock VolCB,
                          _In_ PFileContextBlock FileCB,
                          _In_ AttributeType Type,
                          _In_ ULONGLONG ClusterSize,
                          _Inout_updates_(NTFS_DIRECTORY_PREFETCH_RANGES) NTFS_PREFETCH_RANGE *Ranges,
                          _Inout_ PULONG RangeCount,
                          _Inout_ PULONG Uncached)
{
    NtfsRetrievalExtent Extents[16];
    ULONGLONG Vcn = 0;
    ULONGLONG ExtentVcn;
    ULONG Count;
    ULONG Extent;
    NTSTATUS Status;

    ASSERT(ClusterSize != 0);
    ASSERT(*RangeCount <= NTFS_DIRECTORY_PREFETCH_RANGES);
    ASSERT(*Uncached <= NTFS_DIRECTORY_PREFETCH_BLOCKS);
    do
    {
        Count = RTL_NUMBER_OF(Extents);
        Status = NtfsFileRecordQueryRetrievalPointers(FileCB->FileRec,
                                                      Type,
                                                      (PWSTR)L"$I30",
                                                      Vcn,
                                                      &ExtentVcn,
                                                      Extents,
                                                      &Count);
        if ((!NT_SUCCESS(Status) && Status != STATUS_BUFFER_OVERFLOW) || !Count)
            return;
        ASSERT(Count <= RTL_NUMBER_OF(Extents));
        ASSERT(ExtentVcn <= Vcn);

        for (Extent = 0;
             Extent < Count && *RangeCount < NTFS_DIRECTORY_PREFETCH_RANGES && *Uncached < NTFS_DIRECTORY_PREFETCH_BLOCKS;
             Extent++)
        {
            ULONGLONG Clusters;
            ULONG Missing;

            if (Extents[Extent].NextVcn <= ExtentVcn)
                return;
            Clusters = Extents[Extent].NextVcn - ExtentVcn;
            if (Extents[Extent].Lcn >= 0 &&
                (ULONGLONG)Extents[Extent].Lcn <= ~(ULONGLONG)0 / ClusterSize &&
                Clusters <= (~(ULONGLONG)0 - (ULONGLONG)Extents[Extent].Lcn * ClusterSize) / ClusterSize)
            {
                Ranges[*RangeCount].Offset = (ULONGLONG)Extents[Extent].Lcn * ClusterSize;
                Ranges[*RangeCount].Length = Clusters * ClusterSize;
                Missing = NtfsCountUncachedBlocksKm(VolCB->StorageDevice,
                                                    Ranges[*RangeCount].Offset,
                                                    Ranges[*RangeCount].Length,
                                                    NTFS_DIRECTORY_PREFETCH_BLOCKS - *Uncached);
                if (Missing)
                {
                    *Uncached += Missing;
                    (*RangeCount)++;
                }
            }
            ExtentVcn = Extents[Extent].NextVcn;
        }
        if (Extent < Count)
            return;
        Vcn = Extents[Count - 1].NextVcn;
    } while (Status == STATUS_BUFFER_OVERFLOW);
}

/* TRUE when the metadata was released to read the uncached index blocks of the directory and is held again */
static
BOOLEAN
NtfsPrefetchDirectoryIndex(_In_ PVolumeContextBlock VolCB,
                           _In_ PFileContextBlock FileCB,
                           _In_ BOOLEAN Shared)
{
    NTFS_PREFETCH_RANGE Ranges[NTFS_DIRECTORY_PREFETCH_RANGES];
    ULONGLONG ClusterSize;
    ULONG RangeCount = 0;
    ULONG Uncached = 0;
    ULONG Budget;
    ULONG Index;

    ASSERT(KeAreApcsDisabled());
    ASSERT(ExIsResourceAcquiredExclusiveLite(NtfsGetMainResource(FileCB)));
    ASSERT(Shared || ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(!Shared || !ExIsResourceAcquiredExclusiveLite(&VolCB->MetadataResource));
    ASSERT(ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) != 0);
    if (ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource) != 1 ||
        !VolCB->DiskVolume ||
        !VolCB->StorageDevice ||
        !FileCB->FileRec)
    {
        return FALSE;
    }

    ClusterSize = (ULONGLONG)VolCB->BytesPerSector * NtfsVolumeGetSectorsPerCluster(VolCB->DiskVolume);
    if (!ClusterSize)
        return FALSE;

    NtfsCollectPrefetchRanges(VolCB, FileCB, TypeBitmap, ClusterSize, Ranges, &RangeCount, &Uncached);
    NtfsCollectPrefetchRanges(VolCB, FileCB, TypeIndexAllocation, ClusterSize, Ranges, &RangeCount, &Uncached);

    ASSERT(Uncached <= NTFS_DIRECTORY_PREFETCH_BLOCKS);
    ASSERT(RangeCount <= NTFS_DIRECTORY_PREFETCH_RANGES);
    if (!Uncached)
        return FALSE;

    if (Shared)
        NtfsReleaseMetadataShared(VolCB);
    else
        NtfsReleaseMetadata(VolCB);
    Budget = NTFS_DIRECTORY_PREFETCH_BLOCKS;
    for (Index = 0; Index < RangeCount && Budget; Index++)
    {
        Budget -= NtfsReadAheadBlocksKm(VolCB->StorageDevice, Ranges[Index].Offset, Ranges[Index].Length, Budget);
        ASSERT(Budget <= NTFS_DIRECTORY_PREFETCH_BLOCKS);
    }
    if (Shared)
        NtfsAcquireMetadataShared(VolCB);
    else
        NtfsAcquireMetadata(VolCB);
    return TRUE;
}

_Function_class_(IRP_MJ_DIRECTORY_CONTROL)
_Function_class_(DRIVER_DISPATCH)
NTSTATUS
NTAPI
NtfsFsdDirectoryControl(_In_ PDEVICE_OBJECT VolumeDeviceObject,
                        _Inout_ PIRP Irp)
{
    /* Overview:
     * See: https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/irp-mj-directory-control
     */

    PIO_STACK_LOCATION IrpSp;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    FILE_INFORMATION_CLASS FileInformationRequest;
    PVolumeContextBlock VolCB;
    PFileContextBlock FileCB;
    PVOID SystemBuffer;
    PVOID UserBuffer = NULL;
    ULONG BufferLength;
    BOOLEAN MetadataShared;

    IrpSp = IoGetCurrentIrpStackLocation(Irp);
    FileCB = NtfsGetFileContext(IrpSp->FileObject);
    VolCB = (PVolumeContextBlock)(VolumeDeviceObject->DeviceExtension);
    SystemBuffer = GetBuffer(Irp);
    BufferLength = IrpSp->Parameters.QueryDirectory.Length;

    if (!SystemBuffer && IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY)
    {
        Status = STATUS_INVALID_USER_BUFFER;
        Irp->IoStatus.Information = 0;
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_DISK_INCREMENT);
        return Status;
    }

    /* A caller's own buffer is filled here and copied out once, where a fault cannot strand a lock */
    if (IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY && !Irp->MdlAddress &&
        !Irp->AssociatedIrp.SystemBuffer && Irp->RequestorMode != KernelMode)
    {
        UserBuffer = SystemBuffer;
        SystemBuffer = ExAllocatePoolWithTag(PagedPool, BufferLength, TAG_NTFS);
        if (!SystemBuffer)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            Irp->IoStatus.Information = 0;
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_DISK_INCREMENT);
            return Status;
        }
    }

    if (IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY)
    {
        if (FileCB &&
            IrpSp->Parameters.QueryDirectory.FileInformationClass == FileReparsePointInformation &&
            FileCB->RequestedType == TypeIndexAllocation &&
            FileCB->RequestedStream &&
            !_wcsicmp(FileCB->RequestedStream, L"$R"))
        {
            Status = NtfsQueryReparsePoints(VolCB, FileCB, IrpSp, SystemBuffer, &BufferLength);
            goto Complete;
        }

        if (!FileCB || !FileCB->FileDir)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Complete;
        }

        KeEnterCriticalRegion();
        ExAcquireResourceExclusiveLite(NtfsGetMainResource(FileCB), TRUE);
        MetadataShared = FileCB->DirRecordCurrent && !FileCB->Txf &&
                         !ExIsResourceAcquiredSharedLite(&VolCB->MetadataResource);
        if (MetadataShared)
        {
            NtfsAcquireMetadataShared(VolCB);
            if (FileCB->DirRecordGeneration != VolCB->DirGeneration)
            {
                NtfsReleaseMetadataShared(VolCB);
                MetadataShared = FALSE;
            }
        }
        if (!MetadataShared)
            NtfsAcquireMetadata(VolCB);

        if (NtfsVolumeDismountStarted(VolCB))
        {
            Status = STATUS_VOLUME_DISMOUNTED;
            goto DirectoryDone;
        }
        FileInformationRequest = IrpSp->Parameters.QueryDirectory.FileInformationClass;

        switch (FileInformationRequest)
        {
            case FileBothDirectoryInformation:
            case FileNamesInformation:
            case FileIdBothDirectoryInformation:
            case FileIdFullDirectoryInformation:
            case FileDirectoryInformation:
            case FileFullDirectoryInformation:
                Status = STATUS_SUCCESS;
                if (!MetadataShared)
                {
                    Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
                    FileCB->DirRecordCurrent = NT_SUCCESS(Status);
                    FileCB->DirRecordGeneration = VolCB->DirGeneration;
                }
                if (NT_SUCCESS(Status) && FileCB->FileDirDirect &&
                    NtfsPrefetchDirectoryIndex(VolCB, FileCB, MetadataShared))
                {
                    if (MetadataShared && FileCB->DirRecordGeneration != VolCB->DirGeneration)
                    {
                        NtfsReleaseMetadataShared(VolCB);
                        NtfsAcquireMetadata(VolCB);
                        MetadataShared = FALSE;
                    }
                    if (NtfsVolumeDismountStarted(VolCB))
                        Status = STATUS_VOLUME_DISMOUNTED;
                    else if (!MetadataShared)
                    {
                        Status = NtfsRefreshDirectoryRecord(VolCB, FileCB);
                        FileCB->DirRecordCurrent = NT_SUCCESS(Status);
                        FileCB->DirRecordGeneration = VolCB->DirGeneration;
                    }
                }
                if (NT_SUCCESS(Status) && FileCB->FileDirDirect)
                {
                    Status = NtfsDirectoryLoadForEnumeration(FileCB->FileDir,
                                                              FileCB->FileRec);
                }
                if (!NT_SUCCESS(Status))
                    goto DirectoryDone;
                break;
            default:
                break;
        }

        switch(FileInformationRequest)
        {
            case FileBothDirectoryInformation:
            case FileNamesInformation:
            case FileIdBothDirectoryInformation:
            case FileIdFullDirectoryInformation:
            case FileDirectoryInformation:
            case FileFullDirectoryInformation:
                Status = GetFileBothDirectoryInformation(VolCB,
                                                         FileCB,
                                                         IrpSp->Flags,
                                                         IrpSp->Parameters.QueryDirectory.FileName,
                                                         FileInformationRequest,
                                                         SystemBuffer,
                                                         &BufferLength);
                if (NT_SUCCESS(Status) && BufferLength == IrpSp->Parameters.QueryDirectory.Length)
                {
                    Status = NtfsStoreTruncatedDirectoryEntry(FileCB,
                                                              FileInformationRequest,
                                                              SystemBuffer,
                                                              &BufferLength);
                }
                break;
            case FileObjectIdInformation:
            case FileReparsePointInformation:
            default:
                Status = STATUS_INVALID_INFO_CLASS;
                break;
        }

DirectoryDone:
        if (MetadataShared)
            NtfsReleaseMetadataShared(VolCB);
        else
            NtfsReleaseMetadata(VolCB);
        ExReleaseResourceLite(NtfsGetMainResource(FileCB));
        KeLeaveCriticalRegion();
    }

    else
    {
        if (IrpSp->MinorFunction == IRP_MN_NOTIFY_CHANGE_DIRECTORY)
        {
            if (!FileCB || !FileCB->FileDir || !FileCB->StreamCB || !VolCB->NotifySync)
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else
            {
                KeEnterCriticalRegion();
                NtfsAcquireMetadata(VolCB);
                if (NtfsVolumeDismountStarted(VolCB))
                    Status = STATUS_VOLUME_DISMOUNTED;
                else
                    Status = FileCB->NotifyName.Buffer ? STATUS_SUCCESS : NtfsCaptureNotifyName(VolCB, FileCB);
                if (NT_SUCCESS(Status))
                {
                    FsRtlNotifyFullChangeDirectory(
                        VolCB->NotifySync,
                        &VolCB->NotifyList,
                        FileCB,
                        (PSTRING)&FileCB->NotifyName,
                        BooleanFlagOn(IrpSp->Flags, SL_WATCH_TREE),
                        FALSE,
                        IrpSp->Parameters.NotifyDirectory.CompletionFilter,
                        Irp,
                        NULL,
                        NULL);
                }
                NtfsReleaseMetadata(VolCB);
                KeLeaveCriticalRegion();
                if (NT_SUCCESS(Status))
                    return STATUS_PENDING;
            }
        }

        else
        {
            Status = STATUS_INVALID_DEVICE_REQUEST;
        }
    }

Complete:
    // Set to number of bytes written
    if (NT_SUCCESS(Status) && IrpSp->MinorFunction == IRP_MN_QUERY_DIRECTORY)
    {
        Irp->IoStatus.Information =
            NtfsDirectoryBytesUsed(IrpSp->Parameters.QueryDirectory.FileInformationClass,
                                   SystemBuffer,
                                   IrpSp->Parameters.QueryDirectory.Length - BufferLength);
    }
    else if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_OVERFLOW)
    {
        Irp->IoStatus.Information = IrpSp->Parameters.QueryDirectory.Length - BufferLength;
    }
    else
    {
        Irp->IoStatus.Information = 0;
    }

    if (UserBuffer)
    {
        if (Irp->IoStatus.Information != 0)
        {
            _SEH2_TRY
            {
                RtlCopyMemory(UserBuffer, SystemBuffer, Irp->IoStatus.Information);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
                Irp->IoStatus.Information = 0;
            }
            _SEH2_END;
        }
        ExFreePoolWithTag(SystemBuffer, TAG_NTFS);
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}
