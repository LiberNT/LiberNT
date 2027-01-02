/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Delete, rename, and hard-link namespace operations
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

/*
 * The multi-record sequences below are ordered so every intermediate
 * on-disk state stays readable and favors recoverable leaks over
 * cross-links: names disappear before records, records are blanked
 * before their clusters return to $Bitmap. Crash atomicity across a
 * whole operation still requires the future LFS transaction work.
 */

static NTSTATUS
AppendFilteredRuns(
    _Inout_ PDataRun* Head,
    _Inout_ PDataRun* Tail,
    _In_opt_ PDataRun Source)
{
    for (PDataRun Run = Source;
         Run;
         Run = Run->NextRun)
    {
        PDataRun Copy;

        if (Run->Length == 0)
            return STATUS_FILE_CORRUPT_ERROR;
        if (Run->IsSparse)
            continue;
        if (Run->LCN >
            ~(ULONGLONG)0 - Run->Length)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }

        Copy =
            new(PagedPool, TAG_DATA_RUN)
                DataRun();
        if (!Copy)
            return STATUS_INSUFFICIENT_RESOURCES;
        Copy->NextRun = NULL;
        Copy->LCN = Run->LCN;
        Copy->Length = Run->Length;
        Copy->IsSparse = FALSE;
        if (*Tail)
            (*Tail)->NextRun = Copy;
        else
            *Head = Copy;
        *Tail = Copy;
    }
    return STATUS_SUCCESS;
}

/*
 * Copies a $FILE_NAME's name into a caller-owned buffer and returns a
 * counted string pointing into it. Used to preserve a DOS/WIN32 alias
 * name across the record edits that would otherwise invalidate it.
 */
static UNICODE_STRING
CaptureAlias(
    _In_ PFileNameEx AliasValue,
    _Out_ PWCHAR AliasNameBuffer)
{
    ULONG Bytes = AliasValue->NameLength * sizeof(WCHAR);

    RtlCopyMemory(AliasNameBuffer, AliasValue->Name, Bytes);
    AliasNameBuffer[AliasValue->NameLength] = 0;
    return NtfsMakeCountedUnicodeString(AliasNameBuffer, Bytes);
}

static NTSTATUS
GetResidentFileName(
    _In_ PAttribute Candidate,
    _Out_ PFileNameEx* FileName)
{
    PFileNameEx Value;

    if (Candidate->IsNonResident ||
        Candidate->Resident.DataOffset < 0x18 ||
        Candidate->Resident.DataOffset > Candidate->Length ||
        Candidate->Resident.DataLength >
            Candidate->Length - Candidate->Resident.DataOffset ||
        Candidate->Resident.DataLength < FIELD_OFFSET(FileNameEx, Name))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Value = reinterpret_cast<PFileNameEx>(GetResidentDataPointer(Candidate));
    if (Value->NameLength * sizeof(WCHAR) >
        Candidate->Resident.DataLength - FIELD_OFFSET(FileNameEx, Name))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    *FileName = Value;
    return STATUS_SUCCESS;
}

/*
 * Walks the resident $FILE_NAME attributes of one base record. Offset
 * starts at zero and advances across calls; a NULL attribute result
 * means the walk is complete.
 */
NTSTATUS
MasterFileTable::EnumerateFileNames(
    _In_ PFileRecord File,
    _Inout_ PULONG Offset,
    _Out_ PAttribute* Attribute,
    _Out_ PFileNameEx* FileName)
{
    PFileRecordHeader Header = File->Header;
    PUCHAR Data = File->Data;
    NTSTATUS Status;

    *Attribute = NULL;
    *FileName = NULL;

    if (File->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
    {
        PAttribute Candidate;

        Status = File->FindNextAttributeFromList(TypeFileName, Offset, &Candidate);
        if (!NT_SUCCESS(Status) || !Candidate)
            return Status;
        Status = GetResidentFileName(Candidate, FileName);
        if (NT_SUCCESS(Status))
            *Attribute = Candidate;
        return Status;
    }

    if (*Offset == 0)
        *Offset = Header->AttributeOffset;
    if (Header->AttributeOffset <
            sizeof(FileRecordHeader) ||
        Header->ActualSize >
            Header->AllocatedSize ||
        Header->AllocatedSize >
            File->RecordBufferSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    while (*Offset + 0x18 <= Header->ActualSize)
    {
        PAttribute Candidate =
            reinterpret_cast<PAttribute>(
                Data + *Offset);

        if (Candidate->AttributeType ==
            TypeAttributeEndMarker)
        {
            return STATUS_SUCCESS;
        }
        if (Candidate->Length < 0x18 ||
            (Candidate->Length &
             (sizeof(ULONGLONG) - 1)) != 0 ||
            Candidate->Length >
                Header->ActualSize - *Offset)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        if (Candidate->AttributeType >
            (ULONG)TypeFileName)
        {
            return STATUS_SUCCESS;
        }
        if (Candidate->AttributeType ==
                (ULONG)TypeFileName &&
            !Candidate->IsNonResident)
        {
            Status = GetResidentFileName(Candidate, FileName);
            if (!NT_SUCCESS(Status))
                return Status;
            *Offset += Candidate->Length;
            *Attribute = Candidate;
            return STATUS_SUCCESS;
        }
        *Offset += Candidate->Length;
    }
    return STATUS_FILE_CORRUPT_ERROR;
}

/*
 * Finds the resident $FILE_NAME carrying exactly this parent and name,
 * and reports any DOS/WIN32 alias forming a pair with it.
 */
NTSTATUS
MasterFileTable::FindFileNamePair(
    _In_ PFileRecord File,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING Name,
    _Out_ PAttribute* NameAttribute,
    _Out_ PFileNameEx* NameValue,
    _Out_ PAttribute* AliasAttribute,
    _Out_ PFileNameEx* AliasValue)
{
    ULONG Offset = 0;
    NTSTATUS Status;

    *NameAttribute = NULL;
    *NameValue = NULL;
    *AliasAttribute = NULL;
    *AliasValue = NULL;

    for (;;)
    {
        PAttribute Attribute;
        PFileNameEx Value;
        UNICODE_STRING Candidate;
        LONG Comparison;

        Status = EnumerateFileNames(
            File,
            &Offset,
            &Attribute,
            &Value);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!Attribute)
            break;
        if (Value->ParentFileReference !=
            ParentReference)
        {
            continue;
        }

        Candidate =
            NtfsMakeCountedUnicodeString(
                Value->Name,
                Value->NameLength *
                    sizeof(WCHAR));
        Status = DiskVolume->CompareFileNames(
            Name,
            &Candidate,
            &Comparison);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Comparison == 0)
        {
            if (!*NameAttribute)
            {
                *NameAttribute = Attribute;
                *NameValue = Value;
            }
            if (Candidate.Length == Name->Length &&
                RtlCompareMemory(Candidate.Buffer, Name->Buffer, Name->Length) == Name->Length)
            {
                *NameAttribute = Attribute;
                *NameValue = Value;
                break;
            }
        }
    }

    if (!*NameAttribute)
        return STATUS_NOT_FOUND;

    /*
     * Only a DOS/WIN32 sibling of the removed name forms a dying pair;
     * an unrelated POSIX name in the same directory is a hard link.
     */
    Offset = 0;
    for (;;)
    {
        PAttribute Attribute;
        PFileNameEx Value;
        UCHAR NameType = (*NameValue)->NameType;

        Status = EnumerateFileNames(File, &Offset, &Attribute, &Value);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!Attribute)
            break;
        if (Value->ParentFileReference == ParentReference &&
            ((NameType == NAME_TYPE_WIN32 && Value->NameType == NAME_TYPE_DOS) ||
             (NameType == NAME_TYPE_DOS && Value->NameType == NAME_TYPE_WIN32)))
        {
            *AliasAttribute = Attribute;
            *AliasValue = Value;
            break;
        }
    }
    return STATUS_SUCCESS;
}

/*
 * Removes one directory name from a file record, together with its
 * DOS/WIN32 alias when one exists. The alias is re-found after the primary
 * removal because that removal compacts the record and invalidates the
 * earlier pointer. Link-count adjustment stays with the caller.
 */
NTSTATUS
MasterFileTable::RemoveFileNameFromRecord(
    _In_ PFileRecord File,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING Name)
{
    PAttribute NameAttribute;
    PAttribute AliasAttribute;
    PFileNameEx NameValue;
    PFileNameEx AliasValue;
    WCHAR AliasName[NTFS_MAX_FILE_NAME_LENGTH + 1];
    UNICODE_STRING AliasString;
    BOOLEAN HasAlias;
    NTSTATUS Status;

    Status = FindFileNamePair(
        File,
        ParentReference,
        Name,
        &NameAttribute,
        &NameValue,
        &AliasAttribute,
        &AliasValue);
    if (!NT_SUCCESS(Status))
        return Status;

    HasAlias = AliasAttribute != NULL;
    if (HasAlias)
        AliasString = CaptureAlias(AliasValue, AliasName);

    Status = File->RemoveListedAttribute(NameAttribute);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!HasAlias)
        return STATUS_SUCCESS;

    Status = FindFileNamePair(
        File,
        ParentReference,
        &AliasString,
        &NameAttribute,
        &NameValue,
        &AliasAttribute,
        &AliasValue);
    if (!NT_SUCCESS(Status))
        return Status;
    return File->RemoveListedAttribute(NameAttribute);
}

/* Rename temporarily keeps both names. A resident data stream can fill the
 * record even when the final name is shorter. Move its data out of the record
 * before changing the namespace, preserving its length and contents. */
NTSTATUS
MasterFileTable::EnsureFileNameSpace(
    _In_ PFileRecord File,
    _In_ ULONG NameLength,
    _In_ PFileRecord OldParent,
    _In_ PFileRecord NewParent,
    _In_ ULONG AliasLength)
{
    ULONG Required = ALIGN_UP_BY(0x18 + FIELD_OFFSET(FileNameEx, Name) +
                                NameLength * sizeof(WCHAR), sizeof(ULONGLONG));
    PAttribute DataAttribute;
    PFileRecord Parents[] = {OldParent, NewParent};
    NTSTATUS Status;

    if (AliasLength)
    {
        Required += ALIGN_UP_BY(0x18 + FIELD_OFFSET(FileNameEx, Name) +
                                AliasLength * sizeof(WCHAR), sizeof(ULONGLONG));
    }
    /* A directory makes room by pushing its index root down on insert. */
    if (File->Header->Flags & FR_IS_DIRECTORY)
        return STATUS_SUCCESS;
    if (File->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
        return STATUS_SUCCESS;
    if (File->Header->ActualSize > File->Header->AllocatedSize)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Required <= File->Header->AllocatedSize - File->Header->ActualSize)
        return STATUS_SUCCESS;
    DataAttribute = File->FindAttributeInRecord(TypeData, NULL, NULL);
    if (!DataAttribute || DataAttribute->IsNonResident ||
        !DataAttribute->Resident.DataLength)
        return STATUS_BUFFER_TOO_SMALL;
    Status = File->PromoteResidentData(DataAttribute, NULL, 0, 0,
                                     DataAttribute->Resident.DataLength,
                                     DataAttribute->Resident.DataLength);
    if (!NT_SUCCESS(Status))
        return Status;

    /* Promotion updates duplicated allocation sizes in parent indexes.
     * Refresh the caller's copies before it modifies those indexes. */
    for (ULONG Index = 0; Index < RTL_NUMBER_OF(Parents); ++Index)
    {
        PFileRecord Refreshed = NULL;
        if (Index && NewParent == OldParent)
            continue;
        Status = GetFileRecord(Parents[Index]->RecordNumber, &Refreshed);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = Parents[Index]->RefreshFrom(*Refreshed);
        delete Refreshed;
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return Required <= File->Header->AllocatedSize - File->Header->ActualSize
        ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

/*
 * Publishes an additional $FILE_NAME on a record: a new POSIX name copying
 * the duplicated header fields (timestamps, sizes, flags) from an existing
 * name, reparented to NewParentReference. The caller raises the link count,
 * commits the record, and adds the matching index entry.
 */
NTSTATUS
MasterFileTable::InsertFileNameLink(
    _In_ PFileRecord File,
    _In_ const FileNameEx* Source,
    _In_ ULONGLONG ParentReference,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ UCHAR NameType,
    _Out_ PAttribute* NewAttribute,
    _Out_ PFileNameEx* NewValue)
{
    PUCHAR NewData;
    PFileNameEx Value;
    ULONG NewDataLength;
    NTSTATUS Status;

    *NewAttribute = NULL;
    *NewValue = NULL;

    NewDataLength =
        FIELD_OFFSET(FileNameEx, Name) +
        NameLength * sizeof(WCHAR);
    NewData =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[NewDataLength];
    if (!NewData)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(NewData, NewDataLength);
    Value = reinterpret_cast<PFileNameEx>(NewData);
    RtlCopyMemory(
        Value,
        Source,
        FIELD_OFFSET(FileNameEx, NameLength));
    Value->ParentFileReference = ParentReference;
    Value->NameLength = (UCHAR)NameLength;
    Value->NameType = NameType;
    if (!(File->Header->Flags & FR_IS_DIRECTORY))
    {
        PAttribute DataAttribute =
            File->GetAttribute(TypeData, NULL);

        if (DataAttribute && !DataAttribute->IsNonResident)
        {
            Value->AllocatedSize = NtfsResidentAllocatedSize(DataAttribute->Resident.DataLength);
            Value->DataSize = DataAttribute->Resident.DataLength;
        }
        else if (DataAttribute && DataAttribute->NonResident.FirstVCN == 0)
        {
            Value->AllocatedSize =
                (DataAttribute->Flags & (ATTR_COMPRESSION_MASK | ATTR_SPARSE))
                    ? DataAttribute->NonResident.CompressedDataSize
                    : DataAttribute->NonResident.AllocatedSize;
            Value->DataSize = DataAttribute->NonResident.DataSize;
        }
    }
    {
        const ULONG StorageMask = FILE_PERM_SPARSE |
                                  FILE_PERM_COMPRESSED |
                                  FILE_PERM_REPARSE_PT;
        PAttribute StandardAttribute =
            File->FindAttributeInRecord(TypeStandardInformation, NULL, NULL);
        PAttribute ReparseAttribute =
            File->GetAttribute(TypeReparsePoint, NULL);
        ULONG ReparseTag = 0;
        ULONG TagLength = sizeof(ReparseTag);

        if (StandardAttribute &&
            !StandardAttribute->IsNonResident &&
            StandardAttribute->Resident.DataLength >=
                FIELD_OFFSET(StandardInformationEx, FilePermissions) +
                    sizeof(ULONG))
        {
            Value->Flags =
                (Value->Flags & ~StorageMask) |
                (reinterpret_cast<PStandardInformationEx>(
                     GetResidentDataPointer(StandardAttribute))->
                         FilePermissions & StorageMask);
        }
        if ((Value->Flags & FILE_PERM_REPARSE_PT) &&
            ReparseAttribute &&
            NT_SUCCESS(File->CopyData(ReparseAttribute,
                                      reinterpret_cast<PUCHAR>(&ReparseTag),
                                      &TagLength,
                                      0)) &&
            TagLength == 0)
        {
            Value->Extended.ReparseTag = ReparseTag;
        }
    }
    RtlCopyMemory(Value->Name,
                  Name,
                  NameLength * sizeof(WCHAR));

    PAttribute Inserted;

    Status = InsertFileNameAttribute(File, NewData, NewDataLength, &Inserted);
    delete[] NewData;
    if (!NT_SUCCESS(Status))
        return Status;
    *NewAttribute = Inserted;
    *NewValue =
        reinterpret_cast<PFileNameEx>(
            GetResidentDataPointer(Inserted));
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::PlaceFileNameValue(
    _In_ PFileRecord Record,
    _In_reads_bytes_(Length) PUCHAR Value,
    _In_ ULONG Length,
    _Out_ PAttribute* Inserted)
{
    NTSTATUS Status;

    Status = Record->InsertResidentAttribute(TypeFileName, NULL, Inserted);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Record->ReplaceResidentData(*Inserted, Value, Length);
    if (!NT_SUCCESS(Status))
    {
        (void)Record->RemoveAttributeRecord(*Inserted);
        *Inserted = NULL;
        return Status;
    }
    (*Inserted)->Resident.IndexedFlag = 1;
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::InsertFileNameAttribute(
    _In_ PFileRecord File,
    _In_reads_bytes_(Length) PUCHAR Value,
    _In_ ULONG Length,
    _Out_ PAttribute* NewAttribute)
{
    PULONGLONG ExtentReferences = NULL;
    ULONGLONG OwnerReference;
    ULONG ExtentCount = 0;
    PFileRecord Owner = File;
    PFileRecord Allocated = NULL;
    PAttribute Inserted = NULL;
    USHORT AttributeId;
    BOOLEAN OwnerReferenced = FALSE;
    NTSTATUS Status;

    *NewAttribute = NULL;
    Status = PlaceFileNameValue(File, Value, Length, &Inserted);
    if (!File->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
    {
        *NewAttribute = Inserted;
        return Status;
    }

    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = CollectDistinctExtentReferences(File, &ExtentReferences,
                                                 &ExtentCount);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = STATUS_BUFFER_TOO_SMALL;
        for (ULONG Index = 0; Index < ExtentCount && Status == STATUS_BUFFER_TOO_SMALL; Index++)
        {
            Owner = File->GetExtentRecord(ExtentReferences[Index]);
            if (!Owner)
            {
                delete[] ExtentReferences;
                return STATUS_FILE_CORRUPT_ERROR;
            }
            Status = PlaceFileNameValue(Owner, Value, Length, &Inserted);
        }
        delete[] ExtentReferences;
    }
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = AllocateExtensionFileRecord(MakeFileReference(File), &Allocated);
        if (!NT_SUCCESS(Status))
            return Status;
        Owner = Allocated;
        Status = Owner->SetAutomaticTimestampMask(0);
        if (NT_SUCCESS(Status))
            Status = PlaceFileNameValue(Owner, Value, Length, &Inserted);
    }

    if (NT_SUCCESS(Status) && Owner != File)
        Status = WriteFileRecordToMFT(Owner);
    if (NT_SUCCESS(Status))
    {
        AttributeId = Inserted->AttributeID;
        OwnerReference = MakeFileReference(Owner);
        Status = File->InsertAttributeListEntry(Inserted, Owner, 0, FALSE, &OwnerReferenced);
        /* Publishing the list entry may move base attributes and drops cached extents. */
        if (!Allocated)
        {
            if (Owner != File)
                Owner = File->GetExtentRecord(OwnerReference);
            Inserted = Owner ? Owner->FindAttributeInRecord(TypeFileName, NULL, &AttributeId) : NULL;
        }
    }
    if (!NT_SUCCESS(Status))
    {
        if (Inserted && Owner && NT_SUCCESS(Owner->RemoveAttributeRecord(Inserted)) &&
            Owner != File && !Allocated)
        {
            (void)WriteFileRecordToMFT(Owner);
        }
        if (Allocated && !OwnerReferenced)
            (void)DeallocateExtensionFileRecord(Allocated);
        delete Allocated;
        return Status;
    }

    if (Allocated)
    {
        delete Allocated;
        Owner = File->GetExtentRecord(OwnerReference);
        Inserted = Owner ? Owner->FindAttributeInRecord(TypeFileName, NULL, &AttributeId) : NULL;
    }
    if (!Inserted)
        return STATUS_FILE_CORRUPT_ERROR;
    *NewAttribute = Inserted;
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::LookupParentAndChild(
    _Inout_ PWCHAR Query,
    _Out_ PFileRecord* Parent,
    _Out_ PFileRecord* Child,
    _Out_ PULONGLONG ChildReference,
    _Out_ PWCHAR* Name,
    _Out_ PULONG NameLength)
{
    NTSTATUS Status;

    *Child = NULL;
    *ChildReference = 0;

    /* Existing-name lookup: accept any component within the length bound. */
    Status = SplitAndResolveParent(
        Query,
        FALSE,
        Parent,
        Name,
        NameLength);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = LookupChildInParent(
        *Parent,
        *Name,
        Child,
        ChildReference);
    if (!NT_SUCCESS(Status))
    {
        delete *Parent;
        *Parent = NULL;
    }
    return Status;
}

NTSTATUS
MasterFileTable::LookupChildInParent(
    _In_ PFileRecord Parent,
    _In_ PWCHAR Name,
    _Out_ PFileRecord* Child,
    _Out_ PULONGLONG ChildReference)
{
    Directory ParentIndex(DiskVolume);
    NTSTATUS Status;

    *Child = NULL;
    *ChildReference = 0;
    Status = ParentIndex.FindNextFile(
        Parent,
        Name,
        ChildReference);
    if (!NT_SUCCESS(Status))
        return Status;
    if (GetFRNFromFileRef(*ChildReference) >
        MAXULONG)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Status = GetFileRecord(
        (ULONG)GetFRNFromFileRef(
            *ChildReference),
        Child);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(*Child)->Header ||
        !((*Child)->Header->Flags &
          FR_IN_USE) ||
        (*Child)->Header->BaseFileRecord != 0 ||
        (*Child)->Header->SequenceNumber !=
            GetSequenceFromFileRef(
                *ChildReference))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    else if ((*Child)->RecordNumber <=
             NTFS_LAST_RESERVED_FILE_RECORD)
    {
        Status = STATUS_ACCESS_DENIED;
    }
    if (!NT_SUCCESS(Status))
    {
        delete *Child;
        *Child = NULL;
    }
    return Status;
}

/*
 * Gathers every physical cluster still owned by a dying file: each
 * VCN-zero nonresident attribute contributes its complete composite
 * run list, and a nonresident $ATTRIBUTE_LIST contributes its own.
 */
NTSTATUS
MasterFileTable::CollectReleasableRuns(
    _In_ PFileRecord File,
    _Out_ PDataRun* Runs)
{
    PAttribute ListAttribute;
    PDataRun Head = NULL;
    PDataRun Tail = NULL;
    NTSTATUS Status;

    *Runs = NULL;

    ListAttribute = File->GetAttribute(
        TypeAttributeList,
        NULL);
    if (ListAttribute)
    {
        ULONG Offset = 0;

        if (ListAttribute->IsNonResident)
        {
            Status = AppendFilteredRuns(
                &Head,
                &Tail,
                File->GetCachedDataRuns(
                    ListAttribute));
            if (!NT_SUCCESS(Status))
                goto Fail;
        }
        Status = File->LoadAttributeList();
        if (!NT_SUCCESS(Status))
            goto Fail;

        while (Offset +
               FIELD_OFFSET(AttributeListEx,
                            Padding) <=
               File->AttributeListLength)
        {
            PAttributeListEx Entry =
                reinterpret_cast<
                    PAttributeListEx>(
                        File->
                            AttributeListData +
                        Offset);
            PFileRecord Owner;
            PAttribute Attribute;
            WCHAR EntryName[
                NTFS_MAX_FILE_NAME_LENGTH + 1];

            if (Entry->RecordLength <
                    FIELD_OFFSET(AttributeListEx,
                                 Padding) ||
                (Entry->RecordLength &
                 (sizeof(ULONGLONG) - 1)) != 0 ||
                Entry->RecordLength >
                    File->AttributeListLength -
                    Offset ||
                Entry->NameOffset +
                    Entry->NameLength *
                        sizeof(WCHAR) >
                    Entry->RecordLength)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Fail;
            }

            /*
             * The list's own runs were captured above; a self-entry in
             * the list must not add them twice.
             */
            if (Entry->FirstVCN != 0 ||
                Entry->Type ==
                    (UINT32)TypeAttributeList)
            {
                Offset += Entry->RecordLength;
                continue;
            }

            Owner =
                GetFRNFromFileRef(
                    Entry->BaseFileRef) ==
                File->RecordNumber
                ? File
                : File->GetExtentRecord(
                      Entry->BaseFileRef);
            if (!Owner)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Fail;
            }
            if (Entry->NameLength != 0)
            {
                RtlCopyMemory(
                    EntryName,
                    reinterpret_cast<PUCHAR>(
                        Entry) +
                        Entry->NameOffset,
                    Entry->NameLength *
                        sizeof(WCHAR));
            }
            EntryName[Entry->NameLength] = 0;

            Attribute =
                Owner->FindAttributeInRecord(
                    (AttributeType)Entry->Type,
                    Entry->NameLength != 0
                        ? EntryName
                        : NULL,
                    &Entry->AttributeId);
            if (!Attribute)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Fail;
            }
            if (Attribute->IsNonResident)
            {
                Status = AppendFilteredRuns(
                    &Head,
                    &Tail,
                    File->GetCachedDataRuns(
                        Attribute));
                if (!NT_SUCCESS(Status))
                    goto Fail;
            }
            Offset += Entry->RecordLength;
        }
    }
    else
    {
        ULONG Offset =
            File->Header->AttributeOffset;

        while (Offset + 0x18 <=
               File->Header->ActualSize)
        {
            PAttribute Attribute =
                reinterpret_cast<PAttribute>(
                    File->Data + Offset);

            if (Attribute->AttributeType ==
                TypeAttributeEndMarker)
            {
                break;
            }
            if (Attribute->Length < 0x18 ||
                (Attribute->Length &
                 (sizeof(ULONGLONG) - 1)) != 0 ||
                Attribute->Length >
                    File->Header->ActualSize -
                    Offset)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Fail;
            }
            if (Attribute->IsNonResident)
            {
                Status = AppendFilteredRuns(
                    &Head,
                    &Tail,
                    File->GetCachedDataRuns(
                        Attribute));
                if (!NT_SUCCESS(Status))
                    goto Fail;
            }
            Offset += Attribute->Length;
        }
    }

    *Runs = Head;
    return STATUS_SUCCESS;

Fail:
    FreeDataRun(Head);
    return Status;
}

/*
 * Gathers the distinct extension-record references a file's $ATTRIBUTE_LIST
 * points at (its own base record excluded), for teardown. A file with no
 * attribute list yields an empty set.
 */
NTSTATUS
MasterFileTable::CollectDistinctExtentReferences(
    _In_ PFileRecord File,
    _Out_ PULONGLONG* ExtentReferences,
    _Out_ PULONG ExtentCount)
{
    ULONG Offset = 0;
    ULONG Capacity = 0;
    PULONGLONG References = NULL;
    NTSTATUS Status;

    ASSERT(File != NULL);
    ASSERT(ExtentReferences != NULL);
    ASSERT(ExtentCount != NULL);

    *ExtentReferences = NULL;
    *ExtentCount = 0;
    if (!File->GetAttribute(TypeAttributeList, NULL))
    {
        ASSERT(*ExtentReferences == NULL);
        ASSERT(*ExtentCount == 0);
        return STATUS_SUCCESS;
    }
    Status = File->LoadAttributeList();
    if (!NT_SUCCESS(Status))
        return Status;

    while (Offset +
           FIELD_OFFSET(AttributeListEx, Padding) <=
           File->AttributeListLength)
    {
        PAttributeListEx Entry =
            reinterpret_cast<PAttributeListEx>(
                File->AttributeListData + Offset);
        BOOLEAN Known = FALSE;

        if (Entry->RecordLength <
                FIELD_OFFSET(AttributeListEx, Padding) ||
            Entry->RecordLength >
                File->AttributeListLength - Offset)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Fail;
        }
        Offset += Entry->RecordLength;

        if (GetFRNFromFileRef(Entry->BaseFileRef) ==
            File->RecordNumber)
        {
            continue;
        }
        for (ULONG Index = 0;
             Index < *ExtentCount;
             Index++)
        {
            if (References[Index] ==
                Entry->BaseFileRef)
            {
                Known = TRUE;
                break;
            }
        }
        if (Known)
            continue;
        ASSERT(*ExtentCount <= Capacity);
        if (*ExtentCount == Capacity)
        {
            ULONG NewCapacity;

            if (Capacity &&
                (Capacity > MAXULONG / 2 ||
                 (SIZE_T)Capacity >
                     (~(SIZE_T)0) / sizeof(ULONGLONG) / 2))
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Fail;
            }
            NewCapacity = Capacity ? Capacity * 2 : 8;
            ASSERT(NewCapacity > Capacity);
            PULONGLONG Grown =
                new(PagedPool, TAG_MFT) ULONGLONG[NewCapacity];

            if (!Grown)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Fail;
            }
            if (References)
            {
                RtlCopyMemory(Grown,
                              References,
                              *ExtentCount * sizeof(ULONGLONG));
                delete[] References;
            }
            References = Grown;
            Capacity = NewCapacity;
        }
        ASSERT(*ExtentCount < Capacity);
        References[(*ExtentCount)++] =
            Entry->BaseFileRef;
    }
    ASSERT(*ExtentCount == 0 || References != NULL);
    ASSERT(*ExtentCount != 0 || References == NULL);
    *ExtentReferences = References;
    return STATUS_SUCCESS;

Fail:
    if (References)
        delete[] References;
    *ExtentCount = 0;
    return Status;
}

NTSTATUS
MasterFileTable::DeleteFile(
    _Inout_ PWCHAR Query,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _Out_opt_ PBOOLEAN RecordDeleted,
    _In_ BOOLEAN KeepUnlinkedRecord)
{
    PFileRecord Parent = NULL;
    PFileRecord Child = NULL;
    PWCHAR Name;
    ULONGLONG ChildReference;
    ULONG NameLength;
    NTSTATUS Status;

    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Query || !DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    Status = LookupParentAndChild(
        Query,
        &Parent,
        &Child,
        &ChildReference,
        &Name,
        &NameLength);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DeleteChild(
        Parent,
        Child,
        ChildReference,
        Name,
        NameLength,
        RemoveDirectory,
        CanonicalRecord,
        CanDeleteRecord,
        RecordDeleted,
        KeepUnlinkedRecord);
    delete Child;
    delete Parent;
    return Status;
}

NTSTATUS
MasterFileTable::DeleteFileInDirectory(
    _Inout_ PFileRecord Parent,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _Out_opt_ PBOOLEAN RecordDeleted,
    _In_ BOOLEAN KeepUnlinkedRecord)
{
    PFileRecord Child = NULL;
    ULONGLONG ChildReference;
    NTSTATUS Status;

    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Parent || !Name || !DiskVolume ||
        NameLength == 0 ||
        NameLength > NTFS_MAX_FILE_NAME_LENGTH ||
        Name[NameLength] != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (Parent->DiskVolume != DiskVolume ||
        !Parent->Header ||
        Parent->BaseRecordOwner ||
        !(Parent->Header->Flags & FR_IN_USE))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!(Parent->Header->Flags & FR_IS_DIRECTORY))
        return STATUS_NOT_A_DIRECTORY;

    Status = LookupChildInParent(
        Parent,
        Name,
        &Child,
        &ChildReference);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = DeleteChild(
        Parent,
        Child,
        ChildReference,
        Name,
        NameLength,
        RemoveDirectory,
        CanonicalRecord,
        CanDeleteRecord,
        RecordDeleted,
        KeepUnlinkedRecord);
    delete Child;
    return Status;
}

NTSTATUS
MasterFileTable::DeleteLookedUpChild(
    _Inout_ PFileRecord Parent,
    _Inout_ PFileRecord Child,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _Out_opt_ PBOOLEAN RecordDeleted,
    _In_ BOOLEAN KeepUnlinkedRecord)
{
    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!Parent || !Child || !Name || !DiskVolume ||
        NameLength == 0 ||
        NameLength > NTFS_MAX_FILE_NAME_LENGTH ||
        Name[NameLength] != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (Parent->DiskVolume != DiskVolume ||
        !Parent->Header ||
        Parent->BaseRecordOwner ||
        !(Parent->Header->Flags & FR_IN_USE) ||
        Child->DiskVolume != DiskVolume ||
        Child == Parent ||
        Child == CanonicalRecord ||
        !Child->Header ||
        Child->BaseRecordOwner ||
        Child->Header->BaseFileRecord != 0 ||
        !(Child->Header->Flags & FR_IN_USE))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!(Parent->Header->Flags & FR_IS_DIRECTORY))
        return STATUS_NOT_A_DIRECTORY;
    if (Child->RecordNumber <= NTFS_LAST_RESERVED_FILE_RECORD)
        return STATUS_ACCESS_DENIED;
    return DeleteChild(Parent,
                       Child,
                       MakeFileReference(Child),
                       Name,
                       NameLength,
                       RemoveDirectory,
                       CanonicalRecord,
                       CanDeleteRecord,
                       RecordDeleted,
                       KeepUnlinkedRecord);
}

namespace
{
struct ExtentReferenceCollection
{
    PULONGLONG References = NULL;
    ULONG Count = 0;

    PFileRecord* Records = NULL;

    /* Reserve scratch space before unlinking. Count is bounded by the
       ULONGLONG array already allocated for the references. */
    NTSTATUS AllocateRecords()
    {
        if (!Count)
            return STATUS_SUCCESS;

        Records = new(PagedPool, TAG_MFT) PFileRecord[Count];
        return Records ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    }

    ~ExtentReferenceCollection()
    {
        delete[] Records;
        delete[] References;
    }
};
}

NTSTATUS
MasterFileTable::DeleteChild(
    _Inout_ PFileRecord Parent,
    _Inout_ PFileRecord Child,
    _In_ ULONGLONG ChildReference,
    _In_reads_(NameLength) PWCHAR Name,
    _In_ ULONG NameLength,
    _In_ BOOLEAN RemoveDirectory,
    _In_opt_ PFileRecord CanonicalRecord,
    _In_ BOOLEAN CanDeleteRecord,
    _Out_opt_ PBOOLEAN RecordDeleted,
    _In_ BOOLEAN KeepUnlinkedRecord)
{
    PAttribute NameAttribute;
    PAttribute AliasAttribute;
    PFileNameEx NameValue;
    PFileNameEx AliasValue;
    ULONGLONG ParentReference;
    ULONG RemovedLinks;
    UNICODE_STRING NameString;
    WCHAR AliasName[
        NTFS_MAX_FILE_NAME_LENGTH + 1];
    UNICODE_STRING AliasString = {};
    ExtentReferenceCollection Extents;
    BOOLEAN IsDirectory;
    NTSTATUS Status;

    ASSERT(Parent && Child && Name);
    ASSERT(Child->RecordNumber == GetFRNFromFileRef(ChildReference));
    ParentReference =
        MakeFileReference(Parent);

    if (CanonicalRecord &&
        (!CanonicalRecord->Data ||
         CanonicalRecord->DiskVolume != Child->DiskVolume ||
         CanonicalRecord->RecordBufferSize != Child->RecordBufferSize ||
         CanonicalRecord->RecordNumber != Child->RecordNumber ||
         CanonicalRecord->Header->SequenceNumber != Child->Header->SequenceNumber ||
         CanonicalRecord->BaseRecordOwner || Child->BaseRecordOwner))
    {
        Status = STATUS_INVALID_PARAMETER;
        return Status;
    }

    IsDirectory =
        !!(Child->Header->Flags &
           FR_IS_DIRECTORY);
    if (IsDirectory != !!RemoveDirectory)
    {
        Status = IsDirectory
            ? STATUS_FILE_IS_A_DIRECTORY
            : STATUS_NOT_A_DIRECTORY;
        return Status;
    }
    if (IsDirectory)
    {
        Directory Enumerator(DiskVolume);
        NtfsDirectoryEntry Entry;

        Status = Enumerator.LoadDirectory(
            Child);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = Enumerator.GetNextEntry(
            TRUE,
            &Entry);
        if (NT_SUCCESS(Status))
        {
            Status =
                STATUS_DIRECTORY_NOT_EMPTY;
            return Status;
        }
        if (Status != STATUS_NO_MORE_FILES)
            return Status;
    }

    NameString = NtfsMakeCountedUnicodeString(
        Name,
        NameLength * sizeof(WCHAR));
    Status = FindFileNamePair(
        Child,
        ParentReference,
        &NameString,
        &NameAttribute,
        &NameValue,
        &AliasAttribute,
        &AliasValue);
    if (!NT_SUCCESS(Status))
        return Status;
    RemovedLinks = 1;
    if (AliasAttribute)
    {
        AliasString = CaptureAlias(AliasValue, AliasName);
        RemovedLinks = 2;
    }

    if (Child->Header->HardLinkCount <= RemovedLinks && !CanDeleteRecord &&
        !KeepUnlinkedRecord)
    {
        Status = STATUS_INVALID_DEVICE_STATE;
        return Status;
    }

    if (Child->Header->HardLinkCount <= RemovedLinks &&
        !KeepUnlinkedRecord)
    {
        Status = CollectDistinctExtentReferences(
            Child,
            &Extents.References,
            &Extents.Count);
        if (NT_SUCCESS(Status))
            Status = Extents.AllocateRecords();
        if (!NT_SUCCESS(Status))
            return Status;
    }

    {
        Directory ParentIndex(DiskVolume);

        Status =
            ParentIndex.RemoveFileFromDirectory(
                Parent,
                ChildReference,
                &NameString);
        if (!NT_SUCCESS(Status))
            return Status;
        if (AliasAttribute)
        {
            Status =
                ParentIndex.
                    RemoveFileFromDirectory(
                        Parent,
                        ChildReference,
                        &AliasString);
            if (!NT_SUCCESS(Status))
            {
                NTSTATUS RestoreStatus;

                /* The primary index entry is already gone; restore it before failing. */
                ASSERT(NameValue != NULL);
                RestoreStatus =
                    ParentIndex.AddFileToDirectory(
                        Parent,
                        ChildReference,
                        NameValue);
                if (!NT_SUCCESS(RestoreStatus))
                {
                    DPRINT1(
                        "Delete-child rollback failed: "
                        "0x%lx.\n",
                        RestoreStatus);
                }
                return Status;
            }
        }
    }

    if (Child->Header->HardLinkCount >
        RemovedLinks || KeepUnlinkedRecord)
    {
        /* Other links survive: drop only these names. */
        Status = RemoveFileNameFromRecord(
            Child,
            ParentReference,
            &NameString);
        if (!NT_SUCCESS(Status))
            return Status;
        Child->Header->HardLinkCount =
            Child->Header->HardLinkCount > RemovedLinks
                ? (USHORT)(
                      Child->Header->HardLinkCount -
                      RemovedLinks)
                : 0;
        Status = Child->StampChangeTime(FALSE);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = WriteFileRecordToMFT(Child);
        if (NT_SUCCESS(Status) && CanonicalRecord)
            Status = CanonicalRecord->RefreshFrom(*Child);
        return Status;
    }

    /*
     * Last name: the record set and its allocation go away. Runs are
     * captured while the records are still alive, records are blanked
     * next, and only then do the clusters return to $Bitmap.
     */
    return ReleaseFileRecordSet(
        Child,
        ChildReference,
        RecordDeleted,
        Extents.References,
        Extents.Records,
        Extents.Count);
}

NTSTATUS
MasterFileTable::ReleaseFileRecordSet(
    _Inout_ PFileRecord File,
    _In_ ULONGLONG FileReference,
    _Out_opt_ PBOOLEAN RecordDeleted,
    _In_reads_opt_(ExtentCount) PULONGLONG ExtentReferences,
    _Out_opt_ PFileRecord* Extents,
    _In_ ULONG ExtentCount)
{
    PDataRun ReleaseRuns = NULL;
    BOOLEAN HasReparseTag = FALSE;
    BOOLEAN HasObjectId;
    ULONG ReparseTag = 0;
    PAttribute ReparseAttribute;
    ObjectIdEx ObjectId;
    NTSTATUS Status;

    ASSERT(File != NULL);
    ASSERT(ExtentCount == 0 || (ExtentReferences && Extents));

    HasObjectId = NT_SUCCESS(File->ReadObjectId(&ObjectId));

    ReparseAttribute = File->GetAttribute(TypeReparsePoint, NULL);
    if (ReparseAttribute)
    {
        ULONG TagLength = sizeof(ReparseTag);

        Status = File->CopyData(ReparseAttribute,
                                reinterpret_cast<PUCHAR>(&ReparseTag),
                                &TagLength,
                                0);
        if (!NT_SUCCESS(Status))
            return Status;
        HasReparseTag = TagLength == 0;
    }

    Status = CollectReleasableRuns(
        File,
        &ReleaseRuns);
    for (ULONG Index = 0;
         NT_SUCCESS(Status) && Index < ExtentCount;
         Index++)
    {
        Extents[Index] =
            File->GetExtentRecord(
                ExtentReferences[Index]);
        if (!Extents[Index])
            Status = STATUS_FILE_CORRUPT_ERROR;
    }
    /* The runs to release hold the attribute list too. */
    File->ForgetAttributeListRuns();
    /* The base record goes first: no file may name a record that is free. */
    if (NT_SUCCESS(Status))
        Status = DeallocateBaseFileRecord(File);
    for (ULONG Index = 0;
         NT_SUCCESS(Status) && Index < ExtentCount;
         Index++)
    {
        Status = DeallocateExtensionFileRecord(
            Extents[Index]);
    }
    if (NT_SUCCESS(Status))
    {
        if (RecordDeleted)
            *RecordDeleted = TRUE;
        if (HasReparseTag)
        {
            Status = NtfsUpdateReparseIndex(DiskVolume,
                                            ReparseTag,
                                            FileReference,
                                            TRUE);
        }
        if (NT_SUCCESS(Status) && HasObjectId)
            Status = NtfsUpdateObjectIdIndex(DiskVolume, &ObjectId, FileReference, TRUE);
    }
    if (NT_SUCCESS(Status) && ReleaseRuns)
    {
        NTSTATUS ReleaseStatus =
            DiskVolume->ReleaseClusters(
                ReleaseRuns);
        if (!NT_SUCCESS(ReleaseStatus))
        {
            DPRINT1(
                "Deleted file's clusters were "
                "not all released: 0x%lx.\n",
                ReleaseStatus);
        }
    }
    FreeDataRun(ReleaseRuns);
    return Status;
}

NTSTATUS
MasterFileTable::DeleteUnlinkedFile(
    _In_ ULONGLONG FileReference,
    _Out_opt_ PBOOLEAN RecordDeleted)
{
    PFileRecord File = NULL;
    ExtentReferenceCollection Extents;
    NTSTATUS Status;

    if (RecordDeleted)
        *RecordDeleted = FALSE;
    if (!DiskVolume || GetFRNFromFileRef(FileReference) > MAXULONG)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    Status = GetFileRecord(
        (ULONG)GetFRNFromFileRef(FileReference),
        &File);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!(File->Header->Flags & FR_IN_USE) ||
        File->Header->BaseFileRecord != 0 ||
        File->Header->SequenceNumber !=
            GetSequenceFromFileRef(FileReference))
    {
        Status = STATUS_FILE_DELETED;
    }
    else if (File->Header->HardLinkCount != 0 ||
             File->GetAttribute(TypeFileName, NULL))
    {
        Status = STATUS_INVALID_DEVICE_STATE;
    }
    else if (File->Header->Flags & FR_IS_DIRECTORY)
    {
        Directory Enumerator(DiskVolume);
        NtfsDirectoryEntry Entry;

        Status = Enumerator.LoadDirectory(File);
        if (NT_SUCCESS(Status))
            Status = Enumerator.GetNextEntry(TRUE, &Entry);
        if (NT_SUCCESS(Status))
            Status = STATUS_DIRECTORY_NOT_EMPTY;
        else if (Status == STATUS_NO_MORE_FILES)
            Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        Status = CollectDistinctExtentReferences(
            File,
            &Extents.References,
            &Extents.Count);
        if (NT_SUCCESS(Status))
            Status = Extents.AllocateRecords();
    }
    if (NT_SUCCESS(Status))
    {
        Status = ReleaseFileRecordSet(
            File,
            FileReference,
            RecordDeleted,
            Extents.References,
            Extents.Records,
            Extents.Count);
    }
    delete File;
    return Status;
}

NTSTATUS
MasterFileTable::CreateHardLink(
    _Inout_ PWCHAR ExistingQuery,
    _Inout_ PWCHAR NewQuery)
{
    Directory NewParentIndex(DiskVolume);
    PFileRecord OldParent = NULL;
    PFileRecord Child = NULL;
    PFileRecord NewParent = NULL;
    PAttribute NameAttribute;
    PAttribute NewAttribute;
    PFileNameEx SourceValue;
    PFileNameEx NewValue;
    PWCHAR OldName;
    PWCHAR NewName;
    ULONGLONG ChildReference;
    ULONGLONG ExistingReference;
    ULONGLONG NewParentReference;
    ULONG OldNameLength;
    ULONG NewNameLength;
    ULONG WalkOffset = 0;
    UNICODE_STRING NameString;
    NTSTATUS Status;

    if (!ExistingQuery || !NewQuery ||
        !DiskVolume)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    Status = LookupParentAndChild(
        ExistingQuery,
        &OldParent,
        &Child,
        &ChildReference,
        &OldName,
        &OldNameLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Child->Header->Flags &
        FR_IS_DIRECTORY)
    {
        Status = STATUS_FILE_IS_A_DIRECTORY;
        goto Done;
    }

    Status = SplitAndResolveParent(
        NewQuery,
        TRUE,
        &NewParent,
        &NewName,
        &NewNameLength);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (NewParent->RecordNumber ==
        OldParent->RecordNumber)
    {
        /*
         * One directory, one record object: two loaded copies would
         * desynchronize as soon as either side commits.
         */
        delete NewParent;
        NewParent = OldParent;
    }
    NewParentReference =
        MakeFileReference(NewParent);

    Status = NewParentIndex.FindNextFile(
        NewParent,
        NewName,
        &ExistingReference);
    if (NT_SUCCESS(Status))
    {
        Status = STATUS_OBJECT_NAME_COLLISION;
        goto Done;
    }
    if (Status != STATUS_NOT_FOUND)
        goto Done;

    Status = EnsureFileNameSpace(Child, NewNameLength, OldParent, NewParent);
    if (Status == STATUS_BUFFER_TOO_SMALL)
        Status = Child->CreateInitialAttributeList();
    if (!NT_SUCCESS(Status))
        goto Done;

    /* Copy the duplicated information from any existing name. */
    Status = EnumerateFileNames(
        Child,
        &WalkOffset,
        &NameAttribute,
        &SourceValue);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (!NameAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Status = InsertFileNameLink(
        Child,
        SourceValue,
        NewParentReference,
        NewName,
        NewNameLength,
        NAME_TYPE_POSIX,
        &NewAttribute,
        &NewValue);
    if (!NT_SUCCESS(Status))
        goto Done;
    Child->Header->HardLinkCount++;
    Status = Child->StampChangeTime(TRUE);
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = WriteFileRecordToMFT(Child);
    if (!NT_SUCCESS(Status))
        goto Done;

    NameString = NtfsMakeCountedUnicodeString(
        NewValue->Name,
        NewNameLength * sizeof(WCHAR));
    Status = NewParentIndex.AddFileToDirectory(
        NewParent,
        ChildReference,
        NewValue);
    if (!NT_SUCCESS(Status))
    {
        /* Unpublish the link the record already carries. */
        NTSTATUS RollbackStatus =
            RemoveFileNameFromRecord(
                Child,
                NewParentReference,
                &NameString);
        if (NT_SUCCESS(RollbackStatus))
        {
            Child->Header->HardLinkCount--;
            RollbackStatus =
                WriteFileRecordToMFT(Child);
        }
        if (!NT_SUCCESS(RollbackStatus))
        {
            DPRINT1(
                "Hard-link rollback failed: "
                "0x%lx.\n",
                RollbackStatus);
        }
    }

Done:
    if (NewParent != OldParent)
        delete NewParent;
    delete Child;
    delete OldParent;
    return Status;
}

NTSTATUS
MasterFileTable::ReconnectFile(
    _In_ PFileRecord File,
    _In_ ULONGLONG OldParentReference,
    _In_ PFileRecord NewParent,
    _In_opt_ PWCHAR NewName)
{
    Directory NewParentIndex(DiskVolume);
    ULONGLONG NewParentReference;
    ULONGLONG FileReference;
    ULONGLONG ExistingReference;
    PAttribute NameAttribute;
    PFileNameEx Value;
    ULONG WalkOffset = 0;
    ULONG Moved = 0;
    NTSTATUS Status;

    if (!File || !NewParent || !DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (!(NewParent->Header->Flags & FR_IS_DIRECTORY))
        return STATUS_NOT_A_DIRECTORY;

    NewParentReference = MakeFileReference(NewParent);
    FileReference = MakeFileReference(File);

    if (NewName)
    {
        UCHAR Source[FIELD_OFFSET(FileNameEx, NameLength)];
        ULONG NameLength = (ULONG)NtfsWcsLen(NewName);
        UCHAR NameType = NAME_TYPE_POSIX;
        PAttribute NewAttribute;
        PFileNameEx NewValue;

        if (!NameLength || NameLength > NTFS_MAX_FILE_NAME_LENGTH)
            return STATUS_OBJECT_NAME_INVALID;
        Status = NewParentIndex.FindNextFile(NewParent, NewName, &ExistingReference);
        if (NT_SUCCESS(Status))
            return STATUS_OBJECT_NAME_COLLISION;
        if (Status != STATUS_NOT_FOUND)
            return Status;

        for (;;)
        {
            WalkOffset = 0;
            do
            {
                Status = EnumerateFileNames(File, &WalkOffset, &NameAttribute, &Value);
            } while (NT_SUCCESS(Status) && NameAttribute &&
                     Value->ParentFileReference != OldParentReference);
            if (!NT_SUCCESS(Status))
                return Status;
            if (!NameAttribute)
                break;
            if (!Moved || Value->NameType != NAME_TYPE_DOS)
            {
                RtlCopyMemory(Source, Value, sizeof(Source));
                NameType = (Value->NameType & NAME_TYPE_WIN32) ? NAME_TYPE_WIN32 : NAME_TYPE_POSIX;
            }
            Status = File->RemoveListedAttribute(NameAttribute);
            if (!NT_SUCCESS(Status))
                return Status;
            Moved++;
        }
        if (!Moved)
            return STATUS_NOT_FOUND;

        Status = EnsureFileNameSpace(File, NameLength, NewParent, NewParent);
        if (!NT_SUCCESS(Status))
            return Status;
        Status = InsertFileNameLink(File,
                                    reinterpret_cast<const FileNameEx*>(Source),
                                    NewParentReference,
                                    NewName,
                                    NameLength,
                                    NameType,
                                    &NewAttribute,
                                    &NewValue);
        if (!NT_SUCCESS(Status))
            return Status;
        File->Header->HardLinkCount = (USHORT)(File->Header->HardLinkCount > Moved
                                                   ? File->Header->HardLinkCount - Moved + 1
                                                   : 1);
        Status = WriteFileRecordToMFT(File);
        if (!NT_SUCCESS(Status))
            return Status;
        return NewParentIndex.AddFileToDirectory(NewParent, FileReference, NewValue);
    }

    for (;;)
    {
        Status = EnumerateFileNames(File, &WalkOffset, &NameAttribute, &Value);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!NameAttribute)
            break;
        if (Value->ParentFileReference == OldParentReference)
        {
            PFileRecord Owner = File->GetAttributeOwner(NameAttribute);

            Value->ParentFileReference = NewParentReference;
            Moved++;
            if (Owner != File)
            {
                Status = Owner ? WriteFileRecordToMFT(Owner) : STATUS_FILE_CORRUPT_ERROR;
                if (!NT_SUCCESS(Status))
                    return Status;
            }
        }
    }
    if (!Moved)
        return STATUS_NOT_FOUND;

    Status = WriteFileRecordToMFT(File);
    if (!NT_SUCCESS(Status))
        return Status;

    WalkOffset = 0;
    for (;;)
    {
        Status = EnumerateFileNames(File, &WalkOffset, &NameAttribute, &Value);
        if (!NT_SUCCESS(Status) || !NameAttribute)
            return Status;
        if (Value->ParentFileReference != NewParentReference)
            continue;
        Status = NewParentIndex.AddFileToDirectory(NewParent, FileReference, Value);
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

NTSTATUS
MasterFileTable::RemoveFileNamesUnderParent(
    _In_ PFileRecord File,
    _In_ ULONGLONG ParentReference,
    _Out_ PULONG Removed,
    _In_opt_ const FileNameEx* Only)
{
    PAttribute NameAttribute;
    PFileNameEx Value;
    ULONG WalkOffset;
    NTSTATUS Status;

    *Removed = 0;
    if (!File || !DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    for (;;)
    {
        WalkOffset = 0;
        do
        {
            Status = EnumerateFileNames(File, &WalkOffset, &NameAttribute, &Value);
        } while (NT_SUCCESS(Status) && NameAttribute &&
                 (Value->ParentFileReference != ParentReference ||
                  (Only &&
                   (Value->NameLength != Only->NameLength ||
                    RtlCompareMemory(Value->Name, Only->Name, Only->NameLength * sizeof(WCHAR)) !=
                        Only->NameLength * sizeof(WCHAR)))));
        if (!NT_SUCCESS(Status))
            return Status;
        if (!NameAttribute)
            break;
        Status = File->RemoveListedAttribute(NameAttribute);
        if (!NT_SUCCESS(Status))
            return Status;
        (*Removed)++;
    }
    if (!*Removed)
        return STATUS_NOT_FOUND;

    File->Header->HardLinkCount = File->Header->HardLinkCount > *Removed
                                      ? (USHORT)(File->Header->HardLinkCount - *Removed)
                                      : 1;
    return WriteFileRecordToMFT(File);
}

/*
 * Splits a path into its final component and parent directory and resolves
 * the parent. ValidateName applies new-name character rules (creation,
 * rename, and link destinations); an existing-name lookup instead accepts
 * any component within the length bound. On success Parent is caller-owned.
 */
NTSTATUS
MasterFileTable::SplitAndResolveParent(
    _Inout_ PWCHAR Query,
    _In_ BOOLEAN ValidateName,
    _Out_ PFileRecord* Parent,
    _Out_ PWCHAR* Name,
    _Out_ PULONG NameLength)
{
    SIZE_T QueryCharacters;
    ULONG NameOffset;
    WCHAR SavedCharacter;
    NTSTATUS Status;

    *Parent = NULL;
    *Name = NULL;
    *NameLength = 0;

    QueryCharacters = NtfsWcsLen(Query);
    while (QueryCharacters != 0 &&
           Query[QueryCharacters - 1] == L'\\')
    {
        QueryCharacters--;
    }
    if (QueryCharacters == 0 ||
        QueryCharacters > MAXULONG)
    {
        return STATUS_OBJECT_NAME_INVALID;
    }
    Query[QueryCharacters] = L'\0';

    NameOffset = (ULONG)QueryCharacters;
    while (NameOffset != 0 &&
           Query[NameOffset - 1] != L'\\')
    {
        NameOffset--;
    }
    *Name = Query + NameOffset;
    *NameLength =
        (ULONG)QueryCharacters - NameOffset;
    if (ValidateName)
    {
        Status = NtfsValidateComponentName(
            *Name,
            *NameLength);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    else if (*NameLength == 0 ||
             *NameLength > NTFS_MAX_FILE_NAME_LENGTH)
    {
        return STATUS_OBJECT_NAME_INVALID;
    }

    if (NameOffset == 0)
    {
        Status = GetFileRecord(_Root, Parent);
    }
    else
    {
        SavedCharacter = Query[NameOffset - 1];
        Query[NameOffset - 1] = L'\0';
        Status = Query[0] == L'\0'
            ? GetFileRecord(_Root, Parent)
            : GetFileRecordFromQuery(
                  Query,
                  Parent);
        Query[NameOffset - 1] = SavedCharacter;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    if (!*Parent ||
        !((*Parent)->Header->Flags &
          FR_IS_DIRECTORY))
    {
        delete *Parent;
        *Parent = NULL;
        return STATUS_NOT_A_DIRECTORY;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::RenameFile(
    _Inout_ PWCHAR OldQuery,
    _Inout_ PWCHAR NewQuery,
    _In_opt_ PCWSTR PreferredShortName,
    _In_ ULONG PreferredShortNameLength)
{
    Directory OldParentIndex(DiskVolume);
    Directory NewParentIndex(DiskVolume);
    PFileRecord OldParent = NULL;
    PFileRecord Child = NULL;
    PFileRecord NewParent = NULL;
    PAttribute NameAttribute;
    PAttribute AliasAttribute;
    PAttribute NewAttribute;
    PFileNameEx NameValue;
    PFileNameEx AliasValue;
    PFileNameEx NewValue;
    PWCHAR OldName;
    PWCHAR NewName;
    ULONGLONG ChildReference;
    ULONGLONG ExistingReference;
    ULONGLONG OldParentReference;
    ULONGLONG NewParentReference;
    ULONG OldNameLength;
    ULONG NewNameLength;
    ULONG RemovedLinks = 1;
    UNICODE_STRING OldNameString;
    UNICODE_STRING NewNameString;
    WCHAR AliasName[
        NTFS_MAX_FILE_NAME_LENGTH + 1];
    UNICODE_STRING AliasString = {};
    WCHAR ShortName[13];
    ULONG ShortNameLength = 0;
    BOOLEAN WantAlias;
    BOOLEAN OwnShortName;
    BOOLEAN CaseOnly;
    BOOLEAN NewEntryAdded = FALSE;
    BOOLEAN OldEntryRemoved = FALSE;
    NTSTATUS Status;

    if (!OldQuery || !NewQuery || !DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    Status = LookupParentAndChild(
        OldQuery,
        &OldParent,
        &Child,
        &ChildReference,
        &OldName,
        &OldNameLength);
    if (!NT_SUCCESS(Status))
        return Status;
    OldParentReference =
        MakeFileReference(OldParent);

    Status = SplitAndResolveParent(
        NewQuery,
        TRUE,
        &NewParent,
        &NewName,
        &NewNameLength);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (NewParent->RecordNumber ==
        OldParent->RecordNumber)
    {
        /*
         * One directory, one record object: two loaded copies would
         * desynchronize as soon as either side commits.
         */
        delete NewParent;
        NewParent = OldParent;
    }
    NewParentReference =
        MakeFileReference(NewParent);

    OldNameString =
        NtfsMakeCountedUnicodeString(
            OldName,
            OldNameLength * sizeof(WCHAR));
    NewNameString =
        NtfsMakeCountedUnicodeString(
            NewName,
            NewNameLength * sizeof(WCHAR));
    if (NewParentReference ==
        OldParentReference)
    {
        LONG Comparison;

        Status = DiskVolume->CollateFileNames(
            &OldNameString,
            &NewNameString,
            NewParent->IsCaseSensitiveDirectory(),
            &Comparison);
        if (!NT_SUCCESS(Status))
            goto Done;
        CaseOnly = Comparison == 0;
    }
    else
    {
        CaseOnly = FALSE;
    }
    if (CaseOnly)
    {
        Status = FindFileNamePair(Child, OldParentReference, &OldNameString,
                                 &NameAttribute, &NameValue, &AliasAttribute, &AliasValue);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (NameValue->NameLength == NewNameLength &&
            RtlCompareMemory(NameValue->Name, NewName, NewNameLength * sizeof(WCHAR)) ==
                NewNameLength * sizeof(WCHAR))
        {
            Status = STATUS_SUCCESS;
            goto Done;
        }
    }

    Status = NewParentIndex.FindNextFile(
        NewParent,
        NewName,
        &ExistingReference);
    if (NT_SUCCESS(Status))
    {
        if (!(CaseOnly &&
              ExistingReference ==
                  ChildReference))
        {
            Status =
                STATUS_OBJECT_NAME_COLLISION;
            goto Done;
        }
    }
    else if (Status != STATUS_NOT_FOUND)
    {
        goto Done;
    }

    WantAlias = DiskVolume->Generate8dot3Names &&
                !NtfsIsLegalShortName(NewName, NewNameLength);
    Status = EnsureFileNameSpace(Child, NewNameLength, OldParent, NewParent,
                                 WantAlias ? 12 : 0);
    if (Status == STATUS_BUFFER_TOO_SMALL && WantAlias)
    {
        WantAlias = FALSE;
        Status = EnsureFileNameSpace(Child, NewNameLength, OldParent, NewParent);
    }
    if (Status == STATUS_BUFFER_TOO_SMALL &&
        !Child->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
    {
        Status = Child->CreateInitialAttributeList();
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    Status = FindFileNamePair(
        Child,
        OldParentReference,
        &OldNameString,
        &NameAttribute,
        &NameValue,
        &AliasAttribute,
        &AliasValue);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (AliasAttribute)
    {
        AliasString = CaptureAlias(AliasValue, AliasName);
        RemovedLinks = 2;
    }
    OwnShortName = DiskVolume->Generate8dot3Names &&
                   (AliasAttribute || Child->Header->HardLinkCount == 1) &&
                   NtfsIsLegalShortName(NewName, NewNameLength);
    if (WantAlias && (AliasAttribute || Child->Header->HardLinkCount == 1))
    {
        Status = NtfsGenerateShortName(
            DiskVolume,
            NewParent,
            NewName,
            NewNameLength,
            PreferredShortName,
            PreferredShortNameLength,
            ChildReference,
            (AliasAttribute && NewParent == OldParent) ? &AliasString : NULL,
            ShortName,
            &ShortNameLength);
        if (Status == STATUS_NOT_FOUND)
            ShortNameLength = 0;
        else if (!NT_SUCCESS(Status))
            goto Done;
    }

    Status = InsertFileNameLink(
        Child,
        NameValue,
        NewParentReference,
        NewName,
        NewNameLength,
        ShortNameLength ? NAME_TYPE_WIN32 : (OwnShortName ? NAME_TYPE_WIN32_AND_DOS : NAME_TYPE_POSIX),
        &NewAttribute,
        &NewValue);
    if (Status == STATUS_BUFFER_TOO_SMALL &&
        (Child->Header->Flags & FR_IS_DIRECTORY))
    {
        Directory ChildIndex(DiskVolume);

        Status = ChildIndex.PushDownResidentRoot(Child);
        if (NT_SUCCESS(Status))
        {
            Status = FindFileNamePair(
                Child,
                OldParentReference,
                &OldNameString,
                &NameAttribute,
                &NameValue,
                &AliasAttribute,
                &AliasValue);
        }
        if (NT_SUCCESS(Status))
        {
            Status = InsertFileNameLink(
                Child,
                NameValue,
                NewParentReference,
                NewName,
                NewNameLength,
                ShortNameLength ? NAME_TYPE_WIN32 : (OwnShortName ? NAME_TYPE_WIN32_AND_DOS : NAME_TYPE_POSIX),
                &NewAttribute,
                &NewValue);
        }
    }
    if (Status == STATUS_BUFFER_TOO_SMALL &&
        !Child->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
    {
        Status = Child->CreateInitialAttributeList();
        if (NT_SUCCESS(Status))
        {
            Status = FindFileNamePair(
                Child,
                OldParentReference,
                &OldNameString,
                &NameAttribute,
                &NameValue,
                &AliasAttribute,
                &AliasValue);
        }
        if (NT_SUCCESS(Status))
        {
            Status = InsertFileNameLink(
                Child,
                NameValue,
                NewParentReference,
                NewName,
                NewNameLength,
                ShortNameLength ? NAME_TYPE_WIN32 : (OwnShortName ? NAME_TYPE_WIN32_AND_DOS : NAME_TYPE_POSIX),
                &NewAttribute,
                &NewValue);
        }
    }
    if (!NT_SUCCESS(Status))
        goto Done;
    ASSERT(!OldEntryRemoved);
    Status = WriteFileRecordToMFT(Child);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (CaseOnly)
    {
        Status =
            OldParentIndex.
                RemoveFileFromDirectory(
                    OldParent,
                    ChildReference,
                    &OldNameString);
        if (!NT_SUCCESS(Status))
            goto Rollback;
        OldEntryRemoved = TRUE;
    }

    Status = NewParentIndex.AddFileToDirectory(
        NewParent,
        ChildReference,
        NewValue);
    if (!NT_SUCCESS(Status))
        goto Rollback;
    NewEntryAdded = TRUE;

    if (!CaseOnly)
    {
        Status =
            OldParentIndex.
                RemoveFileFromDirectory(
                    OldParent,
                    ChildReference,
                    &OldNameString);
        if (!NT_SUCCESS(Status))
            goto Rollback;
        OldEntryRemoved = TRUE;
    }
    if (AliasAttribute)
    {
        Status =
            OldParentIndex.
                RemoveFileFromDirectory(
                    OldParent,
                    ChildReference,
                    &AliasString);
        if (!NT_SUCCESS(Status))
            goto Rollback;
    }

    /* Drop the old on-record names and settle the link count. */
    Status = RemoveFileNameFromRecord(
        Child,
        OldParentReference,
        &OldNameString);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (RemovedLinks > 1)
    {
        Child->Header->HardLinkCount =
            (USHORT)(
                Child->Header->HardLinkCount -
                (RemovedLinks - 1));
    }
    if (ShortNameLength)
    {
        Status = FindFileNamePair(
            Child,
            NewParentReference,
            &NewNameString,
            &NameAttribute,
            &NameValue,
            &AliasAttribute,
            &AliasValue);
        if (NT_SUCCESS(Status))
        {
            Status = InsertFileNameLink(
                Child,
                NameValue,
                NewParentReference,
                ShortName,
                ShortNameLength,
                NAME_TYPE_DOS,
                &NewAttribute,
                &NewValue);
        }
        if (Status == STATUS_BUFFER_TOO_SMALL &&
            (Child->Header->Flags & FR_IS_DIRECTORY))
        {
            Directory ChildIndex(DiskVolume);

            Status = ChildIndex.PushDownResidentRoot(Child);
            if (NT_SUCCESS(Status))
            {
                Status = FindFileNamePair(
                    Child,
                    NewParentReference,
                    &NewNameString,
                    &NameAttribute,
                    &NameValue,
                    &AliasAttribute,
                    &AliasValue);
            }
            if (NT_SUCCESS(Status))
            {
                Status = InsertFileNameLink(
                    Child,
                    NameValue,
                    NewParentReference,
                    ShortName,
                    ShortNameLength,
                    NAME_TYPE_DOS,
                    &NewAttribute,
                    &NewValue);
            }
        }
        if (Status == STATUS_BUFFER_TOO_SMALL &&
            !Child->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
        {
            Status = Child->CreateInitialAttributeList();
            if (NT_SUCCESS(Status))
            {
                Status = FindFileNamePair(
                    Child,
                    NewParentReference,
                    &NewNameString,
                    &NameAttribute,
                    &NameValue,
                    &AliasAttribute,
                    &AliasValue);
            }
            if (NT_SUCCESS(Status))
            {
                Status = InsertFileNameLink(
                    Child,
                    NameValue,
                    NewParentReference,
                    ShortName,
                    ShortNameLength,
                    NAME_TYPE_DOS,
                    &NewAttribute,
                    &NewValue);
            }
        }
        if (!NT_SUCCESS(Status))
            goto Done;
        Child->Header->HardLinkCount++;
    }
    Status = Child->StampChangeTime(!(Child->Header->Flags & FR_IS_DIRECTORY));
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = WriteFileRecordToMFT(Child);
    if (NT_SUCCESS(Status) && ShortNameLength)
    {
        Directory AliasIndex(DiskVolume);
        UNICODE_STRING ShortString = NtfsMakeCountedUnicodeString(
            ShortName,
            (USHORT)(ShortNameLength * sizeof(WCHAR)));

        Status = FindFileNamePair(
            Child,
            NewParentReference,
            &ShortString,
            &NameAttribute,
            &NameValue,
            &AliasAttribute,
            &AliasValue);
        if (NT_SUCCESS(Status))
        {
            Status = AliasIndex.AddFileToDirectory(
                NewParent,
                ChildReference,
                NameValue);
        }
        if (!NT_SUCCESS(Status) && NameAttribute &&
            NT_SUCCESS(Child->RemoveListedAttribute(NameAttribute)))
        {
            Child->Header->HardLinkCount--;
            (void)WriteFileRecordToMFT(Child);
        }
    }
    goto Done;

Rollback:
    {
        NTSTATUS RollbackStatus = Status;

        ASSERT(!NT_SUCCESS(RollbackStatus));
        if (NewEntryAdded)
        {
            (void)NewParentIndex.
                RemoveFileFromDirectory(
                    NewParent,
                    ChildReference,
                    &NewNameString);
        }
        ASSERT(NewAttribute);
        if (NewAttribute &&
            NT_SUCCESS(Child->RemoveListedAttribute(NewAttribute)))
        {
            (void)WriteFileRecordToMFT(Child);
        }
        if (OldEntryRemoved)
        {
            PAttribute OriginalAttribute;
            PFileNameEx OriginalValue;
            PAttribute OriginalAlias;
            PFileNameEx OriginalAliasValue;

            if (NT_SUCCESS(FindFileNamePair(
                    Child,
                    OldParentReference,
                    &OldNameString,
                    &OriginalAttribute,
                    &OriginalValue,
                    &OriginalAlias,
                    &OriginalAliasValue)))
            {
                (void)OldParentIndex.
                    AddFileToDirectory(
                        OldParent,
                        ChildReference,
                        OriginalValue);
            }
        }
        Status = RollbackStatus;
    }

Done:
    if (NewParent != OldParent)
        delete NewParent;
    delete Child;
    delete OldParent;
    return Status;
}

NTSTATUS
MasterFileTable::GetPathFromFileReference(
    _In_ ULONGLONG FileReference,
    _Out_ PWCHAR Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG PathLength)
{
    ULONGLONG Current = FileReference & 0x0000FFFFFFFFFFFFULL;
    USHORT Sequence = (USHORT)(FileReference >> 48);
    PFileRecord File = NULL;
    ULONG Position = BufferLength;
    ULONG Depth = 0;
    NTSTATUS Status;

    *PathLength = 0;
    if (BufferLength < 2)
        return STATUS_BUFFER_TOO_SMALL;
    if (Current > MAXULONG)
        return STATUS_INVALID_PARAMETER;

    Status = GetFileRecord((ULONG)Current, &File);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_PARAMETER;
    if (!(File->Header->Flags & FR_IN_USE) ||
        File->Header->BaseFileRecord != 0 ||
        (Sequence != 0 && File->Header->SequenceNumber != Sequence))
    {
        delete File;
        return STATUS_INVALID_PARAMETER;
    }

    while (Current != _Root)
    {
        PAttribute Attribute;
        PFileNameEx FileName;
        PFileNameEx Chosen = NULL;
        ULONG Offset = 0;
        ULONGLONG Parent;

        for (;;)
        {
            Status = EnumerateFileNames(File, &Offset, &Attribute, &FileName);
            if (!NT_SUCCESS(Status) || !FileName)
                break;
            if (FileName->NameType != NAME_TYPE_DOS)
            {
                Chosen = FileName;
                break;
            }
        }
        if (!Chosen)
        {
            delete File;
            return NT_SUCCESS(Status) ? STATUS_FILE_CORRUPT_ERROR : Status;
        }
        if (Position < (ULONG)Chosen->NameLength + 1)
        {
            delete File;
            return STATUS_BUFFER_TOO_SMALL;
        }
        Position -= Chosen->NameLength;
        RtlCopyMemory(&Buffer[Position], Chosen->Name, Chosen->NameLength * sizeof(WCHAR));
        Buffer[--Position] = L'\\';

        Parent = Chosen->ParentFileReference & 0x0000FFFFFFFFFFFFULL;
        delete File;
        File = NULL;
        if (++Depth > 4096 || Parent > MAXULONG)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = GetFileRecord((ULONG)Parent, &File);
        if (!NT_SUCCESS(Status))
            return Status;
        Current = Parent;
    }
    delete File;

    if (Position == BufferLength)
        Buffer[--Position] = L'\\';

    RtlMoveMemory(Buffer, &Buffer[Position], (BufferLength - Position) * sizeof(WCHAR));
    *PathLength = BufferLength - Position;
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::GetLinkName(
    _In_ PFileRecord File,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING Name,
    _Out_ PUNICODE_STRING LinkName)
{
    PAttribute NameAttribute;
    PAttribute AliasAttribute;
    PFileNameEx NameValue;
    PFileNameEx AliasValue;
    NTSTATUS Status;

    RtlZeroMemory(LinkName, sizeof(*LinkName));
    Status = FindFileNamePair(File, ParentReference, Name,
                             &NameAttribute, &NameValue, &AliasAttribute, &AliasValue);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NameValue->NameType == NAME_TYPE_DOS && AliasValue)
        NameValue = AliasValue;
    *LinkName = NtfsMakeCountedUnicodeString(NameValue->Name,
                                            NameValue->NameLength * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::GetLinkShortName(
    _In_ PFileRecord File,
    _In_ ULONGLONG ParentReference,
    _In_ PUNICODE_STRING Name,
    _Out_ PUNICODE_STRING ShortName)
{
    PAttribute NameAttribute;
    PAttribute AliasAttribute;
    PFileNameEx NameValue;
    PFileNameEx AliasValue;
    NTSTATUS Status;

    RtlZeroMemory(ShortName, sizeof(*ShortName));
    Status = FindFileNamePair(File, ParentReference, Name,
                             &NameAttribute, &NameValue, &AliasAttribute, &AliasValue);
    if (!NT_SUCCESS(Status))
        return Status;
    if (NameValue->NameType != NAME_TYPE_DOS &&
        NameValue->NameType != NAME_TYPE_WIN32_AND_DOS)
    {
        NameValue = AliasValue;
    }
    if (NameValue &&
        (NameValue->NameType == NAME_TYPE_DOS ||
         NameValue->NameType == NAME_TYPE_WIN32_AND_DOS))
    {
        *ShortName = NtfsMakeCountedUnicodeString(NameValue->Name,
                                                 NameValue->NameLength * sizeof(WCHAR));
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::EnumerateLinks(
    _In_ PFileRecord File,
    _Inout_ PULONG Context,
    _Out_ PULONGLONG ParentReference,
    _Out_ PUNICODE_STRING LinkName)
{
    PAttribute Attribute;
    PFileNameEx FileName;
    NTSTATUS Status;

    RtlZeroMemory(LinkName, sizeof(*LinkName));
    *ParentReference = 0;
    do
    {
        Status = EnumerateFileNames(File, Context, &Attribute, &FileName);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!FileName)
            return STATUS_NO_MORE_ENTRIES;
    } while (FileName->NameType == NAME_TYPE_DOS);

    *ParentReference = FileName->ParentFileReference;
    *LinkName = NtfsMakeCountedUnicodeString(FileName->Name,
                                            FileName->NameLength * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS
MasterFileTable::IsDescendantDirectory(
    _In_ ULONGLONG FileReference,
    _In_ ULONGLONG AncestorReference,
    _Out_ PBOOLEAN Descendant)
{
    ULONGLONG Checkpoint = FileReference;
    ULONGLONG Distance = 0;
    ULONGLONG Interval = 1;

    *Descendant = FALSE;
    for (;;)
    {
        ULONGLONG Number = FileReference & 0x0000FFFFFFFFFFFFULL;
        PFileRecord File;
        PAttribute Attribute;
        PFileNameEx NameValue;
        ULONGLONG ParentReference = 0;
        ULONG Offset = 0;
        NTSTATUS Status;

        if (FileReference == AncestorReference)
        {
            *Descendant = TRUE;
            return STATUS_SUCCESS;
        }
        if (Number == _Root)
            return STATUS_SUCCESS;
        if (Number > MAXULONG)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = GetFileRecord((ULONG)Number, &File);
        if (!NT_SUCCESS(Status))
            return Status;
        if ((File->Header->Flags & (FR_IN_USE | FR_IS_DIRECTORY)) !=
                (FR_IN_USE | FR_IS_DIRECTORY) ||
            File->Header->BaseFileRecord != 0 ||
            File->Header->SequenceNumber != (USHORT)(FileReference >> 48))
        {
            delete File;
            return STATUS_FILE_CORRUPT_ERROR;
        }
        for (;;)
        {
            Status = EnumerateFileNames(File, &Offset, &Attribute, &NameValue);
            if (!NT_SUCCESS(Status) || !NameValue)
                break;
            if (ParentReference && ParentReference != NameValue->ParentFileReference)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                break;
            }
            ParentReference = NameValue->ParentFileReference;
        }
        delete File;
        if (!NT_SUCCESS(Status))
            return Status;
        if (!ParentReference || ParentReference == Checkpoint)
            return STATUS_FILE_CORRUPT_ERROR;
        FileReference = ParentReference;
        if (++Distance == Interval)
        {
            Checkpoint = FileReference;
            Distance = 0;
            Interval *= 2;
        }
    }
}
