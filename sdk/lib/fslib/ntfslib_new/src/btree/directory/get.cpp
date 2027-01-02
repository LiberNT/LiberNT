/*
 * PROJECT:     ReactOS Kernel
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     NTFS filesystem driver
 * COPYRIGHT:   Copyright 2024 Carl Bialorucki <carl.bialorucki@reactos.org>
 *              Copyright 2024 Justin Miller <justin.miller@reactos.org>
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

static
NTSTATUS
AddKeyToBothDirInfo(_In_     PBTreeKey Key,
                    _In_opt_ PBTreeKey ShortNameKey,
                    _In_     BOOLEAN IsLastEntry,
                    _In_     FILE_INFORMATION_CLASS InformationClass,
                    _Inout_  PVOID Buffer,
                    _Inout_  PULONG BufferLength,
                    _Out_    PULONG EntryLength = NULL)
{
    FILE_ID_BOTH_DIR_INFORMATION Info = {};
    PFileNameEx FileNameData;
    PFileNameEx ShortNameData;
    ULONG EntrySize;
    NTSTATUS Status;

    FileNameData = GetFileName(Key);

    Info.FileIndex = 0;
    Info.CreationTime.QuadPart = FileNameData->CreationTime;
    Info.LastAccessTime.QuadPart = FileNameData->LastAccessTime;
    Info.LastWriteTime.QuadPart = FileNameData->LastWriteTime;
    Info.ChangeTime.QuadPart = FileNameData->ChangeTime;
    Info.EndOfFile.QuadPart = FileNameData->DataSize;
    Info.AllocationSize.QuadPart = FileNameData->AllocatedSize;
    Info.FileAttributes = FileNameData->Flags & ~(ULONG)(FN_DIRECTORY | FN_INDEX_VIEW);
    if (!(FileNameData->Flags & FILE_PERM_REPARSE_PT))
        Info.FileAttributes &= ~(ULONG)FILE_PERM_EA;
    Info.EaSize = (FileNameData->Flags & FILE_PERM_REPARSE_PT)
        ? FileNameData->Extended.ReparseTag
        : NtfsFileNameEaSize(FileNameData);
    if ((FileNameData->Flags & FILE_PERM_REPARSE_PT) &&
        FileNameData->Extended.ReparseTag == NTFS_IO_REPARSE_TAG_WOF)
    {
        Info.FileAttributes &= ~NTFS_WOF_HIDDEN_ATTRIBUTES;
        Info.EaSize = 0;
    }
    Info.FileId.QuadPart = FileRef(Key);

    if (FileNameData->Flags & FN_DIRECTORY)
        Info.FileAttributes |= FILE_ATTRIBUTE_DIRECTORY;
    if (Info.FileAttributes == 0)
        Info.FileAttributes = FILE_PERM_NORMAL;

    if (ShortNameKey)
    {
        ShortNameData = GetFileName(ShortNameKey);
        if (ShortNameData->NameLength > MAX_SHORTNAME_LENGTH)
            return STATUS_FILE_CORRUPT_ERROR;
        Info.ShortNameLength = (UCHAR)GetWStrLength(ShortNameData->NameLength);
        RtlCopyMemory(Info.ShortName,
                      ShortNameData->Name,
                      GetWStrLength(ShortNameData->NameLength));
    }

    Status = NtfsDirectoryStoreInfo(InformationClass,
                                    &Info,
                                    FileNameData->Name,
                                    GetWStrLength(FileNameData->NameLength),
                                    Buffer,
                                    BufferLength,
                                    &EntrySize);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IsLastEntry)
        static_cast<PFILE_NAMES_INFORMATION>(Buffer)->NextEntryOffset = 0;

    if (EntryLength)
        *EntryLength = EntrySize;

    return STATUS_SUCCESS;
}

static
BOOLEAN
NameContainsWildCards(_In_ PUNICODE_STRING Name)
{
    for (USHORT Index = 0; Index < Name->Length / sizeof(WCHAR); Index++)
    {
        WCHAR Character = Name->Buffer[Index];

        if (Character == L'*' ||
            Character == L'?' ||
            Character == DOS_STAR ||
            Character == DOS_QM ||
            Character == DOS_DOT)
        {
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN
Directory::IsEligibleForFileDir(PBTreeKey Key,
                                PUNICODE_STRING FileNameFilter)
{
    // Is this a dummy key?
    if (IsLastEntry(Key))
        return FALSE;

    // Does this match the file name filter?
    if (FileNameFilter
        && !DoesFileNameMatch(FileNameFilter, Key))
        return FALSE;

    // Is this a super hidden metadata file?
    if (GetFRNFromFileRef(FileRef(Key)) <= NTFS_LAST_RESERVED_FILE_RECORD
        && !DiskVolume->ShowMetadataFiles)
        return FALSE;

    // Is this a duplicated short name?
    if (Key->Flags & DIR_KEY_8DOT3)
        return FALSE;

    return TRUE;
}

BOOLEAN
Directory::IsEligibleForFileDir(PIndexEntry Entry,
                                PUNICODE_STRING FileNameFilter)
{
    PFileNameEx FileNameData;

    if (Entry->Flags & INDEX_ENTRY_END)
        return FALSE;

    FileNameData = (PFileNameEx)Entry->IndexStream;
    if (FileNameFilter &&
        !DoesFileNameMatch(FileNameFilter, Entry))
    {
        WCHAR ShortName[MAX_SHORTNAME_LENGTH + 1];
        UCHAR ShortNameLength;
        UNICODE_STRING ShortNameString;

        if (!DirectEnumeration ||
            FileNameData->NameType != NAME_TYPE_WIN32 ||
            !NT_SUCCESS(FindDirectShortName(Entry,
                                            ShortName,
                                            &ShortNameLength)) ||
            ShortNameLength == 0)
        {
            return FALSE;
        }
        ShortNameString = NtfsMakeCountedUnicodeString(ShortName, ShortNameLength);
        if (!NtfsIsNameInExpression(FileNameFilter,
                                    &ShortNameString,
                                    TRUE,
                                    DiskVolume->GetUpcaseTable()))
        {
            return FALSE;
        }
    }

    if (GetFRNFromFileRef(Entry->Data.Directory.IndexedFile) <=
            NTFS_LAST_RESERVED_FILE_RECORD &&
        !DiskVolume->ShowMetadataFiles)
    {
        return FALSE;
    }

    return FileNameData->NameType != NAME_TYPE_DOS;
}

NTSTATUS
Directory::LoadDirectoryForEnumeration(_In_ PFileRecord File)
{
    PIndexRootEx IndexRoot;
    ULONG IndexRecordSize;
    NTSTATUS Status;

    if (!File || !(File->Header->Flags & FR_IS_DIRECTORY))
        return STATUS_NOT_FOUND;

    EnumerationFile = File;
    CaseSensitive = File->IsCaseSensitiveDirectory();
    EnumerationRoot = File->GetAttribute(
        TypeIndexRoot,
        const_cast<PWSTR>(L"$I30"));
    EnumerationAllocation = File->GetAttribute(
        TypeIndexAllocation,
        const_cast<PWSTR>(L"$I30"));
    EnumerationBitmap = File->GetAttribute(
        TypeBitmap,
        const_cast<PWSTR>(L"$I30"));

    if (!EnumerationRoot ||
        EnumerationRoot->IsNonResident ||
        EnumerationRoot->Resident.DataLength <
            FIELD_OFFSET(IndexRootEx, Header) + sizeof(IndexNodeHeader))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Failed;
    }

    IndexRoot =
        (PIndexRootEx)GetResidentDataPointer(EnumerationRoot);
    IndexRecordSize = BytesPerIndexRecord(DiskVolume);
    if (IndexRecordSize == 0 ||
        IndexRoot->AttributeType != TypeFileName ||
        IndexRoot->CollationRule != ATTRDEF_COLLATION_FILENAME ||
        IndexRoot->BytesPerIndexRec != IndexRecordSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Failed;
    }

    Status = EnsureEnumerationState();
    if (!NT_SUCCESS(Status))
        goto Failed;
    DirectEnumeration = TRUE;
    Status = ResetDirectEnumeration();
    if (!NT_SUCCESS(Status))
        goto Failed;
    return STATUS_SUCCESS;

Failed:
    EnumerationFile = NULL;
    EnumerationRoot = NULL;
    EnumerationAllocation = NULL;
    EnumerationBitmap = NULL;
    EnumerationDepth = 0;
    EnumerationLoadedDepth = -1;
    EnumerationLoadedVCN = ~(ULONGLONG)0;
    DirectEnumeration = FALSE;
    return Status;
}

NTSTATUS
Directory::EnsureEnumerationState()
{
    if (EnumerationState)
        return STATUS_SUCCESS;
    EnumerationState = new(PagedPool, TAG_BTREE) DirectEnumerationState();
    return EnumerationState ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS
Directory::ResetDirectEnumeration()
{
    PIndexNodeHeader Header;
    ULONG HeaderBytes;
    NTSTATUS Status;

    if (!DirectEnumeration || !EnumerationFile || !EnumerationRoot || !EnumerationState)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(EnumerationState->Stack, sizeof(EnumerationState->Stack));
    EnumerationState->Stack[0].EntryOffset = MAXULONG;
    EnumerationState->Stack[0].IsRoot = TRUE;
    EnumerationDepth = 1;
    EnumerationLoadedDepth = -1;
    EnumerationLoadedVCN = ~(ULONGLONG)0;

    Status = LoadDirectNode(0, &Header, &HeaderBytes);
    if (!NT_SUCCESS(Status))
        EnumerationDepth = 0;
    return Status;
}

NTSTATUS
Directory::LoadDirectNode(_In_ ULONG Depth,
                          _Out_ PIndexNodeHeader* Header,
                          _Out_ PULONG HeaderBytes)
{
    const ULONGLONG MaximumValue = ~(ULONGLONG)0;
    DirectEnumerationFrame* Frame;
    ULONG IndexRecordSize;

    if (!Header || !HeaderBytes || Depth >= EnumerationDepth)
        return STATUS_INVALID_PARAMETER;

    Frame = &EnumerationState->Stack[Depth];
    if (Frame->IsRoot)
    {
        PIndexRootEx IndexRoot =
            (PIndexRootEx)GetResidentDataPointer(EnumerationRoot);

        *Header = &IndexRoot->Header;
        *HeaderBytes =
            EnumerationRoot->Resident.DataLength -
            FIELD_OFFSET(IndexRootEx, Header);
    }
    else
    {
        PIndexBuffer NodeBuffer;
        ULONGLONG AllocationUnit;
        ULONGLONG AllocationOffset;
        ULONGLONG IndexRecordNumber;
        ULONGLONG BitmapLength;
        ULONG BitmapBytesRemaining = sizeof(UCHAR);
        ULONG BytesRemaining;
        UCHAR BitmapMask;
        UCHAR BitmapValue;
        NTSTATUS Status;

        if (!EnumerationAllocation ||
            !EnumerationAllocation->IsNonResident ||
            !EnumerationBitmap)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        IndexRecordSize = BytesPerIndexRecord(DiskVolume);
        AllocationUnit = IndexRecordSize < BytesPerCluster(DiskVolume)
            ? DiskVolume->BytesPerSector
            : BytesPerCluster(DiskVolume);
        if (IndexRecordSize == 0 ||
            AllocationUnit == 0 ||
            Frame->VCN > MaximumValue / AllocationUnit)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        AllocationOffset = Frame->VCN * AllocationUnit;
        if (AllocationOffset % IndexRecordSize != 0)
            return STATUS_FILE_CORRUPT_ERROR;

        IndexRecordNumber = AllocationOffset / IndexRecordSize;

        if (!EnumerationBuffer ||
            EnumerationBufferSize < IndexRecordSize)
        {
            delete[] EnumerationBuffer;
            EnumerationBuffer =
                new(PagedPool, TAG_BTREE) UCHAR[IndexRecordSize];
            EnumerationBufferSize =
                EnumerationBuffer ? IndexRecordSize : 0;
            EnumerationLoadedDepth = -1;
            EnumerationLoadedVCN = ~(ULONGLONG)0;
        }
        if (!EnumerationBuffer)
            return STATUS_INSUFFICIENT_RESOURCES;

        if (EnumerationLoadedDepth != (LONG)Depth ||
            EnumerationLoadedVCN != Frame->VCN)
        {
            BitmapLength =
                GetAttributeDataSize(EnumerationBitmap);
            if ((IndexRecordNumber >> 3) >= BitmapLength)
                return STATUS_FILE_CORRUPT_ERROR;

            BitmapMask =
                (UCHAR)(1 << (IndexRecordNumber & 7));
            Status = EnumerationFile->CopyData(
                EnumerationBitmap,
                &BitmapValue,
                &BitmapBytesRemaining,
                IndexRecordNumber >> 3);
            if (!NT_SUCCESS(Status) ||
                BitmapBytesRemaining != 0 ||
                !(BitmapValue & BitmapMask))
            {
                return NT_SUCCESS(Status)
                    ? STATUS_FILE_CORRUPT_ERROR
                    : Status;
            }

            BytesRemaining = IndexRecordSize;
            Status = EnumerationFile->CopyData(
                EnumerationAllocation,
                EnumerationBuffer,
                &BytesRemaining,
                AllocationOffset);
            if (!NT_SUCCESS(Status) || BytesRemaining != 0)
            {
                return NT_SUCCESS(Status)
                    ? STATUS_END_OF_FILE
                    : Status;
            }

            NodeBuffer =
                (PIndexBuffer)EnumerationBuffer;
            Status = NtfsApplyFixup(
                &NodeBuffer->RecordHeader,
                IndexRecordSize,
                DiskVolume->BytesPerSector);
            if (!NT_SUCCESS(Status) ||
                RtlCompareMemory(
                    NodeBuffer->RecordHeader.TypeID,
                    "INDX",
                    4) != 4 ||
                NodeBuffer->VCN != Frame->VCN)
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }

            EnumerationLoadedDepth = (LONG)Depth;
            EnumerationLoadedVCN = Frame->VCN;
        }

        NodeBuffer = (PIndexBuffer)EnumerationBuffer;
        *Header = &NodeBuffer->IndexHeader;
        *HeaderBytes =
            IndexRecordSize -
            FIELD_OFFSET(IndexBuffer, IndexHeader);
    }

    if (*HeaderBytes < sizeof(IndexNodeHeader) ||
        (*Header)->IndexOffset < sizeof(IndexNodeHeader) ||
        ((*Header)->IndexOffset & 7) != 0 ||
        (*Header)->IndexOffset > (*Header)->TotalIndexSize ||
        (*Header)->TotalIndexSize > *HeaderBytes)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    if (Frame->EntryOffset == MAXULONG)
        Frame->EntryOffset = (*Header)->IndexOffset;
    if (Frame->EntryOffset < (*Header)->IndexOffset ||
        Frame->EntryOffset >= (*Header)->TotalIndexSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
Directory::GetNextDirectEntry(_Out_ PIndexEntry* Entry)
{
    if (!Entry)
        return STATUS_INVALID_PARAMETER;
    *Entry = NULL;

    while (EnumerationDepth != 0)
    {
        DirectEnumerationFrame* Frame =
            &EnumerationState->Stack[EnumerationDepth - 1];
        PIndexNodeHeader Header;
        PIndexEntry Current;
        ULONG HeaderBytes;
        ULONG Remaining;
        NTSTATUS Status;

        Status = LoadDirectNode(
            EnumerationDepth - 1,
            &Header,
            &HeaderBytes);
        if (!NT_SUCCESS(Status))
            return Status;

        Remaining =
            Header->TotalIndexSize - Frame->EntryOffset;
        Current = (PIndexEntry)(
            (PUCHAR)Header + Frame->EntryOffset);
        if (!NtfsIsDirectoryIndexEntryValid(
                Current,
                Remaining))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        if ((Current->Flags & INDEX_ENTRY_NODE) &&
            !Frame->ChildVisited)
        {
            ULONGLONG ChildVCN = *GetSubnodeVCN(Current);

            Frame->ChildVisited = TRUE;
            if (EnumerationDepth ==
                RTL_NUMBER_OF(EnumerationState->Stack))
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
            for (ULONG Index = 0;
                 Index < EnumerationDepth;
                 Index++)
            {
                if (!EnumerationState->Stack[Index].IsRoot &&
                    EnumerationState->Stack[Index].VCN == ChildVCN)
                {
                    return STATUS_FILE_CORRUPT_ERROR;
                }
            }

            EnumerationState->Stack[EnumerationDepth].VCN =
                ChildVCN;
            EnumerationState->Stack[EnumerationDepth].EntryOffset =
                MAXULONG;
            EnumerationState->Stack[EnumerationDepth].IsRoot =
                FALSE;
            EnumerationState->Stack[EnumerationDepth].ChildVisited =
                FALSE;
            EnumerationDepth++;
            continue;
        }

        if (Current->Flags & INDEX_ENTRY_END)
        {
            EnumerationDepth--;
            EnumerationLoadedDepth = -1;
            EnumerationLoadedVCN = ~(ULONGLONG)0;
            continue;
        }

        if (Current->EntryLength >
            Header->TotalIndexSize - Frame->EntryOffset)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        Frame->EntryOffset += Current->EntryLength;
        Frame->ChildVisited = FALSE;
        *Entry = Current;
        return STATUS_SUCCESS;
    }

    return STATUS_NO_MORE_FILES;
}

NTSTATUS
Directory::SeekDirectEnumeration(
    _In_ PUNICODE_STRING Name,
    _In_ BOOLEAN After)
{
    NTSTATUS Status;

    Status = ResetDirectEnumeration();
    if (!NT_SUCCESS(Status))
        return Status;

    for (;;)
    {
        DirectEnumerationFrame* Frame =
            &EnumerationState->Stack[EnumerationDepth - 1];
        PIndexNodeHeader Header;
        PIndexEntry Current;
        ULONG HeaderBytes;
        ULONGLONG ChildVCN;
        BOOLEAN Matched = FALSE;

        Status = LoadDirectNode(
            EnumerationDepth - 1,
            &Header,
            &HeaderBytes);
        if (!NT_SUCCESS(Status))
            return Status;

        for (;;)
        {
            ULONG Remaining =
                Header->TotalIndexSize - Frame->EntryOffset;
            PFileNameEx EntryName;
            UNICODE_STRING EntryString;
            LONG CompareResult;

            Current = (PIndexEntry)(
                (PUCHAR)Header + Frame->EntryOffset);
            if (!NtfsIsDirectoryIndexEntryValid(
                    Current,
                    Remaining))
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
            if (Current->Flags & INDEX_ENTRY_END)
                break;

            EntryName = (PFileNameEx)Current->IndexStream;
            EntryString = NtfsMakeCountedUnicodeString(
                EntryName->Name,
                EntryName->NameLength * sizeof(WCHAR));
            Status = DiskVolume->CollateFileNames(
                &EntryString,
                Name,
                CaseSensitive,
                &CompareResult);
            if (!NT_SUCCESS(Status))
                return Status;
            if (CompareResult == 0 && !After)
            {
                Matched = TRUE;
                break;
            }
            if (CompareResult > 0)
                break;

            if (Current->EntryLength > Remaining)
                return STATUS_FILE_CORRUPT_ERROR;
            Frame->EntryOffset += Current->EntryLength;
        }

        if (Matched)
        {
            Frame->ChildVisited = TRUE;
            return STATUS_SUCCESS;
        }
        if (!(Current->Flags & INDEX_ENTRY_NODE))
            return STATUS_SUCCESS;

        ChildVCN = *GetSubnodeVCN(Current);
        if (EnumerationDepth ==
            RTL_NUMBER_OF(EnumerationState->Stack))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        for (ULONG Index = 0;
             Index < EnumerationDepth;
             Index++)
        {
            if (!EnumerationState->Stack[Index].IsRoot &&
                EnumerationState->Stack[Index].VCN == ChildVCN)
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
        }

        Frame->ChildVisited = TRUE;
        EnumerationState->Stack[EnumerationDepth].VCN =
            ChildVCN;
        EnumerationState->Stack[EnumerationDepth].EntryOffset =
            MAXULONG;
        EnumerationState->Stack[EnumerationDepth].IsRoot =
            FALSE;
        EnumerationState->Stack[EnumerationDepth].ChildVisited =
            FALSE;
        EnumerationDepth++;
    }
}

NTSTATUS
Directory::FindDirectExactEntry(
    _In_ PUNICODE_STRING Name,
    _Out_ PIndexEntry* Entry)
{
    WCHAR LongNameBuffer[NTFS_MAX_FILE_NAME_LENGTH];
    UNICODE_STRING Target = *Name;
    NTSTATUS Status;

    *Entry = NULL;

    for (ULONG Pass = 0; ; Pass++)
    {
        PFileNameEx FileNameData;
        UNICODE_STRING EntryString;
        PFileRecord File;
        ULONGLONG FileNumber;
        LONG CompareResult;

        Status = SeekDirectEnumeration(&Target, FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = GetNextDirectEntry(Entry);
        if (!NT_SUCCESS(Status))
            return Status;

        FileNameData = (PFileNameEx)(*Entry)->IndexStream;
        EntryString = NtfsMakeCountedUnicodeString(
            FileNameData->Name,
            FileNameData->NameLength * sizeof(WCHAR));
        Status = DiskVolume->CollateFileNames(
            &EntryString,
            &Target,
            CaseSensitive,
            &CompareResult);
        if (!NT_SUCCESS(Status))
            return Status;
        if (CompareResult != 0)
        {
            *Entry = NULL;
            return STATUS_NO_MORE_FILES;
        }
        if (Pass != 0 || FileNameData->NameType != NAME_TYPE_DOS)
            return STATUS_SUCCESS;

        FileNumber = GetFRNFromFileRef(
            (*Entry)->Data.Directory.IndexedFile);
        if (FileNumber > MAXULONG)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = DiskVolume->MFT->GetFileRecord(
            (ULONG)FileNumber,
            &File);
        if (NT_SUCCESS(Status))
        {
            Status = DiskVolume->MFT->GetLinkName(
                File,
                FileNameData->ParentFileReference,
                &EntryString,
                &Target);
            if (NT_SUCCESS(Status) &&
                Target.Length > sizeof(LongNameBuffer))
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
            }
            if (NT_SUCCESS(Status))
            {
                RtlCopyMemory(LongNameBuffer,
                              Target.Buffer,
                              Target.Length);
                Target.Buffer = LongNameBuffer;
                Target.MaximumLength = Target.Length;
            }
            delete File;
        }
        *Entry = NULL;
        if (Status == STATUS_NOT_FOUND)
            return STATUS_NO_MORE_FILES;
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

NTSTATUS
Directory::FindDirectShortName(
    _In_ PIndexEntry Entry,
    _Out_ PWCHAR ShortName,
    _Out_ PUCHAR ShortNameLength)
{
    PFileNameEx FileNameData;
    UNICODE_STRING Name;
    UNICODE_STRING Alias;
    PFileRecord File;
    ULONGLONG FileNumber;
    NTSTATUS Status;

    if (!Entry || !ShortName || !ShortNameLength)
        return STATUS_INVALID_PARAMETER;

    *ShortNameLength = 0;
    RtlZeroMemory(
        ShortName,
        MAX_SHORTNAME_LENGTH * sizeof(WCHAR));

    FileNumber = GetFRNFromFileRef(Entry->Data.Directory.IndexedFile);
    if (FileNumber > MAXULONG)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = DiskVolume->MFT->GetFileRecord((ULONG)FileNumber, &File);
    if (Status == STATUS_NOT_FOUND)
        return STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        return Status;

    FileNameData = (PFileNameEx)Entry->IndexStream;
    Name = NtfsMakeCountedUnicodeString(
        FileNameData->Name,
        FileNameData->NameLength * sizeof(WCHAR));
    Status = DiskVolume->MFT->GetLinkShortName(
        File,
        FileNameData->ParentFileReference,
        &Name,
        &Alias);
    if (NT_SUCCESS(Status) &&
        Alias.Length > MAX_SHORTNAME_LENGTH * sizeof(WCHAR))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(ShortName, Alias.Buffer, Alias.Length);
        *ShortNameLength = (UCHAR)Alias.Length;
    }
    delete File;
    return Status == STATUS_NOT_FOUND ? STATUS_SUCCESS : Status;
}

NTSTATUS
Directory::GetFileBothDirInfoDirect(
    _In_ BOOLEAN ReturnSingleEntry,
    _In_ BOOLEAN RestartScan,
    _In_ PUNICODE_STRING FileNameFilter,
    _In_ FILE_INFORMATION_CLASS InformationClass,
    _Inout_ PVOID Buffer,
    _Inout_ PULONG BufferLength)
{
    PFILE_NAMES_INFORMATION PreviousBuffer = NULL;
    ULONG EntrySize = 0;
    ULONG TotalBufferLength = *BufferLength;
    BOOLEAN ExactName = FileNameFilter && !NameContainsWildCards(FileNameFilter);
    BOOLEAN ExactLookedUp = FALSE;
    WCHAR ExactBuffer[NTFS_MAX_FILE_NAME_LENGTH];
    UNICODE_STRING ExactTarget = {};
    NTSTATUS Status;

    if (RestartScan)
    {
        Status = ResetDirectEnumeration();
        if (!NT_SUCCESS(Status))
            return Status;
        HasResumeName = FALSE;
    }
    else if (HasResumeName)
    {
        /*
         * Where the previous query stopped is recorded as a node and an offset
         * inside it, and both stop describing that entry as soon as the
         * directory is edited. Deleting what was just enumerated is ordinary
         * ("del *.txt"), and it shifts every following entry, so continue from
         * the last name handed out and let the index's own ordering say what
         * comes next.
         */
        UNICODE_STRING ResumeString;

        if (ExactName)
            return STATUS_NO_MORE_FILES;

        ResumeString.Buffer = EnumerationState->ResumeName;
        ResumeString.Length = (USHORT)(ResumeNameLength * sizeof(WCHAR));
        ResumeString.MaximumLength = ResumeString.Length;
        Status = SeekDirectEnumeration(&ResumeString, TRUE);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else if (EnumerationDepth == 0)
    {
        return STATUS_NO_MORE_FILES;
    }

    if (ExactName && CaseSensitive && FileNameFilter->Length <= sizeof(ExactBuffer))
    {
        RtlCopyMemory(ExactBuffer, FileNameFilter->Buffer, FileNameFilter->Length);
        ExactTarget.Buffer = ExactBuffer;
        ExactTarget.Length = FileNameFilter->Length;
        ExactTarget.MaximumLength = FileNameFilter->Length;
    }

    if (FileNameFilter)
    {
        Status = DiskVolume->UpcaseWideString(
            FileNameFilter->Buffer,
            FileNameFilter->Length / sizeof(WCHAR));
        if (!NT_SUCCESS(Status))
            return Status;
    }

    /*
     * The directory may have been edited since the previous query IRP.
     * Force the first child node to be reloaded, then retain it while this
     * call walks adjacent entries.
     */
    EnumerationLoadedDepth = -1;
    EnumerationLoadedVCN = ~(ULONGLONG)0;

    for (;;)
    {
        PIndexEntry IndexEntry;

        if (ExactName)
        {
            Status = ExactLookedUp
                ? STATUS_NO_MORE_FILES
                : FindDirectExactEntry(ExactTarget.Buffer != NULL ? &ExactTarget : FileNameFilter, &IndexEntry);
            ExactLookedUp = TRUE;
        }
        else
        {
            Status = GetNextDirectEntry(&IndexEntry);
        }
        if (Status == STATUS_NO_MORE_FILES)
        {
            if (TotalBufferLength == *BufferLength)
                return STATUS_NO_MORE_FILES;
            Status = STATUS_SUCCESS;
            break;
        }
        if (!NT_SUCCESS(Status))
            break;

        if (IsEligibleForFileDir(
                IndexEntry,
                FileNameFilter))
        {
            BTreeKey Key = {};
            PFileNameEx EmittedName = (PFileNameEx)IndexEntry->IndexStream;
            BOOLEAN FindShortName =
                EmittedName->NameType == NAME_TYPE_WIN32;

            Key.Entry = IndexEntry;
            Status = AddKeyToBothDirInfo(
                &Key,
                NULL,
                FALSE,
                InformationClass,
                Buffer,
                BufferLength,
                &EntrySize);
            if (Status == STATUS_BUFFER_OVERFLOW)
            {
                DirectEnumerationFrame* Frame;

                if (EnumerationDepth == 0)
                    return STATUS_FILE_CORRUPT_ERROR;
                Frame =
                    &EnumerationState->Stack[EnumerationDepth - 1];
                if (Frame->EntryOffset <
                    IndexEntry->EntryLength)
                {
                    return STATUS_FILE_CORRUPT_ERROR;
                }
                Frame->EntryOffset -=
                    IndexEntry->EntryLength;
                Frame->ChildVisited =
                    !!(IndexEntry->Flags & INDEX_ENTRY_NODE);
                Status = STATUS_SUCCESS;
                break;
            }
            if (!NT_SUCCESS(Status))
                break;

            if (FindShortName &&
                (InformationClass == FileBothDirectoryInformation ||
                 InformationClass == FileIdBothDirectoryInformation))
            {
                UCHAR ShortNameLength;

                Status = FindDirectShortName(
                    IndexEntry,
                    static_cast<PFILE_BOTH_DIR_INFORMATION>(Buffer)->ShortName,
                    &ShortNameLength);
                if (!NT_SUCCESS(Status))
                    break;
                static_cast<PFILE_BOTH_DIR_INFORMATION>(Buffer)->ShortNameLength =
                    ShortNameLength;
            }

            ResumeNameLength = (UCHAR)min(EmittedName->NameLength, NTFS_MAX_FILE_NAME_LENGTH);
            RtlCopyMemory(EnumerationState->ResumeName, EmittedName->Name, ResumeNameLength * sizeof(WCHAR));
            HasResumeName = TRUE;

            if (ReturnSingleEntry)
            {
                static_cast<PFILE_NAMES_INFORMATION>(Buffer)->NextEntryOffset = 0;
                break;
            }

            PreviousBuffer = static_cast<PFILE_NAMES_INFORMATION>(Buffer);
            Buffer = static_cast<PUCHAR>(Buffer) + EntrySize;
        }
    }

    if (PreviousBuffer)
        PreviousBuffer->NextEntryOffset = 0;
    return Status;
}

NTSTATUS
Directory::VisitNames(PFileRecord File, PNtfsDirectoryNameCallback Callback, void* Context)
{
    NTSTATUS Status = LoadDirectoryForEnumeration(File);

    while (NT_SUCCESS(Status))
    {
        PIndexEntry Entry;
        Status = GetNextDirectEntry(&Entry);
        if (!NT_SUCCESS(Status))
            return Status == STATUS_NO_MORE_FILES ? STATUS_SUCCESS : Status;
        if (IsEligibleForFileDir(Entry, NULL))
            Status = Callback(Context, Entry->Data.Directory.IndexedFile, (const FileNameEx*)Entry->IndexStream);
    }
    return Status;
}

NTSTATUS
Directory::VerifyOrder(_In_ PFileRecord File,
                       _Out_ PULONGLONG Entries)
{
    UNICODE_STRING Last = {};
    NTSTATUS Status;

    *Entries = 0;
    Status = LoadDirectoryForEnumeration(File);
    while (NT_SUCCESS(Status))
    {
        PIndexEntry Entry;
        PFileNameEx Key;
        UNICODE_STRING Name;
        LONG Comparison;

        Status = GetNextDirectEntry(&Entry);
        if (!NT_SUCCESS(Status))
            return Status == STATUS_NO_MORE_FILES ? STATUS_SUCCESS : Status;

        Key = reinterpret_cast<PFileNameEx>(Entry->IndexStream);
        Name = NtfsMakeCountedUnicodeString(Key->Name, Key->NameLength * sizeof(WCHAR));
        if ((*Entries)++)
        {
            Status = DiskVolume->CollateFileNames(&Last, &Name, CaseSensitive, &Comparison);
            /* Names that differ only in case are equal in a case-insensitive directory, and other systems do create them. */
            if (NT_SUCCESS(Status) &&
                (Comparison > 0 ||
                 (Comparison == 0 && RtlCompareMemory(Last.Buffer, Name.Buffer, Name.Length) == Name.Length)))
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
        }
        ASSERT(Name.Length < sizeof(EnumerationState->ResumeName));
        RtlCopyMemory(EnumerationState->ResumeName, Name.Buffer, Name.Length);
        Last = NtfsMakeCountedUnicodeString(EnumerationState->ResumeName, Name.Length);
    }
    return Status;
}

NTSTATUS
Directory::GetNextEntry(_In_ BOOLEAN RestartScan,
                        _Out_ PNtfsDirectoryEntry Entry)
{
    PBTreeKey Key;
    PBTreeKey ShortNameKey;
    PFileNameEx FileNameData;

    if (!Entry)
        return STATUS_INVALID_PARAMETER;

    if (RestartScan)
        ResetCurrentKey();

    while (CurrentKey && !IsEligibleForFileDir(CurrentKey, NULL))
        CurrentKey = GetNextKey(CurrentKey);

    if (!CurrentKey || IsEndOfNode(CurrentKey))
        return STATUS_NO_MORE_FILES;

    Key = CurrentKey;
    CurrentKey = GetNextKey(CurrentKey);
    FileNameData = GetFileName(Key);
    RtlZeroMemory(Entry, sizeof(*Entry));
    Entry->FileReference = FileRef(Key);
    Entry->CreationTime = FileNameData->CreationTime;
    Entry->LastAccessTime = FileNameData->LastAccessTime;
    Entry->LastWriteTime = FileNameData->LastWriteTime;
    Entry->ChangeTime = FileNameData->ChangeTime;
    Entry->EndOfFile = FileNameData->DataSize;
    Entry->AllocationSize = FileNameData->AllocatedSize;
    Entry->FileAttributes = FileNameData->Flags;
    if ((FileNameData->Flags & FILE_PERM_REPARSE_PT) &&
        FileNameData->Extended.ReparseTag == NTFS_IO_REPARSE_TAG_WOF)
    {
        Entry->FileAttributes &= ~NTFS_WOF_HIDDEN_ATTRIBUTES;
        Entry->EaSize = 0;
        Entry->ReparseTag = 0;
    }
    else if (FileNameData->Flags & FILE_PERM_REPARSE_PT)
    {
        Entry->EaSize = 0;
        Entry->ReparseTag =
            FileNameData->Extended.ReparseTag;
    }
    else
    {
        Entry->FileAttributes &= ~(ULONG)FILE_PERM_EA;
        Entry->EaSize = NtfsFileNameEaSize(FileNameData);
        Entry->ReparseTag = 0;
    }
    Entry->NameLength = FileNameData->NameLength;
    RtlCopyMemory(Entry->Name,
                  FileNameData->Name,
                  FileNameData->NameLength * sizeof(WCHAR));
    Entry->Name[Entry->NameLength] = L'\0';

    ShortNameKey = GetShortNameKey(Key);
    if (ShortNameKey)
    {
        FileNameData = GetFileName(ShortNameKey);
        if (FileNameData->NameLength > MAX_SHORTNAME_LENGTH)
            return STATUS_FILE_CORRUPT_ERROR;

        Entry->ShortNameLength = FileNameData->NameLength;
        RtlCopyMemory(Entry->ShortName,
                      FileNameData->Name,
                      FileNameData->NameLength * sizeof(WCHAR));
        Entry->ShortName[Entry->ShortNameLength] = L'\0';
    }

    return STATUS_SUCCESS;
}

NTSTATUS
Directory::GetFileBothDirInfo(_In_    BOOLEAN ReturnSingleEntry,
                              _In_    BOOLEAN RestartScan,
                              _In_    PUNICODE_STRING FileNameFilter,
                              _In_    FILE_INFORMATION_CLASS InformationClass,
                              _Inout_ PVOID Buffer,
                              _Inout_ PULONG BufferLength)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG EntrySize, TotalBufferLength;
    PFILE_NAMES_INFORMATION PreviousBuffer;
    BOOLEAN SkipToResume = FALSE;

    if (DirectEnumeration)
    {
        return GetFileBothDirInfoDirect(
            ReturnSingleEntry,
            RestartScan,
            FileNameFilter,
            InformationClass,
            Buffer,
            BufferLength);
    }

    Status = EnsureEnumerationState();
    if (!NT_SUCCESS(Status))
        return Status;

    EntrySize = 0;
    PreviousBuffer = NULL;

    /* Restart before testing for the end: a scan that ran to completion must
     * still be restartable. */
    if (RestartScan)
    {
        ResetCurrentKey();
        HasResumeName = FALSE;
    }
    else if (HasResumeName)
    {
        /* Keys move as the directory is edited, so a continued query picks up
         * from the last name handed out rather than from a stale position. */
        ResetCurrentKey();
        SkipToResume = TRUE;
    }

    if (!CurrentKey ||
        IsEndOfNode(CurrentKey))
    {
        // We reached the end of the directory listing.
        return STATUS_NO_MORE_FILES;
    }

    if (FileNameFilter)
    {
        Status = DiskVolume->UpcaseWideString(
            FileNameFilter->Buffer,
            FileNameFilter->Length / sizeof(WCHAR));
        if (!NT_SUCCESS(Status))
            return Status;
    }

    TotalBufferLength = *BufferLength;

    while (CurrentKey)
    {
        if (SkipToResume && !IsLastEntry(CurrentKey))
        {
            PFileNameEx EntryName = (PFileNameEx)CurrentKey->Entry->IndexStream;
            UNICODE_STRING EntryString;
            UNICODE_STRING ResumeString;
            LONG CompareResult;

            EntryString.Buffer = EntryName->Name;
            EntryString.Length = (USHORT)(EntryName->NameLength * sizeof(WCHAR));
            EntryString.MaximumLength = EntryString.Length;
            ResumeString.Buffer = EnumerationState->ResumeName;
            ResumeString.Length = (USHORT)(ResumeNameLength * sizeof(WCHAR));
            ResumeString.MaximumLength = ResumeString.Length;

            Status = DiskVolume->CollateFileNames(&EntryString, &ResumeString, CaseSensitive, &CompareResult);
            if (!NT_SUCCESS(Status))
                goto done;
            if (CompareResult <= 0)
            {
                CurrentKey = GetNextKey(CurrentKey);
                continue;
            }
            SkipToResume = FALSE;
        }

        if (IsEligibleForFileDir(CurrentKey,
                                 FileNameFilter))
        {
            // Add key to buffer
            Status = AddKeyToBothDirInfo(CurrentKey,
                                         GetShortNameKey(CurrentKey),
                                         FALSE,
                                         InformationClass,
                                         Buffer,
                                         BufferLength,
                                         &EntrySize);

            if (Status == STATUS_BUFFER_OVERFLOW)
            {
                /* Writing this key will lead to a buffer overflow.
                 * Terminate the last entry and return STATUS_SUCCESS.
                 */
                Status = STATUS_SUCCESS;
                goto done;
            }

            if (!NT_SUCCESS(Status))
            {
                // Some other error.
                DPRINT1("Failed to add key to buffer!\n");
                goto done;
            }

            PFileNameEx EmittedName = (PFileNameEx)CurrentKey->Entry->IndexStream;
            ResumeNameLength = (UCHAR)min(EmittedName->NameLength, NTFS_MAX_FILE_NAME_LENGTH);
            RtlCopyMemory(EnumerationState->ResumeName, EmittedName->Name, ResumeNameLength * sizeof(WCHAR));
            HasResumeName = TRUE;

            if (ReturnSingleEntry)
            {
                static_cast<PFILE_NAMES_INFORMATION>(Buffer)->NextEntryOffset = 0;
                CurrentKey = GetNextKey(CurrentKey);
                break;
            }

            // Adjust buffer
            PreviousBuffer = static_cast<PFILE_NAMES_INFORMATION>(Buffer);
            Buffer = static_cast<PUCHAR>(Buffer) + EntrySize;
        }

        CurrentKey = GetNextKey(CurrentKey);

        if (!CurrentKey)
        {
            if (TotalBufferLength == *BufferLength)
            {
                /* Traversal reached the end without emitting an eligible
                 * entry. This is the definitive empty-result test because
                 * filtered and metadata entries may all have been skipped.
                 */
                return STATUS_NO_MORE_FILES;
            }

            goto done;
        }
    }

done:
    // Go back to previous entry and terminate it.
    if (PreviousBuffer)
        PreviousBuffer->NextEntryOffset = 0;

    return Status;
}
