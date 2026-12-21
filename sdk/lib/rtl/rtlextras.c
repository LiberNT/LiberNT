/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Counted string, integer parsing, bitmap, hash table, AVL table, decompression, security descriptor and persisted state routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <rtl_native.h>

#define NDEBUG
#include <debug.h>

ULONG NTAPI RtlNumberOfSetBitsInRange(_In_ PRTL_BITMAP BitMapHeader, _In_ ULONG StartingIndex, _In_ ULONG Length);
BOOLEAN NTAPI RtlCreateHashTable(_Inout_ PRTL_DYNAMIC_HASH_TABLE *HashTable, _In_ ULONG Shift, _In_ ULONG Flags);
BOOLEAN NTAPI RtlExpandHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable);
VOID NTAPI RtlDeleteHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable);
BOOLEAN NTAPI RtlInitEnumerationHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable, _Out_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator);
PRTL_DYNAMIC_HASH_TABLE_ENTRY NTAPI RtlEnumerateEntryHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable, _Inout_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator);
VOID NTAPI RtlEndEnumerationHashTable(_In_ PRTL_DYNAMIC_HASH_TABLE HashTable, _Inout_ PRTL_DYNAMIC_HASH_TABLE_ENUMERATOR Enumerator);
NTSTATUS NTAPI RtlDecompressFragment(_In_ USHORT Format, _Out_ PUCHAR Uncompressed, _In_ ULONG UncompressedSize, _In_ PUCHAR Compressed, _In_ ULONG CompressedSize, _In_ ULONG Offset, _Out_ PULONG FinalSize, _In_ PVOID WorkSpace);

typedef enum _STATE_LOCATION_TYPE
{
    LocationTypeRegistry,
    LocationTypeFileSystem,
    LocationTypeMaximum
} STATE_LOCATION_TYPE;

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
    ULONG Length = 0, Written = 0, Capacity;
    BOOLEAN Truncated = FALSE;
    NTSTATUS Status;

    PAGED_CODE_RTL();

    Status = RtlUnicodeToUTF8N(NULL, 0, &Length, SourceString->Buffer, SourceString->Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length + 1 > MAXUSHORT)
        return STATUS_INVALID_PARAMETER_2;

    if (AllocateDestinationString)
    {
        DestinationString->Buffer = RtlpAllocateStringMemory(Length + 1, TAG_ASTR);
        if (DestinationString->Buffer == NULL)
            return STATUS_NO_MEMORY;
        DestinationString->MaximumLength = (USHORT)(Length + 1);
        Capacity = Length + 1;
    }
    else
    {
        Capacity = DestinationString->MaximumLength;
        if (Capacity < Length + 1)
        {
            if (Capacity == 0)
                return STATUS_BUFFER_OVERFLOW;
            Truncated = TRUE;
        }
    }

    Status = RtlUnicodeToUTF8N(DestinationString->Buffer, Capacity - 1, &Written, SourceString->Buffer,
                               SourceString->Length);
    if (!NT_SUCCESS(Status))
    {
        if (AllocateDestinationString)
        {
            RtlpFreeStringMemory(DestinationString->Buffer, TAG_ASTR);
            DestinationString->Buffer = NULL;
            DestinationString->MaximumLength = 0;
        }
        return Status;
    }
    DestinationString->Buffer[Written] = ANSI_NULL;
    DestinationString->Length = (USHORT)Written;
    return Truncated ? STATUS_BUFFER_OVERFLOW : Status;
}

static
ULONG
RtlpWcharDigit(
    _In_ WCHAR Char)
{
    if (Char >= L'0' && Char <= L'9')
        return Char - L'0';
    if (Char >= L'a' && Char <= L'z')
        return Char - L'a' + 10;
    if (Char >= L'A' && Char <= L'Z')
        return Char - L'A' + 10;
    return MAXULONG;
}

static
LONG64
RtlpWcsToI64(
    _In_z_ PCWSTR String,
    _Out_ PCWSTR *End,
    _In_ ULONG Base,
    _Out_ PBOOLEAN Overflow)
{
    PCWSTR Char = String;
    ULONG64 Value = 0, Limit;
    BOOLEAN Negative = FALSE, Digits = FALSE;
    ULONG Digit;

    *Overflow = FALSE;
    *End = String;
    if (Base != 0 && (Base < 2 || Base > 36))
        return 0;
    while (*Char == L' ' || (*Char >= L'\t' && *Char <= L'\r'))
        Char++;
    if (*Char == L'-' || *Char == L'+')
        Negative = (*Char++ == L'-');
    if (Base == 0)
    {
        if (*Char != L'0')
            Base = 10;
        else if (Char[1] == L'x' || Char[1] == L'X')
            Base = 16;
        else
            Base = 8;
    }
    if (Base == 16 && Char[0] == L'0' && (Char[1] == L'x' || Char[1] == L'X'))
        Char += 2;

    Limit = Negative ? (ULONG64)MAXLONGLONG + 1 : (ULONG64)MAXLONGLONG;
    for (; (Digit = RtlpWcharDigit(*Char)) < Base; Char++)
    {
        Digits = TRUE;
        if (*Overflow)
            continue;
        if (Value > (Limit - Digit) / Base)
        {
            *Overflow = TRUE;
            continue;
        }
        Value = Value * Base + Digit;
    }
    if (!Digits)
        return 0;
    *End = Char;
    if (*Overflow)
        return Negative ? MINLONGLONG : MAXLONGLONG;
    return Negative ? (LONG64)(0 - Value) : (LONG64)Value;
}

NTSTATUS
NTAPI
RtlUnicodeStringToInt64(
    _In_ PCUNICODE_STRING String,
    _In_opt_ ULONG Base,
    _Out_ PLONG64 Number,
    _Out_opt_ PWSTR *EndPointer)
{
    WCHAR Local[65];
    PCWSTR Parse, End;
    BOOLEAN Overflow;
    USHORT Count;

    if (String->Length + sizeof(WCHAR) <= String->MaximumLength &&
        String->Buffer[String->MaximumLength / sizeof(WCHAR) - 1] == UNICODE_NULL)
    {
        Parse = String->Buffer;
    }
    else
    {
        Count = min(String->Length / sizeof(WCHAR), 64);
        RtlCopyMemory(Local, String->Buffer, Count * sizeof(WCHAR));
        Local[Count] = UNICODE_NULL;
        Parse = Local;
    }
    *Number = RtlpWcsToI64(Parse, &End, Base, &Overflow);
    if (EndPointer != NULL)
        *EndPointer = String->Buffer + (End - Parse);
    return Overflow ? STATUS_INTEGER_OVERFLOW : STATUS_SUCCESS;
}

ULONG
NTAPI
RtlNumberOfClearBitsInRange(
    _In_ PRTL_BITMAP BitMapHeader,
    _In_ ULONG StartingIndex,
    _In_ ULONG Length)
{
    ULONG Set = RtlNumberOfSetBitsInRange(BitMapHeader, StartingIndex, Length);

    if (Set == MAXULONG)
        return MAXULONG;
    return Length - Set;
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

    ASSERT(TargetBit <= Source->SizeOfBitMap);
    if (NumberOfBits > Source->SizeOfBitMap - TargetBit)
        NumberOfBits = Source->SizeOfBitMap - TargetBit;
    if (NumberOfBits > Destination->SizeOfBitMap)
        NumberOfBits = Destination->SizeOfBitMap;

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
    if ((InitialSize & (InitialSize - 1)) != 0 || InitialSize < 0x80 || InitialSize > 0x7FFF80)
        return FALSE;
    if (!RtlCreateHashTable(HashTable, Shift, Flags))
        return FALSE;
    while ((*HashTable)->TableSize < InitialSize)
    {
        if (!RtlExpandHashTable(*HashTable))
        {
            RtlDeleteHashTable(*HashTable);
            return FALSE;
        }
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
    if (LOBYTE(CompressionFormat) < COMPRESSION_FORMAT_LZNT1)
        return STATUS_INVALID_PARAMETER;
    if (LOBYTE(CompressionFormat) > 8)
        return STATUS_UNSUPPORTED_COMPRESSION;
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
    if (LOBYTE(CompressionFormat) < COMPRESSION_FORMAT_LZNT1)
        return STATUS_INVALID_PARAMETER;
    if (LOBYTE(CompressionFormat) > 8)
        return STATUS_UNSUPPORTED_COMPRESSION;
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
    if (LOBYTE(CompressionFormat) < COMPRESSION_FORMAT_LZNT1)
        return STATUS_INVALID_PARAMETER;
    if (LOBYTE(CompressionFormat) > 8)
        return STATUS_UNSUPPORTED_COMPRESSION;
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
BOOLEAN
RtlpReplaceSidPrefix(
    _Inout_ PISID Sid,
    _In_ const SID *OldSid,
    _In_ const SID *NewSid)
{
    ULONG Count = OldSid->SubAuthorityCount;

    if (Sid->Revision != OldSid->Revision ||
        (Sid->SubAuthorityCount != Count && Sid->SubAuthorityCount != Count + 1) ||
        RtlCompareMemory(&Sid->IdentifierAuthority, &OldSid->IdentifierAuthority, sizeof(SID_IDENTIFIER_AUTHORITY)) !=
            sizeof(SID_IDENTIFIER_AUTHORITY) ||
        RtlCompareMemory(Sid->SubAuthority, OldSid->SubAuthority, Count * sizeof(ULONG)) != Count * sizeof(ULONG))
        return FALSE;
    RtlCopyMemory(Sid->SubAuthority, NewSid->SubAuthority, Count * sizeof(ULONG));
    return TRUE;
}

static
VOID
RtlpReplaceSidsInAcl(
    _Inout_ PACL Acl,
    _In_ const SID *OldSid,
    _In_ const SID *NewSid,
    _Inout_ PULONG Changes)
{
    PACE_HEADER Ace = (PACE_HEADER)(Acl + 1);
    PISID Sid;
    ULONG Index;

    for (Index = 0; Index < Acl->AceCount; Index++)
    {
        if (Ace->AceType <= SYSTEM_ALARM_ACE_TYPE)
            Sid = (PISID)((PUCHAR)Ace + 8);
        else if (Ace->AceType == ACCESS_ALLOWED_COMPOUND_ACE_TYPE)
            Sid = (PISID)((PUCHAR)Ace + 0xC + RtlLengthSid((PSID)((PUCHAR)Ace + 0xC)));
        else
            Sid = NULL;
        if (Sid != NULL && RtlpReplaceSidPrefix(Sid, OldSid, NewSid))
            (*Changes)++;
        Ace = (PACE_HEADER)((PUCHAR)Ace + Ace->AceSize);
    }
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
    BOOLEAN Present = FALSE, Defaulted;
    NTSTATUS Status;

    *NumChanges = 0;
    Status = RtlGetOwnerSecurityDescriptor(SecurityDescriptor, &Owner, &Defaulted);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Owner != NULL && RtlpReplaceSidPrefix(Owner, OldSid, NewSid))
        (*NumChanges)++;
    Status = RtlGetGroupSecurityDescriptor(SecurityDescriptor, &Group, &Defaulted);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Group != NULL && RtlpReplaceSidPrefix(Group, OldSid, NewSid))
        (*NumChanges)++;
    Status = RtlGetDaclSecurityDescriptor(SecurityDescriptor, &Present, &Dacl, &Defaulted);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Present && Dacl != NULL)
        RtlpReplaceSidsInAcl(Dacl, OldSid, NewSid, NumChanges);
    Status = RtlGetSaclSecurityDescriptor(SecurityDescriptor, &Present, &Sacl, &Defaulted);
    if (NT_SUCCESS(Status) && Present && Sacl != NULL)
        RtlpReplaceSidsInAcl(Sacl, OldSid, NewSid, NumChanges);
    return Status;
}

NTSTATUS
NTAPI
RtlGetPersistedStateLocation(
    _In_opt_ PCWSTR SourceID,
    _In_opt_ PCWSTR CustomValue,
    _In_opt_ PCWSTR DefaultPath,
    _In_ STATE_LOCATION_TYPE StateLocationType,
    _Out_writes_bytes_to_opt_(BufferLengthIn, *BufferLengthOut) PWCHAR TargetPath,
    _In_ ULONG BufferLengthIn,
    _Out_opt_ PULONG BufferLengthOut)
{
    SIZE_T Bytes;

    UNREFERENCED_PARAMETER(SourceID);
    UNREFERENCED_PARAMETER(CustomValue);
    PAGED_CODE_RTL();

    if (StateLocationType != LocationTypeRegistry && StateLocationType != LocationTypeFileSystem)
        return STATUS_INVALID_PARAMETER_3;
    /* TODO: the redirection map of the state-separated editions; every source keeps its default location */
    if (DefaultPath == NULL)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    Bytes = (wcslen(DefaultPath) + 1) * sizeof(WCHAR);
    if (Bytes > MAXULONG)
        return STATUS_INVALID_PARAMETER;
    if (BufferLengthOut != NULL)
        *BufferLengthOut = (ULONG)Bytes;
    if (TargetPath == NULL || BufferLengthIn < Bytes)
        return STATUS_BUFFER_OVERFLOW;

    RtlCopyMemory(TargetPath, DefaultPath, Bytes);
    ASSERT(TargetPath[Bytes / sizeof(WCHAR) - 1] == UNICODE_NULL);
    return STATUS_SUCCESS;
}
