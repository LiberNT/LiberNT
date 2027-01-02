/*
 * PROJECT:     ReactOS NTFS library
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Mutate the NTFS $I30 directory index
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

#define NTFS_INDEX_HEADER_LARGE 1

/*
 * Multi-record updates below are sequenced so every intermediate on-disk
 * state keeps the tree readable: new index buffers become reachable only
 * after their content and bitmap bits are durable, and the root switch is
 * always the final single-record commit. Crash atomicity across the whole
 * sequence still requires the future LFS transaction work.
 */

static BOOLEAN
IsIndexEntryValid(
    _In_ PIndexEntry Entry,
    _In_ ULONG Remaining,
    _In_ BOOLEAN ViewIndex)
{
    ULONG HeaderSize = FIELD_OFFSET(IndexEntry, IndexStream);
    ULONG PayloadEnd;

    if (!ViewIndex)
        return NtfsIsDirectoryIndexEntryValid(Entry, Remaining);

    if (Remaining < HeaderSize ||
        Entry->EntryLength < HeaderSize ||
        (Entry->EntryLength & 7) != 0 ||
        Entry->EntryLength > Remaining ||
        (Entry->Flags & ~(INDEX_ENTRY_NODE | INDEX_ENTRY_END)) != 0)
    {
        return FALSE;
    }

    PayloadEnd = Entry->EntryLength;
    if (Entry->Flags & INDEX_ENTRY_NODE)
    {
        if (PayloadEnd < HeaderSize + sizeof(ULONGLONG))
            return FALSE;
        PayloadEnd -= sizeof(ULONGLONG);
    }
    if (Entry->StreamLength > PayloadEnd - HeaderSize)
        return FALSE;
    if (Entry->Flags & INDEX_ENTRY_END)
        return Entry->StreamLength == 0;

    if (Entry->Data.ViewIndex.DataLength == 0)
        return TRUE;
    return Entry->Data.ViewIndex.DataOffset >=
               HeaderSize + Entry->StreamLength &&
           Entry->Data.ViewIndex.DataOffset <= PayloadEnd &&
           Entry->Data.ViewIndex.DataLength <=
               PayloadEnd - Entry->Data.ViewIndex.DataOffset;
}

static ULONG
ReadIndexKeyUlong(
    _In_reads_bytes_(sizeof(ULONG)) const UCHAR* Value)
{
    return (ULONG)Value[0] |
           ((ULONG)Value[1] << 8) |
           ((ULONG)Value[2] << 16) |
           ((ULONG)Value[3] << 24);
}

static LONG
CompareIndexUlongs(
    _In_ ULONG Left,
    _In_ ULONG Right)
{
    return Left < Right ? -1 : (Left > Right ? 1 : 0);
}

static NTSTATUS
CompareIndexKey(
    _In_ PVolume DiskVolume,
    _In_ const IndexSearchKey* Key,
    _In_ PIndexEntry Entry,
    _Out_ LONG* Comparison)
{
    PFileNameEx IndexedName;
    UNICODE_STRING IndexedString;

    switch (Key->CollationRule)
    {
    case ATTRDEF_COLLATION_FILENAME:
        IndexedName =
            reinterpret_cast<PFileNameEx>(
                Entry->IndexStream);
        IndexedString =
            NtfsMakeCountedUnicodeString(
                IndexedName->Name,
                IndexedName->NameLength *
                    sizeof(WCHAR));
        return DiskVolume->CollateFileNames(
            Key->Name,
            &IndexedString,
            Key->CaseSensitive,
            Comparison);

    case ATTRDEF_COLLATION_ULONG:
        if (Key->ValueLength != sizeof(ULONG) ||
            Entry->StreamLength != sizeof(ULONG))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        *Comparison = CompareIndexUlongs(
            ReadIndexKeyUlong(Key->Value),
            ReadIndexKeyUlong(Entry->IndexStream));
        return STATUS_SUCCESS;

    case ATTRDEF_COLLATION_SEC_HASH:
        if (Key->ValueLength != 2 * sizeof(ULONG) ||
            Entry->StreamLength != 2 * sizeof(ULONG))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        *Comparison = CompareIndexUlongs(
            ReadIndexKeyUlong(Key->Value),
            ReadIndexKeyUlong(Entry->IndexStream));
        if (*Comparison == 0)
        {
            *Comparison = CompareIndexUlongs(
                ReadIndexKeyUlong(Key->Value + sizeof(ULONG)),
                ReadIndexKeyUlong(Entry->IndexStream + sizeof(ULONG)));
        }
        return STATUS_SUCCESS;

    case ATTRDEF_COLLATION_ULONG_MULTI:
        if (Key->ValueLength == 0 ||
            Key->ValueLength % sizeof(ULONG) != 0 ||
            Entry->StreamLength != Key->ValueLength)
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        *Comparison = 0;
        for (ULONG Offset = 0;
             Offset < Key->ValueLength && *Comparison == 0;
             Offset += sizeof(ULONG))
        {
            *Comparison = CompareIndexUlongs(
                ReadIndexKeyUlong(Key->Value + Offset),
                ReadIndexKeyUlong(Entry->IndexStream + Offset));
        }
        return STATUS_SUCCESS;

    default:
        return STATUS_NOT_IMPLEMENTED;
    }
}

/*
 * Locates where Name belongs in one index node. Insertion callers leave
 * FoundExact NULL and receive STATUS_OBJECT_NAME_COLLISION for an exact
 * match; removal callers receive the matched entry's offset instead.
 */
NTSTATUS
NtfsFindIndexInsertionPoint(
    _In_ PVolume DiskVolume,
    _In_ PIndexNodeHeader Header,
    _In_ ULONG HeaderBytes,
    _In_ const IndexSearchKey* Key,
    _Out_ PULONG InsertionOffset,
    _Out_ PULONGLONG ChildVcn,
    _Out_ PBOOLEAN Descend,
    _Out_opt_ PBOOLEAN FoundExact,
    _In_opt_ PNtfsIndexEntryTable Table)
{
    PIndexEntry Entry;
    ULONG_PTR End;
    LONG Comparison;
    BOOLEAN Large;
    BOOLEAN FoundEnd = FALSE;
    NTSTATUS Status;

    if (!DiskVolume || !Header || !Key ||
        !InsertionOffset || !ChildVcn ||
        !Descend)
    {
        return STATUS_INVALID_PARAMETER;
    }
    *InsertionOffset = 0;
    *ChildVcn = 0;
    *Descend = FALSE;
    if (FoundExact)
        *FoundExact = FALSE;

    if (HeaderBytes < sizeof(*Header) ||
        Header->IndexOffset < sizeof(*Header) ||
        (Header->IndexOffset & 7) != 0 ||
        Header->IndexOffset >
            Header->TotalIndexSize ||
        Header->TotalIndexSize >
            Header->AllocatedSize ||
        Header->AllocatedSize >
            HeaderBytes ||
        (Header->Flags &
         ~NTFS_INDEX_HEADER_LARGE) != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Large =
        !!(Header->Flags &
           NTFS_INDEX_HEADER_LARGE);

    Entry =
        reinterpret_cast<PIndexEntry>(
            reinterpret_cast<PUCHAR>(Header) +
            Header->IndexOffset);
    End =
        reinterpret_cast<ULONG_PTR>(Header) +
        Header->TotalIndexSize;

    /*
     * Entries are sorted: a node that is sound from end to end is searched by halving. Anything
     * else is walked in order below, which stops and judges exactly where it always did.
     */
    {
        ULONG LocalOffsets[NTFS_INDEX_SEARCH_ENTRIES];
        PULONG Offsets = Table ? Table->Offsets : LocalOffsets;
        ULONG Count = 0;
        ULONG EndOffset = 0;
        BOOLEAN Sorted = Table && Table->Valid;

        if (Sorted)
        {
            /* A cached node does not change: what its first search checked still holds. */
            Count = Table->Count;
            EndOffset = Table->EndOffset;
            ASSERT(Count <= NTFS_INDEX_SEARCH_ENTRIES && EndOffset < Header->TotalIndexSize);
        }
        else
        {
            PIndexEntry Walk = Entry;

            while (reinterpret_cast<ULONG_PTR>(Walk) < End)
            {
                if (!IsIndexEntryValid(Walk,
                                       (ULONG)(End - reinterpret_cast<ULONG_PTR>(Walk)),
                                       Key->CollationRule != ATTRDEF_COLLATION_FILENAME) ||
                    !!(Walk->Flags & INDEX_ENTRY_NODE) != Large)
                {
                    break;
                }
                if (Walk->Flags & INDEX_ENTRY_END)
                {
                    Sorted = reinterpret_cast<ULONG_PTR>(Walk) + Walk->EntryLength == End;
                    EndOffset = (ULONG)(reinterpret_cast<PUCHAR>(Walk) - reinterpret_cast<PUCHAR>(Header));
                    break;
                }
                if (Count == NTFS_INDEX_SEARCH_ENTRIES)
                    break;
                Offsets[Count++] = (ULONG)(reinterpret_cast<PUCHAR>(Walk) - reinterpret_cast<PUCHAR>(Header));
                Walk = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Walk) + Walk->EntryLength);
            }
            if (Table)
            {
                Table->Count = Count;
                Table->EndOffset = EndOffset;
                Table->Valid = Sorted;
            }
        }
        if (Sorted)
        {
            ULONG Low = 0;
            ULONG High = Count;
            PIndexEntry Next;

            while (Low < High)
            {
                ULONG Middle = Low + (High - Low) / 2;

                Status = CompareIndexKey(DiskVolume,
                                         Key,
                                         reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) +
                                                                       Offsets[Middle]),
                                         &Comparison);
                if (!NT_SUCCESS(Status))
                    return Status;
                if (Comparison == 0)
                {
                    if (!FoundExact)
                        return STATUS_OBJECT_NAME_COLLISION;
                    *FoundExact = TRUE;
                    *InsertionOffset = Offsets[Middle];
                    return STATUS_SUCCESS;
                }
                if (Comparison < 0)
                    High = Middle;
                else
                    Low = Middle + 1;
            }
            Next = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) +
                                                 (Low < Count ? Offsets[Low] : EndOffset));
            if (Large)
            {
                *ChildVcn = *GetSubnodeVCN(Next);
                *Descend = TRUE;
            }
            else
            {
                *InsertionOffset = Low < Count ? Offsets[Low] : EndOffset;
            }
            return STATUS_SUCCESS;
        }
    }

    while (reinterpret_cast<ULONG_PTR>(Entry) <
           End)
    {
        BOOLEAN HasChild;

        if (!IsIndexEntryValid(
                Entry,
                (ULONG)(End -
                    reinterpret_cast<ULONG_PTR>(
                        Entry)),
                Key->CollationRule !=
                    ATTRDEF_COLLATION_FILENAME))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        HasChild =
            !!(Entry->Flags & INDEX_ENTRY_NODE);
        if (HasChild != Large)
            return STATUS_FILE_CORRUPT_ERROR;

        if (Entry->Flags & INDEX_ENTRY_END)
        {
            if (reinterpret_cast<ULONG_PTR>(Entry) +
                    Entry->EntryLength != End)
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
            FoundEnd = TRUE;
            if (HasChild)
            {
                *ChildVcn =
                    *GetSubnodeVCN(Entry);
                *Descend = TRUE;
            }
            else
            {
                *InsertionOffset =
                    (ULONG)(
                        reinterpret_cast<PUCHAR>(
                            Entry) -
                        reinterpret_cast<PUCHAR>(
                            Header));
            }
            break;
        }

        Status = CompareIndexKey(
            DiskVolume,
            Key,
            Entry,
            &Comparison);
        if (!NT_SUCCESS(Status))
            return Status;
        if (Comparison == 0)
        {
            if (!FoundExact)
                return STATUS_OBJECT_NAME_COLLISION;
            *FoundExact = TRUE;
            *InsertionOffset =
                (ULONG)(
                    reinterpret_cast<PUCHAR>(
                        Entry) -
                    reinterpret_cast<PUCHAR>(
                        Header));
            return STATUS_SUCCESS;
        }
        if (Comparison < 0)
        {
            if (HasChild)
            {
                *ChildVcn =
                    *GetSubnodeVCN(Entry);
                *Descend = TRUE;
            }
            else
            {
                *InsertionOffset =
                    (ULONG)(
                        reinterpret_cast<PUCHAR>(
                            Entry) -
                        reinterpret_cast<PUCHAR>(
                            Header));
            }
            return STATUS_SUCCESS;
        }

        Entry =
            reinterpret_cast<PIndexEntry>(
                reinterpret_cast<PUCHAR>(Entry) +
                Entry->EntryLength);
    }

    return FoundEnd
        ? STATUS_SUCCESS
        : STATUS_FILE_CORRUPT_ERROR;
}

static NTSTATUS
FindChildLinkOffset(
    _In_ PIndexNodeHeader Header,
    _In_ ULONGLONG ChildVcn,
    _Out_ PULONG LinkOffset,
    _In_ BOOLEAN ViewIndex)
{
    PIndexEntry Entry;
    ULONG_PTR End;

    *LinkOffset = 0;
    if ((Header->Flags &
         NTFS_INDEX_HEADER_LARGE) == 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Entry =
        reinterpret_cast<PIndexEntry>(
            reinterpret_cast<PUCHAR>(Header) +
            Header->IndexOffset);
    End =
        reinterpret_cast<ULONG_PTR>(Header) +
        Header->TotalIndexSize;
    while (reinterpret_cast<ULONG_PTR>(Entry) <
           End)
    {
        if (!IsIndexEntryValid(
                Entry,
                (ULONG)(End -
                    reinterpret_cast<ULONG_PTR>(
                        Entry)),
                ViewIndex) ||
            !(Entry->Flags & INDEX_ENTRY_NODE))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        if (*GetSubnodeVCN(Entry) == ChildVcn)
        {
            *LinkOffset =
                (ULONG)(
                    reinterpret_cast<PUCHAR>(
                        Entry) -
                    reinterpret_cast<PUCHAR>(
                        Header));
            return STATUS_SUCCESS;
        }
        if (Entry->Flags & INDEX_ENTRY_END)
            break;
        Entry =
            reinterpret_cast<PIndexEntry>(
                reinterpret_cast<PUCHAR>(Entry) +
                Entry->EntryLength);
    }

    return STATUS_FILE_CORRUPT_ERROR;
}

static NTSTATUS
BuildIndexEntry(
    _In_ ULONGLONG FileReference,
    _In_ PFileNameEx FileName,
    _Outptr_result_bytebuffer_(*EntryLength)
        PIndexEntry* NewEntry,
    _Out_ PULONG EntryLength)
{
    ULONG FileNameLength;
    ULONG Length;

    if (!FileName || !NewEntry ||
        !EntryLength ||
        FileName->NameLength == 0 ||
        FileName->NameType >
            NAME_TYPE_WIN32_AND_DOS ||
        GetSequenceFromFileRef(
            FileReference) == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    *NewEntry = NULL;
    *EntryLength = 0;

    FileNameLength =
        FIELD_OFFSET(FileNameEx, Name) +
        FileName->NameLength * sizeof(WCHAR);
    if (FileNameLength > MAXUSHORT ||
        FileNameLength >
            MAXULONG -
            FIELD_OFFSET(IndexEntry,
                         IndexStream))
    {
        return STATUS_NAME_TOO_LONG;
    }
    Length = ALIGN_UP_BY(
        FIELD_OFFSET(IndexEntry,
                     IndexStream) +
            FileNameLength,
        sizeof(ULONGLONG));
    if (Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;

    *NewEntry =
        reinterpret_cast<PIndexEntry>(
            NtfsAllocatePoolWithTag(
                PagedPool,
                Length,
                TAG_BTREE));
    if (!*NewEntry)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(*NewEntry,
                  Length);
    (*NewEntry)->Data.Directory.IndexedFile =
        FileReference;
    (*NewEntry)->EntryLength =
        (USHORT)Length;
    (*NewEntry)->StreamLength =
        (USHORT)FileNameLength;
    RtlCopyMemory((*NewEntry)->IndexStream,
                  FileName,
                  FileNameLength);
    *EntryLength = Length;
    return STATUS_SUCCESS;
}

/*
 * Copies one node's complete entry list (terminating END entry included)
 * while splicing PendingEntry in front of the entry at InsertionOffset.
 * With Retarget set, the displaced entry additionally receives a new
 * child VCN; this is how a split publishes its right node in the parent.
 */
static NTSTATUS
ComposeEntryList(
    _In_ PIndexNodeHeader Header,
    _In_ ULONG InsertionOffset,
    _In_ PIndexEntry PendingEntry,
    _In_ ULONG PendingLength,
    _In_ BOOLEAN Retarget,
    _In_ ULONGLONG RetargetVcn,
    _Out_writes_bytes_(*ListBytes) PUCHAR List,
    _Out_ PULONG ListBytes)
{
    PIndexEntry Displaced;
    ULONG ListStart = Header->IndexOffset;
    ULONG ListEnd = Header->TotalIndexSize;
    ULONG Prefix;

    if (InsertionOffset < ListStart ||
        InsertionOffset >= ListEnd)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Prefix = InsertionOffset - ListStart;

    RtlCopyMemory(
        List,
        reinterpret_cast<PUCHAR>(Header) +
            ListStart,
        Prefix);
    RtlCopyMemory(List + Prefix,
                  PendingEntry,
                  PendingLength);
    RtlCopyMemory(
        List + Prefix + PendingLength,
        reinterpret_cast<PUCHAR>(Header) +
            InsertionOffset,
        ListEnd - InsertionOffset);
    *ListBytes =
        ListEnd - ListStart + PendingLength;

    if (Retarget)
    {
        Displaced =
            reinterpret_cast<PIndexEntry>(
                List + Prefix + PendingLength);
        if (!(Displaced->Flags &
              INDEX_ENTRY_NODE))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        *GetSubnodeVCN(Displaced) = RetargetVcn;
    }
    return STATUS_SUCCESS;
}

/*
 * Selects the promoted median of an entry list that no longer fits its
 * node: the first entry carrying at least half of the accumulated entry
 * bytes. Both resulting halves may be empty of ordinary entries; the
 * terminating END entry always stays with the right half.
 */
static NTSTATUS
SplitEntryList(
    _In_reads_bytes_(ListBytes) PUCHAR List,
    _In_ ULONG ListBytes,
    _Out_ PULONG LeftBytes,
    _Out_ PULONG MedianOffset,
    _Out_ PULONG MedianLength,
    _In_ BOOLEAN ViewIndex)
{
    PIndexEntry Entry;
    ULONG Offset = 0;
    ULONG PayloadBytes = 0;
    ULONG Accumulated = 0;

    *LeftBytes = 0;
    *MedianOffset = 0;
    *MedianLength = 0;

    while (Offset < ListBytes)
    {
        Entry =
            reinterpret_cast<PIndexEntry>(
                List + Offset);
        if (!IsIndexEntryValid(
                Entry,
                ListBytes - Offset,
                ViewIndex))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        if (Entry->Flags & INDEX_ENTRY_END)
        {
            if (Offset + Entry->EntryLength !=
                ListBytes)
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
            break;
        }
        PayloadBytes += Entry->EntryLength;
        Offset += Entry->EntryLength;
    }
    if (Offset >= ListBytes ||
        PayloadBytes == 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Offset = 0;
    for (;;)
    {
        Entry =
            reinterpret_cast<PIndexEntry>(
                List + Offset);
        if (Entry->Flags & INDEX_ENTRY_END)
            return STATUS_FILE_CORRUPT_ERROR;
        Accumulated += Entry->EntryLength;
        if (Accumulated * 2 >= PayloadBytes)
        {
            *LeftBytes = Offset;
            *MedianOffset = Offset;
            *MedianLength = Entry->EntryLength;
            return STATUS_SUCCESS;
        }
        Offset += Entry->EntryLength;
    }
}

/*
 * Builds a complete INDX record image around one entry list. The list
 * either already carries its END entry, or a fresh END is appended for
 * the left half of a split, pointing at the median's former subtree.
 */
static NTSTATUS
BuildIndexBufferImage(
    _Out_writes_bytes_(RecordSize) PUCHAR Image,
    _In_ ULONG RecordSize,
    _In_ ULONG BytesPerSector,
    _In_ ULONGLONG Vcn,
    _In_ BOOLEAN Internal,
    _In_reads_bytes_(EntriesBytes)
        const UCHAR* Entries,
    _In_ ULONG EntriesBytes,
    _In_ BOOLEAN BuildEnd,
    _In_ ULONGLONG EndChildVcn)
{
    PIndexBuffer Buffer =
        reinterpret_cast<PIndexBuffer>(Image);
    PIndexEntry EndEntry;
    PUSHORT UpdateSequence;
    ULONG UpdateSequenceCount;
    ULONG EntriesOffset;
    ULONG EndLength;
    ULONG Total;

    if (RecordSize < BytesPerSector ||
        RecordSize % BytesPerSector != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    UpdateSequenceCount =
        RecordSize / BytesPerSector + 1;

    RtlZeroMemory(Image, RecordSize);
    RtlCopyMemory(Buffer->RecordHeader.TypeID,
                  "INDX",
                  4);
    Buffer->RecordHeader.UpdateSequenceOffset =
        (USHORT)(
            FIELD_OFFSET(IndexBuffer,
                         IndexHeader) +
            sizeof(IndexNodeHeader));
    Buffer->RecordHeader.SizeOfUpdateSequence =
        (USHORT)UpdateSequenceCount;
    Buffer->VCN = Vcn;
    UpdateSequence =
        reinterpret_cast<PUSHORT>(
            Image +
            Buffer->
                RecordHeader.
                    UpdateSequenceOffset);
    UpdateSequence[0] = 1;

    EntriesOffset = ALIGN_UP_BY(
        sizeof(IndexNodeHeader) +
            UpdateSequenceCount *
                sizeof(USHORT),
        sizeof(ULONGLONG));
    EndLength = BuildEnd
        ? FIELD_OFFSET(IndexEntry,
                       IndexStream) +
            (Internal
                ? sizeof(ULONGLONG)
                : 0)
        : 0;
    Total = EntriesOffset + EntriesBytes +
        EndLength;
    if (RecordSize <
            FIELD_OFFSET(IndexBuffer,
                         IndexHeader) ||
        Total >
            RecordSize -
            FIELD_OFFSET(IndexBuffer,
                         IndexHeader))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Buffer->IndexHeader.IndexOffset =
        EntriesOffset;
    Buffer->IndexHeader.TotalIndexSize = Total;
    Buffer->IndexHeader.AllocatedSize =
        RecordSize -
        FIELD_OFFSET(IndexBuffer, IndexHeader);
    Buffer->IndexHeader.Flags =
        Internal ? NTFS_INDEX_HEADER_LARGE : 0;

    RtlCopyMemory(
        reinterpret_cast<PUCHAR>(
            &Buffer->IndexHeader) +
            EntriesOffset,
        Entries,
        EntriesBytes);
    if (BuildEnd)
    {
        EndEntry =
            reinterpret_cast<PIndexEntry>(
                reinterpret_cast<PUCHAR>(
                    &Buffer->IndexHeader) +
                EntriesOffset + EntriesBytes);
        EndEntry->EntryLength =
            (USHORT)EndLength;
        EndEntry->Flags = INDEX_ENTRY_END |
            (Internal ? INDEX_ENTRY_NODE : 0);
        if (Internal)
        {
            *GetSubnodeVCN(EndEntry) =
                EndChildVcn;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
WriteIndexNode(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONGLONG Vcn,
    _In_ ULONGLONG AllocationUnit,
    _In_ ULONG RecordSize,
    _Inout_updates_bytes_(RecordSize)
        PUCHAR Image)
{
    PNTFSRecordHeader Record = reinterpret_cast<PNTFSRecordHeader>(Image);
    ULONGLONG Name = NtfsLookupIndexName(IndexName);
    PNtfsLookupSlot Slot = NULL;
    LARGE_INTEGER WriteOffset;
    ULONGLONG AllocationOffset;
    ULONG WriteLength = RecordSize;
    NTSTATUS Status;

    if (Vcn > ~(ULONGLONG)0 / AllocationUnit)
        return STATUS_FILE_CORRUPT_ERROR;
    AllocationOffset = Vcn * AllocationUnit;
    if (AllocationOffset >
        0x7fffffffffffffffULL - RecordSize)
    {
        return STATUS_FILE_TOO_LARGE;
    }

    if (Name)
        Slot = DiskVolume->BeginLookupStore(MakeFileReference(DirectoryFile), Name, Vcn, RecordSize);
    if (Slot)
        RtlCopyMemory(Slot->Buffer, Image, RecordSize);
    Status = NtfsCommitFixup(
        Record,
        RecordSize,
        DiskVolume->BytesPerSector);
    if (NT_SUCCESS(Status))
    {
        WriteOffset.QuadPart =
            (LONGLONG)AllocationOffset;
        Status = DirectoryFile->WriteFileData(
            TypeIndexAllocation,
            const_cast<PWSTR>(IndexName),
            Image,
            &WriteLength,
            &WriteOffset);
        if (NT_SUCCESS(Status) &&
            WriteLength != RecordSize)
        {
            Status = STATUS_END_OF_FILE;
        }
    }
    if (Slot)
    {
        /* The copy is the node as used in memory: of the commit it lacks only the new update sequence array. */
        if (NT_SUCCESS(Status))
        {
            ULONG UsaBytes = Record->SizeOfUpdateSequence * sizeof(USHORT);

            ASSERT(Record->UpdateSequenceOffset + UsaBytes <= RecordSize);
            RtlCopyMemory(Slot->Buffer + Record->UpdateSequenceOffset, Image + Record->UpdateSequenceOffset, UsaBytes);
        }
        DiskVolume->EndLookupStore(Slot, NT_SUCCESS(Status));
    }
    return Status;
}

static NTSTATUS
SetIndexRecordBitmapBit(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_ ULONGLONG Vcn,
    _In_ BOOLEAN Value)
{
    ULONGLONG RecordOrdinal;
    PAttribute BitmapAttribute;
    LARGE_INTEGER WriteOffset;
    ULONGLONG BitmapLength;
    ULONGLONG ByteOffset;
    ULONG BytesRemaining;
    ULONG WriteLength;
    UCHAR GrowthChunk[8] = {};
    UCHAR BitmapByte;
    UCHAR BitmapMask;
    NTSTATUS Status;

    if (!RecordSize || Vcn > ~(ULONGLONG)0 / AllocationUnit)
        return STATUS_FILE_CORRUPT_ERROR;
    RecordOrdinal = Vcn * AllocationUnit / RecordSize;
    ByteOffset = RecordOrdinal >> 3;
    BitmapMask =
        (UCHAR)(1u << (RecordOrdinal & 7));

    BitmapAttribute =
        DirectoryFile->GetAttribute(
            TypeBitmap,
            const_cast<PWSTR>(IndexName));
    if (!BitmapAttribute)
        return STATUS_FILE_CORRUPT_ERROR;
    BitmapLength =
        GetAttributeDataSize(BitmapAttribute);

    if (ByteOffset >= BitmapLength)
    {
        if (!Value)
            return STATUS_SUCCESS;
        if (ByteOffset - BitmapLength >=
            sizeof(GrowthChunk))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        WriteLength = sizeof(GrowthChunk);
        WriteOffset.QuadPart =
            (LONGLONG)BitmapLength;
        Status = DirectoryFile->WriteFileData(
            TypeBitmap,
            const_cast<PWSTR>(IndexName),
            GrowthChunk,
            &WriteLength,
            &WriteOffset);
        if (!NT_SUCCESS(Status))
            return Status;
        if (WriteLength != sizeof(GrowthChunk))
            return STATUS_END_OF_FILE;
        BitmapAttribute =
            DirectoryFile->GetAttribute(
                TypeBitmap,
                const_cast<PWSTR>(IndexName));
        if (!BitmapAttribute)
            return STATUS_FILE_CORRUPT_ERROR;
    }

    BytesRemaining = 1;
    Status = DirectoryFile->CopyData(
        BitmapAttribute,
        &BitmapByte,
        &BytesRemaining,
        ByteOffset);
    if (!NT_SUCCESS(Status))
        return Status;
    if (BytesRemaining != 0)
        return STATUS_END_OF_FILE;

    if (Value)
    {
        if (BitmapByte & BitmapMask)
            return STATUS_FILE_CORRUPT_ERROR;
        BitmapByte |= BitmapMask;
    }
    else
    {
        BitmapByte &= (UCHAR)~BitmapMask;
        DiskVolume->InvalidateLookupNode(MakeFileReference(DirectoryFile), NtfsLookupIndexName(IndexName), Vcn);
    }

    WriteLength = 1;
    WriteOffset.QuadPart = (LONGLONG)ByteOffset;
    Status = DirectoryFile->WriteFileData(
        TypeBitmap,
        const_cast<PWSTR>(IndexName),
        &BitmapByte,
        &WriteLength,
        &WriteOffset);
    if (NT_SUCCESS(Status) && WriteLength != 1)
        Status = STATUS_END_OF_FILE;
    return Status;
}

/*
 * Chooses the target position for a new index record: the first free
 * bitmap slot inside the current allocation, or the append position at
 * its end. Nothing is made durable here; the record becomes owned once
 * its image is written and its bitmap bit is set.
 */
static NTSTATUS
SelectIndexRecordSlot(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _Out_ PULONGLONG Vcn,
    _Out_ PULONGLONG RecordOrdinal)
{
    PAttribute IndexAllocationAttribute;
    PAttribute BitmapAttribute;
    UCHAR Chunk[64];
    ULONGLONG AllocationLength;
    ULONGLONG BitmapLength;
    ULONGLONG RecordCount;
    ULONGLONG Ordinal = 0;
    ULONGLONG ByteOffset = 0;
    NTSTATUS Status;

    *Vcn = 0;
    *RecordOrdinal = 0;

    IndexAllocationAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexAllocation,
            const_cast<PWSTR>(IndexName));
    BitmapAttribute =
        DirectoryFile->GetAttribute(
            TypeBitmap,
            const_cast<PWSTR>(IndexName));
    if (!IndexAllocationAttribute ||
        !IndexAllocationAttribute->
            IsNonResident ||
        !BitmapAttribute)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    AllocationLength =
        GetAttributeDataSize(
            IndexAllocationAttribute);
    BitmapLength =
        GetAttributeDataSize(BitmapAttribute);
    if (AllocationLength % RecordSize != 0)
        return STATUS_FILE_CORRUPT_ERROR;
    RecordCount =
        AllocationLength / RecordSize;

    while (Ordinal < RecordCount &&
           ByteOffset < BitmapLength)
    {
        ULONG BytesRemaining =
            (ULONG)(
                BitmapLength - ByteOffset <
                    sizeof(Chunk)
                ? BitmapLength - ByteOffset
                : sizeof(Chunk));
        ULONG Read = BytesRemaining;

        Status = DirectoryFile->CopyData(
            BitmapAttribute,
            Chunk,
            &BytesRemaining,
            ByteOffset);
        if (!NT_SUCCESS(Status))
            return Status;
        if (BytesRemaining != 0)
            return STATUS_END_OF_FILE;

        for (ULONG Index = 0;
             Index < Read &&
                Ordinal < RecordCount;
             Index++)
        {
            for (ULONG Bit = 0;
                 Bit < 8 &&
                    Ordinal < RecordCount;
                 Bit++, Ordinal++)
            {
                if (!(Chunk[Index] &
                      (1u << Bit)))
                {
                    *RecordOrdinal = Ordinal;
                    *Vcn = Ordinal *
                        (RecordSize /
                         AllocationUnit);
                    return STATUS_SUCCESS;
                }
            }
        }
        ByteOffset += Read;
    }

    *RecordOrdinal = RecordCount;
    *Vcn = RecordCount *
        (RecordSize / AllocationUnit);
    return STATUS_SUCCESS;
}

/*
 * Replaces the complete $INDEX_ROOT value with backup/restore so a
 * failed record commit leaves the previous root intact.
 */
NTSTATUS
Directory::ReplaceIndexRootValue(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_reads_bytes_(ValueLength) PUCHAR Value,
    _In_ ULONG ValueLength)
{
    PAttribute IndexRootAttribute;
    PFileRecord IndexRootOwner;
    PUCHAR RecordBackup;
    NTSTATUS Status;

    IndexRootAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexRoot,
            const_cast<PWSTR>(IndexName));
    if (!IndexRootAttribute ||
        IndexRootAttribute->IsNonResident)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    IndexRootOwner =
        DirectoryFile->GetAttributeOwner(
            IndexRootAttribute);
    if (!IndexRootOwner)
        return STATUS_FILE_CORRUPT_ERROR;

    RecordBackup =
        new(PagedPool, TAG_FILE_RECORD)
            UCHAR[IndexRootOwner->
                RecordBufferSize];
    if (!RecordBackup)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(RecordBackup,
                  IndexRootOwner->Data,
                  IndexRootOwner->
                      RecordBufferSize);

    Status = IndexRootOwner->
        ReplaceResidentData(
            IndexRootAttribute,
            Value,
            ValueLength);
    if (NT_SUCCESS(Status))
    {
        Status = DiskVolume->MFT->
            WriteFileRecordToMFT(
                IndexRootOwner);
    }
    if (!NT_SUCCESS(Status))
    {
        RtlCopyMemory(
            IndexRootOwner->Data,
            RecordBackup,
            IndexRootOwner->RecordBufferSize);
        IndexRootOwner->Header =
            reinterpret_cast<PFileRecordHeader>(
                IndexRootOwner->Data);
        IndexRootOwner->ClearDataRunCache();
    }
    delete[] RecordBackup;
    return Status;
}

static NTSTATUS
BuildRootValueFromList(
    _In_ const IndexRootEx* OldRoot,
    _In_reads_bytes_(ListBytes)
        const UCHAR* List,
    _In_ ULONG ListBytes,
    _In_ BOOLEAN Large,
    _Outptr_result_bytebuffer_(*ValueLength)
        PUCHAR* Value,
    _Out_ PULONG ValueLength)
{
    const ULONG RootPrefix =
        FIELD_OFFSET(IndexRootEx, Header);
    PIndexRootEx NewRoot;
    ULONG Total;

    *Value = NULL;
    *ValueLength = 0;
    if (ListBytes >
        MAXULONG - RootPrefix -
            sizeof(IndexNodeHeader))
    {
        return STATUS_FILE_TOO_LARGE;
    }
    Total = RootPrefix +
        sizeof(IndexNodeHeader) + ListBytes;

    *Value =
        new(PagedPool, TAG_BTREE) UCHAR[Total];
    if (!*Value)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(*Value, Total);
    NewRoot =
        reinterpret_cast<PIndexRootEx>(*Value);
    RtlCopyMemory(NewRoot,
                  OldRoot,
                  RootPrefix);
    NewRoot->Header.IndexOffset =
        sizeof(IndexNodeHeader);
    NewRoot->Header.TotalIndexSize =
        sizeof(IndexNodeHeader) + ListBytes;
    NewRoot->Header.AllocatedSize =
        NewRoot->Header.TotalIndexSize;
    NewRoot->Header.Flags =
        Large ? NTFS_INDEX_HEADER_LARGE : 0;
    RtlCopyMemory(
        reinterpret_cast<PUCHAR>(
            &NewRoot->Header) +
            sizeof(IndexNodeHeader),
        List,
        ListBytes);
    *ValueLength = Total;
    return STATUS_SUCCESS;
}

/*
 * Moves one complete root entry list into an index buffer and leaves the
 * root as a single END entry pointing at it. This serves both the first
 * promotion of a resident-only directory and later root overflows of an
 * already-large index. The buffer content becomes durable before the
 * root switch commits the new shape.
 */
/* The root shrinks only after both new attributes are listed. */
NTSTATUS
Directory::PlaceIndexAllocationInExtension(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ PUCHAR Image,
    _In_ ULONG RecordSize,
    _In_reads_bytes_(RootValueLength) PUCHAR RootValue,
    _In_ ULONG RootValueLength)
{
    const AttributeType Published[] = { TypeIndexAllocation, TypeBitmap };
    UCHAR InitialBitmap[8] = { 1 };
    PFileRecord Extension = NULL;
    PFileRecord RootOwner;
    PAttribute IndexRootAttribute;
    PAttribute NewAttribute = NULL;
    PDataRun IndexRuns = NULL;
    PUCHAR OldList;
    ULONG OldListLength;
    PUCHAR RootBackup = NULL;
    BOOLEAN Referenced = FALSE;
    NTSTATUS RestoreStatus = STATUS_SUCCESS;
    NTSTATUS Status;

    ASSERT(DirectoryFile->FindAttributeInRecord(TypeAttributeList, NULL, NULL));
    Status = DirectoryFile->LoadAttributeList();
    if (!NT_SUCCESS(Status))
        return Status;
    OldListLength = DirectoryFile->AttributeListLength;
    if (!OldListLength || !DirectoryFile->AttributeListData)
        return STATUS_FILE_CORRUPT_ERROR;
    OldList = new(PagedPool, TAG_FILE_RECORD) UCHAR[OldListLength];
    if (!OldList)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(OldList, DirectoryFile->AttributeListData, OldListLength);

    Status = DiskVolume->MFT->AllocateExtensionFileRecord(
        MakeFileReference(DirectoryFile),
        &Extension);
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = Extension->SetAutomaticTimestampMask(0);
    if (NT_SUCCESS(Status))
    {
        Status = Extension->InsertResidentAttribute(
            TypeBitmap,
            const_cast<PWSTR>(IndexName),
            &NewAttribute);
    }
    if (NT_SUCCESS(Status))
    {
        Status = Extension->ReplaceResidentData(
            NewAttribute,
            InitialBitmap,
            sizeof(InitialBitmap));
    }
    if (NT_SUCCESS(Status))
    {
        Status = Extension->InsertResidentAttribute(
            TypeIndexAllocation,
            const_cast<PWSTR>(IndexName),
            &NewAttribute);
    }
    if (NT_SUCCESS(Status))
    {
        Status = Extension->PromoteResidentData(
            NewAttribute,
            Image,
            RecordSize,
            0,
            RecordSize,
            RecordSize,
            NULL,
            NULL,
            &IndexRuns);
    }
    if (NT_SUCCESS(Status))
        Status = DiskVolume->MFT->WriteFileRecordToMFT(Extension);
    for (ULONG Index = 0;
         NT_SUCCESS(Status) && Index < RTL_NUMBER_OF(Published);
         Index++)
    {
        PAttribute Listed = Extension->FindAttributeInRecord(
            Published[Index],
            const_cast<PWSTR>(IndexName),
            NULL);
        BOOLEAN OwnerReferenced = FALSE;

        Status = Listed
            ? DirectoryFile->InsertAttributeListEntry(
                  Listed,
                  Extension,
                  0,
                  FALSE,
                  &OwnerReferenced)
            : STATUS_FILE_CORRUPT_ERROR;
        Referenced = Referenced || OwnerReferenced;
    }
    if (!NT_SUCCESS(Status))
        goto Rollback;

    ASSERT(Referenced && IndexRuns != NULL);
    IndexRootAttribute = DirectoryFile->GetAttribute(
        TypeIndexRoot,
        const_cast<PWSTR>(IndexName));
    RootOwner = IndexRootAttribute
        ? DirectoryFile->GetAttributeOwner(IndexRootAttribute)
        : NULL;
    if (!RootOwner || IndexRootAttribute->IsNonResident)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Rollback;
    }
    RootBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[RootOwner->RecordBufferSize];
    if (!RootBackup)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Rollback;
    }
    RtlCopyMemory(RootBackup, RootOwner->Data, RootOwner->RecordBufferSize);
    Status = RootOwner->ReplaceResidentData(
        IndexRootAttribute,
        RootValue,
        RootValueLength);
    if (NT_SUCCESS(Status))
    {
        Status = DiskVolume->MFT->WriteFileRecordToMFT(RootOwner);
        if (NT_SUCCESS(Status))
            goto Done;
        RtlCopyMemory(RootOwner->Data, RootBackup, RootOwner->RecordBufferSize);
        RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(RootOwner);
        if (!NT_SUCCESS(RestoreStatus))
        {
            RootOwner->DurableStateUnknown = TRUE;
            DirectoryFile->DurableStateUnknown = TRUE;
            goto Done;
        }
    }

Rollback:
    ASSERT(!NT_SUCCESS(Status));
    if (Referenced)
    {
        RestoreStatus = DirectoryFile->ReplaceAttributeList(OldList, OldListLength);
        if (NT_SUCCESS(RestoreStatus))
            RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(DirectoryFile);
        if (!NT_SUCCESS(RestoreStatus))
        {
            DirectoryFile->DurableStateUnknown = TRUE;
            goto Done;
        }
    }
    RestoreStatus = DiskVolume->MFT->DeallocateExtensionFileRecord(Extension);
    if (NT_SUCCESS(RestoreStatus) && IndexRuns)
        RestoreStatus = DiskVolume->ReleaseClusters(IndexRuns);

Done:
    delete[] RootBackup;
    delete[] OldList;
    FreeDataRun(IndexRuns);
    delete Extension;
    return NT_SUCCESS(RestoreStatus) ? Status : RestoreStatus;
}

NTSTATUS
Directory::PushDownRoot(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ const IndexRootEx* OldRoot,
    _In_reads_bytes_(ListBytes) PUCHAR List,
    _In_ ULONG ListBytes,
    _In_ BOOLEAN ListInternal,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _Out_opt_ PBOOLEAN PublishAttempted)
{
    PAttribute IndexAllocationAttribute;
    PAttribute BitmapAttribute;
    PIndexEntry RootEnd;
    PUCHAR Image = NULL;
    PUCHAR RootValue = NULL;
    UCHAR RootEndList[
        FIELD_OFFSET(IndexEntry, IndexStream) +
        sizeof(ULONGLONG)] = {};
    IndexRootEx RootPrefix;
    ULONGLONG Vcn = 0;
    ULONGLONG RecordOrdinal = 0;
    ULONG RootValueLength;
    NTSTATUS Status;

    /* First promotion can publish as part of attribute creation. */
    if (PublishAttempted)
        *PublishAttempted = TRUE;

    /*
     * The record mutations below may relocate attribute values; keep the
     * fixed $INDEX_ROOT prefix in a local copy.
     */
    RtlCopyMemory(&RootPrefix,
                  OldRoot,
                  sizeof(RootPrefix));

    Image =
        new(PagedPool, TAG_BTREE)
            UCHAR[RecordSize];
    if (!Image)
        return STATUS_INSUFFICIENT_RESOURCES;

    IndexAllocationAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexAllocation,
            const_cast<PWSTR>(IndexName));
    BitmapAttribute =
        DirectoryFile->GetAttribute(
            TypeBitmap,
            const_cast<PWSTR>(IndexName));
    if (!IndexAllocationAttribute !=
        !BitmapAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    if (!IndexAllocationAttribute)
    {
        /*
         * First promotion. The full record has no room for the two new
         * attribute headers while the old root list is still resident,
         * so every edit stays in memory in this order: shrink the root
         * to its END-only form, add $BITMAP with the first bit set, add
         * the $INDEX_ALLOCATION stub, and let the stub's promotion write
         * the already-durable buffer image and commit the record once.
         */
        PAttribute IndexRootAttribute;
        PAttribute NewAttribute;
        PDataRun IndexRuns = NULL;
        PUCHAR BaseBackup;
        UCHAR InitialBitmap[8] = { 1 };

        Status = BuildIndexBufferImage(
            Image,
            RecordSize,
            DiskVolume->FixupStride ? DiskVolume->FixupStride : DiskVolume->BytesPerSector,
            0,
            ListInternal,
            List,
            ListBytes,
            FALSE,
            0);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = NtfsCommitFixup(
            reinterpret_cast<PNTFSRecordHeader>(
                Image),
            RecordSize,
            DiskVolume->BytesPerSector);
        if (!NT_SUCCESS(Status))
            goto Done;

        RootEnd =
            reinterpret_cast<PIndexEntry>(
                RootEndList);
        RootEnd->EntryLength =
            (USHORT)sizeof(RootEndList);
        RootEnd->Flags =
            INDEX_ENTRY_END | INDEX_ENTRY_NODE;
        *GetSubnodeVCN(RootEnd) = 0;
        Status = BuildRootValueFromList(
            &RootPrefix,
            RootEndList,
            sizeof(RootEndList),
            TRUE,
            &RootValue,
            &RootValueLength);
        if (!NT_SUCCESS(Status))
            goto Done;

        if (!DirectoryFile->FindAttributeInRecord(TypeAttributeList, NULL, NULL))
        {
            IndexRootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
            if (!IndexRootAttribute || IndexRootAttribute->IsNonResident ||
                DirectoryFile->GetAttributeOwner(IndexRootAttribute) != DirectoryFile)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            BaseBackup = new(PagedPool, TAG_FILE_RECORD) UCHAR[DirectoryFile->RecordBufferSize];
            if (!BaseBackup)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }
            RtlCopyMemory(BaseBackup, DirectoryFile->Data, DirectoryFile->RecordBufferSize);

            Status = DirectoryFile->ReplaceResidentData(IndexRootAttribute, RootValue, RootValueLength);
            if (NT_SUCCESS(Status))
            {
                Status = DirectoryFile->InsertResidentAttribute(TypeBitmap, const_cast<PWSTR>(IndexName),
                                                                &NewAttribute);
            }
            if (NT_SUCCESS(Status))
                Status = DirectoryFile->ReplaceResidentData(NewAttribute, InitialBitmap, sizeof(InitialBitmap));
            if (NT_SUCCESS(Status))
            {
                Status = DirectoryFile->InsertResidentAttribute(TypeIndexAllocation, const_cast<PWSTR>(IndexName),
                                                                &NewAttribute);
            }
            if (NT_SUCCESS(Status))
            {
                Status = DirectoryFile->PromoteResidentData(NewAttribute, Image, RecordSize, 0, RecordSize, RecordSize,
                                                            NULL, NULL, &IndexRuns);
            }
            if (NT_SUCCESS(Status))
            {
                ASSERT(IndexRuns != NULL);
                Status = DiskVolume->MFT->WriteFileRecordToMFT(DirectoryFile);
            }
            if (!NT_SUCCESS(Status))
            {
                NTSTATUS RestoreStatus = STATUS_SUCCESS;

                RtlCopyMemory(DirectoryFile->Data, BaseBackup, DirectoryFile->RecordBufferSize);
                DirectoryFile->Header = reinterpret_cast<PFileRecordHeader>(DirectoryFile->Data);
                DirectoryFile->ClearDataRunCache();
                if (IndexRuns)
                    RestoreStatus = DiskVolume->MFT->WriteFileRecordToMFT(DirectoryFile);
                if (!NT_SUCCESS(RestoreStatus))
                    DirectoryFile->DurableStateUnknown = TRUE;
                else if (IndexRuns)
                    (void)DiskVolume->ReleaseClusters(IndexRuns);
            }
            FreeDataRun(IndexRuns);
            delete[] BaseBackup;
            if (Status != STATUS_BUFFER_TOO_SMALL)
                goto Done;
            /* A full base without a list first moves attributes into an extension. */
            Status = DirectoryFile->CreateInitialAttributeList();
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        /* The record and the list cannot name the new attributes in one write, so they go to a record of their own. */
        Status = PlaceIndexAllocationInExtension(DiskVolume, DirectoryFile, IndexName, Image, RecordSize, RootValue,
                                                 RootValueLength);
        goto Done;
    }
    else
    {
        /* With an existing allocation the old root is authoritative
           until we attempt to switch it to the new index block. */
        if (PublishAttempted)
            *PublishAttempted = FALSE;
        Status = SelectIndexRecordSlot(
            DirectoryFile,
            IndexName,
            RecordSize,
            AllocationUnit,
            &Vcn,
            &RecordOrdinal);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = BuildIndexBufferImage(
            Image,
            RecordSize,
            DiskVolume->FixupStride ? DiskVolume->FixupStride : DiskVolume->BytesPerSector,
            Vcn,
            ListInternal,
            List,
            ListBytes,
            FALSE,
            0);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = WriteIndexNode(
            DiskVolume,
            DirectoryFile,
            IndexName,
            Vcn,
            AllocationUnit,
            RecordSize,
            Image);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = SetIndexRecordBitmapBit(
            DiskVolume,
            DirectoryFile,
            IndexName,
            RecordSize,
            AllocationUnit,
            Vcn,
            TRUE);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    RootEnd =
        reinterpret_cast<PIndexEntry>(
            RootEndList);
    RootEnd->EntryLength =
        (USHORT)sizeof(RootEndList);
    RootEnd->Flags =
        INDEX_ENTRY_END | INDEX_ENTRY_NODE;
    *GetSubnodeVCN(RootEnd) = Vcn;

    Status = BuildRootValueFromList(
        &RootPrefix,
        RootEndList,
        sizeof(RootEndList),
        TRUE,
        &RootValue,
        &RootValueLength);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (PublishAttempted)
        *PublishAttempted = TRUE;
    Status = ReplaceIndexRootValue(
        DiskVolume,
        DirectoryFile,
        IndexName,
        RootValue,
        RootValueLength);
    if (!NT_SUCCESS(Status))
    {
        NTSTATUS CleanupStatus =
            SetIndexRecordBitmapBit(
                DiskVolume,
                DirectoryFile,
                IndexName,
                RecordSize,
                AllocationUnit,
                Vcn,
                FALSE);
        if (!NT_SUCCESS(CleanupStatus))
        {
            DPRINT1(
                "Index bitmap bit %llu was not "
                "released after a failed root "
                "switch: 0x%lx.\n",
                RecordOrdinal,
                CleanupStatus);
        }
    }

Done:
    delete[] RootValue;
    delete[] Image;
    return Status;
}

/*
 * Turns the median of a split into the entry promoted to the parent:
 * the median's key travels upward while its child slot points at the
 * left node that now holds every key collating before it.
 */
static NTSTATUS
BuildPromotedEntry(
    _In_reads_bytes_(MedianLength)
        const UCHAR* Median,
    _In_ ULONG MedianLength,
    _In_ BOOLEAN Internal,
    _In_ ULONGLONG LeftVcn,
    _Outptr_result_bytebuffer_(*PromotedLength)
        PIndexEntry* Promoted,
    _Out_ PULONG PromotedLength)
{
    PIndexEntry Entry;
    ULONG Length;

    *Promoted = NULL;
    *PromotedLength = 0;

    Length = Internal
        ? MedianLength
        : MedianLength + sizeof(ULONGLONG);
    if (Length > MAXUSHORT)
        return STATUS_NAME_TOO_LONG;
    Entry =
        reinterpret_cast<PIndexEntry>(
            NtfsAllocatePoolWithTag(
                PagedPool,
                Length,
                TAG_BTREE));
    if (!Entry)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Entry, Length);
    RtlCopyMemory(Entry, Median, MedianLength);
    Entry->EntryLength = (USHORT)Length;
    Entry->Flags |= INDEX_ENTRY_NODE;
    *GetSubnodeVCN(Entry) = LeftVcn;
    *Promoted = Entry;
    *PromotedLength = Length;
    return STATUS_SUCCESS;
}

/* The node as on the device: allocated in the bitmap, an INDX record of this VCN, update sequence undone. */
static NTSTATUS
LoadIndexNode(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_ ULONGLONG Vcn,
    _Out_writes_bytes_(RecordSize) PUCHAR Image)
{
    PAttribute IndexAllocationAttribute;
    PAttribute BitmapAttribute;
    PIndexBuffer NodeBuffer;
    ULONGLONG AllocationLength;
    ULONGLONG BitmapLength;
    ULONGLONG AllocationOffset;
    ULONGLONG RecordNumber;
    ULONGLONG BitmapByte;
    ULONG BytesRemaining;
    ULONG NodeBytes = RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader);
    UCHAR BitmapValue;
    UCHAR BitmapMask;
    NTSTATUS Status;

    IndexAllocationAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexAllocation,
            const_cast<PWSTR>(IndexName));
    BitmapAttribute =
        DirectoryFile->GetAttribute(
            TypeBitmap,
            const_cast<PWSTR>(IndexName));
    if (!IndexAllocationAttribute ||
        !IndexAllocationAttribute->
            IsNonResident ||
        !BitmapAttribute)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    AllocationLength =
        GetAttributeDataSize(
            IndexAllocationAttribute);
    BitmapLength =
        GetAttributeDataSize(BitmapAttribute);

    if (Vcn > ~(ULONGLONG)0 / AllocationUnit)
        return STATUS_FILE_CORRUPT_ERROR;
    AllocationOffset = Vcn * AllocationUnit;
    if (AllocationOffset % RecordSize != 0 ||
        AllocationOffset > AllocationLength ||
        RecordSize >
            AllocationLength -
            AllocationOffset)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    RecordNumber =
        AllocationOffset / RecordSize;
    BitmapByte = RecordNumber >> 3;
    if (BitmapByte >= BitmapLength)
        return STATUS_FILE_CORRUPT_ERROR;
    BytesRemaining = 1;
    Status = DirectoryFile->CopyData(
        BitmapAttribute,
        &BitmapValue,
        &BytesRemaining,
        BitmapByte);
    BitmapMask =
        (UCHAR)(1u << (RecordNumber & 7));
    if (!NT_SUCCESS(Status))
        return Status;
    if (BytesRemaining != 0 ||
        !(BitmapValue & BitmapMask))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    BytesRemaining = RecordSize;
    Status = DirectoryFile->CopyData(
        IndexAllocationAttribute,
        Image,
        &BytesRemaining,
        AllocationOffset);
    if (!NT_SUCCESS(Status))
        return Status;
    if (BytesRemaining != 0)
        return STATUS_END_OF_FILE;
    NodeBuffer =
        reinterpret_cast<PIndexBuffer>(Image);
    Status = NtfsApplyFixup(
        &NodeBuffer->RecordHeader,
        RecordSize,
        DiskVolume->BytesPerSector);
    if (!NT_SUCCESS(Status))
        return Status;
    if (RtlCompareMemory(
            NodeBuffer->RecordHeader.TypeID,
            "INDX",
            4) != 4 ||
        NodeBuffer->VCN != Vcn ||
        NodeBuffer->IndexHeader.IndexOffset < sizeof(IndexNodeHeader) ||
        (NodeBuffer->IndexHeader.IndexOffset & 7) != 0 ||
        NodeBuffer->IndexHeader.IndexOffset > NodeBuffer->IndexHeader.TotalIndexSize ||
        NodeBuffer->IndexHeader.TotalIndexSize > NodeBytes ||
        NodeBuffer->IndexHeader.AllocatedSize > NodeBytes)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
PinIndexNode(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_ ULONGLONG Vcn,
    _Inout_ PNtfsLookupSlot* Slot)
{
    ULONGLONG FileReference = MakeFileReference(DirectoryFile);
    ULONGLONG Name = NtfsLookupIndexName(IndexName);
    PNtfsLookupSlot Held;
    BOOLEAN Hit;
    NTSTATUS Status;

    Held = DiskVolume->AcquireLookupSlot(FileReference, Name, Vcn, RecordSize, &Hit, *Slot);
    *Slot = Held;
    if (!Held)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Hit)
        return STATUS_SUCCESS;
    Held->Valid = FALSE;
    Held->Table.Valid = FALSE;
    Status = LoadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Vcn, Held->Buffer);
    if (!NT_SUCCESS(Status))
        return Status;
    Held->FileReference = FileReference;
    Held->IndexName = Name;
    Held->VCN = Vcn;
    Held->Valid = Name != 0;
    return STATUS_SUCCESS;
}

/* A copy of the node for the caller to change. */
static NTSTATUS
ReadIndexNode(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_ ULONGLONG Vcn,
    _Out_writes_bytes_(RecordSize) PUCHAR Image)
{
    ULONGLONG Name = NtfsLookupIndexName(IndexName);
    PNtfsLookupSlot Slot = NULL;
    NTSTATUS Status;

    if (Name && DiskVolume->CopyLookupNode(MakeFileReference(DirectoryFile), Name, Vcn, Image, RecordSize))
        return STATUS_SUCCESS;
    Status = PinIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Vcn, &Slot);
    if (NT_SUCCESS(Status))
        RtlCopyMemory(Image, Slot->Buffer, RecordSize);
    if (Slot)
        DiskVolume->ReleaseLookupSlot(Slot);
    return Status;
}

/*
 * Ascends the recorded descent path after a node overflow. Each level
 * splits around its median, publishes the right node, and retries the
 * promoted entry one level up until it fits, reaching the root at worst.
 */
NTSTATUS
Directory::SplitAndPromote(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ BOOLEAN ViewIndex,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_reads_(PathDepth)
        const ULONGLONG* PathVcns,
    _In_ ULONG PathDepth,
    _Inout_updates_bytes_(RecordSize)
        PUCHAR NodeImage,
    _In_ ULONG LeafInsertionOffset,
    _In_ PIndexEntry FirstPending,
    _In_ ULONG FirstPendingLength)
{
    PIndexEntry Pending = FirstPending;
    PIndexEntry Promoted = NULL;
    PUCHAR Scratch = NULL;
    PUCHAR SideImage = NULL;
    ULONG PendingLength = FirstPendingLength;
    ULONG InsertionOffset =
        LeafInsertionOffset;
    ULONG ScratchCapacity;
    ULONG Level = PathDepth;
    BOOLEAN Retarget = FALSE;
    ULONGLONG RetargetVcn = 0;
    ULONGLONG* NewVcns = NULL;
    ULONG NewCount = 0;
    BOOLEAN PublishAttempted = FALSE;
    NTSTATUS Status;

    /* One node's entry list (<= RecordSize) plus one pending entry. */
    ScratchCapacity =
        RecordSize + (MAXUSHORT + 1);
    Scratch =
        new(PagedPool, TAG_BTREE)
            UCHAR[ScratchCapacity];
    SideImage =
        new(PagedPool, TAG_BTREE)
            UCHAR[RecordSize];
    NewVcns =
        new(PagedPool, TAG_BTREE)
            ULONGLONG[2 * PathDepth];
    if (!Scratch || !SideImage || !NewVcns)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    while (Level != 0)
    {
        PIndexBuffer NodeBuffer =
            reinterpret_cast<PIndexBuffer>(
                NodeImage);
        PIndexNodeHeader Header =
            &NodeBuffer->IndexHeader;
        ULONGLONG NodeVcn =
            PathVcns[Level - 1];
        ULONGLONG NewVcn;
        ULONGLONG LeftVcn;
        ULONGLONG NewOrdinal;
        ULONG ListBytes;
        ULONG LeftBytes;
        ULONG MedianOffset;
        ULONG MedianLength;
        BOOLEAN Internal;

        if (Header->TotalIndexSize -
                Header->IndexOffset >
            ScratchCapacity - PendingLength)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Status = ComposeEntryList(
            Header,
            InsertionOffset,
            Pending,
            PendingLength,
            Retarget,
            RetargetVcn,
            Scratch,
            &ListBytes);
        if (!NT_SUCCESS(Status))
            goto Done;
        Internal =
            !!(Header->Flags &
               NTFS_INDEX_HEADER_LARGE);

        if (Header->IndexOffset + ListBytes <=
            Header->AllocatedSize)
        {
            RtlCopyMemory(
                reinterpret_cast<PUCHAR>(
                    Header) +
                    Header->IndexOffset,
                Scratch,
                ListBytes);
            Header->TotalIndexSize =
                Header->IndexOffset +
                ListBytes;
            PublishAttempted = TRUE;
            Status = WriteIndexNode(
                DiskVolume,
                DirectoryFile,
                IndexName,
                NodeVcn,
                AllocationUnit,
                RecordSize,
                NodeImage);
            goto Done;
        }

        Status = SplitEntryList(
            Scratch,
            ListBytes,
            &LeftBytes,
            &MedianOffset,
            &MedianLength,
            ViewIndex);
        if (!NT_SUCCESS(Status))
            goto Done;

        Status = SelectIndexRecordSlot(
            DirectoryFile,
            IndexName,
            RecordSize,
            AllocationUnit,
            &NewVcn,
            &NewOrdinal);
        if (!NT_SUCCESS(Status))
            goto Done;

        /*
         * Both halves go to new nodes, which stay unreachable until one
         * write of the parent switches to them: a failure leaves the
         * previous tree.
         */
        Status = BuildIndexBufferImage(
            SideImage,
            RecordSize,
            DiskVolume->FixupStride ? DiskVolume->FixupStride : DiskVolume->BytesPerSector,
            NewVcn,
            Internal,
            Scratch + MedianOffset +
                MedianLength,
            ListBytes - MedianOffset -
                MedianLength,
            FALSE,
            0);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = WriteIndexNode(
            DiskVolume,
            DirectoryFile,
            IndexName,
            NewVcn,
            AllocationUnit,
            RecordSize,
            SideImage);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = SetIndexRecordBitmapBit(
            DiskVolume,
            DirectoryFile,
            IndexName,
            RecordSize,
            AllocationUnit,
            NewVcn,
            TRUE);
        if (!NT_SUCCESS(Status))
            goto Done;
        NewVcns[NewCount++] = NewVcn;

        Status = SelectIndexRecordSlot(
            DirectoryFile,
            IndexName,
            RecordSize,
            AllocationUnit,
            &LeftVcn,
            &NewOrdinal);
        if (!NT_SUCCESS(Status))
            goto Done;
        ASSERT(LeftVcn != NewVcn && LeftVcn != NodeVcn);

        Status = BuildPromotedEntry(
            Scratch + MedianOffset,
            MedianLength,
            Internal,
            LeftVcn,
            &Promoted,
            &PendingLength);
        if (!NT_SUCCESS(Status))
            goto Done;

        Status = BuildIndexBufferImage(
            SideImage,
            RecordSize,
            DiskVolume->FixupStride ? DiskVolume->FixupStride : DiskVolume->BytesPerSector,
            LeftVcn,
            Internal,
            Scratch,
            LeftBytes,
            TRUE,
            Internal
                ? *GetSubnodeVCN(
                    reinterpret_cast<
                        PIndexEntry>(
                            Scratch +
                            MedianOffset))
                : 0);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = WriteIndexNode(
            DiskVolume,
            DirectoryFile,
            IndexName,
            LeftVcn,
            AllocationUnit,
            RecordSize,
            SideImage);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = SetIndexRecordBitmapBit(
            DiskVolume,
            DirectoryFile,
            IndexName,
            RecordSize,
            AllocationUnit,
            LeftVcn,
            TRUE);
        if (!NT_SUCCESS(Status))
            goto Done;
        NewVcns[NewCount++] = LeftVcn;

        if (Pending != FirstPending)
            NtfsFreePool(Pending);
        Pending = Promoted;
        Promoted = NULL;
        Retarget = TRUE;
        RetargetVcn = NewVcn;
        Level--;

        if (Level != 0)
        {
            PIndexNodeHeader ParentHeader;

            Status = ReadIndexNode(
                DiskVolume,
                DirectoryFile,
                IndexName,
                RecordSize,
                AllocationUnit,
                PathVcns[Level - 1],
                NodeImage);
            if (!NT_SUCCESS(Status))
                goto Done;
            ParentHeader =
                &reinterpret_cast<PIndexBuffer>(
                    NodeImage)->IndexHeader;
            Status = FindChildLinkOffset(
                ParentHeader,
                PathVcns[Level],
                &InsertionOffset,
                ViewIndex);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
    }

    /* The promoted entry now belongs in the resident root. */
    {
        PAttribute IndexRootAttribute;
        PIndexRootEx IndexRoot;
        PUCHAR RootValue = NULL;
        ULONG RootValueLength;
        ULONG ListBytes;

        IndexRootAttribute =
            DirectoryFile->GetAttribute(
                TypeIndexRoot,
                const_cast<PWSTR>(IndexName));
        if (!IndexRootAttribute ||
            IndexRootAttribute->IsNonResident ||
            IndexRootAttribute->
                Resident.DataLength <
                    FIELD_OFFSET(IndexRootEx,
                                 Header) +
                    sizeof(IndexNodeHeader))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        IndexRoot =
            reinterpret_cast<PIndexRootEx>(
                GetResidentDataPointer(
                    IndexRootAttribute));
        Status = FindChildLinkOffset(
            &IndexRoot->Header,
            PathVcns[0],
            &InsertionOffset,
            ViewIndex);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (IndexRoot->Header.TotalIndexSize -
                IndexRoot->Header.IndexOffset >
            ScratchCapacity - PendingLength)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        Status = ComposeEntryList(
            &IndexRoot->Header,
            InsertionOffset,
            Pending,
            PendingLength,
            Retarget,
            RetargetVcn,
            Scratch,
            &ListBytes);
        if (!NT_SUCCESS(Status))
            goto Done;

        Status = BuildRootValueFromList(
            IndexRoot,
            Scratch,
            ListBytes,
            TRUE,
            &RootValue,
            &RootValueLength);
        if (!NT_SUCCESS(Status))
            goto Done;
        PublishAttempted = TRUE;
        Status = ReplaceIndexRootValue(
            DiskVolume,
            DirectoryFile,
            IndexName,
            RootValue,
            RootValueLength);
        delete[] RootValue;
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            /*
             * The root record itself is full: push the composed root
             * list one level down and re-point the root at it.
             */
            Status = PushDownRoot(
                DiskVolume,
                DirectoryFile,
                IndexName,
                IndexRoot,
                Scratch,
                ListBytes,
                TRUE,
                RecordSize,
                AllocationUnit,
                &PublishAttempted);
        }
    }

Done:
    ASSERT(!NT_SUCCESS(Status) || (PublishAttempted && NewCount == 2 * (PathDepth - Level)));
    if (NT_SUCCESS(Status) || !PublishAttempted)
    {
        const ULONGLONG* Unused = NT_SUCCESS(Status) ? PathVcns + Level : NewVcns;
        ULONG UnusedCount = NT_SUCCESS(Status) ? PathDepth - Level : NewCount;

        while (UnusedCount--)
        {
            (void)SetIndexRecordBitmapBit(
                DiskVolume,
                DirectoryFile,
                IndexName,
                RecordSize,
                AllocationUnit,
                Unused[UnusedCount],
                FALSE);
        }
    }
    delete[] NewVcns;
    if (Pending && Pending != FirstPending)
        NtfsFreePool(Pending);
    if (Promoted)
        NtfsFreePool(Promoted);
    delete[] SideImage;
    delete[] Scratch;
    return Status;
}

/*
 * Inserts one entry into a node's entry list at InsertionOffset (the mirror
 * of CutEntryInNodeHeader). The caller has already ensured the list has room;
 * AllocatedSize, if it changes, is the caller's concern.
 */
static void
SpliceEntryIntoHeader(
    _Inout_ PIndexNodeHeader Header,
    _In_ ULONG InsertionOffset,
    _In_ PIndexEntry Entry,
    _In_ ULONG EntryLength)
{
    RtlMoveMemory(
        reinterpret_cast<PUCHAR>(Header) +
            InsertionOffset + EntryLength,
        reinterpret_cast<PUCHAR>(Header) +
            InsertionOffset,
        Header->TotalIndexSize - InsertionOffset);
    RtlCopyMemory(
        reinterpret_cast<PUCHAR>(Header) +
            InsertionOffset,
        Entry,
        EntryLength);
    Header->TotalIndexSize += EntryLength;
}

NTSTATUS
Directory::PushDownResidentRoot(
    _In_ PFileRecord DirectoryFile)
{
    PAttribute IndexRootAttribute;
    PIndexRootEx IndexRoot;
    PUCHAR List;
    ULONG ListBytes;
    ULONG MinimumListBytes;
    ULONG IndexRecordSize;
    ULONGLONG AllocationUnit;
    BOOLEAN Large;
    NTSTATUS Status;

    if (!DiskVolume || !DirectoryFile ||
        !DirectoryFile->Header ||
        !DirectoryFile->Data ||
        !(DirectoryFile->Header->Flags &
          FR_IS_DIRECTORY) ||
        DiskVolume->IsReadOnly)
    {
        return STATUS_INVALID_PARAMETER;
    }

    IndexRootAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexRoot,
            const_cast<PWSTR>(NtfsI30Name));
    if (!IndexRootAttribute ||
        IndexRootAttribute->IsNonResident ||
        IndexRootAttribute->
            Resident.DataOffset < 0x18 ||
        IndexRootAttribute->
            Resident.DataLength <
                FIELD_OFFSET(IndexRootEx,
                             Header) +
                sizeof(IndexNodeHeader) ||
        IndexRootAttribute->
            Resident.DataOffset >
                IndexRootAttribute->Length ||
        IndexRootAttribute->
            Resident.DataLength >
                IndexRootAttribute->Length -
                IndexRootAttribute->
                    Resident.DataOffset)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    IndexRoot =
        reinterpret_cast<PIndexRootEx>(
            GetResidentDataPointer(
                IndexRootAttribute));
    IndexRecordSize =
        BytesPerIndexRecord(DiskVolume);
    if (IndexRecordSize == 0 ||
        IndexRoot->AttributeType !=
            TypeFileName ||
        IndexRoot->CollationRule !=
            ATTRDEF_COLLATION_FILENAME ||
        IndexRoot->BytesPerIndexRec !=
            IndexRecordSize ||
        IndexRoot->ClusPerIndexRec !=
            IndexRootClustersPerIndexRecord(DiskVolume))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    AllocationUnit =
        IndexRecordSize <
            BytesPerCluster(DiskVolume)
            ? DiskVolume->BytesPerSector
            : BytesPerCluster(DiskVolume);
    if (AllocationUnit == 0 ||
        IndexRecordSize % AllocationUnit != 0 ||
        IndexRoot->Header.IndexOffset <
            sizeof(IndexNodeHeader) ||
        (IndexRoot->Header.IndexOffset & 7) != 0 ||
        IndexRoot->Header.TotalIndexSize <=
            IndexRoot->Header.IndexOffset ||
        IndexRoot->Header.TotalIndexSize >
            IndexRootAttribute->
                Resident.DataLength -
                FIELD_OFFSET(IndexRootEx,
                             Header))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Large = !!(IndexRoot->Header.Flags &
               NTFS_INDEX_HEADER_LARGE);
    ListBytes =
        IndexRoot->Header.TotalIndexSize -
        IndexRoot->Header.IndexOffset;
    MinimumListBytes =
        FIELD_OFFSET(IndexEntry, IndexStream) +
        (Large ? sizeof(ULONGLONG) : 0);
    if (ListBytes <= MinimumListBytes)
        return STATUS_BUFFER_TOO_SMALL;

    List =
        new(PagedPool, TAG_BTREE)
            UCHAR[ListBytes];
    if (!List)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(List,
                  reinterpret_cast<PUCHAR>(
                      &IndexRoot->Header) +
                      IndexRoot->Header.IndexOffset,
                  ListBytes);

    Status = PushDownRoot(
        DiskVolume,
        DirectoryFile,
        NtfsI30Name,
        IndexRoot,
        List,
        ListBytes,
        Large,
        IndexRecordSize,
        AllocationUnit);
    delete[] List;
    return Status;
}

NTSTATUS
Directory::EmptyIndex(
    _In_ PFileRecord DirectoryFile)
{
    alignas(IndexEntry) UCHAR EndEntry[FIELD_OFFSET(IndexEntry, IndexStream)] = {};
    IndexRootEx Prefix = {};
    PAttribute AllocationAttribute, BitmapAttribute;
    PUCHAR RootValue = NULL, FreeNodes = NULL;
    ULONG RootValueLength, BitmapLength = 0, Written;
    LARGE_INTEGER Start = {};
    NTSTATUS Status;

    if (DiskVolume->IsReadOnly || !(DirectoryFile->Header->Flags & FR_IS_DIRECTORY))
        return STATUS_INVALID_PARAMETER;

    AllocationAttribute = DirectoryFile->GetAttribute(TypeIndexAllocation, const_cast<PWSTR>(NtfsI30Name));
    BitmapAttribute = DirectoryFile->GetAttribute(TypeBitmap, const_cast<PWSTR>(NtfsI30Name));
    if (!AllocationAttribute != !BitmapAttribute ||
        (AllocationAttribute &&
         (!AllocationAttribute->IsNonResident ||
          GetAttributeDataSize(AllocationAttribute) % BytesPerIndexRecord(DiskVolume) != 0 ||
          GetAttributeDataSize(BitmapAttribute) > MAXULONG)))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Prefix.AttributeType = TypeFileName;
    Prefix.CollationRule = ATTRDEF_COLLATION_FILENAME;
    Prefix.BytesPerIndexRec = BytesPerIndexRecord(DiskVolume);
    Prefix.ClusPerIndexRec = IndexRootClustersPerIndexRecord(DiskVolume);
    reinterpret_cast<PIndexEntry>(EndEntry)->EntryLength = sizeof(EndEntry);
    reinterpret_cast<PIndexEntry>(EndEntry)->Flags = INDEX_ENTRY_END;
    Status = BuildRootValueFromList(&Prefix, EndEntry, sizeof(EndEntry), FALSE, &RootValue, &RootValueLength);
    if (!NT_SUCCESS(Status))
        return Status;

    if (BitmapAttribute)
    {
        BitmapLength = (ULONG)GetAttributeDataSize(BitmapAttribute);
        FreeNodes = new(PagedPool, TAG_BTREE) UCHAR[BitmapLength];
        if (!FreeNodes)
        {
            delete[] RootValue;
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlZeroMemory(FreeNodes, BitmapLength);
    }

    Status = ReplaceIndexRootValue(DiskVolume, DirectoryFile, NtfsI30Name, RootValue, RootValueLength);
    if (NT_SUCCESS(Status) && BitmapLength)
    {
        Written = BitmapLength;
        Status = DirectoryFile->WriteFileData(TypeBitmap, const_cast<PWSTR>(NtfsI30Name), FreeNodes, &Written, &Start);
        if (NT_SUCCESS(Status) && Written != BitmapLength)
            Status = STATUS_END_OF_FILE;
    }
    DiskVolume->ForgetLookupNodes();
    delete[] FreeNodes;
    delete[] RootValue;
    return Status;
}

NTSTATUS
Directory::AddIndexEntry(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG IndexedAttributeType,
    _In_ const IndexSearchKey* Key,
    _In_ PIndexEntry NewEntry,
    _In_ ULONG EntryLength)
{
    PAttribute IndexRootAttribute;
    PAttribute IndexAllocationAttribute;
    PAttribute BitmapAttribute;
    PIndexRootEx IndexRoot;
    PUCHAR NewRootData = NULL;
    PUCHAR IndexBufferData = NULL;
    PNtfsLookupSlot Pinned = NULL;
    ULONG InsertionOffset;
    ULONG NewRootDataLength;
    ULONG IndexRecordSize;
    ULONG VisitedCount = 0;
    ULONGLONG ChildVcn;
    ULONGLONG VisitedVcns[64];
    ULONGLONG AllocationUnit;
    BOOLEAN Descend;
    NTSTATUS Status;

    if (!DiskVolume || !DirectoryFile ||
        !DirectoryFile->Header ||
        !DirectoryFile->Data ||
        !IndexName || !Key || !NewEntry ||
        DirectoryFile->Header->SequenceNumber == 0 ||
        DiskVolume->IsReadOnly)
    {
        return STATUS_INVALID_PARAMETER;
    }

    IndexRootAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexRoot,
            const_cast<PWSTR>(IndexName));
    if (!IndexRootAttribute ||
        IndexRootAttribute->IsNonResident ||
        IndexRootAttribute->
            Resident.DataOffset < 0x18 ||
        IndexRootAttribute->
            Resident.DataLength <
                FIELD_OFFSET(IndexRootEx,
                             Header) +
                sizeof(IndexNodeHeader) ||
        IndexRootAttribute->
            Resident.DataOffset >
                IndexRootAttribute->Length ||
        IndexRootAttribute->
            Resident.DataLength >
                IndexRootAttribute->Length -
                IndexRootAttribute->
                    Resident.DataOffset)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    IndexRoot =
        reinterpret_cast<PIndexRootEx>(
            GetResidentDataPointer(
                IndexRootAttribute));
    IndexRecordSize =
        BytesPerIndexRecord(DiskVolume);
    if (IndexRecordSize == 0 ||
        IndexRoot->AttributeType !=
            IndexedAttributeType ||
        IndexRoot->CollationRule !=
            Key->CollationRule ||
        IndexRoot->BytesPerIndexRec !=
            IndexRecordSize ||
        IndexRoot->ClusPerIndexRec !=
            IndexRootClustersPerIndexRecord(DiskVolume))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    AllocationUnit =
        IndexRecordSize <
            BytesPerCluster(DiskVolume)
            ? DiskVolume->BytesPerSector
            : BytesPerCluster(DiskVolume);
    if (AllocationUnit == 0 ||
        IndexRecordSize % AllocationUnit != 0)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Status = NtfsFindIndexInsertionPoint(
        DiskVolume,
        &IndexRoot->Header,
        IndexRootAttribute->
            Resident.DataLength -
            FIELD_OFFSET(IndexRootEx,
                         Header),
        Key,
        &InsertionOffset,
        &ChildVcn,
        &Descend);
    if (!NT_SUCCESS(Status))
        goto Done;

    if (!Descend)
    {
        PIndexNodeHeader NewHeader;
        ULONG RootPrefix =
            FIELD_OFFSET(IndexRootEx, Header);
        ULONG NewTotal;

        if (IndexRoot->Header.TotalIndexSize >
                MAXULONG - EntryLength)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        NewTotal =
            IndexRoot->Header.TotalIndexSize +
            EntryLength;
        NewRootDataLength =
            RootPrefix + NewTotal;
        NewRootData =
            new(PagedPool, TAG_BTREE)
                UCHAR[NewRootDataLength];
        if (!NewRootData)
        {
            Status =
                STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        RtlZeroMemory(NewRootData,
                      NewRootDataLength);
        RtlCopyMemory(NewRootData,
                      IndexRoot,
                      RootPrefix +
                      IndexRoot->
                          Header.TotalIndexSize);
        NewHeader =
            &reinterpret_cast<PIndexRootEx>(
                NewRootData)->Header;
        SpliceEntryIntoHeader(
            NewHeader,
            InsertionOffset,
            NewEntry,
            EntryLength);
        NewHeader->AllocatedSize = NewTotal;

        Status = ReplaceIndexRootValue(
            DiskVolume,
            DirectoryFile,
            IndexName,
            NewRootData,
            NewRootDataLength);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            /*
             * The base record cannot hold the grown root: promote the
             * composed entry list into the first index buffer.
             */
            Status = PushDownRoot(
                DiskVolume,
                DirectoryFile,
                IndexName,
                IndexRoot,
                reinterpret_cast<PUCHAR>(
                    NewHeader) +
                    NewHeader->IndexOffset,
                NewHeader->TotalIndexSize -
                    NewHeader->IndexOffset,
                FALSE,
                IndexRecordSize,
                AllocationUnit);
        }
        if (!NT_SUCCESS(Status))
            goto Done;
        goto Done;
    }

    IndexAllocationAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexAllocation,
            const_cast<PWSTR>(IndexName));
    BitmapAttribute =
        DirectoryFile->GetAttribute(
            TypeBitmap,
            const_cast<PWSTR>(IndexName));
    if (!IndexAllocationAttribute ||
        !IndexAllocationAttribute->
            IsNonResident ||
        !BitmapAttribute)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    if (!DiskVolume->IndexWorkBuffer ||
        DiskVolume->IndexWorkBufferSize < IndexRecordSize)
    {
        delete[] DiskVolume->IndexWorkBuffer;
        DiskVolume->IndexWorkBuffer =
            new(PagedPool, TAG_BTREE) UCHAR[IndexRecordSize];
        DiskVolume->IndexWorkBufferSize =
            DiskVolume->IndexWorkBuffer ? IndexRecordSize : 0;
    }
    IndexBufferData = DiskVolume->IndexWorkBuffer;
    if (!IndexBufferData)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    while (Descend)
    {
        PIndexBuffer NodeBuffer;

        if (VisitedCount ==
            RTL_NUMBER_OF(VisitedVcns))
        {
            Status =
                STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        for (ULONG Index = 0;
             Index < VisitedCount;
             Index++)
        {
            if (VisitedVcns[Index] ==
                ChildVcn)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
        VisitedVcns[VisitedCount++] =
            ChildVcn;

        Status = PinIndexNode(
            DiskVolume,
            DirectoryFile,
            IndexName,
            IndexRecordSize,
            AllocationUnit,
            ChildVcn,
            &Pinned);
        if (!NT_SUCCESS(Status))
            goto Done;
        NodeBuffer =
            reinterpret_cast<PIndexBuffer>(
                Pinned->Buffer);

        Descend = FALSE;
        Status = NtfsFindIndexInsertionPoint(
            DiskVolume,
            &NodeBuffer->IndexHeader,
            IndexRecordSize -
                FIELD_OFFSET(IndexBuffer,
                             IndexHeader),
            Key,
            &InsertionOffset,
            &ChildVcn,
            &Descend,
            NULL,
            &Pinned->Table);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (Descend)
            continue;

        /* Only the leaf changes: it is edited in a copy of its own. */
        RtlCopyMemory(IndexBufferData, Pinned->Buffer, IndexRecordSize);
        DiskVolume->ReleaseLookupSlot(Pinned);
        Pinned = NULL;
        NodeBuffer =
            reinterpret_cast<PIndexBuffer>(
                IndexBufferData);

        if (NodeBuffer->
                IndexHeader.TotalIndexSize >
                    MAXULONG - EntryLength)
        {
            Status = STATUS_FILE_TOO_LARGE;
            goto Done;
        }
        if (NodeBuffer->
                IndexHeader.TotalIndexSize +
                    EntryLength >
            NodeBuffer->
                IndexHeader.AllocatedSize)
        {
            /*
             * The target leaf is full: split along the recorded path
             * and let the median climb toward the root.
             */
            Status = SplitAndPromote(
                DiskVolume,
                DirectoryFile,
                IndexName,
                Key->CollationRule != ATTRDEF_COLLATION_FILENAME,
                IndexRecordSize,
                AllocationUnit,
                VisitedVcns,
                VisitedCount,
                IndexBufferData,
                InsertionOffset,
                NewEntry,
                EntryLength);
            if (!NT_SUCCESS(Status))
                goto Done;
            break;
        }
        SpliceEntryIntoHeader(
            &NodeBuffer->IndexHeader,
            InsertionOffset,
            NewEntry,
            EntryLength);

        Status = WriteIndexNode(
            DiskVolume,
            DirectoryFile,
            IndexName,
            VisitedVcns[VisitedCount - 1],
            AllocationUnit,
            IndexRecordSize,
            IndexBufferData);
        if (!NT_SUCCESS(Status))
            goto Done;
        break;
    }

Done:
    if (Pinned)
        DiskVolume->ReleaseLookupSlot(Pinned);
    /* Volume-owned scratch. */
    delete[] NewRootData;
    return Status;
}

NTSTATUS
Directory::AddFileToDirectory(
    _In_ PFileRecord DirectoryFile,
    _In_ ULONGLONG FileReference,
    _In_ PFileNameEx FileToAdd)
{
    IndexSearchKey Key;
    UNICODE_STRING Name;
    PIndexEntry NewEntry = NULL;
    ULONG EntryLength;
    NTSTATUS TimestampStatus;
    NTSTATUS Status;

    if (!DiskVolume || !DirectoryFile ||
        !DirectoryFile->Header ||
        !FileToAdd ||
        !(DirectoryFile->Header->Flags &
          FR_IS_DIRECTORY) ||
        FileToAdd->ParentFileReference !=
            MakeFileReference(DirectoryFile))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = BuildIndexEntry(
        FileReference,
        FileToAdd,
        &NewEntry,
        &EntryLength);
    if (!NT_SUCCESS(Status))
        return Status;
    Name = NtfsMakeCountedUnicodeString(
        FileToAdd->Name,
        FileToAdd->NameLength * sizeof(WCHAR));
    Key.CollationRule = ATTRDEF_COLLATION_FILENAME;
    Key.Name = &Name;
    Key.Value = NULL;
    Key.ValueLength = 0;
    Key.CaseSensitive = DirectoryFile->IsCaseSensitiveDirectory();

    Status = AddIndexEntry(
        DirectoryFile,
        NtfsI30Name,
        TypeFileName,
        &Key,
        NewEntry,
        EntryLength);
    NtfsFreePool(NewEntry);
    if (!NT_SUCCESS(Status))
        return Status;

    TimestampStatus =
        DirectoryFile->TouchDirectory();
    if (!NT_SUCCESS(TimestampStatus))
    {
        DPRINT1(
            "Directory entry was committed but "
            "timestamp update failed: 0x%lx.\n",
            TimestampStatus);
    }
    return STATUS_SUCCESS;
}

static void
CutEntryInNodeHeader(
    _Inout_ PIndexNodeHeader Header,
    _In_ ULONG EntryOffset,
    _In_ ULONG EntryLength)
{
    RtlMoveMemory(
        reinterpret_cast<PUCHAR>(Header) +
            EntryOffset,
        reinterpret_cast<PUCHAR>(Header) +
            EntryOffset + EntryLength,
        Header->TotalIndexSize -
            EntryOffset - EntryLength);
    Header->TotalIndexSize -= EntryLength;
}

/*
 * Copies an index entry without its child slot: file reference and stream,
 * or the key and the data of a view index. The caller reattaches a child
 * through BuildPromotedEntry when the key replaces an internal entry.
 */
static NTSTATUS
BuildKeyOnlyEntry(
    _In_ PIndexEntry Source,
    _In_ BOOLEAN ViewIndex,
    _Outptr_result_bytebuffer_(*KeyLength)
        PIndexEntry* KeyEntry,
    _Out_ PULONG KeyLength)
{
    PIndexEntry Entry;
    ULONG ContentLength;
    ULONG Length;

    *KeyEntry = NULL;
    *KeyLength = 0;
    if (Source->StreamLength == 0)
        return STATUS_FILE_CORRUPT_ERROR;
    ContentLength =
        FIELD_OFFSET(IndexEntry, IndexStream) +
        Source->StreamLength;
    if (ViewIndex && Source->Data.ViewIndex.DataLength != 0)
    {
        ContentLength =
            (ULONG)Source->Data.ViewIndex.DataOffset +
            Source->Data.ViewIndex.DataLength;
    }
    ASSERT(ContentLength <= Source->EntryLength);
    Length = ALIGN_UP_BY(
        ContentLength,
        sizeof(ULONGLONG));
    Entry =
        reinterpret_cast<PIndexEntry>(
            NtfsAllocatePoolWithTag(
                PagedPool,
                Length,
                TAG_BTREE));
    if (!Entry)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Entry, Length);
    RtlCopyMemory(Entry, Source, ContentLength);
    Entry->EntryLength = (USHORT)Length;
    Entry->Flags = 0;
    *KeyEntry = Entry;
    *KeyLength = Length;
    return STATUS_SUCCESS;
}

static NTSTATUS
FindTrailingIndexEntries(
    _In_ PIndexNodeHeader Header,
    _In_ ULONG HeaderBytes,
    _In_ BOOLEAN ViewIndex,
    _Out_ PIndexEntry* LastReal,
    _Out_ PIndexEntry* EndEntry)
{
    PIndexEntry Entry;
    ULONG_PTR End;

    *LastReal = NULL;
    *EndEntry = NULL;
    if (HeaderBytes < sizeof(*Header) ||
        Header->IndexOffset < sizeof(*Header) ||
        (Header->IndexOffset & 7) != 0 ||
        Header->IndexOffset >
            Header->TotalIndexSize ||
        Header->TotalIndexSize >
            Header->AllocatedSize ||
        Header->AllocatedSize > HeaderBytes)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Entry =
        reinterpret_cast<PIndexEntry>(
            reinterpret_cast<PUCHAR>(Header) +
            Header->IndexOffset);
    End =
        reinterpret_cast<ULONG_PTR>(Header) +
        Header->TotalIndexSize;
    while (reinterpret_cast<ULONG_PTR>(Entry) <
           End)
    {
        if (!IsIndexEntryValid(
                Entry,
                (ULONG)(End -
                    reinterpret_cast<ULONG_PTR>(
                        Entry)),
                ViewIndex))
        {
            return STATUS_FILE_CORRUPT_ERROR;
        }
        if (Entry->Flags & INDEX_ENTRY_END)
        {
            *EndEntry = Entry;
            return STATUS_SUCCESS;
        }
        *LastReal = Entry;
        Entry =
            reinterpret_cast<PIndexEntry>(
                reinterpret_cast<PUCHAR>(Entry) +
                Entry->EntryLength);
    }
    return STATUS_FILE_CORRUPT_ERROR;
}

/* The way down the last links of a subtree, and the one node of it that gives up its last key. */
typedef struct IndexSubtreeMaximum
{
    ULONGLONG Path[64];
    ULONGLONG Fresh[64];
    ULONG PathCount;
    ULONG ChangedLevel;
    ULONG FreshCount;
    BOOLEAN Found;
    BOOLEAN LeafEmptied;
} IndexSubtreeMaximum;

/*
 * Finds the collation maximum of one subtree and writes nothing. Image
 * becomes the node at ChangedLevel without that key. The nodes below it
 * hold no key at all, and neither does any node when Found is FALSE.
 */
static NTSTATUS
FindSubtreeMaximum(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_ ULONGLONG Vcn,
    _In_ BOOLEAN ViewIndex,
    _Out_writes_bytes_(RecordSize) PUCHAR Image,
    _Out_ IndexSubtreeMaximum* Maximum,
    _Outptr_result_maybenull_ PIndexEntry* KeyEntry,
    _Out_ PULONG KeyLength)
{
    PIndexNodeHeader Header = &reinterpret_cast<PIndexBuffer>(Image)->IndexHeader;
    const ULONG HeaderBytes = RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader);
    PIndexEntry LastReal, EndEntry;
    NTSTATUS Status;

    *KeyEntry = NULL;
    *KeyLength = 0;
    RtlZeroMemory(Maximum, sizeof(*Maximum));
    for (;;)
    {
        if (Maximum->PathCount == RTL_NUMBER_OF(Maximum->Path))
            return STATUS_FILE_CORRUPT_ERROR;
        for (ULONG Index = 0; Index < Maximum->PathCount; Index++)
        {
            if (Maximum->Path[Index] == Vcn)
                return STATUS_FILE_CORRUPT_ERROR;
        }
        Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Vcn, Image);
        if (NT_SUCCESS(Status))
            Status = FindTrailingIndexEntries(Header, HeaderBytes, ViewIndex, &LastReal, &EndEntry);
        if (!NT_SUCCESS(Status))
            return Status;
        if (LastReal)
        {
            Maximum->ChangedLevel = Maximum->PathCount;
            Maximum->Found = TRUE;
        }
        Maximum->Path[Maximum->PathCount++] = Vcn;
        if (!(EndEntry->Flags & INDEX_ENTRY_NODE))
            break;
        Vcn = *GetSubnodeVCN(EndEntry);
    }
    if (!Maximum->Found)
        return STATUS_SUCCESS;

    if (!LastReal)
    {
        Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit,
                               Maximum->Path[Maximum->ChangedLevel], Image);
        if (NT_SUCCESS(Status))
            Status = FindTrailingIndexEntries(Header, HeaderBytes, ViewIndex, &LastReal, &EndEntry);
        if (NT_SUCCESS(Status) && !LastReal)
            Status = STATUS_FILE_CORRUPT_ERROR;
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Status = BuildKeyOnlyEntry(LastReal, ViewIndex, KeyEntry, KeyLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (LastReal->Flags & INDEX_ENTRY_NODE)
        *GetSubnodeVCN(EndEntry) = *GetSubnodeVCN(LastReal);
    CutEntryInNodeHeader(Header, (ULONG)(reinterpret_cast<PUCHAR>(LastReal) - reinterpret_cast<PUCHAR>(Header)),
                         LastReal->EntryLength);
    Status = FindTrailingIndexEntries(Header, HeaderBytes, ViewIndex, &LastReal, &EndEntry);
    if (NT_SUCCESS(Status))
        Maximum->LeafEmptied = !LastReal && !(EndEntry->Flags & INDEX_ENTRY_NODE);
    return Status;
}

static void
ReleaseIndexNodes(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_reads_(Count) const ULONGLONG* Vcns,
    _In_ ULONG Count)
{
    while (Count--)
    {
        NTSTATUS Status = SetIndexRecordBitmapBit(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit,
                                                  Vcns[Count], FALSE);

        if (!NT_SUCCESS(Status))
            DPRINT1("Index buffer %I64u stays allocated: 0x%lx.\n", Vcns[Count], Status);
    }
}

/*
 * Writes the changed node and the nodes above it in the subtree to new
 * places. Nothing links to them before the caller writes TopVcn into
 * the entry above, so a failure leaves the index as it was.
 */
static NTSTATUS
CopySubtreePath(
    _In_ PVolume DiskVolume,
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_ BOOLEAN ViewIndex,
    _Inout_updates_bytes_(RecordSize) PUCHAR Image,
    _Inout_ IndexSubtreeMaximum* Maximum,
    _Out_ PULONGLONG TopVcn)
{
    PIndexBuffer Buffer = reinterpret_cast<PIndexBuffer>(Image);
    ULONG Level = Maximum->ChangedLevel;
    ULONGLONG Ordinal;
    NTSTATUS Status;

    ASSERT(Maximum->Found && Level < Maximum->PathCount && Maximum->FreshCount == 0);
    for (;;)
    {
        Status = SelectIndexRecordSlot(DirectoryFile, IndexName, RecordSize, AllocationUnit, TopVcn, &Ordinal);
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(*TopVcn != Maximum->Path[Level]);
        Buffer->VCN = *TopVcn;
        Status = WriteIndexNode(DiskVolume, DirectoryFile, IndexName, *TopVcn, AllocationUnit, RecordSize, Image);
        if (NT_SUCCESS(Status))
        {
            Status = SetIndexRecordBitmapBit(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit,
                                             *TopVcn, TRUE);
        }
        if (!NT_SUCCESS(Status))
            break;
        Maximum->Fresh[Maximum->FreshCount++] = *TopVcn;
        if (Level-- == 0)
            return STATUS_SUCCESS;

        {
            PIndexEntry LastReal, EndEntry;

            Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit,
                                   Maximum->Path[Level], Image);
            if (NT_SUCCESS(Status))
            {
                Status = FindTrailingIndexEntries(&Buffer->IndexHeader,
                                                  RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader), ViewIndex,
                                                  &LastReal, &EndEntry);
            }
            if (!NT_SUCCESS(Status))
                break;
            ASSERT(EndEntry->Flags & INDEX_ENTRY_NODE);
            *GetSubnodeVCN(EndEntry) = *TopVcn;
        }
    }
    ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Maximum->Fresh,
                      Maximum->FreshCount);
    Maximum->FreshCount = 0;
    return Status;
}

/* A node with at most one name must not lose it: Windows 11 does not list the names behind a node that has none. */
static BOOLEAN
IsLastIndexEntry(
    _In_ PIndexNodeHeader Header,
    _In_opt_ PIndexEntry LastReal)
{
    return !LastReal || reinterpret_cast<PUCHAR>(LastReal) == reinterpret_cast<PUCHAR>(Header) + Header->IndexOffset;
}

static PIndexEntry
NextIndexEntry(_In_ PIndexEntry Entry)
{
    ASSERT(!(Entry->Flags & INDEX_ENTRY_END));
    return reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Entry) + Entry->EntryLength);
}

/* The nodes from the root down to the leaf that holds PathKey, or the name right before it. */
NTSTATUS
Directory::FindIndexLeafPath(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ const IndexSearchKey* PathKey,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _Out_writes_bytes_(RecordSize) PUCHAR Image,
    _Out_writes_bytes_(PathCapacity * sizeof(ULONGLONG)) ULONGLONG* Path,
    _In_ ULONG PathCapacity,
    _Out_ PULONG PathCount)
{
    const BOOLEAN ViewIndex = PathKey->CollationRule != ATTRDEF_COLLATION_FILENAME;
    PAttribute RootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
    PIndexNodeHeader Header;
    PIndexEntry LastReal, EndEntry;
    ULONG HeaderBytes;
    ULONG Offset;
    ULONGLONG ChildVcn = 0;
    BOOLEAN Descend;
    BOOLEAN FoundExact;
    BOOLEAN Rightmost = FALSE;
    NTSTATUS Status;

    *PathCount = 0;
    if (!RootAttribute || RootAttribute->IsNonResident ||
        RootAttribute->Resident.DataLength < FIELD_OFFSET(IndexRootEx, Header) + sizeof(IndexNodeHeader))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Header = &reinterpret_cast<PIndexRootEx>(GetResidentDataPointer(RootAttribute))->Header;
    HeaderBytes = RootAttribute->Resident.DataLength - FIELD_OFFSET(IndexRootEx, Header);

    for (;;)
    {
        if (Rightmost)
        {
            Status = FindTrailingIndexEntries(Header, HeaderBytes, ViewIndex, &LastReal, &EndEntry);
            if (!NT_SUCCESS(Status))
                return Status;
            Descend = !!(EndEntry->Flags & INDEX_ENTRY_NODE);
            if (Descend)
                ChildVcn = *GetSubnodeVCN(EndEntry);
        }
        else
        {
            Status = NtfsFindIndexInsertionPoint(DiskVolume, Header, HeaderBytes, PathKey, &Offset, &ChildVcn,
                                                 &Descend, &FoundExact);
            if (!NT_SUCCESS(Status))
                return Status;
            if (FoundExact)
            {
                PIndexEntry Entry = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) + Offset);

                Descend = !!(Entry->Flags & INDEX_ENTRY_NODE);
                if (Descend)
                    ChildVcn = *GetSubnodeVCN(Entry);
                Rightmost = TRUE;
            }
        }
        if (!Descend)
            return STATUS_SUCCESS;

        if (*PathCount == PathCapacity)
            return STATUS_FILE_CORRUPT_ERROR;
        for (ULONG Index = 0; Index < *PathCount; Index++)
        {
            if (Path[Index] == ChildVcn)
                return STATUS_FILE_CORRUPT_ERROR;
        }
        Path[(*PathCount)++] = ChildVcn;
        Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, ChildVcn, Image);
        if (!NT_SUCCESS(Status))
            return Status;
        Header = &reinterpret_cast<PIndexBuffer>(Image)->IndexHeader;
        HeaderBytes = RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader);
    }
}

/* Puts one entry, or none, in the place of the one at Offset of a parent. The link behind it then points to NextVcn. */
NTSTATUS
Directory::ReplaceIndexSeparator(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ BOOLEAN ViewIndex,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_reads_(ParentLevel) const ULONGLONG* Path,
    _In_ ULONG ParentLevel,
    _Inout_ PUCHAR Parent,
    _In_ ULONG Offset,
    _In_opt_ PIndexEntry Replacement,
    _In_ ULONG ReplacementLength,
    _In_ ULONGLONG NextVcn)
{
    PIndexNodeHeader Header = ParentLevel == 0
        ? &reinterpret_cast<PIndexRootEx>(Parent)->Header
        : &reinterpret_cast<PIndexBuffer>(Parent)->IndexHeader;
    PIndexEntry Entry = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) + Offset);
    PAttribute RootAttribute;
    PIndexRootEx Root;
    PUCHAR List;
    PUCHAR RootValue = NULL;
    ULONG RootLength;
    ULONG ListBytes;
    NTSTATUS Status;

    CutEntryInNodeHeader(Header, Offset, Entry->EntryLength);
    ASSERT(Entry->Flags & INDEX_ENTRY_NODE);
    *GetSubnodeVCN(Entry) = NextVcn;
    if (ParentLevel != 0)
    {
        if (Replacement)
        {
            return SplitAndPromote(DiskVolume, DirectoryFile, IndexName, ViewIndex, RecordSize, AllocationUnit, Path,
                                   ParentLevel, Parent, Offset, Replacement, ReplacementLength);
        }
        return WriteIndexNode(DiskVolume, DirectoryFile, IndexName, Path[ParentLevel - 1], AllocationUnit, RecordSize,
                              Parent);
    }

    RootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
    if (!RootAttribute || RootAttribute->IsNonResident)
        return STATUS_FILE_CORRUPT_ERROR;
    Root = reinterpret_cast<PIndexRootEx>(GetResidentDataPointer(RootAttribute));
    ListBytes = Header->TotalIndexSize - Header->IndexOffset;
    List = new(PagedPool, TAG_BTREE) UCHAR[ListBytes + ReplacementLength];
    if (!List)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Replacement)
    {
        Status = ComposeEntryList(Header, Offset, Replacement, ReplacementLength, FALSE, 0, List, &ListBytes);
    }
    else
    {
        RtlCopyMemory(List, reinterpret_cast<PUCHAR>(Header) + Header->IndexOffset, ListBytes);
        Status = STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
        Status = BuildRootValueFromList(Root, List, ListBytes, TRUE, &RootValue, &RootLength);
    if (NT_SUCCESS(Status))
        Status = ReplaceIndexRootValue(DiskVolume, DirectoryFile, IndexName, RootValue, RootLength);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Status = PushDownRoot(DiskVolume, DirectoryFile, IndexName, Root, List, ListBytes, TRUE, RecordSize,
                              AllocationUnit);
    }
    delete[] RootValue;
    delete[] List;
    return Status;
}

/*
 * Shares the names out so that the shortest possible one goes up to the
 * parent, where it has the best chance to fit. It comes from behind the old
 * separator at KeepOffset, or from before it, so that this one goes down.
 */
static NTSTATUS
SplitAtShortestEntry(
    _In_reads_bytes_(ListBytes) PUCHAR List,
    _In_ ULONG ListBytes,
    _In_ ULONG KeepOffset,
    _In_ BOOLEAN Before,
    _In_ BOOLEAN Behind,
    _In_ BOOLEAN Internal,
    _In_ ULONG RecordSize,
    _In_ ULONG Stride,
    _In_reads_(2) const ULONGLONG* Vcns,
    _Out_writes_bytes_(RecordSize) PUCHAR LeftImage,
    _Out_writes_bytes_(RecordSize) PUCHAR RightImage,
    _Out_ PULONG MedianOffset,
    _Out_ PULONG MedianLength)
{
    ULONG LastLength = 0;
    ULONG LastOffset = 0;

    for (;;)
    {
        ULONG BestLength = MAXULONG;
        ULONG BestOffset = 0;
        ULONG Offset = 0;
        PIndexEntry Entry = reinterpret_cast<PIndexEntry>(List);
        NTSTATUS Status;

        while (!(Entry->Flags & INDEX_ENTRY_END))
        {
            const ULONG Length = Entry->EntryLength;
            const BOOLEAN Last = !!(NextIndexEntry(Entry)->Flags & INDEX_ENTRY_END);

            ASSERT(Length != 0);
            ASSERT(Offset + Length < ListBytes);
            if (Offset != 0 && !Last && ((Before && Offset < KeepOffset) || (Behind && Offset > KeepOffset)) &&
                (Length > LastLength || (Length == LastLength && Offset > LastOffset)) && Length < BestLength)
            {
                BestLength = Length;
                BestOffset = Offset;
            }
            Offset += Length;
            Entry = NextIndexEntry(Entry);
        }
        if (BestLength == MAXULONG)
            return STATUS_DISK_FULL;

        Entry = reinterpret_cast<PIndexEntry>(List + BestOffset);
        Status = BuildIndexBufferImage(RightImage, RecordSize, Stride, Vcns[1], Internal,
                                       List + BestOffset + BestLength, ListBytes - BestOffset - BestLength, FALSE, 0);
        if (NT_SUCCESS(Status))
        {
            Status = BuildIndexBufferImage(LeftImage, RecordSize, Stride, Vcns[0], Internal, List, BestOffset, TRUE,
                                           Internal ? *GetSubnodeVCN(Entry) : 0);
        }
        if (Status != STATUS_BUFFER_TOO_SMALL)
        {
            *MedianOffset = BestOffset;
            *MedianLength = BestLength;
            return Status;
        }
        LastLength = BestLength;
        LastOffset = BestOffset;
    }
}

/*
 * Joins the node Path[Level] with the one next to it, or shares their names
 * out when one node cannot hold them all. The new nodes go to free places,
 * and one write of the parent switches to them. Without a free place the
 * node that gets more names is written first, then the parent, and then the
 * node that has fewer: a name is there twice for a moment, and never missing.
 * With MoveSeparator the name between the two nodes always leaves the parent.
 */
NTSTATUS
Directory::JoinIndexNodes(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ BOOLEAN ViewIndex,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_reads_(Level + 1) const ULONGLONG* Path,
    _In_ ULONG Level,
    _In_ ULONG ParentBytes,
    _Inout_ PUCHAR Parent,
    _In_ BOOLEAN MoveSeparator)
{
    const ULONG NodeBytes = RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader);
    const ULONG Stride = DiskVolume->FixupStride ? DiskVolume->FixupStride : DiskVolume->BytesPerSector;
    PIndexNodeHeader ParentHeader = Level == 0
        ? &reinterpret_cast<PIndexRootEx>(Parent)->Header
        : &reinterpret_cast<PIndexBuffer>(Parent)->IndexHeader;
    PIndexNodeHeader LeftHeader, RightHeader;
    PIndexEntry Separator, LastReal, EndEntry;
    PIndexEntry Key = NULL;
    PIndexEntry Middle = NULL;
    PIndexEntry Promoted = NULL;
    PUCHAR Buffer;
    PUCHAR Left, Right, NewLeft, NewRight, Image, List;
    ULONGLONG OldVcns[2];
    ULONGLONG NewVcns[2] = {};
    ULONGLONG LeftEnd = 0;
    ULONGLONG Ordinal;
    ULONG SeparatorOffset;
    ULONG KeyLength = 0;
    ULONG MiddleLength = 0;
    ULONG PromotedLength = 0;
    ULONG LeftBytes, RightBytes, ListBytes;
    ULONG LeftPart, MedianOffset, MedianLength;
    ULONG NewCount = 0;
    ULONG Count;
    ULONG Small;
    ULONG Grown;
    BOOLEAN Internal;
    BOOLEAN InPlace = FALSE;
    BOOLEAN GrownWritten = FALSE;
    NTSTATUS Status;

    Buffer = new(PagedPool, TAG_BTREE) UCHAR[7 * RecordSize + MAXUSHORT + 1];
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    Left = Buffer;
    Right = Left + RecordSize;
    NewLeft = Right + RecordSize;
    NewRight = NewLeft + RecordSize;
    Image = NewRight + RecordSize;
    List = Image + RecordSize;

    Status = FindChildLinkOffset(ParentHeader, Path[Level], &SeparatorOffset, ViewIndex);
    if (NT_SUCCESS(Status))
        Status = FindTrailingIndexEntries(ParentHeader, ParentBytes, ViewIndex, &LastReal, &EndEntry);
    if (!NT_SUCCESS(Status))
        goto Done;
    ASSERT(LastReal);
    Separator = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(ParentHeader) + SeparatorOffset);
    Small = 0;
    if (Separator->Flags & INDEX_ENTRY_END)
    {
        Separator = LastReal;
        SeparatorOffset = (ULONG)(reinterpret_cast<PUCHAR>(Separator) - reinterpret_cast<PUCHAR>(ParentHeader));
        Small = 1;
    }
    Grown = Small;
    if (!(Separator->Flags & NextIndexEntry(Separator)->Flags & INDEX_ENTRY_NODE))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    OldVcns[0] = *GetSubnodeVCN(Separator);
    OldVcns[1] = *GetSubnodeVCN(NextIndexEntry(Separator));
    if (OldVcns[Small] != Path[Level] || OldVcns[0] == OldVcns[1])
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, OldVcns[0], Left);
    if (NT_SUCCESS(Status))
        Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, OldVcns[1], Right);
    LeftHeader = &reinterpret_cast<PIndexBuffer>(Left)->IndexHeader;
    RightHeader = &reinterpret_cast<PIndexBuffer>(Right)->IndexHeader;
    if (NT_SUCCESS(Status))
        Status = FindTrailingIndexEntries(RightHeader, NodeBytes, ViewIndex, &LastReal, &EndEntry);
    if (!NT_SUCCESS(Status))
        goto Done;
    Internal = !!(EndEntry->Flags & INDEX_ENTRY_NODE);
    Status = FindTrailingIndexEntries(LeftHeader, NodeBytes, ViewIndex, &LastReal, &EndEntry);
    if (NT_SUCCESS(Status) && Internal != !!(EndEntry->Flags & INDEX_ENTRY_NODE))
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (NT_SUCCESS(Status))
        Status = BuildKeyOnlyEntry(Separator, ViewIndex, &Key, &KeyLength);
    if (NT_SUCCESS(Status) && Internal)
    {
        LeftEnd = *GetSubnodeVCN(EndEntry);
        Status = BuildPromotedEntry(reinterpret_cast<PUCHAR>(Key), KeyLength, FALSE, LeftEnd, &Middle, &MiddleLength);
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    /* the names of both nodes in their order, with the separator between them */
    LeftBytes = (ULONG)(reinterpret_cast<PUCHAR>(EndEntry) - reinterpret_cast<PUCHAR>(LeftHeader)) -
                LeftHeader->IndexOffset;
    RightBytes = RightHeader->TotalIndexSize - RightHeader->IndexOffset;
    ListBytes = LeftBytes + (Internal ? MiddleLength : KeyLength) + RightBytes;
    ASSERT(ListBytes <= 2 * RecordSize + MAXUSHORT + 1);
    RtlCopyMemory(List, reinterpret_cast<PUCHAR>(LeftHeader) + LeftHeader->IndexOffset, LeftBytes);
    RtlCopyMemory(List + LeftBytes, Internal ? Middle : Key, Internal ? MiddleLength : KeyLength);
    RtlCopyMemory(List + ListBytes - RightBytes, reinterpret_cast<PUCHAR>(RightHeader) + RightHeader->IndexOffset,
                  RightBytes);

    Count = 1;
    Status = BuildIndexBufferImage(NewRight, RecordSize, Stride, OldVcns[1 - Small], Internal, List, ListBytes, FALSE,
                                   0);
    if (Status == STATUS_BUFFER_TOO_SMALL)
    {
        Count = 2;
        if (MoveSeparator)
        {
            Status = SplitAtShortestEntry(List, ListBytes, LeftBytes, TRUE, TRUE, Internal, RecordSize, Stride, OldVcns,
                                          NewLeft, NewRight, &MedianOffset, &MedianLength);
            Grown = NT_SUCCESS(Status) && MedianOffset < LeftBytes ? 1 : 0;
        }
        else
        {
            Status = SplitEntryList(List, ListBytes, &LeftPart, &MedianOffset, &MedianLength, ViewIndex);
            if (NT_SUCCESS(Status))
            {
                Status = BuildIndexBufferImage(NewRight, RecordSize, Stride, OldVcns[1], Internal,
                                               List + MedianOffset + MedianLength,
                                               ListBytes - MedianOffset - MedianLength, FALSE, 0);
            }
            if (NT_SUCCESS(Status))
            {
                Status = BuildIndexBufferImage(NewLeft, RecordSize, Stride, OldVcns[0], Internal, List, LeftPart, TRUE,
                                               Internal
                                                   ? *GetSubnodeVCN(reinterpret_cast<PIndexEntry>(List + MedianOffset))
                                                   : 0);
            }
        }
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    while (NewCount < Count)
    {
        ULONGLONG Vcn;

        Status = SelectIndexRecordSlot(DirectoryFile, IndexName, RecordSize, AllocationUnit, &Vcn, &Ordinal);
        if (!NT_SUCCESS(Status))
            break;
        ASSERT(Vcn != OldVcns[0]);
        ASSERT(Vcn != OldVcns[1]);
        /* A written image has the update sequence in it and cannot be written again. */
        RtlCopyMemory(Image, NewCount == 0 ? NewRight : NewLeft, RecordSize);
        reinterpret_cast<PIndexBuffer>(Image)->VCN = Vcn;
        Status = WriteIndexNode(DiskVolume, DirectoryFile, IndexName, Vcn, AllocationUnit, RecordSize, Image);
        if (NT_SUCCESS(Status))
        {
            Status = SetIndexRecordBitmapBit(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Vcn,
                                             TRUE);
        }
        if (!NT_SUCCESS(Status))
            break;
        NewVcns[NewCount++] = Vcn;
    }
    if (!NT_SUCCESS(Status))
    {
        ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, NewVcns, NewCount);
        NewCount = 0;
        if (Status != STATUS_DISK_FULL && Status != STATUS_BUFFER_TOO_SMALL)
            goto Done;

        if (Count == 2 && !MoveSeparator)
        {
            Status = SplitAtShortestEntry(List, ListBytes, LeftBytes, Small == 1, Small == 0, Internal, RecordSize,
                                          Stride, OldVcns, NewLeft, NewRight, &MedianOffset, &MedianLength);
            if (!NT_SUCCESS(Status))
                goto Done;
        }
        if (Count == 1)
            Grown = 1 - Small;
        InPlace = TRUE;
        NewVcns[0] = Count == 1 ? OldVcns[Grown] : OldVcns[1];
        NewVcns[1] = OldVcns[0];
        reinterpret_cast<PIndexBuffer>(NewRight)->VCN = NewVcns[0];
        GrownWritten = TRUE;
        RtlCopyMemory(Image, Count == 1 || Grown == 1 ? NewRight : NewLeft, RecordSize);
        Status = WriteIndexNode(DiskVolume, DirectoryFile, IndexName, OldVcns[Grown], AllocationUnit, RecordSize,
                                Image);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    if (Count == 2)
    {
        Status = BuildPromotedEntry(List + MedianOffset, MedianLength, Internal, NewVcns[1], &Promoted,
                                    &PromotedLength);
    }
    if (NT_SUCCESS(Status))
    {
        ULONG ParentLevel = Level;
        ULONG Offset = SeparatorOffset;

        if (Count == 1 && Level != 0 && IsLastIndexEntry(ParentHeader, Separator) &&
            (NextIndexEntry(Separator)->Flags & INDEX_ENTRY_END))
        {
            /* The parent would have no name left, and neither has any node above it: the root links to the new node. */
            PAttribute RootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
            PIndexRootEx Root;
            PIndexEntry Link;

            Status = STATUS_FILE_CORRUPT_ERROR;
            if (RootAttribute && !RootAttribute->IsNonResident)
            {
                const ULONG RootLength = RootAttribute->Resident.DataLength;
                PUCHAR RootValue = new(PagedPool, TAG_BTREE) UCHAR[RootLength];

                Status = STATUS_INSUFFICIENT_RESOURCES;
                if (RootValue)
                {
                    RtlCopyMemory(RootValue, GetResidentDataPointer(RootAttribute), RootLength);
                    Root = reinterpret_cast<PIndexRootEx>(RootValue);
                    Status = FindChildLinkOffset(&Root->Header, Path[0], &Offset, ViewIndex);
                    if (NT_SUCCESS(Status))
                    {
                        Link = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(&Root->Header) + Offset);
                        ASSERT(Link->Flags & INDEX_ENTRY_END);
                        ASSERT(Offset == Root->Header.IndexOffset);
                        *GetSubnodeVCN(Link) = NewVcns[0];
                        Status = ReplaceIndexRootValue(DiskVolume, DirectoryFile, IndexName, RootValue, RootLength);
                    }
                    delete[] RootValue;
                }
            }
            if (NT_SUCCESS(Status))
            {
                ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Path, Level);
            }
        }
        else
        {
            Status = ReplaceIndexSeparator(DirectoryFile, IndexName, ViewIndex, RecordSize, AllocationUnit, Path,
                                           ParentLevel, Parent, Offset, Promoted, PromotedLength, NewVcns[0]);
        }
    }
    if (!NT_SUCCESS(Status))
    {
        /* These errors come before the write that switches over. After another one the new nodes may be in use. */
        if (Status == STATUS_DISK_FULL || Status == STATUS_BUFFER_TOO_SMALL || Status == STATUS_INSUFFICIENT_RESOURCES)
        {
            ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, NewVcns, NewCount);
            if (GrownWritten)
            {
                (void)WriteIndexNode(DiskVolume, DirectoryFile, IndexName, OldVcns[Grown], AllocationUnit, RecordSize,
                                     Grown == 0 ? Left : Right);
            }
            if (Status == STATUS_BUFFER_TOO_SMALL)
                Status = STATUS_DISK_FULL;
        }
        goto Done;
    }

    if (!InPlace)
    {
        ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, OldVcns, 2);
    }
    else if (Count == 1)
    {
        ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, OldVcns + Small, 1);
    }
    else
    {
        Status = WriteIndexNode(DiskVolume, DirectoryFile, IndexName, OldVcns[1 - Grown], AllocationUnit, RecordSize,
                                Grown == 1 ? NewLeft : NewRight);
    }

Done:
    if (Key)
        NtfsFreePool(Key);
    if (Middle)
        NtfsFreePool(Middle);
    if (Promoted)
        NtfsFreePool(Promoted);
    delete[] Buffer;
    return Status;
}

/*
 * Makes sure that the leaf with PathKey keeps a name when it loses one.
 * Joined is TRUE when the index has changed, which takes one step at a time.
 * OnlyNode is TRUE when this name is the last one of the whole index.
 */
NTSTATUS
Directory::PrepareIndexLeafRemoval(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ const IndexSearchKey* PathKey,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _Out_ PBOOLEAN Joined,
    _Out_ PBOOLEAN OnlyNode)
{
    const BOOLEAN ViewIndex = PathKey->CollationRule != ATTRDEF_COLLATION_FILENAME;
    const ULONG RootPrefix = FIELD_OFFSET(IndexRootEx, Header);
    const ULONG NodeBytes = RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader);
    PIndexNodeHeader Header;
    PIndexEntry LastReal, EndEntry;
    PAttribute RootAttribute;
    PUCHAR Parent = NULL;
    PUCHAR Image;
    ULONGLONG Path[64];
    ULONG ParentBytes;
    ULONG PathCount;
    BOOLEAN ParentHasNames;
    NTSTATUS Status;

    *Joined = FALSE;
    *OnlyNode = FALSE;
    Image = new(PagedPool, TAG_BTREE) UCHAR[RecordSize];
    if (!Image)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = FindIndexLeafPath(DirectoryFile, IndexName, PathKey, RecordSize, AllocationUnit, Image, Path,
                               RTL_NUMBER_OF(Path), &PathCount);
    if (!NT_SUCCESS(Status) || PathCount == 0)
        goto Done;

    RootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
    ParentBytes = RootAttribute->Resident.DataLength;
    Parent = new(PagedPool, TAG_BTREE) UCHAR[ParentBytes > RecordSize ? ParentBytes : RecordSize];
    if (!Parent)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    RtlCopyMemory(Parent, GetResidentDataPointer(RootAttribute), ParentBytes);
    ParentBytes -= RootPrefix;
    Status = FindTrailingIndexEntries(&reinterpret_cast<PIndexRootEx>(Parent)->Header, ParentBytes, ViewIndex,
                                      &LastReal, &EndEntry);
    if (!NT_SUCCESS(Status))
        goto Done;
    ParentHasNames = LastReal != NULL;
    *OnlyNode = !ParentHasNames;

    for (ULONG Level = 0; Level < PathCount; Level++)
    {
        Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Path[Level], Image);
        Header = &reinterpret_cast<PIndexBuffer>(Image)->IndexHeader;
        if (NT_SUCCESS(Status))
            Status = FindTrailingIndexEntries(Header, NodeBytes, ViewIndex, &LastReal, &EndEntry);
        if (!NT_SUCCESS(Status))
            goto Done;
        if (ParentHasNames && IsLastIndexEntry(Header, LastReal))
        {
            *OnlyNode = FALSE;
            Status = JoinIndexNodes(DirectoryFile, IndexName, ViewIndex, RecordSize, AllocationUnit, Path, Level,
                                    ParentBytes, Parent, FALSE);
            *Joined = NT_SUCCESS(Status);
            goto Done;
        }
        ParentHasNames = LastReal != NULL;
        if (Level + 1 < PathCount && ParentHasNames)
            *OnlyNode = FALSE;
        RtlCopyMemory(Parent, Image, RecordSize);
        ParentBytes = NodeBytes;
    }

Done:
    if (!NT_SUCCESS(Status))
        *OnlyNode = FALSE;
    delete[] Parent;
    delete[] Image;
    return Status;
}

/*
 * Without a free place a name of an upper node can only go when the name that
 * takes its place fits there. This moves it one level down instead, and a
 * short name up.
 */
NTSTATUS
Directory::MoveIndexSeparatorDown(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ const IndexSearchKey* SearchKey)
{
    const ULONG RecordSize = BytesPerIndexRecord(DiskVolume);
    const ULONG ClusterSize = BytesPerCluster(DiskVolume);
    const ULONGLONG AllocationUnit = RecordSize < ClusterSize ? DiskVolume->BytesPerSector : ClusterSize;
    const BOOLEAN ViewIndex = SearchKey->CollationRule != ATTRDEF_COLLATION_FILENAME;
    PAttribute RootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
    PIndexNodeHeader Header;
    PIndexEntry Entry;
    PUCHAR Parent;
    ULONGLONG Path[64];
    ULONGLONG ChildVcn;
    ULONG HeaderBytes;
    ULONG Offset;
    ULONG Level;
    BOOLEAN Descend;
    BOOLEAN FoundExact;
    NTSTATUS Status;

    if (!RootAttribute || RootAttribute->IsNonResident ||
        RootAttribute->Resident.DataLength < FIELD_OFFSET(IndexRootEx, Header) + sizeof(IndexNodeHeader))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    HeaderBytes = RootAttribute->Resident.DataLength;
    Parent = new(PagedPool, TAG_BTREE) UCHAR[HeaderBytes > RecordSize ? HeaderBytes : RecordSize];
    if (!Parent)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Parent, GetResidentDataPointer(RootAttribute), HeaderBytes);
    HeaderBytes -= FIELD_OFFSET(IndexRootEx, Header);
    Header = &reinterpret_cast<PIndexRootEx>(Parent)->Header;

    Status = STATUS_FILE_CORRUPT_ERROR;
    for (Level = 0; Level < RTL_NUMBER_OF(Path); Level++)
    {
        Status = NtfsFindIndexInsertionPoint(DiskVolume, Header, HeaderBytes, SearchKey, &Offset, &ChildVcn, &Descend,
                                             &FoundExact);
        if (!NT_SUCCESS(Status))
            break;
        Entry = reinterpret_cast<PIndexEntry>(reinterpret_cast<PUCHAR>(Header) + Offset);
        if (FoundExact ? !(Entry->Flags & INDEX_ENTRY_NODE) : !Descend)
        {
            Status = STATUS_DISK_FULL;
            break;
        }
        Path[Level] = FoundExact ? *GetSubnodeVCN(Entry) : ChildVcn;
        if (FoundExact)
        {
            Status = JoinIndexNodes(DirectoryFile, IndexName, ViewIndex, RecordSize, AllocationUnit, Path, Level,
                                    HeaderBytes, Parent, TRUE);
            break;
        }
        Status = ReadIndexNode(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, ChildVcn, Parent);
        if (!NT_SUCCESS(Status))
            break;
        Header = &reinterpret_cast<PIndexBuffer>(Parent)->IndexHeader;
        HeaderBytes = RecordSize - FIELD_OFFSET(IndexBuffer, IndexHeader);
        Status = STATUS_FILE_CORRUPT_ERROR;
    }
    delete[] Parent;
    return Status;
}

/* The last name of an index with nodes goes: one write leaves an empty root, and then the nodes are freed. */
NTSTATUS
Directory::EmptyIndexRoot(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG RecordSize,
    _In_ ULONGLONG AllocationUnit,
    _In_reads_(PathCount) const ULONGLONG* Path,
    _In_ ULONG PathCount)
{
    PAttribute RootAttribute = DirectoryFile->GetAttribute(TypeIndexRoot, const_cast<PWSTR>(IndexName));
    UCHAR List[FIELD_OFFSET(IndexEntry, IndexStream)] = {};
    PIndexEntry EndEntry = reinterpret_cast<PIndexEntry>(List);
    PUCHAR RootValue;
    ULONG RootLength;
    NTSTATUS Status;

    if (!RootAttribute || RootAttribute->IsNonResident)
        return STATUS_FILE_CORRUPT_ERROR;
    EndEntry->EntryLength = sizeof(List);
    EndEntry->Flags = INDEX_ENTRY_END;
    Status = BuildRootValueFromList(reinterpret_cast<PIndexRootEx>(GetResidentDataPointer(RootAttribute)), List,
                                    sizeof(List), FALSE, &RootValue, &RootLength);
    if (NT_SUCCESS(Status))
        Status = ReplaceIndexRootValue(DiskVolume, DirectoryFile, IndexName, RootValue, RootLength);
    if (NT_SUCCESS(Status))
        ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, RecordSize, AllocationUnit, Path, PathCount);
    delete[] RootValue;
    return Status;
}

NTSTATUS
Directory::RemoveFileFromDirectory(
    _In_ PFileRecord DirectoryFile,
    _In_ ULONGLONG FileReference,
    _In_ PUNICODE_STRING Name)
{
    IndexSearchKey Key = { ATTRDEF_COLLATION_FILENAME, Name, NULL, 0, FALSE };

    if (!DirectoryFile || !DirectoryFile->Header ||
        !Name || Name->Length == 0 ||
        !(DirectoryFile->Header->Flags & FR_IS_DIRECTORY))
    {
        return STATUS_INVALID_PARAMETER;
    }
    Key.CaseSensitive = DirectoryFile->IsCaseSensitiveDirectory();
    return RemoveIndexEntry(DirectoryFile,
                            NtfsI30Name,
                            TypeFileName,
                            &Key,
                            FileReference);
}

NTSTATUS
Directory::RemoveIndexEntry(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG IndexedAttributeType,
    _In_ const IndexSearchKey* SearchKey,
    _In_ ULONGLONG FileReference)
{
    BOOLEAN Joined;
    NTSTATUS Status;

    /* Each round that joins nodes leaves fewer of them or names enough in both, so a few rounds do on a sound index. */
    for (ULONG Round = 0; Round < 256; Round++)
    {
        Status = RemoveIndexEntryOnce(DirectoryFile, IndexName, IndexedAttributeType, SearchKey, FileReference,
                                      &Joined);
        ASSERT(!Joined || NT_SUCCESS(Status));
        if (Joined)
            continue;
        if (Status != STATUS_DISK_FULL && Status != STATUS_BUFFER_TOO_SMALL)
            return Status;
        Status = MoveIndexSeparatorDown(DirectoryFile, IndexName, SearchKey);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_FILE_CORRUPT_ERROR;
}

NTSTATUS
Directory::RemoveIndexEntryOnce(
    _In_ PFileRecord DirectoryFile,
    _In_ PCWSTR IndexName,
    _In_ ULONG IndexedAttributeType,
    _In_ const IndexSearchKey* SearchKey,
    _In_ ULONGLONG FileReference,
    _Out_ PBOOLEAN Joined)
{
    IndexSearchKey Key = *SearchKey;
    PAttribute IndexRootAttribute;
    PIndexRootEx IndexRoot;
    PIndexEntry Matched;
    PIndexEntry Replacement = NULL;
    PIndexEntry MaxKey = NULL;
    PUCHAR NodeImage = NULL;
    PUCHAR RootValue = NULL;
    PUCHAR Scratch = NULL;
    IndexSubtreeMaximum* Maximum = NULL;
    PUCHAR MaximumImage = NULL;
    PNtfsLookupSlot Pinned = NULL;
    ULONG MatchOffset;
    ULONG MaxKeyLength = 0;
    ULONG ReplacementLength = 0;
    ULONG IndexRecordSize;
    ULONG VisitedCount = 0;
    ULONGLONG ChildVcn;
    ULONGLONG RemovedChild;
    ULONGLONG ReplacementChild;
    ULONGLONG VisitedVcns[64];
    ULONGLONG AllocationUnit;
    BOOLEAN Descend;
    BOOLEAN FoundExact = FALSE;
    BOOLEAN MatchedInRoot;
    BOOLEAN MatchedInternal;
    BOOLEAN EntryCommitted = FALSE;
    BOOLEAN OnlyNode = FALSE;
    NTSTATUS TimestampStatus;
    NTSTATUS Status;

    *Joined = FALSE;
    if (!DiskVolume || !DirectoryFile ||
        !DirectoryFile->Header ||
        !DirectoryFile->Data ||
        DiskVolume->IsReadOnly)
    {
        return STATUS_INVALID_PARAMETER;
    }

    IndexRootAttribute =
        DirectoryFile->GetAttribute(
            TypeIndexRoot,
            const_cast<PWSTR>(IndexName));
    if (!IndexRootAttribute ||
        IndexRootAttribute->IsNonResident ||
        IndexRootAttribute->
            Resident.DataLength <
                FIELD_OFFSET(IndexRootEx,
                             Header) +
                sizeof(IndexNodeHeader))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    IndexRoot =
        reinterpret_cast<PIndexRootEx>(
            GetResidentDataPointer(
                IndexRootAttribute));
    IndexRecordSize =
        BytesPerIndexRecord(DiskVolume);
    if (IndexRecordSize == 0 ||
        IndexRoot->AttributeType !=
            IndexedAttributeType ||
        IndexRoot->CollationRule !=
            Key.CollationRule)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    AllocationUnit =
        IndexRecordSize <
            BytesPerCluster(DiskVolume)
            ? DiskVolume->BytesPerSector
            : BytesPerCluster(DiskVolume);
    if (AllocationUnit == 0 ||
        IndexRecordSize % AllocationUnit != 0)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }

    Status = NtfsFindIndexInsertionPoint(
        DiskVolume,
        &IndexRoot->Header,
        IndexRootAttribute->
            Resident.DataLength -
            FIELD_OFFSET(IndexRootEx, Header),
        &Key,
        &MatchOffset,
        &ChildVcn,
        &Descend,
        &FoundExact);
    if (!NT_SUCCESS(Status))
        return Status;
    MatchedInRoot = FoundExact;

    NodeImage =
        new(PagedPool, TAG_BTREE)
            UCHAR[IndexRecordSize];
    if (!NodeImage)
        return STATUS_INSUFFICIENT_RESOURCES;

    while (!FoundExact)
    {
        PIndexBuffer NodeBuffer;

        if (!Descend)
        {
            Status = STATUS_NOT_FOUND;
            goto Done;
        }
        if (VisitedCount ==
            RTL_NUMBER_OF(VisitedVcns))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        for (ULONG Index = 0;
             Index < VisitedCount;
             Index++)
        {
            if (VisitedVcns[Index] == ChildVcn)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
        }
        VisitedVcns[VisitedCount++] = ChildVcn;

        Status = PinIndexNode(
            DiskVolume,
            DirectoryFile,
            IndexName,
            IndexRecordSize,
            AllocationUnit,
            ChildVcn,
            &Pinned);
        if (!NT_SUCCESS(Status))
            goto Done;
        NodeBuffer =
            reinterpret_cast<PIndexBuffer>(
                Pinned->Buffer);
        Descend = FALSE;
        Status = NtfsFindIndexInsertionPoint(
            DiskVolume,
            &NodeBuffer->IndexHeader,
            IndexRecordSize -
                FIELD_OFFSET(IndexBuffer,
                             IndexHeader),
            &Key,
            &MatchOffset,
            &ChildVcn,
            &Descend,
            &FoundExact,
            &Pinned->Table);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    /* Only the node holding the entry changes: it is edited in a copy of its own. */
    if (Pinned)
    {
        RtlCopyMemory(NodeImage, Pinned->Buffer, IndexRecordSize);
        DiskVolume->ReleaseLookupSlot(Pinned);
        Pinned = NULL;
    }

    /* MatchOffset addresses the entry inside its owning node header. */
    Matched = MatchedInRoot
        ? reinterpret_cast<PIndexEntry>(
              reinterpret_cast<PUCHAR>(
                  &IndexRoot->Header) +
              MatchOffset)
        : reinterpret_cast<PIndexEntry>(
              reinterpret_cast<PUCHAR>(
                  &reinterpret_cast<PIndexBuffer>(
                      NodeImage)->IndexHeader) +
              MatchOffset);
    if (Key.CollationRule == ATTRDEF_COLLATION_FILENAME &&
        Matched->Data.Directory.IndexedFile !=
        FileReference)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    MatchedInternal =
        !!(Matched->Flags & INDEX_ENTRY_NODE);
    RemovedChild = MatchedInternal
        ? *GetSubnodeVCN(Matched)
        : 0;

    if (!MatchedInternal)
    {
        /* Leaf removal: cut the entry where it stands. */
        if (MatchedInRoot)
        {
            ULONG RootPrefix =
                FIELD_OFFSET(IndexRootEx,
                             Header);
            ULONG ValueLength =
                IndexRootAttribute->
                    Resident.DataLength;

            RootValue =
                new(PagedPool, TAG_BTREE)
                    UCHAR[ValueLength];
            if (!RootValue)
            {
                Status =
                    STATUS_INSUFFICIENT_RESOURCES;
                goto Done;
            }
            RtlCopyMemory(RootValue,
                          IndexRoot,
                          ValueLength);
            CutEntryInNodeHeader(
                &reinterpret_cast<PIndexRootEx>(
                    RootValue)->Header,
                MatchOffset,
                Matched->EntryLength);
            reinterpret_cast<PIndexRootEx>(
                RootValue)->
                    Header.AllocatedSize =
                reinterpret_cast<PIndexRootEx>(
                    RootValue)->
                        Header.TotalIndexSize;
            Status = ReplaceIndexRootValue(
                DiskVolume,
                DirectoryFile,
                IndexName,
                RootValue,
                RootPrefix +
                    reinterpret_cast<
                        PIndexRootEx>(
                            RootValue)->
                        Header.TotalIndexSize);
        }
        else
        {
            PIndexBuffer NodeBuffer =
                reinterpret_cast<PIndexBuffer>(
                    NodeImage);

            if (MatchOffset == NodeBuffer->IndexHeader.IndexOffset &&
                (NextIndexEntry(Matched)->Flags & INDEX_ENTRY_END))
            {
                Status = PrepareIndexLeafRemoval(DirectoryFile, IndexName, &Key, IndexRecordSize, AllocationUnit,
                                                 Joined, &OnlyNode);
                if (*Joined || !NT_SUCCESS(Status))
                    goto Done;
            }
            if (OnlyNode)
            {
                Status = EmptyIndexRoot(DirectoryFile, IndexName, IndexRecordSize, AllocationUnit, VisitedVcns,
                                        VisitedCount);
            }
            else
            {
                CutEntryInNodeHeader(&NodeBuffer->IndexHeader, MatchOffset, Matched->EntryLength);
                Status = WriteIndexNode(DiskVolume, DirectoryFile, IndexName, VisitedVcns[VisitedCount - 1],
                                        AllocationUnit, IndexRecordSize, NodeImage);
            }
        }
        if (!NT_SUCCESS(Status))
            goto Done;
        EntryCommitted = TRUE;
        goto TouchDirectory;
    }

    /*
     * Internal removal: pull the collation maximum out of the entry's
     * subtree as the replacement key. A keyless subtree is released
     * whole and the entry simply disappears.
     */
    Maximum = new(PagedPool, TAG_BTREE) IndexSubtreeMaximum;
    MaximumImage = new(PagedPool, TAG_BTREE) UCHAR[IndexRecordSize];
    if (!Maximum || !MaximumImage)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    Status = FindSubtreeMaximum(DiskVolume, DirectoryFile, IndexName, IndexRecordSize, AllocationUnit, RemovedChild,
                                SearchKey->CollationRule != ATTRDEF_COLLATION_FILENAME, MaximumImage, Maximum,
                                &MaxKey, &MaxKeyLength);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (!Maximum->Found || Maximum->LeafEmptied)
    {
        Status = PrepareIndexLeafRemoval(DirectoryFile, IndexName, &Key, IndexRecordSize, AllocationUnit, Joined,
                                         &OnlyNode);
        if (*Joined || !NT_SUCCESS(Status))
            goto Done;
        ASSERT(!OnlyNode);
    }
    if (Maximum->Found)
    {
        Status = CopySubtreePath(DiskVolume, DirectoryFile, IndexName, IndexRecordSize, AllocationUnit,
                                 SearchKey->CollationRule != ATTRDEF_COLLATION_FILENAME, MaximumImage, Maximum,
                                 &ReplacementChild);
        if (Status == STATUS_DISK_FULL || Status == STATUS_BUFFER_TOO_SMALL)
        {
            /* Without a free place the key is for a moment in both nodes, and never in none. */
            NtfsFreePool(MaxKey);
            MaxKey = NULL;
            Status = FindSubtreeMaximum(DiskVolume, DirectoryFile, IndexName, IndexRecordSize, AllocationUnit,
                                        RemovedChild, SearchKey->CollationRule != ATTRDEF_COLLATION_FILENAME,
                                        MaximumImage, Maximum, &MaxKey, &MaxKeyLength);
            ReplacementChild = RemovedChild;
        }
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = BuildPromotedEntry(
            reinterpret_cast<PUCHAR>(MaxKey),
            MaxKeyLength,
            FALSE,
            ReplacementChild,
            &Replacement,
            &ReplacementLength);
        if (!NT_SUCCESS(Status))
            goto Done;
    }

    if (MatchedInRoot)
    {
        ULONG ListBytes;
        ULONG ScratchCapacity =
            IndexRecordSize + 4096;

        /*
         * The subtree writes above may have moved record attributes;
         * refresh the root and relocate the matched entry.
         */
        IndexRootAttribute =
            DirectoryFile->GetAttribute(
                TypeIndexRoot,
                const_cast<PWSTR>(IndexName));
        if (!IndexRootAttribute ||
            IndexRootAttribute->IsNonResident)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
        IndexRoot =
            reinterpret_cast<PIndexRootEx>(
                GetResidentDataPointer(
                    IndexRootAttribute));
        Status = FindChildLinkOffset(
            &IndexRoot->Header,
            RemovedChild,
            &MatchOffset,
            Key.CollationRule != ATTRDEF_COLLATION_FILENAME);
        if (!NT_SUCCESS(Status))
            goto Done;
        Matched =
            reinterpret_cast<PIndexEntry>(
                reinterpret_cast<PUCHAR>(
                    &IndexRoot->Header) +
                MatchOffset);

        Scratch =
            new(PagedPool, TAG_BTREE)
                UCHAR[ScratchCapacity];
        if (!Scratch)
        {
            Status =
                STATUS_INSUFFICIENT_RESOURCES;
            goto Done;
        }
        {
            ULONG ListStart =
                IndexRoot->Header.IndexOffset;
            ULONG ListEnd =
                IndexRoot->Header.TotalIndexSize;
            ULONG Prefix =
                MatchOffset - ListStart;
            ULONG Tail =
                ListEnd - MatchOffset -
                Matched->EntryLength;

            if (ListEnd - ListStart -
                    Matched->EntryLength +
                    ReplacementLength >
                ScratchCapacity)
            {
                Status =
                    STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            RtlCopyMemory(
                Scratch,
                reinterpret_cast<PUCHAR>(
                    &IndexRoot->Header) +
                    ListStart,
                Prefix);
            if (Replacement)
            {
                RtlCopyMemory(
                    Scratch + Prefix,
                    Replacement,
                    ReplacementLength);
            }
            RtlCopyMemory(
                Scratch + Prefix +
                    ReplacementLength,
                reinterpret_cast<PUCHAR>(
                    &IndexRoot->Header) +
                    MatchOffset +
                    Matched->EntryLength,
                Tail);
            ListBytes =
                Prefix + ReplacementLength +
                Tail;
        }

        Status = BuildRootValueFromList(
            IndexRoot,
            Scratch,
            ListBytes,
            TRUE,
            &RootValue,
            &ReplacementLength /* reused */);
        if (!NT_SUCCESS(Status))
            goto Done;
        Status = ReplaceIndexRootValue(
            DiskVolume,
            DirectoryFile,
            IndexName,
            RootValue,
            ReplacementLength);
        if (Status == STATUS_BUFFER_TOO_SMALL)
        {
            Status = PushDownRoot(
                DiskVolume,
                DirectoryFile,
                IndexName,
                IndexRoot,
                Scratch,
                ListBytes,
                TRUE,
                IndexRecordSize,
                AllocationUnit);
        }
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    else
    {
        PIndexBuffer NodeBuffer =
            reinterpret_cast<PIndexBuffer>(
                NodeImage);

        CutEntryInNodeHeader(
            &NodeBuffer->IndexHeader,
            MatchOffset,
            Matched->EntryLength);
        if (Replacement)
        {
            Status = SplitAndPromote(
                DiskVolume,
                DirectoryFile,
                IndexName,
                Key.CollationRule != ATTRDEF_COLLATION_FILENAME,
                IndexRecordSize,
                AllocationUnit,
                VisitedVcns,
                VisitedCount,
                NodeImage,
                MatchOffset,
                Replacement,
                ReplacementLength);
        }
        else
        {
            Status = WriteIndexNode(
                DiskVolume,
                DirectoryFile,
                IndexName,
                VisitedVcns[VisitedCount - 1],
                AllocationUnit,
                IndexRecordSize,
                NodeImage);
        }
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    EntryCommitted = TRUE;
    {
        ULONG FirstUnused = 0;

        if (Maximum->Found && Maximum->FreshCount == 0)
        {
            FirstUnused = Maximum->ChangedLevel + 1;
            Status = WriteIndexNode(DiskVolume, DirectoryFile, IndexName, Maximum->Path[Maximum->ChangedLevel],
                                    AllocationUnit, IndexRecordSize, MaximumImage);
            if (!NT_SUCCESS(Status))
            {
                DPRINT1("Index entry was removed but its replacement is still below it too: 0x%lx.\n", Status);
                FirstUnused = Maximum->PathCount;
            }
        }
        ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, IndexRecordSize, AllocationUnit,
                          Maximum->Path + FirstUnused, Maximum->PathCount - FirstUnused);
    }

TouchDirectory:
    if (EntryCommitted)
    {
        TimestampStatus =
            Key.CollationRule == ATTRDEF_COLLATION_FILENAME
            ? DirectoryFile->TouchDirectory()
            : STATUS_SUCCESS;
        if (!NT_SUCCESS(TimestampStatus))
        {
            DPRINT1(
                "Directory entry was removed but "
                "timestamp update failed: 0x%lx.\n",
                TimestampStatus);
        }
        Status = STATUS_SUCCESS;
    }

Done:
    if (Pinned)
        DiskVolume->ReleaseLookupSlot(Pinned);
    if (!EntryCommitted && Maximum && (Status == STATUS_DISK_FULL || Status == STATUS_BUFFER_TOO_SMALL))
    {
        /* These come before the write that would link the new nodes, so nothing names them. */
        ReleaseIndexNodes(DiskVolume, DirectoryFile, IndexName, IndexRecordSize, AllocationUnit, Maximum->Fresh,
                          Maximum->FreshCount);
    }
    delete Maximum;
    delete[] MaximumImage;
    if (MaxKey)
        NtfsFreePool(MaxKey);
    if (Replacement)
        NtfsFreePool(Replacement);
    delete[] Scratch;
    delete[] RootValue;
    delete[] NodeImage;
    return Status;
}
