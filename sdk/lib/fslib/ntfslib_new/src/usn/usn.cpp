/*
 * PROJECT:     LiberNT NTFS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Persistent change journal storage in $Extend\$UsnJrnl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#define NTFS_USN_SIZE_UNIT (256ULL * 1024)
#define NTFS_USN_GIB (1024ULL * 1024 * 1024)
#define NTFS_USN_ALLOCATION_MIN (256ULL * 1024)
#define NTFS_USN_ALLOCATION_INITIAL_MAX (512ULL * 1024)
#define NTFS_USN_READ_CHUNK (64 * 1024)
#define NTFS_USN_MAX_DATA_SIZE 32u
#define NTFS_USN_V2_HEADER_SIZE 60u
#define NTFS_USN_V2_NAME_OFFSET 60u
#define NTFS_USN_RECORD_ALIGN 8u
#define NTFS_USN_REASON_CLOSE 0x80000000UL

static WCHAR NtfsUsnJournalName[] = L"$UsnJrnl";
static WCHAR NtfsUsnMaxName[] = L"$Max";
static WCHAR NtfsUsnStreamName[] = L"$J";

typedef struct NtfsUsnMaxData
{
    UINT64 MaximumSize;
    UINT64 AllocationDelta;
    UINT64 JournalId;
    UINT64 LowestValidUsn;
} NtfsUsnMaxData, *PNtfsUsnMaxData;

static_assert(sizeof(NtfsUsnMaxData) == NTFS_USN_MAX_DATA_SIZE,
              "USN $Max value must stay 32 bytes");
static_assert(sizeof(UsnJrnlEntry) >= NTFS_USN_V2_NAME_OFFSET + sizeof(WCHAR),
              "UsnJrnlEntry must carry the V2 header");

static
ULONGLONG
NtfsUsnAlign8(_In_ ULONGLONG Value)
{
    return (Value + NTFS_USN_RECORD_ALIGN - 1) & ~(ULONGLONG)(NTFS_USN_RECORD_ALIGN - 1);
}

static
ULONGLONG
NtfsUsnPageBase(_In_ ULONGLONG Usn)
{
    return Usn & ~(ULONGLONG)(NTFS_USN_PAGE_SIZE - 1);
}

static
NTSTATUS
NtfsUsnGetResidentValue(_In_ PFileRecord File,
                        _In_ AttributeType Type,
                        _In_opt_ PWSTR Name,
                        _Out_ PUCHAR* Value,
                        _Out_ PULONG Length)
{
    PAttribute Attribute = File->GetAttribute(Type, Name);

    *Value = NULL;
    *Length = 0;
    if (!Attribute)
        return STATUS_NOT_FOUND;
    if (Attribute->IsNonResident)
        return STATUS_FILE_CORRUPT_ERROR;
    if (Attribute->Resident.DataOffset < 0x18 ||
        Attribute->Resident.DataOffset > Attribute->Length ||
        Attribute->Resident.DataLength > Attribute->Length - Attribute->Resident.DataOffset)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    *Value = reinterpret_cast<PUCHAR>(GetResidentDataPointer(Attribute));
    *Length = Attribute->Resident.DataLength;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnOpenExtend(_In_ PVolume Volume,
                  _Out_ PFileRecord* ExtendOut)
{
    PFileRecord Extend = NULL;
    NTSTATUS Status;

    *ExtendOut = NULL;
    if (!Volume || !Volume->MFT)
        return STATUS_INVALID_DEVICE_STATE;
    Status = Volume->MFT->GetFileRecord(_Extend, &Extend);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Extend->Header ||
        !(Extend->Header->Flags & FR_IN_USE) ||
        !(Extend->Header->Flags & FR_IS_DIRECTORY) ||
        Extend->Header->BaseFileRecord != 0)
    {
        delete Extend;
        return STATUS_FILE_CORRUPT_ERROR;
    }
    *ExtendOut = Extend;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnOpenJournal(_In_ PVolume Volume,
                   _Out_ PFileRecord* JournalOut)
{
    PFileRecord Extend = NULL;
    PFileRecord Journal = NULL;
    NTSTATUS Status;

    *JournalOut = NULL;
    Status = NtfsUsnOpenExtend(Volume, &Extend);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Volume->MFT->GetFileRecordInDirectory(
        Extend,
        NtfsUsnJournalName,
        &Journal,
        FALSE);
    delete Extend;
    if (!NT_SUCCESS(Status))
    {
        if (Status == STATUS_NOT_FOUND ||
            Status == STATUS_OBJECT_NAME_NOT_FOUND)
        {
            return STATUS_JOURNAL_NOT_ACTIVE;
        }
        return Status;
    }
    if (!Journal->Header ||
        !(Journal->Header->Flags & FR_IN_USE) ||
        (Journal->Header->Flags & FR_IS_DIRECTORY) ||
        Journal->Header->BaseFileRecord != 0)
    {
        delete Journal;
        return STATUS_FILE_CORRUPT_ERROR;
    }
    *JournalOut = Journal;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnReadMax(_In_ PFileRecord Journal,
               _Out_ PNtfsUsnMaxData Max)
{
    UCHAR Value[NTFS_USN_MAX_DATA_SIZE];
    ULONG Length = sizeof(Value);
    NTSTATUS Status;

    Status = Journal->CopyData(TypeData,
                               NtfsUsnMaxName,
                               Value,
                               &Length,
                               0);
    if (!NT_SUCCESS(Status))
        return Status == STATUS_NOT_FOUND ? STATUS_FILE_CORRUPT_ERROR : Status;
    if (Length != 0)
        return STATUS_FILE_CORRUPT_ERROR;
    RtlCopyMemory(Max, Value, sizeof(*Max));
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnWriteMax(_In_ PFileRecord Journal,
                _In_ const NtfsUsnMaxData* Max)
{
    UCHAR Value[NTFS_USN_MAX_DATA_SIZE];
    LARGE_INTEGER Offset;
    ULONG Length = sizeof(Value);

    RtlCopyMemory(Value, Max, sizeof(Value));
    Offset.QuadPart = 0;
    return Journal->WriteFileData(TypeData,
                                  NtfsUsnMaxName,
                                  Value,
                                  &Length,
                                  &Offset);
}

static
BOOLEAN
NtfsUsnRecordShapeValid(_In_ const UCHAR* Record,
                        _In_ ULONG RecordLength);

static
NTSTATUS
NtfsUsnFindFirstRecord(_In_ PFileRecord Journal,
                       _In_ UINT64 ScanFrom,
                       _In_ UINT64 DataSize,
                       _Out_ PUINT64 FirstUsn)
{
    PUCHAR Page;
    UINT64 PageBase;
    UINT64 LocalStart;
    BOOLEAN FirstPage = TRUE;
    NTSTATUS Status = STATUS_FILE_CORRUPT_ERROR;

    *FirstUsn = 0;
    if (ScanFrom > DataSize)
        ScanFrom = DataSize;
    Page = new(PagedPool, TAG_USN_JOURNAL) UCHAR[NTFS_USN_PAGE_SIZE];
    if (!Page)
        return STATUS_INSUFFICIENT_RESOURCES;
    PageBase = NtfsUsnPageBase(ScanFrom);
    while (PageBase < DataSize)
    {
        ULONG Remaining = NTFS_USN_PAGE_SIZE;
        ULONG Valid;
        UINT64 Offset;

        Status = Journal->CopyData(TypeData,
                                   NtfsUsnStreamName,
                                   Page,
                                   &Remaining,
                                   PageBase);
        if (Status == STATUS_END_OF_FILE)
        {
            Valid = 0;
            Status = STATUS_SUCCESS;
        }
        else if (!NT_SUCCESS(Status))
        {
            goto Done;
        }
        else
        {
            Valid = NTFS_USN_PAGE_SIZE - Remaining;
        }
        if (Valid == 0)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        LocalStart = FirstPage ? ScanFrom - PageBase : 0;
        Offset = PageBase + LocalStart;
        if (LocalStart + 8 <= Valid)
        {
            UsnJrnlEntry* Entry =
                reinterpret_cast<UsnJrnlEntry*>(Page + LocalStart);

            if (Entry->EntrySize != 0)
            {
                if (LocalStart + Entry->EntrySize <= Valid &&
                    NtfsUsnRecordShapeValid(Page + LocalStart, Entry->EntrySize) &&
                    Entry->EntryOffset == Offset)
                {
                    *FirstUsn = Offset;
                    Status = STATUS_SUCCESS;
                    goto Done;
                }
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
        FirstPage = FALSE;
        if (PageBase > ~(UINT64)0 - NTFS_USN_PAGE_SIZE)
            break;
        PageBase += NTFS_USN_PAGE_SIZE;
    }

Done:
    delete[] Page;
    return Status;
}

static
NTSTATUS
NtfsUsnReadState(_In_ PVolume Volume,
                 _In_ PFileRecord Journal,
                 _Out_ PNtfsUsnJournalInformation Information)
{
    NtfsUsnMaxData Max;
    PAttribute JAttribute;
    PDataRun Runs = NULL;
    ULONGLONG ClusterSize;
    ULONGLONG DataSize;
    ULONGLONG InitializedSize;
    ULONGLONG AllocatedSize;
    ULONGLONG LogicalClusters = 0;
    ULONGLONG PhysicalClusters = 0;
    ULONGLONG FirstSparseBytes = 0;
    ULONGLONG FirstUsn;
    BOOLEAN LeadingSparse = TRUE;
    NTSTATUS Status;

    RtlZeroMemory(Information, sizeof(*Information));
    Status = NtfsUsnReadMax(Journal, &Max);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Max.JournalId == 0 ||
        Max.MaximumSize == 0 ||
        Max.AllocationDelta == 0 ||
        Max.AllocationDelta > Max.MaximumSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    JAttribute = Journal->GetAttribute(TypeData, NtfsUsnStreamName);
    if (!JAttribute ||
        !JAttribute->IsNonResident ||
        (JAttribute->Flags & ATTR_SPARSE) == 0 ||
        (JAttribute->Flags & ~ATTR_SPARSE) != 0 ||
        JAttribute->NonResident.FirstVCN != 0 ||
        JAttribute->NonResident.CompressionUnitSize != 4 ||
        JAttribute->Length < 0x48 ||
        JAttribute->NonResident.DataRunsOffset < 0x48 ||
        JAttribute->NonResident.DataRunsOffset >= JAttribute->Length)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    ClusterSize = BytesPerCluster(Volume);
    if (ClusterSize == 0)
        return STATUS_INVALID_DEVICE_STATE;
    DataSize = JAttribute->NonResident.DataSize;
    InitializedSize = JAttribute->NonResident.InitalizedDataSize;
    AllocatedSize = JAttribute->NonResident.AllocatedSize;
    if (InitializedSize > DataSize ||
        DataSize > AllocatedSize ||
        DataSize != InitializedSize ||
        (DataSize & (NTFS_USN_RECORD_ALIGN - 1)) != 0 ||
        AllocatedSize % ClusterSize != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    if (AllocatedSize == 0)
    {
        if (JAttribute->NonResident.LastVCN != ~(ULONGLONG)0 ||
            JAttribute->NonResident.CompressedDataSize != 0)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
    }
    else
    {
        Runs = Journal->FindNonResidentData(JAttribute);
        if (!Runs)
            return STATUS_FILE_CORRUPT_ERROR;
        for (PDataRun Run = Runs; Run; Run = Run->NextRun)
        {
            if (Run->Length == 0 ||
                LogicalClusters > ~(ULONGLONG)0 - Run->Length)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            if (Run->IsSparse)
            {
                if (LeadingSparse)
                    FirstSparseBytes = (LogicalClusters + Run->Length) * ClusterSize;
            }
            else
            {
                LeadingSparse = FALSE;
                if (PhysicalClusters > ~(ULONGLONG)0 - Run->Length)
                {
                    Status = STATUS_FILE_CORRUPT_ERROR;
                    goto Done;
                }
                PhysicalClusters += Run->Length;
            }
            LogicalClusters += Run->Length;
        }
        if (LogicalClusters != AllocatedSize / ClusterSize ||
            JAttribute->NonResident.LastVCN != LogicalClusters - 1 ||
            PhysicalClusters > ~(ULONGLONG)0 / ClusterSize)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        if (PhysicalClusters != 0)
        {
            if (PhysicalClusters * ClusterSize !=
                JAttribute->NonResident.CompressedDataSize)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
        else if (DataSize != 0 ||
                 JAttribute->NonResident.CompressedDataSize != 0)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }

    if (DataSize == 0)
    {
        FirstUsn = 0;
    }
    else
    {
        Status = NtfsUsnFindFirstRecord(Journal,
                                        FirstSparseBytes,
                                        DataSize,
                                        &FirstUsn);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    if (FirstUsn > DataSize)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Information->JournalId = Max.JournalId;
    Information->FirstUsn = FirstUsn;
    Information->NextUsn = DataSize;
    Information->LowestValidUsn = Max.LowestValidUsn;
    Information->MaxUsn = NTFS_USN_MAX_USN;
    Information->MaximumSize = Max.MaximumSize;
    Information->AllocationDelta = Max.AllocationDelta;
    Status = STATUS_SUCCESS;

Done:
    FreeDataRun(Runs);
    return Status;
}

static
BOOLEAN
NtfsUsnRecordShapeValid(_In_ const UCHAR* Record,
                        _In_ ULONG RecordLength)
{
    const UsnJrnlEntry* Entry = reinterpret_cast<const UsnJrnlEntry*>(Record);

    if (!Record ||
        RecordLength < NTFS_USN_V2_HEADER_SIZE ||
        RecordLength > NTFS_USN_PAGE_SIZE ||
        (RecordLength & (NTFS_USN_RECORD_ALIGN - 1)) != 0)
    {
        return FALSE;
    }
    if (Entry->EntrySize != RecordLength ||
        Entry->MajorVersion != 2 ||
        Entry->MinorVersion != 0 ||
        Entry->FileNameOffset != NTFS_USN_V2_NAME_OFFSET ||
        (Entry->FileNameSize & 1) != 0 ||
        (ULONG)Entry->FileNameOffset + Entry->FileNameSize > RecordLength)
    {
        return FALSE;
    }
    return NtfsUsnAlign8((ULONGLONG)Entry->FileNameOffset + Entry->FileNameSize) ==
           RecordLength;
}

static
UINT64
NtfsUsnTrimTarget(_In_ const NtfsUsnJournalInformation* Information,
                  _In_ UINT64 NextUsn)
{
    UINT64 FirstUsn = Information->FirstUsn;

    if (Information->AllocationDelta == 0)
        return FirstUsn;
    if (NextUsn > Information->MaximumSize)
    {
        UINT64 Target =
            (NextUsn - Information->MaximumSize) /
            Information->AllocationDelta *
            Information->AllocationDelta;

        if (Target > FirstUsn)
            FirstUsn = Target;
    }
    if (FirstUsn > NextUsn)
        FirstUsn = NextUsn;
    return FirstUsn;
}

static
NTSTATUS
NtfsUsnApplyTrim(_In_ PVolume Volume,
                 _In_ PFileRecord Journal,
                 _In_ const NtfsUsnJournalInformation* Before,
                 _In_ UINT64 NewFirstUsn,
                 _Out_ PNtfsUsnJournalInformation After)
{
    NtfsUsnJournalInformation NewInfo;
    NTSTATUS Status;

    *After = *Before;
    if (NewFirstUsn <= Before->FirstUsn)
        return STATUS_SUCCESS;
    if (NewFirstUsn > Before->NextUsn)
        return STATUS_INVALID_PARAMETER;
    Journal->SetAutomaticTimestampMask(0);
    Status = Journal->SetZeroData(TypeData,
                                  NtfsUsnStreamName,
                                  0,
                                  NewFirstUsn);
    if (!NT_SUCCESS(Status))
    {
        *After = *Before;
        return Status;
    }
    Status = NtfsUsnReadState(Volume, Journal, &NewInfo);
    if (!NT_SUCCESS(Status))
    {
        *After = *Before;
        return Status;
    }
    *After = NewInfo;
    return STATUS_SUCCESS;
}

static
NTSTATUS
NtfsUsnWriteResidentAttribute(_Inout_ PUCHAR* Cursor,
                              _In_ ULONG Type,
                              _In_opt_ PCWSTR Name,
                              _In_opt_ const UCHAR* Value,
                              _In_ ULONG ValueLength,
                              _In_ USHORT AttributeId,
                              _In_ UCHAR IndexedFlag)
{
    PAttribute Attribute = reinterpret_cast<PAttribute>(*Cursor);
    ULONG NameLength = 0;
    ULONG NameOffset = 0x18;
    ULONG ValueOffset;
    ULONG Length;

    if (Name)
    {
        while (Name[NameLength] != L'\0')
            NameLength++;
    }
    ValueOffset = static_cast<ULONG>(
        ALIGN_UP_BY(0x18 + NameLength * sizeof(WCHAR), sizeof(ULONGLONG)));
    Length = static_cast<ULONG>(
        ALIGN_UP_BY(ValueOffset + ValueLength, sizeof(ULONGLONG)));
    RtlZeroMemory(Attribute, Length);
    Attribute->AttributeType = Type;
    Attribute->Length = Length;
    Attribute->IsNonResident = 0;
    Attribute->NameLength = static_cast<UINT8>(NameLength);
    Attribute->NameOffset = static_cast<UINT16>(NameOffset);
    Attribute->Flags = 0;
    Attribute->AttributeID = AttributeId;
    Attribute->Resident.DataLength = ValueLength;
    Attribute->Resident.DataOffset = static_cast<UINT16>(ValueOffset);
    Attribute->Resident.IndexedFlag = IndexedFlag;
    Attribute->Resident.Padding = 0;
    if (NameLength != 0)
    {
        RtlCopyMemory(*Cursor + NameOffset,
                      Name,
                      NameLength * sizeof(WCHAR));
    }
    if (ValueLength != 0 && Value)
        RtlCopyMemory(*Cursor + ValueOffset, Value, ValueLength);
    *Cursor += Length;
    return STATUS_SUCCESS;
}

static
void
NtfsUsnWriteEmptySparseAttribute(_Inout_ PUCHAR* Cursor,
                                 _In_ PCWSTR Name,
                                 _In_ USHORT AttributeId)
{
    PAttribute Attribute = reinterpret_cast<PAttribute>(*Cursor);
    const ULONG NameLength = 2;
    const ULONG NameOffset = 0x48;
    const ULONG DataRunsOffset = 0x50;
    const ULONG Length = 0x58;

    RtlZeroMemory(Attribute, Length);
    Attribute->AttributeType = TypeData;
    Attribute->Length = Length;
    Attribute->IsNonResident = 1;
    Attribute->NameLength = static_cast<UINT8>(NameLength);
    Attribute->NameOffset = static_cast<UINT16>(NameOffset);
    Attribute->Flags = ATTR_SPARSE;
    Attribute->AttributeID = AttributeId;
    Attribute->NonResident.FirstVCN = 0;
    Attribute->NonResident.LastVCN = ~(ULONGLONG)0;
    Attribute->NonResident.DataRunsOffset = static_cast<UINT16>(DataRunsOffset);
    Attribute->NonResident.CompressionUnitSize = 4;
    Attribute->NonResident.Reserved = 0;
    Attribute->NonResident.AllocatedSize = 0;
    Attribute->NonResident.DataSize = 0;
    Attribute->NonResident.InitalizedDataSize = 0;
    Attribute->NonResident.CompressedDataSize = 0;
    RtlCopyMemory(*Cursor + NameOffset, Name, NameLength * sizeof(WCHAR));
    (*Cursor)[DataRunsOffset] = 0;
    *Cursor += Length;
}

static
NTSTATUS
NtfsUsnBuildJournalRecord(_In_ PVolume Volume,
                          _In_ PFileRecord Journal,
                          _In_ const NtfsUsnMaxData* Max)
{
    PFileRecordHeader Header = Journal->Header;
    PUCHAR Image = Journal->Data;
    PUCHAR SiValue;
    PUCHAR FnValue;
    ULONG SiLength;
    ULONG FnLength;
    UCHAR Standard[sizeof(StandardInformationEx)];
    UCHAR FileName[0x42 + 16];
    PStandardInformationEx StandardInfo = reinterpret_cast<PStandardInformationEx>(Standard);
    PFileNameEx FileNameInfo = reinterpret_cast<PFileNameEx>(FileName);
    PUCHAR Cursor;
    UCHAR MaxValue[NTFS_USN_MAX_DATA_SIZE];
    NTSTATUS Status;

    if (!Header || !Image ||
        Header->AllocatedSize > 4096 ||
        Header->AttributeOffset >= Header->AllocatedSize)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Status = NtfsUsnGetResidentValue(Journal,
                                     TypeStandardInformation,
                                     NULL,
                                     &SiValue,
                                     &SiLength);
    if (!NT_SUCCESS(Status) || SiLength < 0x30)
        return STATUS_FILE_CORRUPT_ERROR;
    Status = NtfsUsnGetResidentValue(Journal,
                                     TypeFileName,
                                     NULL,
                                     &FnValue,
                                     &FnLength);
    if (!NT_SUCCESS(Status) ||
        FnLength < 0x42 + 8 * sizeof(WCHAR) ||
        FnLength > sizeof(FileName))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    RtlZeroMemory(Standard, sizeof(Standard));
    RtlCopyMemory(Standard,
                  SiValue,
                  SiLength < sizeof(Standard) ? SiLength : sizeof(Standard));
    RtlCopyMemory(FileName, FnValue, FnLength);

    StandardInfo->FilePermissions =
        FILE_PERM_HIDDEN | FILE_PERM_SYSTEM | FILE_PERM_SPARSE;
    StandardInfo->UpdateSequenceNumber = 0;
    FileNameInfo->Flags = FN_HIDDEN | FN_SYSTEM;
    FileNameInfo->NameType = NAME_TYPE_POSIX;
    FileNameInfo->AllocatedSize = 0;
    FileNameInfo->DataSize = 0;

    RtlZeroMemory(Image + Header->AttributeOffset,
                  Header->AllocatedSize - Header->AttributeOffset);
    Header->Flags = FR_IN_USE | FR_IS_EXTENSION;
    Header->HardLinkCount = 1;
    Header->BaseFileRecord = 0;
    Header->NextAttributeID = 4;
    Cursor = Image + Header->AttributeOffset;

    NtfsUsnWriteResidentAttribute(&Cursor,
                                  TypeStandardInformation,
                                  NULL,
                                  Standard,
                                  sizeof(Standard),
                                  0,
                                  0);
    NtfsUsnWriteResidentAttribute(&Cursor,
                                  TypeFileName,
                                  NULL,
                                  FileName,
                                  FnLength,
                                  1,
                                  1);
    NtfsUsnWriteEmptySparseAttribute(&Cursor,
                                     NtfsUsnStreamName,
                                     2);
    RtlCopyMemory(MaxValue, Max, sizeof(MaxValue));
    NtfsUsnWriteResidentAttribute(&Cursor,
                                  TypeData,
                                  NtfsUsnMaxName,
                                  MaxValue,
                                  sizeof(MaxValue),
                                  3,
                                  0);
    *reinterpret_cast<PULONG>(Cursor) = ATTR_END;
    Cursor += sizeof(ULONGLONG);
    Header->ActualSize = static_cast<UINT32>(Cursor - Image);
    return Volume->MFT->WriteFileRecordToMFT(Journal);
}

static
NTSTATUS
NtfsUsnCreateJournalFile(_In_ PVolume Volume,
                         _In_ PFileRecord Extend,
                         _In_ const NtfsUsnMaxData* Max,
                         _Out_ PFileRecord* JournalOut)
{
    PFileRecord Journal = NULL;
    PAttribute NameAttribute;
    PFileNameEx FileName;
    BOOLEAN SavedGenerate8dot3;
    NTSTATUS Status;

    *JournalOut = NULL;
    SavedGenerate8dot3 = Volume->Generate8dot3Names;
    Volume->Generate8dot3Names = FALSE;
    Status = Volume->MFT->CreateFileInDirectory(
        Extend,
        NtfsUsnJournalName,
        RTL_NUMBER_OF(NtfsUsnJournalName) - 1,
        FALSE,
        FILE_PERM_HIDDEN | FILE_PERM_SYSTEM,
        TRUE,
        &Journal,
        NULL,
        0);
    Volume->Generate8dot3Names = SavedGenerate8dot3;
    if (!NT_SUCCESS(Status))
        return Status;

    Journal->SetAutomaticTimestampMask(0);
    Status = NtfsUsnBuildJournalRecord(Volume, Journal, Max);
    if (!NT_SUCCESS(Status))
        goto Failed;

    Status = Journal->SetSparse(TypeData, NtfsUsnStreamName, TRUE);
    if (!NT_SUCCESS(Status))
        goto Failed;
    NameAttribute = Journal->GetAttribute(TypeFileName, NULL);
    if (!NameAttribute ||
        NameAttribute->IsNonResident ||
        NameAttribute->Resident.DataLength < 0x42 + 8 * sizeof(WCHAR))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Failed;
    }
    FileName = reinterpret_cast<PFileNameEx>(GetResidentDataPointer(NameAttribute));
    FileName->Flags = FN_HIDDEN | FN_SYSTEM;
    Status = Volume->MFT->WriteFileRecordToMFT(Journal);
    if (!NT_SUCCESS(Status))
        goto Failed;

    *JournalOut = Journal;
    return STATUS_SUCCESS;

Failed:
    {
        WCHAR Name[] = L"$UsnJrnl";
        BOOLEAN Deleted = FALSE;

        (void)Volume->MFT->DeleteFileInDirectory(
            Extend,
            Name,
            RTL_NUMBER_OF(NtfsUsnJournalName) - 1,
            FALSE,
            NULL,
            TRUE,
            &Deleted,
            FALSE);
    }
    delete Journal;
    return Status;
}

static
NTSTATUS
NtfsUsnAppendData(_In_ PVolume Volume,
                  _In_ PFileRecord Journal,
                  _In_ const NtfsUsnJournalInformation* Information,
                  _In_ ULONGLONG Start,
                  _In_ ULONG RecordLength,
                  _Inout_updates_bytes_(RecordLength) PUCHAR Record)
{
    PAttribute JAttribute;
    ULONGLONG End;
    ULONGLONG Gap;
    ULONGLONG CurrentAllocation;
    ULONGLONG InitialAllocation;
    ULONGLONG RequiredAllocation;
    ULONGLONG TargetAllocation;
    ULONGLONG VolumeBytes;
    LARGE_INTEGER Offset;
    ULONG Length;
    PUCHAR Buffer;
    BOOLEAN Written = FALSE;
    NTSTATUS Status;

    End = Start + RecordLength;
    Gap = Start - Information->NextUsn;

    JAttribute = Journal->GetAttribute(TypeData, NtfsUsnStreamName);
    if (!JAttribute || !JAttribute->IsNonResident)
        return STATUS_FILE_CORRUPT_ERROR;
    CurrentAllocation = JAttribute->NonResident.AllocatedSize;
    InitialAllocation = Information->AllocationDelta;
    if (InitialAllocation > NTFS_USN_ALLOCATION_INITIAL_MAX)
        InitialAllocation = NTFS_USN_ALLOCATION_INITIAL_MAX;
    if (InitialAllocation < NTFS_USN_ALLOCATION_MIN)
        InitialAllocation = NTFS_USN_ALLOCATION_MIN;
    if (CurrentAllocation == 0)
    {
        TargetAllocation = InitialAllocation;
    }
    else if (End > CurrentAllocation)
    {
        ULONGLONG Blocks =
            (End - CurrentAllocation + Information->AllocationDelta - 1) /
            Information->AllocationDelta;

        TargetAllocation = CurrentAllocation +
                           Blocks * Information->AllocationDelta;
    }
    else
    {
        TargetAllocation = CurrentAllocation;
    }
    VolumeBytes = (ULONGLONG)Volume->ClustersInVolume * BytesPerCluster(Volume);
    if (VolumeBytes != 0 && TargetAllocation > VolumeBytes)
        TargetAllocation = End;
    RequiredAllocation = ALIGN_UP_BY(End, (ULONGLONG)BytesPerCluster(Volume));
    if (TargetAllocation < RequiredAllocation)
        TargetAllocation = RequiredAllocation;

    if (TargetAllocation > CurrentAllocation)
    {
        Status = Journal->ExtendSparseAllocation(NtfsUsnStreamName,
                                                 TargetAllocation);
        if (!NT_SUCCESS(Status) && TargetAllocation > RequiredAllocation)
        {
            Status = Journal->ExtendSparseAllocation(NtfsUsnStreamName,
                                                     RequiredAllocation);
        }
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Offset.QuadPart = static_cast<LONGLONG>(Information->NextUsn);
    if (Gap == 0)
    {
        Length = RecordLength;
        Status = Journal->WriteFileData(TypeData,
                                        NtfsUsnStreamName,
                                        Record,
                                        &Length,
                                        &Offset);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Length != RecordLength)
            return STATUS_END_OF_FILE;
        Written = TRUE;
    }
    else
    {
        ULONG TotalLength = static_cast<ULONG>(Gap) + RecordLength;

        Buffer = new(PagedPool, TAG_USN_JOURNAL) UCHAR[TotalLength];
        if (!Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(Buffer, static_cast<ULONG>(Gap));
        RtlCopyMemory(Buffer + Gap, Record, RecordLength);
        Length = TotalLength;
        Status = Journal->WriteFileData(TypeData,
                                        NtfsUsnStreamName,
                                        Buffer,
                                        &Length,
                                        &Offset);
        delete[] Buffer;
        if (!NT_SUCCESS(Status))
            return Status;
        if (Length != TotalLength)
            return STATUS_END_OF_FILE;
        Written = TRUE;
    }
    if (!Written)
        return STATUS_UNSUCCESSFUL;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsVolumeUsnJournalComputeSize(
    _In_ PNtfsVolume DiskVolume,
    _In_ UINT64 RequestedMaximumSize,
    _In_ UINT64 RequestedAllocationDelta,
    _Out_ PUINT64 MaximumSize,
    _Out_ PUINT64 AllocationDelta)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    UINT64 VolumeBytes;
    UINT64 Maximum;
    UINT64 Delta;

    if (!Volume || !MaximumSize || !AllocationDelta || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    VolumeBytes = (UINT64)Volume->ClustersInVolume *
                  (UINT64)Volume->BytesPerSector *
                  (UINT64)Volume->SectorsPerCluster;
    if (VolumeBytes < NTFS_USN_GIB)
    {
        Maximum = 4 * NTFS_USN_SIZE_UNIT;
        Delta = NTFS_USN_SIZE_UNIT;
    }
    else if (RequestedMaximumSize == 0 ||
             RequestedMaximumSize == 128 * NTFS_USN_SIZE_UNIT ||
             RequestedMaximumSize == 32 * 1024 * 1024)
    {
        Maximum = VolumeBytes < 8 * NTFS_USN_GIB
                      ? 8 * NTFS_USN_SIZE_UNIT
                      : VolumeBytes < 16 * NTFS_USN_GIB
                            ? 16 * NTFS_USN_SIZE_UNIT
                            : 128 * NTFS_USN_SIZE_UNIT;
        Delta = Maximum / 4;
    }
    else
    {
        UINT64 RoundedMaximum;
        UINT64 Requested;

        RoundedMaximum =
            RequestedMaximumSize / NTFS_USN_SIZE_UNIT * NTFS_USN_SIZE_UNIT;
        Maximum = RoundedMaximum > 4 * NTFS_USN_SIZE_UNIT
                      ? RoundedMaximum
                      : 4 * NTFS_USN_SIZE_UNIT;
        Requested =
            RequestedAllocationDelta < Maximum / 4
                ? RequestedAllocationDelta
                : Maximum / 4;
        Requested = Requested / NTFS_USN_SIZE_UNIT * NTFS_USN_SIZE_UNIT;
        Delta = Requested > NTFS_USN_SIZE_UNIT
                    ? Requested
                    : NTFS_USN_SIZE_UNIT;
    }
    *MaximumSize = Maximum;
    *AllocationDelta = Delta;
    return STATUS_SUCCESS;
}

NTSTATUS
NtfsVolumeUsnJournalLoad(
    _In_ PNtfsVolume DiskVolume,
    _Out_ PNtfsUsnJournalInformation Information)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Journal = NULL;
    NTSTATUS Status;

    if (!Volume || !Information || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Information, sizeof(*Information));
    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsUsnReadState(Volume, Journal, Information);
    delete Journal;
    return Status;
}

NTSTATUS
NtfsVolumeUsnJournalRead(
    _In_ PNtfsVolume DiskVolume,
    _In_ UINT64 StartUsn,
    _In_ PNtfsUsnJournalRecordCallback Callback,
    _In_opt_ void* Context,
    _Out_opt_ PUINT64 NextUsn)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Journal = NULL;
    NtfsUsnJournalInformation Information;
    PUCHAR Buffer = NULL;
    ULONGLONG Offset;
    ULONGLONG ChunkOffset = ~(ULONGLONG)0;
    ULONG Valid = 0;
    UINT64 DeliverFrom;
    NTSTATUS Status;

    if (!Volume || !Callback || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsUsnReadState(Volume, Journal, &Information);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (StartUsn > 0x7FFFFFFFFFFFFFFFULL)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    if (NextUsn)
        *NextUsn = Information.NextUsn;
    if (StartUsn == 0)
    {
        DeliverFrom = Information.FirstUsn;
    }
    else
    {
        if (StartUsn < Information.FirstUsn)
        {
            Status = STATUS_JOURNAL_ENTRY_DELETED;
            goto Done;
        }
        DeliverFrom = StartUsn;
    }
    if (DeliverFrom >= Information.NextUsn)
        goto Done;

    Buffer = new(PagedPool, TAG_USN_JOURNAL) UCHAR[NTFS_USN_READ_CHUNK];
    if (!Buffer)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    if (StartUsn == 0)
        Offset = Information.FirstUsn;
    else
    {
        Offset = NtfsUsnPageBase(DeliverFrom);
        if (Offset < Information.FirstUsn)
            Offset = Information.FirstUsn;
    }
    while (Offset < Information.NextUsn)
    {
        ULONG Local;
        ULONG RecordLength;
        UsnJrnlEntry* Entry;
        ULONG Remaining;
        ULONGLONG NextOffset;

        if (ChunkOffset == ~(ULONGLONG)0 ||
            Offset < ChunkOffset ||
            Offset >= ChunkOffset + NTFS_USN_READ_CHUNK)
        {
            ChunkOffset = Offset & ~(ULONGLONG)(NTFS_USN_READ_CHUNK - 1);
            Remaining = NTFS_USN_READ_CHUNK;
            Status = Journal->CopyData(TypeData,
                                       NtfsUsnStreamName,
                                       Buffer,
                                       &Remaining,
                                       ChunkOffset);
            if (Status == STATUS_END_OF_FILE)
            {
                Valid = 0;
                Status = STATUS_SUCCESS;
            }
            else if (!NT_SUCCESS(Status))
            {
                goto Done;
            }
            else
            {
                Valid = NTFS_USN_READ_CHUNK - Remaining;
            }
            if (Valid == 0)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
        Local = static_cast<ULONG>(Offset - ChunkOffset);
        if (Local + 8 > Valid)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Entry = reinterpret_cast<UsnJrnlEntry*>(Buffer + Local);
        if (Entry->EntrySize == 0)
        {
            NextOffset = NtfsUsnPageBase(Offset) + NTFS_USN_PAGE_SIZE;
            if (NextOffset <= Offset)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            Offset = NextOffset;
            continue;
        }
        RecordLength = Entry->EntrySize;
        if (Local + RecordLength > Valid ||
            !NtfsUsnRecordShapeValid(Buffer + Local, RecordLength) ||
            Entry->EntryOffset != Offset)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        if (Offset >= DeliverFrom)
        {
            Status = Callback(Context, Buffer + Local, RecordLength, Offset);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        Offset += RecordLength;
    }
    Status = STATUS_SUCCESS;

Done:
    delete[] Buffer;
    delete Journal;
    return Status;
}

NTSTATUS
NtfsVolumeUsnJournalValidateStart(
    _In_ PNtfsVolume DiskVolume,
    _In_ UINT64 StartUsn)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Journal = NULL;
    NtfsUsnJournalInformation Information;
    UCHAR Page[NTFS_USN_PAGE_SIZE];
    ULONG Remaining;
    ULONG Valid;
    ULONG Position = 0;
    ULONG Used = 0;
    BOOLEAN HasRecord = FALSE;
    ULONGLONG PageBase;
    NTSTATUS Status;

    if (!Volume || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsUsnReadState(Volume, Journal, &Information);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (StartUsn > 0x7FFFFFFFFFFFFFFFULL)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    if (StartUsn == 0 || StartUsn >= Information.NextUsn)
    {
        Status = STATUS_SUCCESS;
        goto Done;
    }
    if (StartUsn < Information.FirstUsn)
    {
        Status = STATUS_JOURNAL_ENTRY_DELETED;
        goto Done;
    }
    if ((StartUsn & (NTFS_USN_RECORD_ALIGN - 1)) != 0)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    PageBase = NtfsUsnPageBase(StartUsn);
    Remaining = NTFS_USN_PAGE_SIZE;
    Status = Journal->CopyData(TypeData,
                               NtfsUsnStreamName,
                               Page,
                               &Remaining,
                               PageBase);
    if (Status == STATUS_END_OF_FILE)
        Status = STATUS_SUCCESS;
    if (!NT_SUCCESS(Status))
        goto Done;
    Valid = NTFS_USN_PAGE_SIZE - Remaining;
    while (Position + 8 <= Valid)
    {
        UsnJrnlEntry* Entry = reinterpret_cast<UsnJrnlEntry*>(Page + Position);
        ULONG RecordLength = Entry->EntrySize;

        if (RecordLength == 0)
            break;
        if (Position + RecordLength > Valid ||
            !NtfsUsnRecordShapeValid(Page + Position, RecordLength) ||
            Entry->EntryOffset != PageBase + Position)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        HasRecord = TRUE;
        if (PageBase + Position == StartUsn)
        {
            Status = STATUS_SUCCESS;
            goto Done;
        }
        Position += RecordLength;
        Used = Position;
    }
    if (HasRecord && StartUsn - PageBase == Used && Used < NTFS_USN_PAGE_SIZE)
        Status = STATUS_SUCCESS;
    else
        Status = STATUS_INVALID_PARAMETER;

Done:
    delete Journal;
    return Status;
}

NTSTATUS
NtfsVolumeUsnJournalCreate(
    _In_ PNtfsVolume DiskVolume,
    _In_ UINT64 RequestedMaximumSize,
    _In_ UINT64 RequestedAllocationDelta,
    _Out_ PNtfsUsnJournalInformation Information)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Extend = NULL;
    PFileRecord Journal = NULL;
    NtfsUsnJournalInformation Current;
    NtfsUsnMaxData Max;
    UINT64 MaximumSize;
    UINT64 AllocationDelta;
    UINT64 Now;
    UINT64 NewFirstUsn;
    NTSTATUS Status;

    if (!Volume || !Information || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    RtlZeroMemory(Information, sizeof(*Information));
    if (Volume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    Status = NtfsVolumeUsnJournalComputeSize(DiskVolume,
                                             RequestedMaximumSize,
                                             RequestedAllocationDelta,
                                             &MaximumSize,
                                             &AllocationDelta);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsQuerySystemTime(&Now);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (Status == STATUS_JOURNAL_NOT_ACTIVE)
    {
        Status = NtfsUsnOpenExtend(Volume, &Extend);
        if (!NT_SUCCESS(Status))
            return Status;
        Max.MaximumSize = MaximumSize;
        Max.AllocationDelta = AllocationDelta;
        Max.JournalId = Now > Volume->UsnJournalLastId
                            ? Now
                            : Volume->UsnJournalLastId + 1;
        Max.LowestValidUsn = 0;
        Status = NtfsUsnCreateJournalFile(Volume, Extend, &Max, &Journal);
        delete Extend;
        if (!NT_SUCCESS(Status))
            return Status;
        Volume->UsnJournalLastId = Max.JournalId;
        RtlZeroMemory(Information, sizeof(*Information));
        Information->JournalId = Max.JournalId;
        Information->FirstUsn = 0;
        Information->NextUsn = 0;
        Information->LowestValidUsn = 0;
        Information->MaxUsn = NTFS_USN_MAX_USN;
        Information->MaximumSize = MaximumSize;
        Information->AllocationDelta = AllocationDelta;
        delete Journal;
        return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(Status))
        return Status;

    Journal->SetAutomaticTimestampMask(0);
    Status = NtfsUsnReadState(Volume, Journal, &Current);
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = NtfsUsnReadMax(Journal, &Max);
    if (!NT_SUCCESS(Status))
        goto Done;
    Max.MaximumSize = MaximumSize;
    Max.AllocationDelta = AllocationDelta;
    Status = NtfsUsnWriteMax(Journal, &Max);
    if (!NT_SUCCESS(Status))
        goto Done;
    *Information = Current;
    Information->MaximumSize = MaximumSize;
    Information->AllocationDelta = AllocationDelta;
    if (Current.JournalId > Volume->UsnJournalLastId)
        Volume->UsnJournalLastId = Current.JournalId;
    NewFirstUsn = NtfsUsnTrimTarget(Information, Information->NextUsn);
    if (NewFirstUsn > Information->FirstUsn)
    {
        Status = NtfsUsnApplyTrim(Volume,
                                  Journal,
                                  Information,
                                  NewFirstUsn,
                                  Information);
    }

Done:
    delete Journal;
    return Status;
}

NTSTATUS
NtfsVolumeUsnJournalTrim(
    _In_ PNtfsVolume DiskVolume,
    _Out_opt_ PNtfsUsnJournalInformation Information)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Journal = NULL;
    NtfsUsnJournalInformation Current;
    UINT64 NewFirstUsn;
    NTSTATUS Status;

    if (!Volume || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    if (Volume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (!NT_SUCCESS(Status))
        return Status;
    Journal->SetAutomaticTimestampMask(0);
    Status = NtfsUsnReadState(Volume, Journal, &Current);
    if (!NT_SUCCESS(Status))
        goto Done;
    NewFirstUsn = NtfsUsnTrimTarget(&Current, Current.NextUsn);
    if (NewFirstUsn > Current.FirstUsn)
    {
        Status = NtfsUsnApplyTrim(Volume,
                                  Journal,
                                  &Current,
                                  NewFirstUsn,
                                  &Current);
    }
    if (NT_SUCCESS(Status) && Information)
        *Information = Current;

Done:
    delete Journal;
    return Status;
}

NTSTATUS
NtfsVolumeUsnJournalDelete(
    _In_ PNtfsVolume DiskVolume)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Extend = NULL;
    PFileRecord Journal = NULL;
    NtfsUsnJournalInformation Information;
    WCHAR Name[] = L"$UsnJrnl";
    NTSTATUS Status;
    BOOLEAN Deleted = FALSE;

    if (!Volume || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    if (Volume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtfsUsnReadState(Volume, Journal, &Information);
    if (NT_SUCCESS(Status) && Information.JournalId > Volume->UsnJournalLastId)
        Volume->UsnJournalLastId = Information.JournalId;
    delete Journal;
    Journal = NULL;
    Status = NtfsUsnOpenExtend(Volume, &Extend);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = Volume->MFT->UnlinkFileInDirectoryKeepingRecord(Extend,
                                                             Name,
                                                             RTL_NUMBER_OF(NtfsUsnJournalName) - 1,
                                                             &Deleted);
    delete Extend;
    if (Status == STATUS_NOT_FOUND ||
        Status == STATUS_OBJECT_NAME_NOT_FOUND)
    {
        return STATUS_JOURNAL_NOT_ACTIVE;
    }
    if (!NT_SUCCESS(Status))
        return Status;
    return NtfsVolumeUsnJournalResetFileUsns(DiskVolume);
}

NTSTATUS
NtfsVolumeUsnJournalResetFileUsns(
    _In_ PNtfsVolume DiskVolume)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Journal = NULL;
    NtfsVolumeInformation VolumeInfo;
    ULONG JournalRecord = MAXULONG;
    BOOLEAN SkipJournal = FALSE;
    ULONGLONG RecordCount;
    ULONG Index;
    NTSTATUS Status;
    NTSTATUS Result = STATUS_SUCCESS;

    if (!Volume || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    if (Volume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (NT_SUCCESS(Status))
    {
        JournalRecord = Journal->RecordNumber;
        SkipJournal = TRUE;
        delete Journal;
    }
    RtlZeroMemory(&VolumeInfo, sizeof(VolumeInfo));
    Status = Volume->MFT->QueryVolumeInformation(&VolumeInfo);
    if (!NT_SUCCESS(Status))
        return Status;
    if (VolumeInfo.BytesPerFileRecordSegment == 0 ||
        VolumeInfo.MftValidDataLength % VolumeInfo.BytesPerFileRecordSegment != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    RecordCount = VolumeInfo.MftValidDataLength / VolumeInfo.BytesPerFileRecordSegment;
    if (RecordCount > MAXULONG)
        RecordCount = MAXULONG;
    for (Index = 0; Index < (ULONG)RecordCount; Index++)
    {
        PFileRecord File = NULL;
        UINT64 Usn = 0;
        BOOLEAN InUse = FALSE;

        if (SkipJournal && Index == JournalRecord)
            continue;
        Status = Volume->MFT->IsFileRecordNumberInUse(Index, &InUse);
        if (!NT_SUCCESS(Status) || !InUse)
            continue;
        Status = Volume->MFT->GetFileRecord(Index, &File);
        if (!NT_SUCCESS(Status))
            continue;
        if (!File->Header ||
            !(File->Header->Flags & FR_IN_USE) ||
            (File->Header->Flags & FR_IS_EXTENSION) ||
            File->Header->BaseFileRecord != 0)
        {
            delete File;
            continue;
        }
        Status = File->GetUpdateSequenceNumber(&Usn);
        if (NT_SUCCESS(Status) && Usn != 0)
        {
            Status = File->SetUpdateSequenceNumber(0);
            if (!NT_SUCCESS(Status) && NT_SUCCESS(Result))
                Result = Status;
        }
        delete File;
    }
    return Result;
}

NTSTATUS
NtfsVolumeUsnJournalAppend(
    _In_ PNtfsVolume DiskVolume,
    _In_opt_ PNtfsFileRecord File,
    _In_ UINT64 FileReference,
    _Inout_updates_bytes_(RecordLength) PUCHAR Record,
    _In_ ULONG RecordLength,
    _Out_opt_ PUINT64 Usn,
    _Out_opt_ PNtfsUsnJournalInformation Information)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PFileRecord Journal = NULL;
    PFileRecord Target = NULL;
    BOOLEAN OwnTarget = FALSE;
    BOOLEAN UpdateFile = FALSE;
    UINT64 OldUsn = 0;
    UINT64 Start = 0;
    UINT64 NewFirstUsn;
    NtfsUsnJournalInformation Current;
    NtfsUsnJournalInformation After;
    NTSTATUS Status;
    NTSTATUS RollbackStatus;

    if (!Volume || !Volume->MFT || !Record)
        return STATUS_INVALID_PARAMETER;
    if (!NtfsUsnRecordShapeValid(Record, RecordLength))
        return STATUS_INVALID_PARAMETER;
    if (Volume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;

    Status = NtfsUsnOpenJournal(Volume, &Journal);
    if (!NT_SUCCESS(Status))
        return Status;
    Journal->SetAutomaticTimestampMask(0);
    Status = NtfsUsnReadState(Volume, Journal, &Current);
    if (!NT_SUCCESS(Status))
        goto Done;

    Start = Current.NextUsn;
    if ((Start & (NTFS_USN_PAGE_SIZE - 1)) + RecordLength > NTFS_USN_PAGE_SIZE)
        Start = (Start | (NTFS_USN_PAGE_SIZE - 1)) + 1;
    if (Start > (UINT64)NTFS_USN_MAX_USN - RecordLength)
    {
        Status = STATUS_FILE_TOO_LARGE;
        goto Done;
    }
    if ((reinterpret_cast<UsnJrnlEntry*>(Record)->Reason & NTFS_USN_REASON_CLOSE) == 0)
    {
        File = NULL;
        FileReference = 0;
    }

    if (File)
    {
        Target = reinterpret_cast<PFileRecord>(File);
        if (!Target->Header ||
            !(Target->Header->Flags & FR_IN_USE) ||
            Target->Header->BaseFileRecord != 0)
        {
            Target = NULL;
            FileReference = 0;
        }
        else
        {
            UINT64 TargetReference =
                ((UINT64)Target->Header->SequenceNumber << 48) |
                Target->RecordNumber;

            if (FileReference != 0 && FileReference != TargetReference)
            {
                Target = NULL;
                FileReference = 0;
            }
            else
            {
                FileReference = TargetReference;
            }
        }
    }
    if (!Target && FileReference != 0)
    {
        ULONG RecordNumber = static_cast<ULONG>(FileReference & 0x0000FFFFFFFFFFFFULL);
        PFileRecord Loaded = NULL;

        Status = Volume->MFT->GetFileRecord(RecordNumber, &Loaded);
        if (NT_SUCCESS(Status))
        {
            if (Loaded->Header &&
                (Loaded->Header->Flags & FR_IN_USE) &&
                Loaded->Header->BaseFileRecord == 0 &&
                Loaded->Header->SequenceNumber ==
                    static_cast<USHORT>(FileReference >> 48))
            {
                Target = Loaded;
                OwnTarget = TRUE;
            }
            else
            {
                delete Loaded;
            }
        }
        else if (Status != STATUS_NOT_FOUND &&
                 Status != STATUS_FILE_DELETED &&
                 Status != STATUS_END_OF_FILE)
        {
            goto Done;
        }
        else
        {
            Status = STATUS_SUCCESS;
        }
    }
    if (Target)
    {
        UINT64 JournalReference =
            ((UINT64)Journal->Header->SequenceNumber << 48) |
            Journal->RecordNumber;
        UINT64 TargetReference =
            ((UINT64)Target->Header->SequenceNumber << 48) |
            Target->RecordNumber;

        if (TargetReference == JournalReference)
        {
            if (OwnTarget)
                delete Target;
            Target = NULL;
            OwnTarget = FALSE;
        }
    }

    if (Target)
    {
        Status = Target->GetUpdateSequenceNumber(&OldUsn);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (OldUsn != Start)
        {
            Status = Target->SetUpdateSequenceNumber(Start);
            if (!NT_SUCCESS(Status))
                goto Done;
            UpdateFile = TRUE;
        }
    }

    reinterpret_cast<UsnJrnlEntry*>(Record)->EntrySize = RecordLength;
    reinterpret_cast<UsnJrnlEntry*>(Record)->EntryOffset = Start;
    Status = NtfsUsnAppendData(Volume, Journal, &Current, Start, RecordLength, Record);
    if (!NT_SUCCESS(Status))
        goto RollbackFile;
    After = Current;
    After.NextUsn = Start + RecordLength;
    NewFirstUsn = NtfsUsnTrimTarget(&After, After.NextUsn);
    if (NewFirstUsn > After.FirstUsn)
    {
        NTSTATUS TrimStatus = NtfsUsnApplyTrim(Volume,
                                               Journal,
                                               &After,
                                               NewFirstUsn,
                                               &After);
        if (!NT_SUCCESS(TrimStatus))
        {
            DPRINT1("USN journal trim after append failed: 0x%lx\n", TrimStatus);
            After = Current;
            After.NextUsn = Start + RecordLength;
        }
    }
    if (Usn)
        *Usn = Start;
    if (Information)
        *Information = After;
    Status = STATUS_SUCCESS;
    goto Done;

RollbackFile:
    if (UpdateFile)
    {
        RollbackStatus = Target->SetUpdateSequenceNumber(OldUsn);
        if (!NT_SUCCESS(RollbackStatus))
            DPRINT1("Unable to restore file USN after append failure: 0x%lx\n", RollbackStatus);
    }
Done:
    if (OwnTarget && Target)
        delete Target;
    delete Journal;
    return Status;
}

NTSTATUS
NtfsFileRecordGetUsn(
    _In_ PNtfsFileRecord File,
    _Out_ PUINT64 Usn)
{
    if (!File)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PFileRecord>(File)->GetUpdateSequenceNumber(Usn);
}

NTSTATUS
NtfsFileRecordSetUsn(
    _In_ PNtfsFileRecord File,
    _In_ UINT64 Usn)
{
    if (!File)
        return STATUS_INVALID_PARAMETER;
    return reinterpret_cast<PFileRecord>(File)->SetUpdateSequenceNumber(Usn);
}

NTSTATUS
NtfsVolumeReadFileUsn(
    _In_ PNtfsVolume DiskVolume,
    _In_ UINT64 FileReference,
    _Out_ PUINT64 Usn)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;

    if (!Volume || !Volume->MFT || !Usn)
        return STATUS_INVALID_PARAMETER;
    Status = NtfsMasterFileTableGetFileRecordByReference(
        NtfsVolumeGetMft(DiskVolume),
        FileReference,
        &File);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = reinterpret_cast<PFileRecord>(File)->GetUpdateSequenceNumber(Usn);
    NtfsFileRecordDestroy(File);
    return Status;
}

NTSTATUS
NtfsVolumeWriteFileUsn(
    _In_ PNtfsVolume DiskVolume,
    _In_ UINT64 FileReference,
    _In_ UINT64 Usn)
{
    PVolume Volume = reinterpret_cast<PVolume>(DiskVolume);
    PNtfsFileRecord File = NULL;
    NTSTATUS Status;

    if (!Volume || !Volume->MFT)
        return STATUS_INVALID_PARAMETER;
    if (Volume->IsReadOnly)
        return STATUS_MEDIA_WRITE_PROTECTED;
    Status = NtfsMasterFileTableGetFileRecordByReference(
        NtfsVolumeGetMft(DiskVolume),
        FileReference,
        &File);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = reinterpret_cast<PFileRecord>(File)->SetUpdateSequenceNumber(Usn);
    NtfsFileRecordDestroy(File);
    return Status;
}
