/*
 * PROJECT:     LiberNT NTFS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Gives a file that outgrows its record an attribute list and a second record
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"
#include "attributelist.h"

#define ATTRIBUTE_NAME_MAXIMUM 0xff
#define LIST_ENTRY_NAME_OFFSET 0x1a
#define LIST_NONRESIDENT_HEADER_ROOM 0x50
#define LIST_ENTRY_BYTES(NameLength) ALIGN_UP_BY(LIST_ENTRY_NAME_OFFSET + (NameLength) * sizeof(WCHAR), sizeof(ULONGLONG))

static_assert(FIELD_OFFSET(AttributeListEx, AttributeId) + sizeof(USHORT) == LIST_ENTRY_NAME_OFFSET, "$ATTRIBUTE_LIST entry");
static_assert(LIST_ENTRY_BYTES(ATTRIBUTE_NAME_MAXIMUM) <= MAXUSHORT, "$ATTRIBUTE_LIST entry length");

/* What may leave the base record, the best choice last. The first three go only when the record has no room left. */
enum MoveGroup
{
    MoveIndexRoot,
    MoveIndexAllocation,
    MoveMappedStream,
    MoveSecurity,
    MoveExtendedAttributes,
    MoveSmallStream,
    MoveNothing
};

struct MoveOption
{
    ULONG Offset[2];
    ULONG Count;
    ULONG Bytes;
};

struct AttributeListPlan
{
    ULONG Offset[4];
    ULONG Count;
    ULONG ListBytes;
};

static inline PAttribute
AttributeAt(_In_ PUCHAR Record, _In_ ULONG Offset)
{
    return reinterpret_cast<PAttribute>(Record + Offset);
}

static MoveGroup
ClassifyAttribute(_In_ const Attribute* Candidate)
{
    const BOOLEAN Mapped = Candidate->IsNonResident != 0;

    if (Mapped && Candidate->NonResident.FirstVCN != 0)
        return MoveNothing;

    switch (Candidate->AttributeType)
    {
        case TypeData:
            if (Mapped)
                return (Candidate->Flags & ~ATTR_SPARSE) == 0 ? MoveMappedStream : MoveNothing;
            return Candidate->Flags == 0 ? MoveSmallStream : MoveNothing;
        case TypeIndexRoot:
            return Mapped ? MoveNothing : MoveIndexRoot;
        case TypeIndexAllocation:
            return Mapped && Candidate->Flags == 0 ? MoveIndexAllocation : MoveNothing;
        case TypeSecurityDescriptor:
            return Candidate->NameLength == 0 && Candidate->Flags == 0 ? MoveSecurity : MoveNothing;
        case TypeEAInformation:
        case TypeEA:
            return !Mapped && Candidate->NameLength == 0 && Candidate->Flags == 0 ? MoveExtendedAttributes : MoveNothing;
        default:
            return MoveNothing;
    }
}

static BOOLEAN
PlanMoves(_In_ const AttributeListPlan* Plan, _In_ ULONG Offset)
{
    for (ULONG Index = 0; Index < Plan->Count; Index++)
    {
        if (Plan->Offset[Index] == Offset)
            return TRUE;
    }
    return FALSE;
}

/* Keeps the offsets in ascending order. */
static void
PlanMove(_Inout_ AttributeListPlan* Plan, _In_ ULONG Offset)
{
    ULONG Slot = Plan->Count++;

    ASSERT(Slot < RTL_NUMBER_OF(Plan->Offset));
    for (; Slot != 0 && Plan->Offset[Slot - 1] > Offset; Slot--)
        Plan->Offset[Slot] = Plan->Offset[Slot - 1];
    Plan->Offset[Slot] = Offset;
}

/* Sends the largest streams along until the header of a nonresident list fits into the record. */
static void
PlanRoomForList(_In_ PUCHAR Record, _In_ ULONG First, _In_ ULONG Room, _Inout_ AttributeListPlan* Plan)
{
    for (ULONG Index = 0; Index < Plan->Count; Index++)
        Room += AttributeAt(Record, Plan->Offset[Index])->Length;

    while (Plan->Count != 0 && Plan->Count < RTL_NUMBER_OF(Plan->Offset) && Room < LIST_NONRESIDENT_HEADER_ROOM)
    {
        ULONG Largest = 0;
        ULONG LargestBytes = 0;

        for (ULONG Offset = First; AttributeAt(Record, Offset)->AttributeType != TypeAttributeEndMarker;
             Offset += AttributeAt(Record, Offset)->Length)
        {
            const PAttribute Stream = AttributeAt(Record, Offset);
            const MoveGroup Group = ClassifyAttribute(Stream);

            if ((Group == MoveMappedStream || (Group == MoveSmallStream && Stream->NameLength != 0)) &&
                Stream->Length > LargestBytes && !PlanMoves(Plan, Offset))
            {
                Largest = Offset;
                LargestBytes = Stream->Length;
            }
        }
        if (LargestBytes == 0)
            return;
        PlanMove(Plan, Largest);
        Room += LargestBytes;
    }
}

NTSTATUS
FileRecord::PlanAttributeList(_In_opt_ PAttribute GrowingData, _Out_ AttributeListPlan* Plan)
{
    MoveOption Options[MoveNothing] = {};
    MoveOption& Eas = Options[MoveExtendedAttributes];
    const ULONG First = Header->AttributeOffset;
    ULONG Room;
    NTSTATUS Status;

    RtlZeroMemory(Plan, sizeof(*Plan));

    /* This checks every attribute of the record and its end marker, so the walks below need no checks. */
    Status = ValidateAttributeForUpdate(AttributeAt(Data, First), !!AttributeAt(Data, First)->IsNonResident, NULL);
    if (!NT_SUCCESS(Status))
        return STATUS_FILE_CORRUPT_ERROR;
    Room = Header->AllocatedSize - Header->ActualSize;

    for (ULONG Offset = First; AttributeAt(Data, Offset)->AttributeType != TypeAttributeEndMarker;
         Offset += AttributeAt(Data, Offset)->Length)
    {
        const PAttribute Current = AttributeAt(Data, Offset);
        const MoveGroup Group = ClassifyAttribute(Current);

        Plan->ListBytes += LIST_ENTRY_BYTES(Current->NameLength);
        if (Group == MoveNothing)
            continue;
        if (Current == GrowingData && (Group == MoveSmallStream || Group == MoveMappedStream))
            PlanMove(Plan, Offset);

        if (Group == MoveExtendedAttributes)
        {
            if (Eas.Count == 2 ||
                (Eas.Count == 1 && AttributeAt(Data, Eas.Offset[0])->AttributeType == Current->AttributeType))
            {
                return STATUS_EA_CORRUPT_ERROR;
            }
            Eas.Offset[Eas.Count++] = Offset;
            Eas.Bytes += Current->Length;
        }
        else if (Current->Length > Options[Group].Bytes && (Group != MoveSmallStream || Current->NameLength != 0))
        {
            Options[Group] = { { Offset, 0 }, 1, Current->Length };
        }
    }

    if (GrowingData)
    {
        if (Plan->Count == 0)
            return STATUS_FILE_CORRUPT_ERROR;
    }
    else
    {
        const BOOLEAN Full = Room < LIST_NONRESIDENT_HEADER_ROOM;
        ULONG Group = MoveNothing;

        /* The two extended attribute records describe each other and never part. */
        if (Eas.Count != 2 || Eas.Bytes < Options[MoveSecurity].Bytes)
            Eas.Count = 0;

        while (Group != 0 && Plan->Count == 0)
        {
            Group--;
            if (Group <= MoveMappedStream && !Full)
                break;
            for (ULONG Index = 0; Index < Options[Group].Count; Index++)
                PlanMove(Plan, Options[Group].Offset[Index]);
        }
        if (Plan->Count == 0 && Full)
            return STATUS_BUFFER_TOO_SMALL;
    }

    PlanRoomForList(Data, First, Room, Plan);
    return STATUS_SUCCESS;
}

/* The base record is only read here: until the caller switches it over, the new record is a spare one. */
NTSTATUS
FileRecord::FillExtensionRecord(_In_ const AttributeListPlan* Plan, _In_ FileRecord* Extension)
{
    WCHAR* Name;
    NTSTATUS Status;

    Status = Extension->SetAutomaticTimestampMask(0);
    if (!NT_SUCCESS(Status))
        return Status;
    Name = new(PagedPool, TAG_NTFS) WCHAR[ATTRIBUTE_NAME_MAXIMUM + 1];
    if (!Name)
        return STATUS_INSUFFICIENT_RESOURCES;

    for (ULONG Index = 0; Index < Plan->Count && NT_SUCCESS(Status); Index++)
    {
        const PAttribute From = AttributeAt(Data, Plan->Offset[Index]);
        PAttribute To = NULL;

        RtlCopyMemory(Name, reinterpret_cast<PUCHAR>(From) + From->NameOffset, From->NameLength * sizeof(WCHAR));
        Name[From->NameLength] = 0;
        Status = Extension->InsertResidentAttribute((AttributeType)From->AttributeType, Name, &To);
        if (!NT_SUCCESS(Status))
            break;

        if (!From->IsNonResident)
        {
            Status = Extension->ReplaceResidentData(To, reinterpret_cast<PUCHAR>(From) + From->Resident.DataOffset,
                                                    From->Resident.DataLength);
            if (NT_SUCCESS(Status))
                To->Resident.IndexedFlag = From->Resident.IndexedFlag;
        }
        else
        {
            PDataRun Runs = FindNonResidentData(From);

            Status = Runs ? Extension->BuildNonResidentMappingSegment(
                                To, Runs, 0, From->Flags, From->NonResident.CompressionUnitSize,
                                From->NonResident.AllocatedSize, From->NonResident.DataSize,
                                From->NonResident.InitalizedDataSize,
                                From->Flags ? From->NonResident.CompressedDataSize : 0)
                          : STATUS_FILE_CORRUPT_ERROR;
            FreeDataRun(Runs);
        }
        if (NT_SUCCESS(Status))
            To->Flags = From->Flags;
    }

    delete[] Name;
    return NT_SUCCESS(Status) ? DiskVolume->MFT->WriteFileRecordToMFT(Extension) : Status;
}

/* Adds an entry for each attribute of this record, at the place the order of the list gives it. */
NTSTATUS
FileRecord::ListOwnAttributes(_Inout_updates_bytes_(Capacity) PUCHAR List, _In_ ULONG Capacity, _Inout_ PULONG Used)
{
    for (ULONG Offset = Header->AttributeOffset; AttributeAt(Data, Offset)->AttributeType != TypeAttributeEndMarker;
         Offset += AttributeAt(Data, Offset)->Length)
    {
        const PAttribute Listed = AttributeAt(Data, Offset);
        const PWSTR Name = reinterpret_cast<PWSTR>(reinterpret_cast<PUCHAR>(Listed) + Listed->NameOffset);
        const ULONGLONG FirstVcn = Listed->IsNonResident ? Listed->NonResident.FirstVCN : 0;
        const ULONG Bytes = LIST_ENTRY_BYTES(Listed->NameLength);
        PAttributeListEx Entry;
        ULONG Place = 0;

        if (Listed->AttributeType == TypeAttributeList)
            continue;
        if (Bytes > Capacity - *Used)
            return STATUS_FILE_CORRUPT_ERROR;

        while (Place < *Used)
        {
            LONG Order;
            NTSTATUS Status;

            Entry = reinterpret_cast<PAttributeListEx>(List + Place);
            Status = CompareAttributeListKeys(DiskVolume, Entry->Type, reinterpret_cast<PWSTR>(List + Place + Entry->NameOffset),
                                              Entry->NameLength, Entry->FirstVCN, Listed->AttributeType, Name,
                                              Listed->NameLength, FirstVcn, &Order);
            if (!NT_SUCCESS(Status))
                return Status;
            if (Order > 0)
                break;
            Place += Entry->RecordLength;
        }

        RtlMoveMemory(List + Place + Bytes, List + Place, *Used - Place);
        RtlZeroMemory(List + Place, Bytes);
        *Used += Bytes;

        Entry = reinterpret_cast<PAttributeListEx>(List + Place);
        Entry->Type = Listed->AttributeType;
        Entry->RecordLength = (USHORT)Bytes;
        Entry->NameLength = Listed->NameLength;
        Entry->NameOffset = LIST_ENTRY_NAME_OFFSET;
        Entry->FirstVCN = FirstVcn;
        Entry->BaseFileRef = ((ULONGLONG)Header->SequenceNumber << 48) | RecordNumber;
        Entry->AttributeId = Listed->AttributeID;
        RtlCopyMemory(List + Place + LIST_ENTRY_NAME_OFFSET, Name, Listed->NameLength * sizeof(WCHAR));
    }
    return STATUS_SUCCESS;
}

void
FileRecord::DropCachedAttributeList()
{
    delete[] AttributeListData;
    AttributeListData = NULL;
    AttributeListLength = 0;
}

NTSTATUS
FileRecord::SwitchToAttributeList(
    _In_ const AttributeListPlan* Plan,
    _In_opt_ FileRecord* Extension,
    _Out_writes_bytes_(Plan->ListBytes) PUCHAR List,
    _Out_ PBOOLEAN WriteBegan)
{
    LARGE_INTEGER Start = {};
    PAttribute ListAttribute;
    ULONG Removed = 0;
    ULONG Used = 0;
    ULONG Written;
    NTSTATUS Status = STATUS_SUCCESS;

    for (ULONG Index = 0; Index < Plan->Count; Index++)
    {
        const PAttribute Moved = AttributeAt(Data, Plan->Offset[Index] - Removed);

        Removed += Moved->Length;
        Status = RemoveAttributeRecord(Moved);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Status = InsertResidentAttribute(TypeAttributeList, NULL, &ListAttribute);
    if (NT_SUCCESS(Status))
        Status = ListOwnAttributes(List, Plan->ListBytes, &Used);
    if (NT_SUCCESS(Status) && Extension)
        Status = Extension->ListOwnAttributes(List, Plan->ListBytes, &Used);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Used == Plan->ListBytes);

    *WriteBegan = TRUE;
    Written = Used;
    Status = WriteFileData(TypeAttributeList, NULL, List, &Written, &Start);
    if (NT_SUCCESS(Status) && Written != Used)
        Status = STATUS_END_OF_FILE;
    return Status;
}

NTSTATUS
FileRecord::CreateInitialAttributeList(_In_opt_ PAttribute GrowingData)
{
    AttributeListPlan Plan;
    PFileRecord Extension = NULL;
    PUCHAR Original;
    BOOLEAN WriteBegan = FALSE;
    BOOLEAN ExtensionInUse = FALSE;
    NTSTATUS Status;

    if (!DiskVolume || DiskVolume->IsReadOnly || !Data || !Header)
        return STATUS_INVALID_PARAMETER;
    if (Header->BaseFileRecord != 0 || Header->SequenceNumber == 0 || FindAttributeInRecord(TypeAttributeList, NULL, NULL))
        return STATUS_INVALID_PARAMETER;

    Status = PlanAttributeList(GrowingData, &Plan);
    if (!NT_SUCCESS(Status))
        return Status;

    /* The list is built behind the copy of the record. */
    Original = new(PagedPool, TAG_FILE_RECORD) UCHAR[RecordBufferSize + Plan.ListBytes];
    if (!Original)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Original, Data, RecordBufferSize);

    if (Plan.Count != 0)
    {
        Status = DiskVolume->MFT->AllocateExtensionFileRecord(((ULONGLONG)Header->SequenceNumber << 48) | RecordNumber,
                                                              &Extension);
        if (NT_SUCCESS(Status))
            Status = FillExtensionRecord(&Plan, Extension);
    }

    if (NT_SUCCESS(Status))
    {
        Status = SwitchToAttributeList(&Plan, Extension, Original + RecordBufferSize, &WriteBegan);
        DropCachedAttributeList();
        ExtensionInUse = NT_SUCCESS(Status);
        if (!NT_SUCCESS(Status))
        {
            RtlCopyMemory(Data, Original, RecordBufferSize);
            ClearDataRunCache();
            ClearExtentCache();
            if (WriteBegan)
            {
                const NTSTATUS RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(this);

                /* The record on disk may name the extension, so losing a record is better than freeing one in use. */
                if (!NT_SUCCESS(RestoreStatus))
                {
                    ExtensionInUse = TRUE;
                    Status = RestoreStatus;
                }
            }
        }
    }

    if (Extension && !ExtensionInUse)
        (void)DiskVolume->MFT->DeallocateExtensionFileRecord(Extension);
    delete Extension;
    delete[] Original;
    return Status;
}
