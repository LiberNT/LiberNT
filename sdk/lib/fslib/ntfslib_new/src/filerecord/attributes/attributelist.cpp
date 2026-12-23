/*
 * PROJECT:     LiberNT NTFS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creates the attribute list of a file that outgrows its record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"
#include "attributelist.h"

typedef struct _INITIAL_ATTRIBUTE_LIST_ENTRY
{
    PAttribute Attribute;
    PFileRecord Owner;
    PWSTR Name;
    ULONG NameLength;
    ULONGLONG FirstVcn;
    ULONG RecordLength;
} INITIAL_ATTRIBUTE_LIST_ENTRY,
 *PINITIAL_ATTRIBUTE_LIST_ENTRY;

static const ULONG InitialListHeaderSpace = 0x50;
#define INITIAL_LIST_MOVED_MAXIMUM 4

/* Moves data streams along with the chosen attributes until the list has room to become nonresident. */
static void
AddInitialListCandidates(
    _In_ PFileRecordHeader Header,
    _In_ PUCHAR Data,
    _Inout_ PAttribute* Candidates,
    _Inout_ PULONG CandidateCount)
{
    ULONG Available = Header->AllocatedSize > Header->ActualSize ? Header->AllocatedSize - Header->ActualSize : 0;
    ULONG Index;

    ASSERT(*CandidateCount <= INITIAL_LIST_MOVED_MAXIMUM);
    for (Index = 0; Index < *CandidateCount; Index++)
        Available += Candidates[Index]->Length;

    while (*CandidateCount != 0 && *CandidateCount < INITIAL_LIST_MOVED_MAXIMUM && Available < InitialListHeaderSpace)
    {
        PAttribute Largest = NULL;
        ULONG Offset = Header->AttributeOffset;

        for (;;)
        {
            PAttribute Attribute = reinterpret_cast<PAttribute>(Data + Offset);
            BOOLEAN Movable;

            if (Attribute->AttributeType == TypeAttributeEndMarker)
                break;
            Movable = Attribute->AttributeType == TypeData &&
                (Attribute->IsNonResident
                     ? (Attribute->Flags == 0 || Attribute->Flags == ATTR_SPARSE) && Attribute->NonResident.FirstVCN == 0
                     : Attribute->Flags == 0 && Attribute->NameLength != 0);
            for (Index = 0; Index < *CandidateCount; Index++)
            {
                if (Candidates[Index] == Attribute)
                    Movable = FALSE;
            }
            if (Movable && (!Largest || Attribute->Length > Largest->Length))
                Largest = Attribute;
            Offset += Attribute->Length;
        }
        if (!Largest)
            break;

        for (Index = *CandidateCount; Index != 0 && Candidates[Index - 1] > Largest; Index--)
            Candidates[Index] = Candidates[Index - 1];
        Candidates[Index] = Largest;
        (*CandidateCount)++;
        Available += Largest->Length;
    }
}

NTSTATUS
FileRecord::CreateInitialAttributeList(_In_opt_ PAttribute GrowingData)
{
    PAttribute Candidate = NULL;
    PAttribute Candidates[INITIAL_LIST_MOVED_MAXIMUM] = {};
    PAttribute DataCandidate = NULL;
    PAttribute EaCandidate = NULL;
    PAttribute EaInformationCandidate = NULL;
    PAttribute FallbackCandidate = NULL;
    PAttribute IndexCandidate = NULL;
    PAttribute IndexRootCandidate = NULL;
    PAttribute ListAttribute = NULL;
    PAttribute MovedAttributes[INITIAL_LIST_MOVED_MAXIMUM] = {};
    PFileRecord Extension = NULL;
    PINITIAL_ATTRIBUTE_LIST_ENTRY Entries = NULL;
    PUCHAR BaseRecordBackup = NULL;
    PUCHAR CandidateData[INITIAL_LIST_MOVED_MAXIMUM] = {};
    PDataRun CandidateRuns[INITIAL_LIST_MOVED_MAXIMUM] = {};
    PUCHAR ListData = NULL;
    PWSTR CandidateNames[INITIAL_LIST_MOVED_MAXIMUM] = {};
    ULONGLONG BaseFileReference;
    ULONG AttributeCount = 0;
    ULONG CandidateCount = 0;
    ULONG CandidateDataLengths[INITIAL_LIST_MOVED_MAXIMUM] = {};
    ULONG CandidateNameLengths[INITIAL_LIST_MOVED_MAXIMUM] = {};
    ULONG CandidateRecordLength = 0;
    ULONG EntryCount;
    ULONG EntryIndex;
    ULONG ListLength = 0;
    ULONG MovedCount = 0;
    ULONG Offset;
    ULONG WrittenLength;
    BOOLEAN BaseFull;
    BOOLEAN BaseWriteAttempted = FALSE;
    BOOLEAN BaseRestored = TRUE;
    BOOLEAN EndMarkerFound = FALSE;
    BOOLEAN Published = FALSE;
    NTSTATUS CleanupStatus;
    NTSTATUS Status;

    if (!DiskVolume || DiskVolume->IsReadOnly ||
        !Data || !Header ||
        Header->BaseFileRecord != 0 ||
        Header->SequenceNumber == 0 ||
        FindAttributeInRecord(
            TypeAttributeList,
            NULL,
            NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }

    BaseRecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[RecordBufferSize];
    if (!BaseRecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(BaseRecordBackup,
                  Data,
                  RecordBufferSize);

    /*
     * Moving one existing resident named stream is sufficient to replace its
     * in-record bytes with the much smaller nonresident $ATTRIBUTE_LIST
     * header. Prefer the largest stream so the list can promote without a
     * second structural move. The native EA attributes form one inseparable
     * pair, but their mutation path is extension-aware and can now relocate
     * both together. A legacy per-file security descriptor is also safe to
     * relocate because it is read-only in the current mutation API.
     */
    Offset = Header->AttributeOffset;
    while (Offset < Header->ActualSize)
    {
        PAttribute Attribute;
        ULONG Remaining =
            Header->ActualSize - Offset;

        if (Remaining < sizeof(ULONG))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Attribute =
            reinterpret_cast<PAttribute>(
                Data + Offset);
        if (Attribute->AttributeType ==
            TypeAttributeEndMarker)
        {
            EndMarkerFound = TRUE;
            break;
        }
        Status = ValidateAttributeForUpdate(
            Attribute,
            !!Attribute->IsNonResident,
            NULL);
        if (!NT_SUCCESS(Status))
            goto Done;

        if (!Attribute->IsNonResident &&
            Attribute->AttributeType == TypeData &&
            Attribute->Flags == 0 &&
            (GrowingData
                 ? Attribute == GrowingData
                 : Attribute->NameLength != 0) &&
            (GrowingData ||
             Attribute->Length >
                 CandidateRecordLength))
        {
            Candidate = Attribute;
            CandidateRecordLength =
                Attribute->Length;
        }
        else if (Attribute->AttributeType ==
                    TypeSecurityDescriptor &&
                 Attribute->NameLength == 0 &&
                 Attribute->Flags == 0 &&
                 (!Attribute->IsNonResident ||
                  Attribute->NonResident.FirstVCN == 0) &&
                 (!FallbackCandidate ||
                  Attribute->Length >
                      FallbackCandidate->Length))
        {
            FallbackCandidate = Attribute;
        }
        else if (Attribute->IsNonResident &&
                 Attribute->AttributeType == TypeData &&
                 (Attribute->Flags == 0 ||
                  Attribute->Flags == ATTR_SPARSE) &&
                 Attribute->NonResident.FirstVCN == 0 &&
                 (GrowingData
                      ? Attribute == GrowingData
                      : !DataCandidate ||
                        Attribute->Length >
                            DataCandidate->Length))
        {
            DataCandidate = Attribute;
        }
        else if (!Attribute->IsNonResident &&
                 Attribute->AttributeType == TypeIndexRoot &&
                 (!IndexRootCandidate ||
                  Attribute->Length > IndexRootCandidate->Length))
        {
            IndexRootCandidate = Attribute;
        }
        else if (Attribute->IsNonResident &&
                 Attribute->AttributeType == TypeIndexAllocation &&
                 Attribute->Flags == 0 &&
                 Attribute->NonResident.FirstVCN == 0 &&
                 (!IndexCandidate ||
                  Attribute->Length > IndexCandidate->Length))
        {
            IndexCandidate = Attribute;
        }
        else if (!Attribute->IsNonResident &&
                 Attribute->AttributeType ==
                    TypeEAInformation &&
                 Attribute->NameLength == 0 &&
                 Attribute->Flags == 0)
        {
            if (EaInformationCandidate)
            {
                Status = STATUS_EA_CORRUPT_ERROR;
                goto Done;
            }
            EaInformationCandidate = Attribute;
        }
        else if (!Attribute->IsNonResident &&
                 Attribute->AttributeType ==
                    TypeEA &&
                 Attribute->NameLength == 0 &&
                 Attribute->Flags == 0)
        {
            if (EaCandidate)
            {
                Status = STATUS_EA_CORRUPT_ERROR;
                goto Done;
            }
            EaCandidate = Attribute;
        }
        Offset += Attribute->Length;
    }
    if (!EndMarkerFound)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    ASSERT(!GrowingData ||
           DataCandidate == GrowingData ||
           Candidate == GrowingData);
    if (GrowingData)
    {
        if (DataCandidate == GrowingData)
        {
            Candidates[CandidateCount++] = DataCandidate;
        }
        else if (Candidate == GrowingData)
        {
            Candidates[CandidateCount++] = Candidate;
        }
        else
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }
    else if (Candidate)
    {
        Candidates[CandidateCount++] = Candidate;
    }
    else if (EaInformationCandidate &&
             EaCandidate &&
             (!FallbackCandidate ||
              EaInformationCandidate->Length +
                  EaCandidate->Length >=
                  FallbackCandidate->Length))
    {
        Candidates[CandidateCount++] =
            EaInformationCandidate;
        Candidates[CandidateCount++] =
            EaCandidate;
    }
    else if (FallbackCandidate)
    {
        Candidates[CandidateCount++] =
            FallbackCandidate;
    }
    BaseFull =
        Header->ActualSize >
            Header->AllocatedSize ||
        Header->AllocatedSize -
            Header->ActualSize < 0x50;
    if (CandidateCount == 0 &&
        BaseFull &&
        DataCandidate)
    {
        Candidates[CandidateCount++] =
            DataCandidate;
    }
    if (CandidateCount == 0 &&
        BaseFull &&
        IndexCandidate)
    {
        Candidates[CandidateCount++] =
            IndexCandidate;
    }
    if (CandidateCount == 0 &&
        BaseFull &&
        IndexRootCandidate)
    {
        Candidates[CandidateCount++] =
            IndexRootCandidate;
    }
    if (CandidateCount == 0 &&
        BaseFull)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
        goto Done;
    }
    AddInitialListCandidates(Header, Data, Candidates, &CandidateCount);

    if (CandidateCount != 0)
    {
        for (ULONG Index = 0;
             Index < CandidateCount;
             Index++)
        {
            CandidateNameLengths[Index] =
                Candidates[Index]->NameLength;
            if (Candidates[Index]->IsNonResident)
            {
                CandidateRuns[Index] = FindNonResidentData(Candidates[Index]);
                if (!CandidateRuns[Index])
                {
                    Status = STATUS_FILE_CORRUPT_ERROR;
                    goto Done;
                }
            }
            else
            {
                CandidateDataLengths[Index] =
                    Candidates[Index]->Resident.DataLength;
            }
            CandidateNames[Index] =
                new(PagedPool, TAG_NTFS)
                    WCHAR[
                        CandidateNameLengths[Index] +
                        1];
            if (!CandidateNames[Index])
            {
                Status =
                    STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }
            RtlCopyMemory(
                CandidateNames[Index],
                reinterpret_cast<PUCHAR>(
                    Candidates[Index]) +
                    Candidates[Index]->NameOffset,
                CandidateNameLengths[Index] *
                    sizeof(WCHAR));
            CandidateNames[Index][
                CandidateNameLengths[Index]] = 0;

            if (CandidateDataLengths[Index] == 0)
                continue;
            CandidateData[Index] =
                new(PagedPool, TAG_NTFS)
                    UCHAR[
                        CandidateDataLengths[
                            Index]];
            if (!CandidateData[Index])
            {
                Status =
                    STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }
            RtlCopyMemory(
                CandidateData[Index],
                reinterpret_cast<PUCHAR>(
                    Candidates[Index]) +
                    Candidates[Index]->
                        Resident.DataOffset,
                CandidateDataLengths[Index]);
        }

        BaseFileReference =
            ((ULONGLONG)
                Header->SequenceNumber << 48) |
            RecordNumber;
        Status = DiskVolume->MFT->
            AllocateExtensionFileRecord(
                BaseFileReference,
                &Extension);
        if (!NT_SUCCESS(Status))
            goto Done;

        Status = Extension->
            SetAutomaticTimestampMask(0);
        if (!NT_SUCCESS(Status))
            goto Done;

        for (ULONG Index = 0;
             Index < CandidateCount;
             Index++)
        {
            Status = Extension->
                InsertResidentAttribute(
                    (AttributeType)
                        Candidates[Index]->
                            AttributeType,
                    CandidateNames[Index],
                    &MovedAttributes[Index]);
            if (!NT_SUCCESS(Status))
                goto Done;
            if (CandidateRuns[Index])
            {
                Status = Extension->BuildNonResidentMappingSegment(
                    MovedAttributes[Index], CandidateRuns[Index], 0,
                    Candidates[Index]->Flags,
                    Candidates[Index]->NonResident.CompressionUnitSize,
                    Candidates[Index]->NonResident.AllocatedSize,
                    Candidates[Index]->NonResident.DataSize,
                    Candidates[Index]->NonResident.InitalizedDataSize,
                    Candidates[Index]->Flags != 0
                        ? Candidates[Index]->NonResident.CompressedDataSize
                        : 0);
            }
            else
            {
                Status = Extension->ReplaceResidentData(
                    MovedAttributes[Index], CandidateData[Index],
                    CandidateDataLengths[Index]);
            }
            if (!NT_SUCCESS(Status))
                goto Done;
            MovedAttributes[Index]->Flags =
                Candidates[Index]->Flags;
            if (!Candidates[Index]->IsNonResident)
            {
                ASSERT(!MovedAttributes[Index]->IsNonResident);
                MovedAttributes[Index]->Resident.IndexedFlag =
                    Candidates[Index]->Resident.IndexedFlag;
            }
            MovedCount++;
        }
        for (ULONG Index = 0; Index < MovedCount; Index++)
        {
            MovedAttributes[Index] = Extension->FindAttributeInRecord(
                (AttributeType)Candidates[Index]->AttributeType,
                CandidateNameLengths[Index] ? CandidateNames[Index] : NULL, NULL);
            if (!MovedAttributes[Index])
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
        Status = DiskVolume->MFT->
            WriteFileRecordToMFT(Extension);
        if (!NT_SUCCESS(Status))
            goto Done;

        /*
         * Remove later records first so pointers to earlier ones remain
         * valid while the record tail shifts.
         */
        for (ULONG Index = CandidateCount;
             Index != 0;
             Index--)
        {
            Status = RemoveAttributeRecord(
                Candidates[Index - 1]);
            if (!NT_SUCCESS(Status))
                goto RestoreBase;
        }
    }
    Status = InsertResidentAttribute(
        TypeAttributeList,
        NULL,
        &ListAttribute);
    if (!NT_SUCCESS(Status))
        goto RestoreBase;
    if (!ListAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto RestoreBase;
    }

    Offset = Header->AttributeOffset;
    EndMarkerFound = FALSE;
    while (Offset < Header->ActualSize)
    {
        PAttribute Attribute;
        ULONG Remaining =
            Header->ActualSize - Offset;

        if (Remaining < sizeof(ULONG))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto RestoreBase;
        }
        Attribute =
            reinterpret_cast<PAttribute>(
                Data + Offset);
        if (Attribute->AttributeType ==
            TypeAttributeEndMarker)
        {
            EndMarkerFound = TRUE;
            break;
        }
        Status = ValidateAttributeForUpdate(
            Attribute,
            !!Attribute->IsNonResident,
            NULL);
        if (!NT_SUCCESS(Status))
            goto RestoreBase;
        if (Attribute->AttributeType == TypeAttributeList)
        {
            Offset += Attribute->Length;
            continue;
        }
        if (AttributeCount == MAXULONG)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto RestoreBase;
        }
        AttributeCount++;
        Offset += Attribute->Length;
    }
    if (!EndMarkerFound ||
        AttributeCount == MAXULONG)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto RestoreBase;
    }

    EntryCount =
        AttributeCount +
        MovedCount;
    Entries =
        new(PagedPool, TAG_NTFS)
            INITIAL_ATTRIBUTE_LIST_ENTRY[
                EntryCount]();
    if (!Entries)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto RestoreBase;
    }

    EntryIndex = 0;
    Offset = Header->AttributeOffset;
    while (Offset < Header->ActualSize)
    {
        PAttribute Attribute =
            reinterpret_cast<PAttribute>(
                Data + Offset);
        PINITIAL_ATTRIBUTE_LIST_ENTRY Entry;
        ULONG NameBytes;

        if (Attribute->AttributeType ==
            TypeAttributeEndMarker)
        {
            break;
        }
        if (Attribute->AttributeType == TypeAttributeList)
        {
            Offset += Attribute->Length;
            continue;
        }
        Entry = &Entries[EntryIndex++];
        Entry->Attribute = Attribute;
        Entry->Owner = this;
        Entry->NameLength =
            Attribute->NameLength;
        Entry->Name = Entry->NameLength
            ? reinterpret_cast<PWSTR>(
                reinterpret_cast<PUCHAR>(
                    Attribute) +
                Attribute->NameOffset)
            : NULL;
        Entry->FirstVcn =
            Attribute->IsNonResident
            ? Attribute->NonResident.FirstVCN
            : 0;
        NameBytes =
            Entry->NameLength * sizeof(WCHAR);
        if (NameBytes > MAXULONG - 0x1a)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto RestoreBase;
        }
        Entry->RecordLength = ALIGN_UP_BY(
            0x1a + NameBytes,
            sizeof(ULONGLONG));
        if (Entry->RecordLength > MAXUSHORT ||
            ListLength >
                MAXULONG - Entry->RecordLength)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto RestoreBase;
        }
        ListLength += Entry->RecordLength;
        Offset += Attribute->Length;
    }

    for (ULONG Index = 0;
         Index < MovedCount;
         Index++)
    {
        PINITIAL_ATTRIBUTE_LIST_ENTRY Entry =
            &Entries[EntryIndex++];
        ULONG NameBytes =
            MovedAttributes[Index]->NameLength *
            sizeof(WCHAR);

        Entry->Attribute =
            MovedAttributes[Index];
        Entry->Owner = Extension;
        Entry->NameLength =
            MovedAttributes[Index]->NameLength;
        Entry->Name =
            reinterpret_cast<PWSTR>(
                reinterpret_cast<PUCHAR>(
                    MovedAttributes[Index]) +
                MovedAttributes[Index]->NameOffset);
        Entry->FirstVcn =
            MovedAttributes[Index]->
                IsNonResident
            ? MovedAttributes[Index]->
                NonResident.FirstVCN
            : 0;
        if (NameBytes > MAXULONG - 0x1a)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto RestoreBase;
        }
        Entry->RecordLength = ALIGN_UP_BY(
            0x1a + NameBytes,
            sizeof(ULONGLONG));
        if (Entry->RecordLength > MAXUSHORT ||
            ListLength >
                MAXULONG - Entry->RecordLength)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto RestoreBase;
        }
        ListLength += Entry->RecordLength;
    }
    if (EntryIndex != EntryCount ||
        ListLength == 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto RestoreBase;
    }

    for (ULONG Index = 1;
         Index < EntryCount;
         Index++)
    {
        INITIAL_ATTRIBUTE_LIST_ENTRY Current =
            Entries[Index];
        ULONG Position = Index;

        while (Position != 0)
        {
            LONG Comparison;

            Status = CompareAttributeListKeys(
                DiskVolume,
                Entries[Position - 1].
                    Attribute->AttributeType,
                Entries[Position - 1].Name,
                Entries[Position - 1].NameLength,
                Entries[Position - 1].FirstVcn,
                Current.Attribute->AttributeType,
                Current.Name,
                Current.NameLength,
                Current.FirstVcn,
                &Comparison);
            if (!NT_SUCCESS(Status))
                goto RestoreBase;
            if (Comparison <= 0)
                break;
            Entries[Position] =
                Entries[Position - 1];
            Position--;
        }
        Entries[Position] = Current;
    }

    ListData =
        new(PagedPool, TAG_NTFS)
            UCHAR[ListLength]();
    if (!ListData)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto RestoreBase;
    }

    Offset = 0;
    for (ULONG Index = 0;
         Index < EntryCount;
         Index++)
    {
        PINITIAL_ATTRIBUTE_LIST_ENTRY Source =
            &Entries[Index];
        PAttributeListEx Target =
            reinterpret_cast<PAttributeListEx>(
                ListData + Offset);
        ULONGLONG OwnerReference =
            ((ULONGLONG)Source->Owner->
                Header->SequenceNumber << 48) |
            Source->Owner->
                RecordNumber;

        Target->Type =
            Source->Attribute->AttributeType;
        Target->RecordLength =
            (USHORT)Source->RecordLength;
        Target->NameLength =
            (UCHAR)Source->NameLength;
        Target->NameOffset = 0x1a;
        Target->FirstVCN =
            Source->FirstVcn;
        Target->BaseFileRef =
            OwnerReference;
        Target->AttributeId =
            Source->Attribute->AttributeID;
        if (Source->NameLength != 0)
        {
            RtlCopyMemory(
                ListData + Offset +
                    Target->NameOffset,
                Source->Name,
                Source->NameLength *
                    sizeof(WCHAR));
        }
        Offset += Source->RecordLength;
    }
    if (Offset != ListLength)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto RestoreBase;
    }

    {
        LARGE_INTEGER ListOffset = {};

        WrittenLength = ListLength;
        BaseWriteAttempted = TRUE;
        Status = WriteFileData(
            TypeAttributeList,
            NULL,
            ListData,
            &WrittenLength,
            &ListOffset);
    }
    if (!NT_SUCCESS(Status) ||
        WrittenLength != ListLength)
    {
        if (NT_SUCCESS(Status))
            Status = STATUS_END_OF_FILE;
        goto RestoreBase;
    }

    delete[] AttributeListData;
    AttributeListData = NULL;
    AttributeListLength = 0;
    Published = TRUE;
    Status = STATUS_SUCCESS;
    goto Done;

RestoreBase:
    RtlCopyMemory(Data,
                  BaseRecordBackup,
                  RecordBufferSize);
    Header =
        reinterpret_cast<PFileRecordHeader>(
            Data);
    ClearDataRunCache();
    ClearExtentCache();
    delete[] AttributeListData;
    AttributeListData = NULL;
    AttributeListLength = 0;
    if (BaseWriteAttempted)
    {
        CleanupStatus = DiskVolume->MFT->
            WriteFileRecordToMFT(this);
        if (!NT_SUCCESS(CleanupStatus))
        {
            BaseRestored = FALSE;
            Status = CleanupStatus;
        }
    }

Done:
    if (Extension &&
        !Published &&
        BaseRestored)
    {
        CleanupStatus = DiskVolume->MFT->
            DeallocateExtensionFileRecord(
                Extension);
        if (NT_SUCCESS(Status) &&
            !NT_SUCCESS(CleanupStatus))
        {
            Status = CleanupStatus;
        }
    }
    delete Extension;
    delete[] Entries;
    delete[] ListData;
    for (ULONG Index = 0;
         Index < RTL_NUMBER_OF(CandidateData);
         Index++)
    {
        delete[] CandidateData[Index];
        delete[] CandidateNames[Index];
        FreeDataRun(CandidateRuns[Index]);
    }
    delete[] BaseRecordBackup;
    return Status;
}
