/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Counted string, integer parsing, bitmap, hash table, AVL table, decompression and security descriptor routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl_native.h>

#define NDEBUG
#include <debug.h>

ULONG NTAPI RtlNumberOfSetBitsInRange(_In_ PRTL_BITMAP BitMapHeader, _In_ ULONG StartingIndex, _In_ ULONG Length);
BOOLEAN NTAPI RtlCreateHashTable(_Inout_ PRTL_DYNAMIC_HASH_TABLE *HashTable, _In_ ULONG Shift, _In_ ULONG Flags);
BOOLEAN NTAPI RtlExpandHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable);
BOOLEAN NTAPI RtlInitEnumerationHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable, _Out_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator);
PRTL_DYNAMIC_HASH_TABLE_ENTRY NTAPI RtlEnumerateEntryHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable, _Inout_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator);
VOID NTAPI RtlEndEnumerationHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable, _Inout_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator);
NTSTATUS NTAPI RtlDecompressFragment(_In_ USHORT Format, _Out_ PUCHAR Uncompressed, _In_ ULONG UncompressedSize, _In_ PUCHAR Compressed, _In_ ULONG CompressedSize, _In_ ULONG Offset, _Out_ PULONG FinalSize, _In_ PVOID WorkSpace);

NTSTATUS
NTAPI
RtlInitStringEx(
    _Out_ PSTRING DestinationString,
    _In_opt_z_ PCSZ SourceString)
{
    return RtlInitAnsiStringEx(DestinationString, SourceString);
}

NTSTATUS
NTAPI
RtlInitUTF8StringEx(
    _Out_ PUTF8_STRING DestinationString,
    _In_opt_z_ PCSZ SourceString)
{
    return RtlInitAnsiStringEx(DestinationString, SourceString);
}

VOID
NTAPI
RtlFreeUTF8String(
    _Inout_ PUTF8_STRING Utf8String)
{
    RtlFreeAnsiString(Utf8String);
}

NTSTATUS
NTAPI
RtlUnicodeStringToUTF8String(
    _Inout_ PUTF8_STRING DestinationString,
    _In_ PCUNICODE_STRING SourceString,
    _In_ BOOLEAN AllocateDestinationString)
{
    ULONG Length = 0, Written = 0;
    NTSTATUS Status;

    PAGED_CODE_RTL();

    Status = RtlUnicodeToUTF8N(NULL, 0, &Length, SourceString->Buffer, SourceString->Length);
    if (!NT_SUCCESS(Status) && Status != STATUS_SOME_NOT_MAPPED)
        return Status;
    if (Length + 1 > MAXUSHORT)
        return STATUS_INVALID_PARAMETER_2;

    if (AllocateDestinationString)
    {
        DestinationString->Buffer = RtlpAllocateStringMemory(Length + 1, TAG_ASTR);
        if (DestinationString->Buffer == NULL)
            return STATUS_NO_MEMORY;
        DestinationString->MaximumLength = (USHORT)(Length + 1);
    }
    else if (Length >= DestinationString->MaximumLength)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Status = RtlUnicodeToUTF8N(DestinationString->Buffer, Length, &Written, SourceString->Buffer, SourceString->Length);
    if (!NT_SUCCESS(Status) && Status != STATUS_SOME_NOT_MAPPED)
    {
        if (AllocateDestinationString)
        {
            RtlpFreeStringMemory(DestinationString->Buffer, TAG_ASTR);
            DestinationString->Buffer = NULL;
        }
        return Status;
    }
    DestinationString->Length = (USHORT)Written;
    DestinationString->Buffer[Written] = ANSI_NULL;
    return Status;
}

NTSTATUS
NTAPI
RtlUnicodeStringToInt64(
    _In_ PCUNICODE_STRING String,
    _In_opt_ ULONG Base,
    _Out_ PLONG64 Number,
    _Out_opt_ PWSTR *EndPointer)
{
    PCWSTR Char = String->Buffer;
    PCWSTR End = String->Buffer + String->Length / sizeof(WCHAR);
    ULONG64 Value = 0, Limit;
    BOOLEAN Negative = FALSE;

    if (Base == 1 || Base > 36)
        return STATUS_INVALID_PARAMETER;

    while (Char < End && (*Char == L' ' || *Char == L'\t'))
        Char++;
    if (Char < End && (*Char == L'+' || *Char == L'-'))
    {
        Negative = (*Char == L'-');
        Char++;
    }
    if (Base == 0)
    {
        Base = 10;
        if (Char + 1 < End && Char[0] == L'0')
        {
            if (Char[1] == L'x' || Char[1] == L'X') { Base = 16; Char += 2; }
            else if (Char[1] == L'o' || Char[1] == L'O') { Base = 8; Char += 2; }
            else if (Char[1] == L'b' || Char[1] == L'B') { Base = 2; Char += 2; }
        }
    }

    Limit = Negative ? (ULONG64)MAXLONGLONG + 1 : (ULONG64)MAXLONGLONG;
    for (; Char < End; Char++)
    {
        ULONG Digit;

        if (*Char >= L'0' && *Char <= L'9') Digit = *Char - L'0';
        else if (*Char >= L'a' && *Char <= L'z') Digit = *Char - L'a' + 10;
        else if (*Char >= L'A' && *Char <= L'Z') Digit = *Char - L'A' + 10;
        else break;
        if (Digit >= Base)
            break;
        if (Value > (Limit - Digit) / Base)
            return STATUS_INTEGER_OVERFLOW;
        Value = Value * Base + Digit;
    }

    if (EndPointer != NULL)
        *EndPointer = (PWSTR)Char;
    *Number = Negative ? -(LONG64)Value : (LONG64)Value;
    return STATUS_SUCCESS;
}

ULONG
NTAPI
RtlNumberOfClearBitsInRange(
    _In_ PRTL_BITMAP BitMapHeader,
    _In_ ULONG StartingIndex,
    _In_ ULONG Length)
{
    return Length - RtlNumberOfSetBitsInRange(BitMapHeader, StartingIndex, Length);
}

VOID
NTAPI
RtlExtractBitMap(
    _In_ PRTL_BITMAP Source,
    _In_ PRTL_BITMAP Destination,
    _In_ ULONG TargetBit,
    _In_ ULONG NumberOfBits)
{
    ULONG Index;

    ASSERT(TargetBit <= Source->SizeOfBitMap && NumberOfBits <= Source->SizeOfBitMap - TargetBit);
    ASSERT(NumberOfBits <= Destination->SizeOfBitMap);

    for (Index = 0; Index < NumberOfBits; Index++)
    {
        if (RtlTestBit(Source, TargetBit + Index))
            RtlSetBit(Destination, Index);
        else
            RtlClearBit(Destination, Index);
    }
}

BOOLEAN
NTAPI
RtlCreateHashTableEx(
    _Inout_ PRTL_DYNAMIC_HASH_TABLE *HashTable,
    _In_ ULONG InitialSize,
    _In_ ULONG Shift,
    _Reserved_ ULONG Flags)
{
    if (!RtlCreateHashTable(HashTable, Shift, Flags))
        return FALSE;
    while ((*HashTable)->TableSize < InitialSize)
    {
        if (!RtlExpandHashTable(*HashTable))
            break;
    }
    return TRUE;
}

BOOLEAN
NTAPI
RtlInitStrongEnumerationHashTable(
    _In_ PRTL_DYNAMIC_HASH_TABLE HashTable,
    _Out_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator)
{
    return RtlInitEnumerationHashTable(HashTable, Enumerator);
}

PRTL_DYNAMIC_HASH_TABLE_ENTRY
NTAPI
RtlStronglyEnumerateEntryHashTable(
    _In_ PRTL_DYNAMIC_HASH_TABLE HashTable,
    _Inout_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator)
{
    return RtlEnumerateEntryHashTable(HashTable, Enumerator);
}

VOID
NTAPI
RtlEndStrongEnumerationHashTable(
    _In_ PRTL_DYNAMIC_HASH_TABLE HashTable,
    _Inout_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator)
{
    RtlEndEnumerationHashTable(HashTable, Enumerator);
}

VOID
NTAPI
RtlDeleteElementGenericTableAvlEx(
    _In_ PRTL_AVL_TABLE Table,
    _In_ PVOID NodeOrParent)
{
    PVOID Buffer = (PVOID)((PRTL_BALANCED_LINKS)NodeOrParent + 1);
    BOOLEAN Deleted;

    Deleted = RtlDeleteElementGenericTableAvl(Table, Buffer);
    ASSERT(Deleted);
    UNREFERENCED_PARAMETER(Deleted);
}

NTSTATUS
NTAPI
RtlDecompressBufferEx(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedBufferSize, *FinalUncompressedSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _Out_ PULONG FinalUncompressedSize,
    _In_opt_ PVOID WorkSpace)
{
    UNREFERENCED_PARAMETER(WorkSpace);
    return RtlDecompressBuffer(CompressionFormat, UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                               CompressedBufferSize, FinalUncompressedSize);
}

NTSTATUS
NTAPI
RtlDecompressBufferEx2(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedBufferSize, *FinalUncompressedSize) PUCHAR UncompressedBuffer,
    _In_ ULONG UncompressedBufferSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_ ULONG UncompressedChunkSize,
    _Out_ PULONG FinalUncompressedSize,
    _In_opt_ PVOID WorkSpace)
{
    UNREFERENCED_PARAMETER(UncompressedChunkSize);
    /* TODO: chunk sizes other than the 4096 bytes the decoders assume are not honored */
    return RtlDecompressBufferEx(CompressionFormat, UncompressedBuffer, UncompressedBufferSize, CompressedBuffer,
                                 CompressedBufferSize, FinalUncompressedSize, WorkSpace);
}

NTSTATUS
NTAPI
RtlDecompressFragmentEx(
    _In_ USHORT CompressionFormat,
    _Out_writes_bytes_to_(UncompressedFragmentSize, *FinalUncompressedSize) PUCHAR UncompressedFragment,
    _In_ ULONG UncompressedFragmentSize,
    _In_reads_bytes_(CompressedBufferSize) PUCHAR CompressedBuffer,
    _In_ ULONG CompressedBufferSize,
    _In_ ULONG FragmentOffset,
    _In_ ULONG UncompressedChunkSize,
    _Out_ PULONG FinalUncompressedSize,
    _In_ PVOID WorkSpace)
{
    UNREFERENCED_PARAMETER(UncompressedChunkSize);
    return RtlDecompressFragment(CompressionFormat, UncompressedFragment, UncompressedFragmentSize, CompressedBuffer,
                                 CompressedBufferSize, FragmentOffset, FinalUncompressedSize, WorkSpace);
}

BOOLEAN
NTAPI
RtlIsNonEmptyDirectoryReparsePointAllowed(
    _In_ ULONG ReparseTag)
{
    return (ReparseTag & 0x10000000) != 0;
}

static
ULONG
RtlpReplaceSidsInAcl(
    _In_opt_ PACL Acl,
    _In_ PSID OldSid,
    _In_ PSID NewSid)
{
    ULONG Index, Changes = 0, Length = RtlLengthSid(OldSid);
    PACE_HEADER Ace;

    if (Acl == NULL)
        return 0;
    for (Index = 0; Index < Acl->AceCount; Index++)
    {
        PSID AceSid;

        if (!NT_SUCCESS(RtlGetAce(Acl, Index, (PVOID *)&Ace)))
            continue;
        if (Ace->AceType > ACCESS_MAX_MS_V2_ACE_TYPE && Ace->AceType != SYSTEM_MANDATORY_LABEL_ACE_TYPE)
            continue;
        AceSid = (PSID)&((PACCESS_ALLOWED_ACE)Ace)->SidStart;
        if (RtlEqualSid(AceSid, OldSid))
        {
            RtlCopyMemory(AceSid, NewSid, Length);
            Changes++;
        }
    }
    return Changes;
}

NTSTATUS
NTAPI
RtlReplaceSidInSd(
    _Inout_ PSECURITY_DESCRIPTOR SecurityDescriptor,
    _In_ PSID OldSid,
    _In_ PSID NewSid,
    _Out_ ULONG *NumChanges)
{
    PSID Owner = NULL, Group = NULL;
    PACL Dacl = NULL, Sacl = NULL;
    BOOLEAN Present, Defaulted, SameLength, SelfRelative;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    ULONG Revision, Changes = 0;

    if (NumChanges == NULL || SecurityDescriptor == NULL || !RtlValidSid(OldSid) || !RtlValidSid(NewSid) ||
        !RtlValidSecurityDescriptor(SecurityDescriptor))
        return STATUS_INVALID_PARAMETER;
    *NumChanges = 0;
    SameLength = (BOOLEAN)(RtlLengthSid(OldSid) == RtlLengthSid(NewSid));
    RtlGetControlSecurityDescriptor(SecurityDescriptor, &Control, &Revision);
    SelfRelative = (BOOLEAN)((Control & SE_SELF_RELATIVE) != 0);

    RtlGetOwnerSecurityDescriptor(SecurityDescriptor, &Owner, &Defaulted);
    if (Owner != NULL && RtlEqualSid(Owner, OldSid))
    {
        if (!SelfRelative)
        {
            RtlSetOwnerSecurityDescriptor(SecurityDescriptor, NewSid, Defaulted);
            Changes++;
        }
        else if (SameLength)
        {
            RtlCopyMemory(Owner, NewSid, RtlLengthSid(NewSid));
            Changes++;
        }
    }
    RtlGetGroupSecurityDescriptor(SecurityDescriptor, &Group, &Defaulted);
    if (Group != NULL && RtlEqualSid(Group, OldSid))
    {
        if (!SelfRelative)
        {
            RtlSetGroupSecurityDescriptor(SecurityDescriptor, NewSid, Defaulted);
            Changes++;
        }
        else if (SameLength)
        {
            RtlCopyMemory(Group, NewSid, RtlLengthSid(NewSid));
            Changes++;
        }
    }
    if (SameLength)
    {
        if (NT_SUCCESS(RtlGetDaclSecurityDescriptor(SecurityDescriptor, &Present, &Dacl, &Defaulted)) && Present)
            Changes += RtlpReplaceSidsInAcl(Dacl, OldSid, NewSid);
        if (NT_SUCCESS(RtlGetSaclSecurityDescriptor(SecurityDescriptor, &Present, &Sacl, &Defaulted)) && Present)
            Changes += RtlpReplaceSidsInAcl(Sacl, OldSid, NewSid);
    }

    *NumChanges = Changes;
    return STATUS_SUCCESS;
}
