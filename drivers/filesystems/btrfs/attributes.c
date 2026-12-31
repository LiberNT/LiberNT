/*
 * PROJECT:     LiberNT Btrfs
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Read and update the Btrfs DOS attributes
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include "btrfsp.h"

static const CHAR DosName[] = "user.DOSATTRIB";

static BTRFS_KEY
BtrfsDosKey(_In_ ULONGLONG Inode)
{
    BTRFS_KEY Key;

    Key.ObjectId = Inode;
    Key.Type = BTRFS_XATTR_ITEM_KEY;
    Key.Offset = BtrfsNameHash(DosName, sizeof(DosName) - 1);
    return Key;
}

static NTSTATUS
BtrfsFindDosRecord(
    _In_reads_bytes_(Size) const UCHAR *Data,
    _In_ ULONG Size,
    _Out_ PULONG Offset,
    _Out_ PULONG Length,
    _Out_ PULONG Value)
{
    ULONG Pos = 0;

    *Offset = Size;
    *Length = 0;
    *Value = 0;
    while (Pos < Size)
    {
        const BTRFS_DIR_ITEM *Entry;
        ULONG Bytes;

        if (Size - Pos < BTRFS_DIR_ITEM_FIXED_SIZE) return STATUS_FILE_CORRUPT_ERROR;
        Entry = (const BTRFS_DIR_ITEM *)(Data + Pos);
        Bytes = BTRFS_DIR_ITEM_FIXED_SIZE + Entry->NameLength + Entry->DataLength;
        if (Bytes > Size - Pos) return STATUS_FILE_CORRUPT_ERROR;
        if (Entry->NameLength == sizeof(DosName) - 1 &&
            RtlCompareMemory(Entry->Name, DosName, sizeof(DosName) - 1) == sizeof(DosName) - 1)
        {
            const CHAR *Hex = Entry->Name + Entry->NameLength;
            ULONG Index, Count = Entry->DataLength;

            if (*Length != 0 || Count < 3 || Hex[0] != '0' || (Hex[1] != 'x' && Hex[1] != 'X'))
                return STATUS_NOT_SUPPORTED;
            if (Hex[Count - 1] == '\0') Count--;
            if (Count < 3 || Count > 10) return STATUS_NOT_SUPPORTED;
            for (Index = 2; Index < Count; Index++)
            {
                UCHAR Digit = Hex[Index];

                if (Digit >= '0' && Digit <= '9') Digit -= '0';
                else if (Digit >= 'a' && Digit <= 'f') Digit = Digit - 'a' + 10;
                else if (Digit >= 'A' && Digit <= 'F') Digit = Digit - 'A' + 10;
                else return STATUS_NOT_SUPPORTED;
                *Value = (*Value << 4) | Digit;
            }
            *Offset = Pos;
            *Length = Bytes;
        }
        Pos += Bytes;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
BtrfsReadDosAttributes(_In_ PBTRFS_VCB Vcb, _In_ const BTRFS_ROOT *Root, _In_ ULONGLONG Inode, _Inout_ PULONG Attributes)
{
    BTRFS_KEY Key = BtrfsDosKey(Inode);
    BTRFS_PATH Path;
    NTSTATUS Status;

    BtrfsAcquireTreeShared(Vcb);
    Status = BtrfsSearch(Vcb, Root, &Key, &Path);
    if (NT_SUCCESS(Status) && BtrfsCompareKeys(&BtrfsPathItem(&Path)->Key, &Key) == 0)
    {
        ULONG Size, Offset, Length, Value;
        const UCHAR *Data = BtrfsPathItemData(Vcb, &Path, &Size);

        Status = Data ? BtrfsFindDosRecord(Data, Size, &Offset, &Length, &Value) : STATUS_FILE_CORRUPT_ERROR;
        if (NT_SUCCESS(Status) && Length)
            *Attributes = (*Attributes & ~BTRFS_DOS_ATTRIBUTES) | (Value & BTRFS_DOS_ATTRIBUTES);
    }
    BtrfsReleasePath(Vcb, &Path);
    BtrfsReleaseTree(Vcb);
    return Status == STATUS_NOT_FOUND || Status == STATUS_NOT_SUPPORTED ? STATUS_SUCCESS : Status;
}

NTSTATUS
BtrfsWriteDosAttributesInode(
    _In_ PBTRFS_VCB Vcb,
    _In_ const BTRFS_ROOT *Root,
    _In_ ULONGLONG Inode,
    _In_ ULONG BaseAttributes,
    _In_ ULONG Attributes)
{
    static const CHAR Hex[] = "0123456789abcdef";
    PBTRFS_LIVE_ROOT Live = BtrfsLiveRoot(Vcb, Root->Id);
    BTRFS_KEY Key = BtrfsDosKey(Inode);
    BTRFS_PATH Path;
    const UCHAR *Data = NULL;
    ULONG Size = 0, Offset = 0, Length = 0, Value = BaseAttributes, Index;
    ULONG RecordSize = BTRFS_DIR_ITEM_FIXED_SIZE + sizeof(DosName) - 1 + 10;
    PBTRFS_DIR_ITEM Record;
    PUCHAR Buffer;
    NTSTATUS Status;

    ASSERT(ExIsResourceAcquiredExclusiveLite(&Vcb->TreeLock));
    if (Live == NULL) return STATUS_FILE_CORRUPT_ERROR;

    Status = BtrfsSearch(Vcb, Root, &Key, &Path);
    if (NT_SUCCESS(Status) && BtrfsCompareKeys(&BtrfsPathItem(&Path)->Key, &Key) == 0)
    {
        ULONG Stored;

        Data = BtrfsPathItemData(Vcb, &Path, &Size);
        Status = Data ? BtrfsFindDosRecord(Data, Size, &Offset, &Length, &Stored) : STATUS_FILE_CORRUPT_ERROR;
        if (NT_SUCCESS(Status) && Length) Value = Stored;
    }
    if (!NT_SUCCESS(Status) && Status != STATUS_NOT_FOUND)
    {
        BtrfsReleasePath(Vcb, &Path);
        return Status;
    }

    Buffer = ExAllocatePoolUninitialized(PagedPool, Size - Length + RecordSize, TAG_BTRFS);
    if (Buffer == NULL)
    {
        BtrfsReleasePath(Vcb, &Path);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Offset) RtlCopyMemory(Buffer, Data, Offset);
    if (Size > Offset + Length)
        RtlCopyMemory(Buffer + Offset + RecordSize, Data + Offset + Length, Size - Offset - Length);
    BtrfsReleasePath(Vcb, &Path);

    Value = (Value & ~(BTRFS_DOS_ATTRIBUTES | FILE_ATTRIBUTE_NORMAL)) | (Attributes & BTRFS_DOS_ATTRIBUTES);
    Record = (PBTRFS_DIR_ITEM)(Buffer + Offset);
    RtlZeroMemory(Record, BTRFS_DIR_ITEM_FIXED_SIZE);
    Record->TransId = Vcb->TransId;
    Record->NameLength = sizeof(DosName) - 1;
    Record->DataLength = 10;
    Record->Type = BTRFS_FT_XATTR;
    RtlCopyMemory(Record->Name, DosName, Record->NameLength);
    Record->Name[Record->NameLength] = '0';
    Record->Name[Record->NameLength + 1] = 'x';
    for (Index = 0; Index < 8; Index++)
        Record->Name[Record->NameLength + 2 + Index] = Hex[(Value >> (28 - Index * 4)) & 15];

    if (Size)
        Status = BtrfsUpdateItem(Vcb, Live, &Key, Buffer, Size - Length + RecordSize);
    else
        Status = BtrfsInsertItem(Vcb, Live, &Key, Buffer, RecordSize, NULL);
    ExFreePoolWithTag(Buffer, TAG_BTRFS);
    return Status;
}

NTSTATUS
BtrfsWriteDosAttributes(_In_ PBTRFS_FCB Fcb, _In_ ULONG Attributes)
{
    return BtrfsWriteDosAttributesInode(Fcb->Vcb, &Fcb->Root, Fcb->Inode, Fcb->Attributes, Attributes);
}
