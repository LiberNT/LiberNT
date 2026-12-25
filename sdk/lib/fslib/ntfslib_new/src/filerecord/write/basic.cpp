/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Query and update $STANDARD_INFORMATION
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#define NTFS_MUTABLE_BASIC_ATTRIBUTES \
    (FILE_PERM_READONLY | FILE_PERM_HIDDEN | FILE_PERM_SYSTEM | \
     FILE_PERM_ARCHIVE | FILE_PERM_NORMAL | FILE_PERM_TEMP | \
     FILE_PERM_OFFLINE | FILE_PERM_NOT_INDXED | FILE_PERM_NO_SCRUB_DATA | \
     FILE_PERM_PINNED | FILE_PERM_UNPINNED)

NTSTATUS
FileRecord::GetStandardInformationForUpdate(
    _Out_ PAttribute* Attribute,
    _Out_ PStandardInformationEx* Standard)
{
    PAttribute Target;
    ULONG DataLength;
    NTSTATUS Status;

    if (!Attribute || !Standard)
        return STATUS_INVALID_PARAMETER;
    *Attribute = NULL;
    *Standard = NULL;

    Target = GetAttribute(TypeStandardInformation,
                          NULL);
    if (!Target)
        return STATUS_FILE_CORRUPT_ERROR;

    /*
     * $STANDARD_INFORMATION is always resident and unnamed. NTFS 1.x stores
     * a 0x30-byte value while NTFS 3.x extends it to 0x48 bytes; the common
     * timestamp/attribute prefix ends at FilePermissions.
     */
    Status = ValidateResidentAttributeForUpdate(
        Target,
        &DataLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Target->AttributeType !=
            TypeStandardInformation ||
        Target->NameLength != 0 ||
        Target->Flags != 0 ||
        DataLength <
            FIELD_OFFSET(StandardInformationEx,
                         FilePermissions) +
                sizeof(ULONG))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    *Attribute = Target;
    *Standard =
        reinterpret_cast<PStandardInformationEx>(
            GetResidentDataPointer(Target));
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::GetBasicInformation(
    _Out_ PNtfsFileBasicInformation Information)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    NTSTATUS Status;

    if (!Information)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Information, sizeof(*Information));

    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(Attribute);

    Information->Fields = NTFS_BASIC_INFO_ALL_FIELDS;
    Information->CreationTime =
        Standard->CreationTime;
    Information->LastAccessTime =
        Standard->LastAccessTime;
    Information->LastWriteTime =
        Standard->LastWriteTime;
    Information->ChangeTime =
        Standard->ChangeTime;
    Information->FileAttributes =
        Standard->FilePermissions & ~(ULONG)FILE_PERM_NORMAL;
    if ((Information->FileAttributes & FILE_PERM_REPARSE_PT) && IsWofBacked())
        Information->FileAttributes &= ~NTFS_WOF_HIDDEN_ATTRIBUTES;
    if (!(Information->FileAttributes & FILE_PERM_REPARSE_PT))
        Information->FileAttributes &= ~(ULONG)FILE_PERM_EA;
    if (Header->Flags & FR_IS_DIRECTORY)
    {
        Information->FileAttributes |=
            FILE_ATTRIBUTE_DIRECTORY;
    }
    if (Information->FileAttributes == 0)
    {
        Information->FileAttributes =
            FILE_PERM_NORMAL;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::SetAutomaticTimestampMask(
    _In_ UINT32 Fields)
{
    if (Fields & ~NTFS_AUTOMATIC_TIMESTAMP_FIELDS)
        return STATUS_INVALID_PARAMETER;
    AutomaticTimestampMask = Fields;
    return STATUS_SUCCESS;
}

UINT32
FileRecord::GetAutomaticTimestampMask() const
{
    return AutomaticTimestampMask;
}

void
FileRecord::DeferDirectoryTimes(_In_ BOOLEAN Defer)
{
    DirectoryTimesDeferred = Defer;
}

BOOLEAN
FileRecord::HasAutomaticTimestampUpdate(
    _In_ UINT32 Fields) const
{
    return Header &&
           Header->BaseFileRecord == 0 &&
           RecordNumber >
               NTFS_LAST_RESERVED_FILE_RECORD &&
           (Fields &
            AutomaticTimestampMask &
            NTFS_AUTOMATIC_TIMESTAMP_FIELDS) != 0;
}

NTSTATUS
FileRecord::PrepareAutomaticTimestamps(
    _In_ UINT32 Fields,
    _Out_opt_ PBOOLEAN Changed)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    ULONGLONG CurrentTime;
    UINT32 EffectiveFields;
    NTSTATUS Status;

    if (Changed)
        *Changed = FALSE;
    if (Fields & ~NTFS_AUTOMATIC_TIMESTAMP_FIELDS)
        return STATUS_INVALID_PARAMETER;
    if (!HasAutomaticTimestampUpdate(Fields))
        return STATUS_SUCCESS;

    EffectiveFields =
        Fields & AutomaticTimestampMask;
    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(Attribute);
    if (EffectiveFields == NTFS_BASIC_INFO_FILE_ATTRIBUTES &&
        (Standard->FilePermissions & (FILE_PERM_NORMAL | FILE_PERM_ARCHIVE)) == FILE_PERM_ARCHIVE)
    {
        return STATUS_SUCCESS;
    }

    Status = NtfsQuerySystemTime(&CurrentTime);
    if (!NT_SUCCESS(Status))
        return Status;

    if (EffectiveFields &
        NTFS_BASIC_INFO_LAST_ACCESS_TIME)
    {
        Standard->LastAccessTime = CurrentTime;
    }
    if (EffectiveFields &
        NTFS_BASIC_INFO_LAST_WRITE_TIME)
    {
        Standard->LastWriteTime = CurrentTime;
    }
    if (EffectiveFields &
        NTFS_BASIC_INFO_CHANGE_TIME)
    {
        Standard->ChangeTime = CurrentTime;
    }
    if (EffectiveFields &
        NTFS_BASIC_INFO_FILE_ATTRIBUTES)
    {
        Standard->FilePermissions =
            (Standard->FilePermissions & ~(ULONG)FILE_PERM_NORMAL) | FILE_PERM_ARCHIVE;
    }
    if (Changed)
        *Changed = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::UpdateAutomaticTimestamps(
    _In_ UINT32 Fields)
{
    PUCHAR RecordBackup;
    BOOLEAN Changed;
    NTSTATUS Status;

    if (!DiskVolume)
        return STATUS_INVALID_DEVICE_STATE;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (Fields & ~NTFS_AUTOMATIC_TIMESTAMP_FIELDS)
        return STATUS_INVALID_PARAMETER;
    if (!HasAutomaticTimestampUpdate(Fields))
        return STATUS_SUCCESS;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    Status = PrepareAutomaticTimestamps(
        Fields,
        &Changed);
    if (NT_SUCCESS(Status) && Changed)
    {
        Status = DiskVolume->MFT->
            WriteFileRecordToMFT(this);
    }
    if (!NT_SUCCESS(Status))
    {
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }

    delete[] RecordBackup;
    return Status;
}

NTSTATUS
FileRecord::TouchDirectory()
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    PUCHAR RecordBackup;
    ULONGLONG CurrentTime;
    NTSTATUS Status;

    if (!DiskVolume || !Header ||
        !(Header->Flags & FR_IS_DIRECTORY))
    {
        return STATUS_NOT_A_DIRECTORY;
    }
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (DirectoryTimesDeferred)
        return STATUS_SUCCESS;

    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(Attribute);

    Status = NtfsQuerySystemTime(&CurrentTime);
    if (!NT_SUCCESS(Status))
        return Status;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    Standard->LastWriteTime = CurrentTime;
    Standard->ChangeTime = CurrentTime;
    Status = DiskVolume->MFT->
        WriteFileRecordToMFT(this);
    if (!NT_SUCCESS(Status))
    {
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }

    delete[] RecordBackup;
    return Status;
}

/*
 * Stamps $STANDARD_INFORMATION's change time in memory. The caller commits
 * the record; this only refreshes the timestamp inside a larger mutation.
 */
NTSTATUS
FileRecord::StampChangeTime(
    _In_ BOOLEAN MarkChanged)
{
    PAttribute StandardAttribute;
    PStandardInformationEx Standard;
    ULONGLONG CurrentTime;
    NTSTATUS Status;

    Status = GetStandardInformationForUpdate(
        &StandardAttribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(StandardAttribute);

    Status = NtfsQuerySystemTime(&CurrentTime);
    if (!NT_SUCCESS(Status))
        return Status;
    Standard->ChangeTime = CurrentTime;
    if (MarkChanged)
    {
        Standard->FilePermissions =
            (Standard->FilePermissions & ~(ULONG)FILE_PERM_NORMAL) | FILE_PERM_ARCHIVE;
    }
    return STATUS_SUCCESS;
}

UINT32
FileRecord::SecurityChangeFields() const
{
    ASSERT(Header != NULL);
    return (Header->Flags & FR_IS_DIRECTORY)
        ? NTFS_BASIC_INFO_CHANGE_TIME
        : (NTFS_BASIC_INFO_CHANGE_TIME | NTFS_BASIC_INFO_FILE_ATTRIBUTES);
}

void
FileRecord::ApplyBasicInformationToFileName(
    _Inout_ PFileNameEx FileName)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;

    if (!NT_SUCCESS(GetStandardInformationForUpdate(&Attribute, &Standard)))
        return;
    FileName->CreationTime = Standard->CreationTime;
    FileName->LastAccessTime = Standard->LastAccessTime;
    FileName->LastWriteTime = Standard->LastWriteTime;
    FileName->ChangeTime = Standard->ChangeTime;
    FileName->Flags =
        (FileName->Flags & ~NTFS_MUTABLE_BASIC_ATTRIBUTES) |
        (Standard->FilePermissions & NTFS_MUTABLE_BASIC_ATTRIBUTES);
}

NTSTATUS
FileRecord::SetBasicInformation(
    _In_ const NtfsFileBasicInformation* Information)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    PUCHAR RecordBackup;
    ULONG RequestedAttributes = 0;
    ULONG StructuralMask;
    NTSTATUS Status;

    if (!Information || !DiskVolume)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;
    if (Information->Fields &
        ~NTFS_BASIC_INFO_ALL_FIELDS)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Information->Fields == 0)
        return STATUS_SUCCESS;

    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    UNREFERENCED_PARAMETER(Attribute);

    if (Information->Fields &
        NTFS_BASIC_INFO_FILE_ATTRIBUTES)
    {
        RequestedAttributes =
            Information->FileAttributes;
        if ((RequestedAttributes &
                FILE_ATTRIBUTE_DIRECTORY) &&
            !(Header->Flags & FR_IS_DIRECTORY))
        {
            return STATUS_INVALID_PARAMETER;
        }
        if ((RequestedAttributes & FILE_PERM_TEMP) &&
            (Header->Flags & FR_IS_DIRECTORY))
        {
            return STATUS_INVALID_PARAMETER;
        }
        /*
         * FILE_ATTRIBUTE_NORMAL says "no attributes" and only means that on
         * its own. Callers still pass it alongside real bits - SetFileAttributes
         * on a file that has ARCHIVE set arrives as NORMAL|ARCHIVE|READONLY -
         * and the request is honoured with NORMAL dropped, not refused.
         */
        RequestedAttributes &= ~(ULONG)FILE_PERM_NORMAL;

        /*
         * Basic information may replace user-settable flags. Structural
         * flags (directory, sparse, compressed, reparse, encrypted, and
         * future bits) are maintained by their dedicated NTFS operations.
         * Accept an already-present structural bit for query/modify/write
         * round trips, but never create one here.
         */
        StructuralMask =
            ~(NTFS_MUTABLE_BASIC_ATTRIBUTES |
              FILE_ATTRIBUTE_DIRECTORY);
        if ((RequestedAttributes &
             StructuralMask) &
            ~Standard->FilePermissions)
        {
            return STATUS_INVALID_PARAMETER;
        }
    }

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    if (Information->Fields &
        NTFS_BASIC_INFO_CREATION_TIME)
    {
        Standard->CreationTime =
            Information->CreationTime;
    }
    if (Information->Fields &
        NTFS_BASIC_INFO_LAST_ACCESS_TIME)
    {
        Standard->LastAccessTime =
            Information->LastAccessTime;
    }
    if (Information->Fields &
        NTFS_BASIC_INFO_LAST_WRITE_TIME)
    {
        Standard->LastWriteTime =
            Information->LastWriteTime;
    }
    if (Information->Fields &
        NTFS_BASIC_INFO_CHANGE_TIME)
    {
        Standard->ChangeTime =
            Information->ChangeTime;
    }
    if (Information->Fields &
        NTFS_BASIC_INFO_FILE_ATTRIBUTES)
    {
        Standard->FilePermissions =
            (Standard->FilePermissions &
             ~NTFS_MUTABLE_BASIC_ATTRIBUTES) |
            (RequestedAttributes &
             NTFS_MUTABLE_BASIC_ATTRIBUTES);
    }

    if ((Information->Fields &
         NTFS_BASIC_INFO_FILE_ATTRIBUTES) &&
        !(Information->Fields &
          NTFS_BASIC_INFO_CHANGE_TIME))
    {
        Status = PrepareAutomaticTimestamps(
            NTFS_BASIC_INFO_CHANGE_TIME,
            NULL);
        if (!NT_SUCCESS(Status))
            goto Restore;
    }

    (void)SynchronizeFileNameInformation(
        NTFS_FILE_NAME_UPDATE_BASIC, 0, 0, 0, 0, 0);
    Status = DiskVolume->MFT->
        WriteFileRecordToMFT(this);
    if (NT_SUCCESS(Status))
    {
        delete[] RecordBackup;
        return STATUS_SUCCESS;
    }

Restore:
    RtlCopyMemory(Data,
                  RecordBackup,
                  RecordBufferSize);
    Header =
        reinterpret_cast<PFileRecordHeader>(Data);
    ClearDataRunCache();

    delete[] RecordBackup;
    return Status;
}

NTSTATUS
FileRecord::GetUpdateSequenceNumber(
    _Out_ PUINT64 Usn)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    NTSTATUS Status;

    if (!Usn)
        return STATUS_INVALID_PARAMETER;
    *Usn = 0;
    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attribute->Resident.DataLength <
        FIELD_OFFSET(StandardInformationEx, UpdateSequenceNumber) +
            sizeof(UINT64))
    {
        return STATUS_SUCCESS;
    }
    *Usn = Standard->UpdateSequenceNumber;
    return STATUS_SUCCESS;
}

NTSTATUS
FileRecord::SetUpdateSequenceNumber(
    _In_ UINT64 Usn)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    PUCHAR RecordBackup;
    NTSTATUS Status;

    if (!DiskVolume || !Header || !Data)
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (!(Header->Flags & FR_IN_USE) ||
        Header->BaseFileRecord != 0)
    {
        return STATUS_FILE_DELETED;
    }

    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attribute->Resident.DataLength <
        FIELD_OFFSET(StandardInformationEx, UpdateSequenceNumber) +
            sizeof(UINT64))
    {
        if (Usn == 0)
            return STATUS_SUCCESS;
        Status = ResizeResidentData(
            Attribute,
            sizeof(StandardInformationEx));
        if (!NT_SUCCESS(Status))
            return Status;
        Status = GetStandardInformationForUpdate(
            &Attribute,
            &Standard);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (Standard->UpdateSequenceNumber == Usn)
        return STATUS_SUCCESS;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  Data,
                  RecordBufferSize);

    Standard->UpdateSequenceNumber = Usn;
    Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    if (!NT_SUCCESS(Status))
    {
        RtlCopyMemory(Data,
                      RecordBackup,
                      RecordBufferSize);
        Header =
            reinterpret_cast<PFileRecordHeader>(Data);
        ClearDataRunCache();
    }
    delete[] RecordBackup;
    return Status;
}

BOOLEAN
FileRecord::IsCaseSensitiveDirectory()
{
    PAttribute Target;

    if (!Header || !(Header->Flags & FR_IS_DIRECTORY))
        return FALSE;
    Target = GetAttribute(TypeStandardInformation, NULL);
    if (!Target || Target->IsNonResident ||
        Target->Resident.DataLength <
            FIELD_OFFSET(StandardInformationEx, VersionNum) +
                sizeof(UINT32))
    {
        return FALSE;
    }
    return (reinterpret_cast<PStandardInformationEx>(
                GetResidentDataPointer(Target))->VersionNum &
            STANDARD_INFORMATION_CASE_SENSITIVE_DIR) != 0;
}

NTSTATUS
FileRecord::SetCaseSensitiveDirectory(
    _In_ BOOLEAN CaseSensitive)
{
    PAttribute Attribute;
    PStandardInformationEx Standard;
    UINT32 OldValue;
    NTSTATUS Status;

    if (!DiskVolume || !Header)
        return STATUS_INVALID_PARAMETER;
    if (!(Header->Flags & FR_IS_DIRECTORY))
        return STATUS_INVALID_PARAMETER;
    if (DiskVolume->IsReadOnly)
        return STATUS_ACCESS_DENIED;

    {
        Directory Index(DiskVolume);

        Status = Index.CheckCaseSensitivityChange(this, CaseSensitive);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = GetStandardInformationForUpdate(
        &Attribute,
        &Standard);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attribute->Resident.DataLength <
        FIELD_OFFSET(StandardInformationEx, VersionNum) +
            sizeof(UINT32))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    OldValue = Standard->VersionNum;
    if (CaseSensitive)
        Standard->VersionNum |= STANDARD_INFORMATION_CASE_SENSITIVE_DIR;
    else
        Standard->VersionNum &= ~(UINT32)STANDARD_INFORMATION_CASE_SENSITIVE_DIR;
    if (Standard->VersionNum == OldValue)
        return STATUS_SUCCESS;

    Status = DiskVolume->MFT->WriteFileRecordToMFT(this);
    if (!NT_SUCCESS(Status))
        Standard->VersionNum = OldValue;
    return Status;
}
