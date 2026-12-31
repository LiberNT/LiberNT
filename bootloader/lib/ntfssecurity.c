/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Writable NTFS volumes: security descriptors of new files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <bl.h>
#include "ntfsvol.h"

#define NV_SD_HEAD            0x14
#define NV_SD_CONTROL         0x02
#define NV_SD_OWNER           0x04
#define NV_SD_GROUP           0x08
#define NV_SD_DACL            0x10
#define NV_SD_LIMIT           0x10000
#define NV_ACL_HEAD           8
#define NV_ACE_FIXED          8
#define NV_SID_LIMIT          68

#define NV_CONTROL_DACL       0x0004
#define NV_CONTROL_INHERITED  0x0400
#define NV_CONTROL_RELATIVE   0x8000

#define NV_ACE_ALLOW          0
#define NV_ACE_DENY           1
#define NV_ACE_FOR_FILES      0x01
#define NV_ACE_FOR_FOLDERS    0x02
#define NV_ACE_ONE_LEVEL      0x04
#define NV_ACE_INHERIT_ONLY   0x08
#define NV_ACE_INHERITED      0x10

#define NV_GENERIC_ALL        0x10000000
#define NV_GENERIC_EXECUTE    0x20000000
#define NV_GENERIC_WRITE      0x40000000
#define NV_GENERIC_READ       0x80000000
#define NV_FILE_ALL           0x001F01FF
#define NV_FILE_READ          0x00120089
#define NV_FILE_WRITE         0x00120116
#define NV_FILE_EXECUTE       0x001200A0

#define NV_SDS_BLOCK          0x40000
#define NV_SDS_HEAD           0x14

static const UCHAR NvAccounts[][16] =
{
    {1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0},
    {1, 1, 0, 0, 0, 0, 0, 5, 18, 0, 0, 0},
    {1, 2, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0, 0x20, 2, 0, 0}
};

static const UCHAR NvCreatorOwner[12] = {1, 1, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0};
static const UCHAR NvCreatorGroup[12] = {1, 1, 0, 0, 0, 0, 0, 3, 1, 0, 0, 0};

static
ULONG
NvSidLength(
    _In_ const UCHAR* Sid)
{
    return 8 + Sid[1] * 4;
}

ULONG
NvPutAce(
    _Out_ PUCHAR Target,
    _In_ ULONG Flags,
    _In_ ULONG Access,
    _In_ ULONG Account)
{
    ULONG SidLength = NvSidLength(NvAccounts[Account]);

    Target[0] = NV_ACE_ALLOW;
    Target[1] = (UCHAR)Flags;
    NvPut(Target + 2, 2, NV_ACE_FIXED + SidLength);
    NvPut(Target + 4, 4, Access);
    RtlCopyMemory(Target + NV_ACE_FIXED, NvAccounts[Account], SidLength);
    return NV_ACE_FIXED + SidLength;
}

ULONG
NvBuildSecurity(
    _Out_writes_bytes_(Limit) PUCHAR Target,
    _In_ ULONG Limit,
    _In_reads_bytes_(AceLength) const UCHAR* Aces,
    _In_ ULONG AceLength,
    _In_ ULONG AceCount,
    _In_ ULONG Control,
    _In_ BOOLEAN OwnedBySystem)
{
    const UCHAR* Owner = NvAccounts[OwnedBySystem ? NV_ACCOUNT_SYSTEM : NV_ACCOUNT_ADMINISTRATORS];
    const UCHAR* Group = NvAccounts[OwnedBySystem ? NV_ACCOUNT_ADMINISTRATORS : NV_ACCOUNT_SYSTEM];
    ULONG OwnerAt = NV_SD_HEAD + NV_ACL_HEAD + AceLength;
    ULONG GroupAt = OwnerAt + NvSidLength(Owner);
    ULONG Length = GroupAt + NvSidLength(Group);

    if (Length > Limit || NV_ACL_HEAD + AceLength > 0xFFFF)
        return 0;

    RtlZeroMemory(Target, NV_SD_HEAD + NV_ACL_HEAD);
    Target[0] = 1;
    NvPut(Target + NV_SD_CONTROL, 2, Control | NV_CONTROL_DACL | NV_CONTROL_RELATIVE);
    NvPut(Target + NV_SD_OWNER, 4, OwnerAt);
    NvPut(Target + NV_SD_GROUP, 4, GroupAt);
    NvPut(Target + NV_SD_DACL, 4, NV_SD_HEAD);
    Target[NV_SD_HEAD] = 2;
    NvPut(Target + NV_SD_HEAD + 2, 2, NV_ACL_HEAD + AceLength);
    NvPut(Target + NV_SD_HEAD + 4, 2, AceCount);
    RtlCopyMemory(Target + NV_SD_HEAD + NV_ACL_HEAD, Aces, AceLength);
    RtlCopyMemory(Target + OwnerAt, Owner, NvSidLength(Owner));
    RtlCopyMemory(Target + GroupAt, Group, NvSidLength(Group));
    return Length;
}

static
ULONG
NvMapAccess(
    _In_ ULONG Access)
{
    if ((Access & NV_GENERIC_ALL) != 0)
        Access |= NV_FILE_ALL;
    if ((Access & NV_GENERIC_EXECUTE) != 0)
        Access |= NV_FILE_EXECUTE;
    if ((Access & NV_GENERIC_WRITE) != 0)
        Access |= NV_FILE_WRITE;
    if ((Access & NV_GENERIC_READ) != 0)
        Access |= NV_FILE_READ;
    return Access & 0x0FFFFFFF;
}

/* The inheritance rules of MS-DTYP 2.5.3.4.1, for the plain allow and deny entries */
static
ULONG
NvInheritAces(
    _In_reads_bytes_(Length) const UCHAR* Acl,
    _In_ ULONG Length,
    _In_ BOOLEAN IsDirectory,
    _In_ ULONG Mark,
    _Out_ PUCHAR Target,
    _Out_ PULONG Count)
{
    ULONG Left = (ULONG)NvGet(Acl + 4, 2), Offset, Size, Used = 0, Flags, Kept, Access, Mapped;
    const UCHAR* Sid;
    const UCHAR* Effective;
    BOOLEAN Applies;

    *Count = 0;
    for (Offset = NV_ACL_HEAD; Left != 0 && Length - Offset >= NV_ACE_FIXED + 8; Left--, Offset += Size)
    {
        const UCHAR* Ace = Acl + Offset;

        Size = (ULONG)NvGet(Ace + 2, 2);
        if (Size < NV_ACE_FIXED + 8 || Size > Length - Offset)
            break;
        Flags = Ace[1];
        Sid = Ace + NV_ACE_FIXED;
        if (Ace[0] > NV_ACE_DENY || NvSidLength(Sid) > Size - NV_ACE_FIXED || NvSidLength(Sid) > NV_SID_LIMIT)
            continue;

        Kept = 0;
        Applies = (Flags & (IsDirectory ? NV_ACE_FOR_FOLDERS : NV_ACE_FOR_FILES)) != 0;
        if (IsDirectory && (Flags & NV_ACE_ONE_LEVEL) == 0)
            Kept = Flags & (NV_ACE_FOR_FILES | NV_ACE_FOR_FOLDERS);
        if (!Applies && Kept == 0)
            continue;

        Access = (ULONG)NvGet(Ace + 4, 4);
        Mapped = NvMapAccess(Access);
        Effective = Sid;
        if (RtlEqualMemory(Sid, NvCreatorOwner, sizeof(NvCreatorOwner)))
            Effective = NvAccounts[NV_ACCOUNT_ADMINISTRATORS];
        else if (RtlEqualMemory(Sid, NvCreatorGroup, sizeof(NvCreatorGroup)))
            Effective = NvAccounts[NV_ACCOUNT_SYSTEM];

        if (Applies)
        {
            BOOLEAN Split = Kept != 0 && (Effective != Sid || Mapped != Access);

            Target[Used] = Ace[0];
            Target[Used + 1] = (UCHAR)(Mark | (Split ? 0 : Kept));
            NvPut(Target + Used + 2, 2, NV_ACE_FIXED + NvSidLength(Effective));
            NvPut(Target + Used + 4, 4, Mapped);
            RtlCopyMemory(Target + Used + NV_ACE_FIXED, Effective, NvSidLength(Effective));
            Used += NV_ACE_FIXED + NvSidLength(Effective);
            (*Count)++;
            if (!Split)
                continue;
        }
        if (Kept != 0)
        {
            Target[Used] = Ace[0];
            Target[Used + 1] = (UCHAR)(Mark | Kept | NV_ACE_INHERIT_ONLY);
            NvPut(Target + Used + 2, 2, NV_ACE_FIXED + NvSidLength(Sid));
            NvPut(Target + Used + 4, 4, Access);
            RtlCopyMemory(Target + Used + NV_ACE_FIXED, Sid, NvSidLength(Sid));
            Used += NV_ACE_FIXED + NvSidLength(Sid);
            (*Count)++;
        }
    }
    return Used;
}

static
NTSTATUS
NvLoadSecurity(
    _In_ PNV_FILE File,
    _Out_ PUCHAR* Descriptor,
    _Out_ PULONG Length)
{
    PNV_ATTR Own = NvFindAttr(File, NV_TYPE_SECURITY, NULL);
    PNV_ATTR Standard = NvFindAttr(File, NV_TYPE_STANDARD, NULL);
    PNV_ATTR Stream;
    PNV_FILE Secure = NULL;
    PNV_TREE Tree = NULL;
    PUCHAR Entry, Buffer = NULL;
    ULONGLONG Offset = 0;
    ULONG Size = 0, DataAt;
    NTSTATUS Status = STATUS_SUCCESS;

    *Descriptor = NULL;
    *Length = 0;
    if (Own)
    {
        if (Own->DataSize > NV_SD_LIMIT)
            return STATUS_FILE_CORRUPT_ERROR;
        Size = (ULONG)Own->DataSize;
        Buffer = NvAllocate(Size);
        Status = Buffer ? NvReadAttr(File, Own, 0, Buffer, Size) : STATUS_NO_MEMORY;
        goto Done;
    }
    if (!Standard || Standard->ValueLength < NV_STANDARD_BYTES)
        return STATUS_NOT_FOUND;

    Status = NvOpenFile(File->Volume, NV_RECORD_SECURE, &Secure);
    if (NT_SUCCESS(Status))
        Status = NvTreeOpen(Secure, "$SII", &Tree);
    if (NT_SUCCESS(Status))
    {
        Entry = NvTreeFind(Tree, Standard->Value + NV_STANDARD_SECURITY, 4, TRUE);
        DataAt = Entry ? (ULONG)NvGet(Entry, 2) : 0;
        if (!Entry || DataAt + NV_SDS_HEAD > (ULONG)NvGet(Entry + 8, 2) || NvGet(Entry + 2, 2) < NV_SDS_HEAD)
        {
            Status = Entry ? STATUS_FILE_CORRUPT_ERROR : STATUS_NOT_FOUND;
        }
        else
        {
            Offset = NvGet(Entry + DataAt + 8, 8);
            Size = (ULONG)NvGet(Entry + DataAt + 16, 4);
        }
    }
    Stream = NT_SUCCESS(Status) ? NvFindAttr(Secure, NV_TYPE_DATA, "$SDS") : NULL;
    if (NT_SUCCESS(Status) && (!Stream || Size <= NV_SDS_HEAD || Size > NV_SD_LIMIT))
        Status = STATUS_FILE_CORRUPT_ERROR;
    if (NT_SUCCESS(Status))
    {
        Size -= NV_SDS_HEAD;
        Buffer = NvAllocate(Size);
        Status = Buffer ? NvReadAttr(Secure, Stream, Offset + NV_SDS_HEAD, Buffer, Size) : STATUS_NO_MEMORY;
    }

Done:
    NvTreeClose(Tree);
    NvCloseFile(Secure);
    if (!NT_SUCCESS(Status))
    {
        NvFree(Buffer);
        return Status;
    }
    *Descriptor = Buffer;
    *Length = Size;
    return STATUS_SUCCESS;
}

static
ULONG
NvHashSecurity(
    _In_reads_bytes_(Length) const UCHAR* Descriptor,
    _In_ ULONG Length)
{
    ULONG Hash = 0, i;

    for (i = 0; i + 4 <= Length; i += 4)
        Hash = (ULONG)NvGet(Descriptor + i, 4) + ((Hash << 3) | (Hash >> 29));
    return Hash;
}

static
NTSTATUS
NvFindSecurity(
    _In_ PNV_FILE Secure,
    _In_ PNV_TREE Hashes,
    _In_ const UCHAR* Descriptor,
    _In_ ULONG Length,
    _In_ ULONG Hash,
    _Out_ PULONG Id)
{
    PNV_ATTR Stream = NvFindAttr(Secure, NV_TYPE_DATA, "$SDS");
    PUCHAR Entry, Buffer;
    UCHAR Key[8];
    ULONG DataAt, Next = 0;
    BOOLEAN Same;

    *Id = 0;
    if (!Stream)
        return STATUS_FILE_CORRUPT_ERROR;
    Buffer = NvAllocate(Length);
    if (!Buffer)
        return STATUS_NO_MEMORY;

    for (;; Next++)
    {
        NvPut(Key, 4, Hash);
        NvPut(Key + 4, 4, Next);
        Entry = NvTreeAtLeast(Hashes, Key, sizeof(Key));
        if (!Entry || NvGet(Entry + 0x10, 4) != Hash)
            break;

        Next = (ULONG)NvGet(Entry + 0x14, 4);
        DataAt = (ULONG)NvGet(Entry, 2);
        Same = DataAt + NV_SDS_HEAD <= (ULONG)NvGet(Entry + 8, 2) &&
               NvGet(Entry + DataAt + 16, 4) == Length + NV_SDS_HEAD &&
               NT_SUCCESS(NvReadAttr(Secure, Stream, NvGet(Entry + DataAt + 8, 8) + NV_SDS_HEAD, Buffer, Length)) &&
               RtlEqualMemory(Buffer, Descriptor, Length);
        if (Same)
        {
            *Id = Next;
            break;
        }
        if (Next == MAXULONG)
            break;
    }
    NvFree(Buffer);
    return NvTreeStatus(Hashes);
}

/* Descriptors are kept in blocks of 256 KB, each followed by its copy, and none crosses a block */
static
NTSTATUS
NvAppendSecurity(
    _In_ PNV_FILE Secure,
    _In_reads_bytes_(Length) const UCHAR* Entry,
    _In_ ULONG Length,
    _Out_ PULONGLONG Position)
{
    PNV_ATTR Stream = NvFindAttr(Secure, NV_TYPE_DATA, "$SDS");
    ULONGLONG Pair, Used = 0;
    PUCHAR Copy;
    NTSTATUS Status;

    if (!Stream)
        return STATUS_FILE_CORRUPT_ERROR;

    Pair = 0;
    if (Stream->DataSize != 0)
    {
        Pair = (Stream->DataSize - 1) / (2 * NV_SDS_BLOCK);
        Used = Stream->DataSize - Pair * (2 * NV_SDS_BLOCK);
        if (Used <= NV_SDS_BLOCK)
            return STATUS_FILE_CORRUPT_ERROR;
        Used = NV_ALIGN(Used - NV_SDS_BLOCK, 16);
    }
    if (Used + Length > NV_SDS_BLOCK)
    {
        Pair++;
        Used = 0;
    }

    Copy = NvAllocate(Length);
    if (!Copy)
        return STATUS_NO_MEMORY;
    *Position = Pair * (2 * NV_SDS_BLOCK) + Used;
    RtlCopyMemory(Copy, Entry, Length);
    NvPut(Copy + 8, 8, *Position);
    Status = NvWriteAttr(Secure, Stream, *Position, Copy, Length);
    if (NT_SUCCESS(Status))
        Status = NvWriteAttr(Secure, Stream, *Position + NV_SDS_BLOCK, Copy, Length);
    NvFree(Copy);
    return Status;
}

NTSTATUS
NvAddSecurity(
    _In_ PNV_VOLUME Volume,
    _In_reads_bytes_(Length) const UCHAR* Descriptor,
    _In_ ULONG Length,
    _Out_ PULONG Id)
{
    ULONG Hash = NvHashSecurity(Descriptor, Length), Next = NV_FIRST_SECURITY_ID;
    PNV_TREE Hashes = NULL, Ids = NULL;
    PNV_FILE Secure;
    PUCHAR Entry = NULL, Last;
    ULONGLONG Position = 0;
    UCHAR Key[8];
    NTSTATUS Status;

    *Id = 0;
    Status = NvOpenFile(Volume, NV_RECORD_SECURE, &Secure);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = NvTreeOpen(Secure, "$SDH", &Hashes);
    if (NT_SUCCESS(Status))
        Status = NvFindSecurity(Secure, Hashes, Descriptor, Length, Hash, Id);
    if (!NT_SUCCESS(Status) || *Id != 0)
        goto Done;

    Status = NvTreeOpen(Secure, "$SII", &Ids);
    if (!NT_SUCCESS(Status))
        goto Done;
    Last = NvTreeLast(Ids);
    if (Last)
        Next = max((ULONG)NvGet(Last + 0x10, 4) + 1, (ULONG)NV_FIRST_SECURITY_ID);

    Entry = NvAllocate(NV_SDS_HEAD + Length);
    if (!Entry)
    {
        Status = STATUS_NO_MEMORY;
        goto Done;
    }
    NvPut(Entry, 4, Hash);
    NvPut(Entry + 4, 4, Next);
    NvPut(Entry + 16, 4, NV_SDS_HEAD + Length);
    RtlCopyMemory(Entry + NV_SDS_HEAD, Descriptor, Length);
    Status = NvAppendSecurity(Secure, Entry, NV_SDS_HEAD + Length, &Position);
    if (NT_SUCCESS(Status))
    {
        NvPut(Entry + 8, 8, Position);
        NvPut(Key, 4, Hash);
        NvPut(Key + 4, 4, Next);
        Status = NvTreeInsert(Hashes, 0, Key, 8, Entry, NV_SDS_HEAD);
    }
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Hashes);
    if (NT_SUCCESS(Status))
        Status = NvTreeInsert(Ids, 0, Key + 4, 4, Entry, NV_SDS_HEAD);
    if (NT_SUCCESS(Status))
        Status = NvTreeCommit(Ids);
    if (NT_SUCCESS(Status))
        *Id = Next;
    else
        NvForgetFile(Secure);

Done:
    NvFree(Entry);
    NvTreeClose(Ids);
    NvTreeClose(Hashes);
    NvCloseFile(Secure);
    return Status;
}

/* TODO: a mandatory label in the SACL of the folder is not passed on */
NTSTATUS
NvInheritSecurity(
    _In_ PNV_VOLUME Volume,
    _In_ PNV_FILE Parent,
    _In_ BOOLEAN IsDirectory,
    _Out_ PULONG Id)
{
    ULONGLONG Reference = NV_REFERENCE(Parent->Number, Parent->Sequence);
    ULONG Length, DaclAt, AclLength = 0, Control = 0, Count = 0, Used = 0, Limit;
    PUCHAR Descriptor, Aces, Result;
    NTSTATUS Status;

    if (Volume->InheritParent == Reference && Volume->InheritId[IsDirectory] != 0)
    {
        *Id = Volume->InheritId[IsDirectory];
        return STATUS_SUCCESS;
    }

    *Id = 0;
    Status = NvLoadSecurity(Parent, &Descriptor, &Length);
    if (Status == STATUS_NOT_FOUND)
        Length = 0;
    else if (!NT_SUCCESS(Status))
        return Status;

    DaclAt = Length >= NV_SD_HEAD ? (ULONG)NvGet(Descriptor + NV_SD_DACL, 4) : 0;
    if (DaclAt != 0 && DaclAt <= Length - NV_ACL_HEAD && Length > NV_SD_HEAD + NV_ACL_HEAD)
    {
        AclLength = (ULONG)NvGet(Descriptor + DaclAt + 2, 2);
        if (AclLength < NV_ACL_HEAD || AclLength > Length - DaclAt)
            AclLength = 0;
        Control = (ULONG)NvGet(Descriptor + NV_SD_CONTROL, 2) & NV_CONTROL_INHERITED;
    }

    Limit = 3 * AclLength + 256;
    Aces = NvAllocate(Limit);
    Result = NvAllocate(Limit + 128);
    if (!Aces || !Result)
    {
        Status = STATUS_NO_MEMORY;
        goto Done;
    }

    if (AclLength != 0)
    {
        Used = NvInheritAces(Descriptor + DaclAt,
                             AclLength,
                             IsDirectory,
                             Control != 0 ? NV_ACE_INHERITED : 0,
                             Aces,
                             &Count);
    }
    if (Count == 0)
    {
        Used = NvPutAce(Aces, 0, NV_FILE_ALL, NV_ACCOUNT_SYSTEM);
        Used += NvPutAce(Aces + Used, 0, NV_FILE_ALL, NV_ACCOUNT_ADMINISTRATORS);
        Count = 2;
        Control = 0;
    }
    ASSERT(Used <= Limit);

    Length = NvBuildSecurity(Result, Limit + 128, Aces, Used, Count, Control, FALSE);
    Status = Length != 0 ? NvAddSecurity(Volume, Result, Length, Id) : STATUS_INSUFFICIENT_RESOURCES;
    if (NT_SUCCESS(Status))
    {
        if (Volume->InheritParent != Reference)
            RtlZeroMemory(Volume->InheritId, sizeof(Volume->InheritId));
        Volume->InheritParent = Reference;
        Volume->InheritId[IsDirectory] = *Id;
    }

Done:
    NvFree(Result);
    NvFree(Aces);
    NvFree(Descriptor);
    return Status;
}
