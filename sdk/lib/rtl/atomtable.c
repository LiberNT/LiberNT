/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Integer and string atoms for NTDLL and the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

NTSTATUS RtlpInitAtomTableLock(PRTL_ATOM_TABLE Table);
VOID RtlpDestroyAtomTableLock(PRTL_ATOM_TABLE Table);
BOOLEAN RtlpLockAtomTable(PRTL_ATOM_TABLE Table);
VOID RtlpUnlockAtomTable(PRTL_ATOM_TABLE Table);
PRTL_ATOM_TABLE RtlpAllocAtomTable(ULONG Size);
VOID RtlpFreeAtomTable(PRTL_ATOM_TABLE Table);
PRTL_ATOM_TABLE_ENTRY RtlpAllocAtomTableEntry(ULONG Size);
VOID RtlpFreeAtomTableEntry(PRTL_ATOM_TABLE_ENTRY Entry);
BOOLEAN RtlpCreateAtomHandleTable(PRTL_ATOM_TABLE Table);
VOID RtlpDestroyAtomHandleTable(PRTL_ATOM_TABLE Table);
BOOLEAN RtlpCreateAtomHandle(PRTL_ATOM_TABLE Table, PRTL_ATOM_TABLE_ENTRY Entry);
VOID RtlpFreeAtomHandle(PRTL_ATOM_TABLE Table, PRTL_ATOM_TABLE_ENTRY Entry);
PRTL_ATOM_TABLE_ENTRY RtlpGetAtomEntry(PRTL_ATOM_TABLE Table, ULONG Index);

C_ASSERT(RTL_MAXIMUM_ATOM_LENGTH <= MAXUCHAR);
C_ASSERT(MAXINTATOM + 0x3fff == MAXUSHORT);

BOOLEAN
NTAPI
RtlGetIntegerAtom(PCWSTR Name, PRTL_ATOM Result)
{
    ULONG Number;

    if ((ULONG_PTR)Name <= MAXUSHORT)
    {
        if ((ULONG_PTR)Name >= MAXINTATOM)
            return FALSE;
        Number = (ULONG)(ULONG_PTR)Name;
    }
    else
    {
        if (*Name != L'#' || !Name[1])
            return FALSE;

        Number = 0;
        while (*++Name)
        {
            if (*Name < L'0' || *Name > L'9')
                return FALSE;
            Number = Number * 10 + (*Name - L'0');
        }
    }

    if (Result)
        *Result = (RTL_ATOM)(Number && Number < MAXINTATOM ? Number : MAXINTATOM);
    return TRUE;
}

NTSTATUS
NTAPI
RtlCreateAtomTableEx(ULONG Count, ULONG Flags, PRTL_ATOM_TABLE *Result)
{
    PRTL_ATOM_TABLE Table;
    NTSTATUS Status;
    ULONG Size;

    ASSERT(Result);
    if (*Result)
        return STATUS_SUCCESS;

    if (!Count)
        Count = 37;
    if (Count > (MAXULONG - FIELD_OFFSET(RTL_ATOM_TABLE, Buckets)) / sizeof(Table->Buckets[0]))
        return STATUS_INVALID_PARAMETER;

    Size = FIELD_OFFSET(RTL_ATOM_TABLE, Buckets) + Count * (ULONG)sizeof(Table->Buckets[0]);
    Table = RtlpAllocAtomTable(Size);
    if (!Table)
        return STATUS_NO_MEMORY;

    Table->Signature = 'motA';
    Table->NumberOfBuckets = Count;
    Table->Flags = Flags;
    Status = RtlpInitAtomTableLock(Table);
    if (!NT_SUCCESS(Status))
    {
        RtlpFreeAtomTable(Table);
        return Status;
    }
    if (!RtlpCreateAtomHandleTable(Table))
    {
        RtlpDestroyAtomTableLock(Table);
        RtlpFreeAtomTable(Table);
        return STATUS_NO_MEMORY;
    }

    *Result = Table;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCreateAtomTable(ULONG Count, PRTL_ATOM_TABLE *Result)
{
    return RtlCreateAtomTableEx(Count, 0, Result);
}

static VOID
RtlpRemoveAtom(PRTL_ATOM_TABLE Table, PRTL_ATOM_TABLE_ENTRY *Link)
{
    PRTL_ATOM_TABLE_ENTRY Entry = *Link;

    ASSERT(Entry != NULL);
    ASSERT(Entry->Atom >= MAXINTATOM);
    *Link = Entry->HashLink;
    RtlpFreeAtomHandle(Table, Entry);
    RtlpFreeAtomTableEntry(Entry);
}

NTSTATUS
NTAPI
RtlEmptyAtomTable(PRTL_ATOM_TABLE Table, BOOLEAN IncludePinned)
{
    ULONG Bucket;

    if (!Table || !RtlpLockAtomTable(Table))
        return STATUS_INVALID_PARAMETER;

    for (Bucket = 0; Bucket < Table->NumberOfBuckets; Bucket++)
    {
        PRTL_ATOM_TABLE_ENTRY *Link = &Table->Buckets[Bucket];
        while (*Link)
        {
            if (!IncludePinned && ((*Link)->Flags & RTL_ATOM_IS_PINNED))
                Link = &(*Link)->HashLink;
            else
                RtlpRemoveAtom(Table, Link);
        }
    }

    RtlpUnlockAtomTable(Table);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlDestroyAtomTable(PRTL_ATOM_TABLE Table)
{
    NTSTATUS Status = RtlEmptyAtomTable(Table, TRUE);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlpDestroyAtomHandleTable(Table);
    RtlpDestroyAtomTableLock(Table);
    RtlpFreeAtomTable(Table);
    return STATUS_SUCCESS;
}

static ULONG
RtlpAtomBucket(PRTL_ATOM_TABLE Table, PCWSTR Name, ULONG Length)
{
    ULONG Index, Hash = 0;

    ASSERT(Table->Signature == 'motA');
    ASSERT(Table->NumberOfBuckets != 0);
    ASSERT(Length <= RTL_MAXIMUM_ATOM_LENGTH);
    for (Index = 0; Index < Length; Index++)
        Hash = Hash * 65599 + RtlUpcaseUnicodeChar(Name[Index]);
    return Hash % Table->NumberOfBuckets;
}

static NTSTATUS
RtlpInsertAtom(PRTL_ATOM_TABLE Table,
               PRTL_ATOM_TABLE_ENTRY *Link,
               PCWSTR Name,
               ULONG Length,
               ULONG Flags)
{
    PRTL_ATOM_TABLE_ENTRY Entry;
    ULONG Bytes;

    ASSERT(!*Link);
    ASSERT(Length != 0);
    ASSERT(Length <= RTL_MAXIMUM_ATOM_LENGTH);
    Bytes = Length * sizeof(WCHAR);
    Entry = RtlpAllocAtomTableEntry(FIELD_OFFSET(RTL_ATOM_TABLE_ENTRY, Name) + Bytes + sizeof(WCHAR));
    if (!Entry)
        return STATUS_NO_MEMORY;

    Entry->ReferenceCount = 1;
    Entry->Flags = (UCHAR)(Flags & 2);
    Entry->NameLength = (UCHAR)Length;
    RtlCopyMemory(Entry->Name, Name, Bytes);
    Entry->Name[Length] = UNICODE_NULL;
    if (!RtlpCreateAtomHandle(Table, Entry))
    {
        RtlpFreeAtomTableEntry(Entry);
        return STATUS_NO_MEMORY;
    }

    if (Entry->Atom < MAXINTATOM)
    {
        RtlpFreeAtomHandle(Table, Entry);
        RtlpFreeAtomTableEntry(Entry);
        return STATUS_NO_MEMORY;
    }
    ASSERT(Entry->Atom == MAXINTATOM + Entry->HandleIndex);
    *Link = Entry;
    return STATUS_SUCCESS;
}

static NTSTATUS
RtlpResolveAtom(PRTL_ATOM_TABLE Table,
                PCWSTR Name,
                PRTL_ATOM Result,
                BOOLEAN Add,
                ULONG Flags)
{
    PRTL_ATOM_TABLE_ENTRY *Link, Entry;
    NTSTATUS Status = STATUS_SUCCESS;
    RTL_ATOM Number;
    ULONG Bucket, Length;

    if (RtlGetIntegerAtom(Name, &Number))
    {
        if (Result)
            *Result = Number == MAXINTATOM ? 0 : Number;
        return Number == MAXINTATOM ? STATUS_INVALID_PARAMETER : STATUS_SUCCESS;
    }

    if ((ULONG_PTR)Name <= MAXUSHORT)
        return STATUS_ACCESS_VIOLATION;
    if (!*Name)
        return STATUS_OBJECT_NAME_INVALID;
    for (Length = 0; Length <= RTL_MAXIMUM_ATOM_LENGTH && Name[Length]; Length++)
        ;
    if (Length > RTL_MAXIMUM_ATOM_LENGTH)
        return Add ? STATUS_INVALID_PARAMETER : STATUS_OBJECT_NAME_NOT_FOUND;

    if (!Table || !RtlpLockAtomTable(Table))
        return STATUS_INVALID_PARAMETER;

    Bucket = RtlpAtomBucket(Table, Name, Length);
    Link = &Table->Buckets[Bucket];
    while ((Entry = *Link) != NULL)
    {
        if (Entry->NameLength == Length && !RtlCompareUnicodeStrings(Entry->Name, Length, Name, Length, TRUE))
            break;
        Link = &Entry->HashLink;
    }

    if (!Entry)
    {
        Status = Add ? RtlpInsertAtom(Table, Link, Name, Length, Flags) : STATUS_OBJECT_NAME_NOT_FOUND;
    }
    else if (Add)
    {
        ASSERT(Entry->ReferenceCount);
        if (Entry->ReferenceCount == MAXUSHORT)
            Entry->Flags |= RTL_ATOM_IS_PINNED;
        else
            Entry->ReferenceCount++;
    }

    if (NT_SUCCESS(Status) && Result)
    {
        ASSERT(*Link != NULL);
        *Result = (*Link)->Atom;
    }
    RtlpUnlockAtomTable(Table);
    return Status;
}

NTSTATUS
NTAPI
RtlAddAtomToAtomTableEx(PRTL_ATOM_TABLE Table, PWSTR Name, PRTL_ATOM Result, ULONG Flags)
{
    return RtlpResolveAtom(Table, Name, Result, TRUE, Flags);
}

NTSTATUS
NTAPI
RtlAddAtomToAtomTable(PRTL_ATOM_TABLE Table, PWSTR Name, PRTL_ATOM Result)
{
    return RtlpResolveAtom(Table, Name, Result, TRUE, 0);
}

NTSTATUS
NTAPI
RtlLookupAtomInAtomTable(PRTL_ATOM_TABLE Table, PWSTR Name, PRTL_ATOM Result)
{
    return RtlpResolveAtom(Table, Name, Result, FALSE, 0);
}

static NTSTATUS
RtlpChangeAtom(PRTL_ATOM_TABLE Table, RTL_ATOM Atom, BOOLEAN Pin)
{
    PRTL_ATOM_TABLE_ENTRY Entry;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Atom < MAXINTATOM)
        return Atom ? STATUS_SUCCESS : STATUS_INVALID_HANDLE;
    if (!Table || !RtlpLockAtomTable(Table))
        return STATUS_INVALID_PARAMETER;

    Entry = RtlpGetAtomEntry(Table, Atom - MAXINTATOM);
    if (!Entry)
        Status = STATUS_INVALID_HANDLE;
    else if (Pin)
        Entry->Flags |= RTL_ATOM_IS_PINNED;
    else if (Entry->Flags & RTL_ATOM_IS_PINNED)
        Status = STATUS_WAS_LOCKED;
    else if (Entry->ReferenceCount > 1)
        Entry->ReferenceCount--;
    else
    {
        ULONG Bucket = RtlpAtomBucket(Table, Entry->Name, Entry->NameLength);
        PRTL_ATOM_TABLE_ENTRY *Link = &Table->Buckets[Bucket];

        ASSERT(Entry->Atom == Atom);
        ASSERT(Entry->ReferenceCount == 1);
        while (*Link && *Link != Entry)
            Link = &(*Link)->HashLink;
        ASSERT(*Link == Entry);
        if (*Link)
            RtlpRemoveAtom(Table, Link);
        else
            Status = STATUS_INVALID_HANDLE;
    }
    RtlpUnlockAtomTable(Table);
    return Status;
}

NTSTATUS
NTAPI
RtlPinAtomInAtomTable(PRTL_ATOM_TABLE Table, RTL_ATOM Atom)
{
    return RtlpChangeAtom(Table, Atom, TRUE);
}

NTSTATUS
NTAPI
RtlDeleteAtomFromAtomTable(PRTL_ATOM_TABLE Table, RTL_ATOM Atom)
{
    return RtlpChangeAtom(Table, Atom, FALSE);
}

NTSTATUS
NTAPI
RtlQueryAtomInAtomTable(PRTL_ATOM_TABLE Table,
                        RTL_ATOM Atom,
                        PULONG References,
                        PULONG Pins,
                        PWSTR Name,
                        PULONG Length)
{
    WCHAR Buffer[RTL_MAXIMUM_ATOM_LENGTH + 1];
    PWSTR Start = Buffer;
    ULONG Bytes, Count, Flags, Capacity;

    if (!Atom)
        return STATUS_INVALID_PARAMETER;
    if (Atom < MAXINTATOM)
    {
        Start = Buffer + RTL_NUMBER_OF(Buffer);
        do
        {
            *--Start = (WCHAR)(L'0' + Atom % 10);
            Atom /= 10;
        } while (Atom);
        *--Start = L'#';
        Bytes = (ULONG)((Buffer + RTL_NUMBER_OF(Buffer) - Start) * sizeof(WCHAR));
        Count = Flags = 1;
    }
    else
    {
        PRTL_ATOM_TABLE_ENTRY Entry;

        if (!Table || !RtlpLockAtomTable(Table))
            return STATUS_INVALID_PARAMETER;
        Entry = RtlpGetAtomEntry(Table, Atom - MAXINTATOM);
        if (!Entry)
        {
            RtlpUnlockAtomTable(Table);
            return STATUS_INVALID_HANDLE;
        }
        ASSERT(Entry->Atom == Atom);
        ASSERT(Entry->ReferenceCount);
        ASSERT(Entry->NameLength != 0);
        ASSERT(Entry->Name[Entry->NameLength] == UNICODE_NULL);
        Bytes = Entry->NameLength * sizeof(WCHAR);
        Count = Entry->ReferenceCount;
        Flags = Entry->Flags;
        if (Name)
            RtlCopyMemory(Buffer, Entry->Name, Bytes);
        RtlpUnlockAtomTable(Table);
    }

    if (References) *References = Count;
    if (Pins) *Pins = Flags;
    if (!Name || !Length)
        return STATUS_SUCCESS;

    Capacity = *Length;
    if (Capacity <= sizeof(WCHAR))
    {
        if (Capacity < sizeof(WCHAR) && Start == Buffer)
            *Length = Bytes;
        return STATUS_BUFFER_TOO_SMALL;
    }

    if (Capacity <= Bytes)
        Bytes = Capacity - sizeof(WCHAR);
    RtlCopyMemory(Name, Start, Bytes);
    if (Bytes + sizeof(WCHAR) <= Capacity)
        Name[Bytes / sizeof(WCHAR)] = UNICODE_NULL;
    *Length = Bytes;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlQueryAtomListInAtomTable(PRTL_ATOM_TABLE Table, ULONG Capacity, PULONG Count, PRTL_ATOM Atoms)
{
    ULONG Bucket, Used = 0;

    if (!Table || !Count || (Capacity && !Atoms) || !RtlpLockAtomTable(Table))
        return STATUS_INVALID_PARAMETER;

    for (Bucket = 0; Bucket < Table->NumberOfBuckets; Bucket++)
    {
        PRTL_ATOM_TABLE_ENTRY Entry;
        for (Entry = Table->Buckets[Bucket]; Entry; Entry = Entry->HashLink)
        {
            ASSERT(Entry->Atom >= MAXINTATOM);
            if (Used < Capacity)
                Atoms[Used] = Entry->Atom;
            Used++;
        }
    }
    RtlpUnlockAtomTable(Table);
    *Count = Used;
    return Used > Capacity ? STATUS_INFO_LENGTH_MISMATCH : STATUS_SUCCESS;
}
