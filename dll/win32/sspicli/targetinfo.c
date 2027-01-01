/*
 * PROJECT:     LiberNT Security Support Provider Interface
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Marshaling of credential target information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "wincred.h"

#define TARGET_INFO_MAGIC 0x91856535
#define TARGET_INFO_STRINGS 7
#define TARGET_INFO_HEADER_SIZE (3 * sizeof(ULONG) + (TARGET_INFO_STRINGS + 1) * sizeof(USHORT))
#define TARGET_INFO_SIZE_SIZE sizeof(ULONG)

static const WCHAR Alphabet[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789#-";

static ULONG EncodedLength(ULONG Bytes)
{
    return (Bytes / 3) * 4 + (Bytes % 3 ? Bytes % 3 + 1 : 0);
}

static WCHAR *Encode(WCHAR *Out, const BYTE *Bytes, ULONG Length)
{
    ULONG Index, Value, Count, Char;

    for (Index = 0; Index < Length; Index += 3)
    {
        Count = min(3, Length - Index);
        Value = Bytes[Index];
        if (Count > 1)
            Value |= Bytes[Index + 1] << 8;
        if (Count > 2)
            Value |= Bytes[Index + 2] << 16;
        for (Char = 0; Char <= Count; Char++)
            *Out++ = Alphabet[(Value >> (6 * Char)) & 63];
    }
    return Out;
}

static int AlphabetIndex(WCHAR Char)
{
    if (Char >= L'A' && Char <= L'Z') return Char - L'A';
    if (Char >= L'a' && Char <= L'z') return Char - L'a' + 26;
    if (Char >= L'0' && Char <= L'9') return Char - L'0' + 52;
    if (Char == L'#') return 62;
    if (Char == L'-') return 63;
    return -1;
}

static BOOL Decode(BYTE *Bytes, ULONG Length, const WCHAR *In)
{
    ULONG Index, Value, Count, Char;
    int Digit;

    for (Index = 0; Index < Length; Index += 3)
    {
        Count = min(3, Length - Index);
        Value = 0;
        for (Char = 0; Char <= Count; Char++)
        {
            if ((Digit = AlphabetIndex(*In++)) < 0)
                return FALSE;
            Value |= (ULONG)Digit << (6 * Char);
        }
        Bytes[Index] = (BYTE)Value;
        if (Count > 1)
            Bytes[Index + 1] = (BYTE)(Value >> 8);
        if (Count > 2)
            Bytes[Index + 2] = (BYTE)(Value >> 16);
    }
    return TRUE;
}

static PCWSTR *TargetStrings(PCREDENTIAL_TARGET_INFORMATIONW Info, PCWSTR *Strings)
{
    Strings[0] = Info->TargetName;
    Strings[1] = Info->NetbiosServerName;
    Strings[2] = Info->DnsServerName;
    Strings[3] = Info->NetbiosDomainName;
    Strings[4] = Info->DnsDomainName;
    Strings[5] = Info->DnsTreeName;
    Strings[6] = Info->PackageName;
    return Strings;
}

NTSTATUS
NTAPI
CredMarshalTargetInfo(
    _In_ PCREDENTIAL_TARGET_INFORMATIONW InTargetInfo,
    _Outptr_result_bytebuffer_(*BufferSize) PUSHORT *Buffer,
    _Out_ PULONG BufferSize)
{
    BYTE Header[TARGET_INFO_HEADER_SIZE] = { 0 };
    PCWSTR Strings[TARGET_INFO_STRINGS];
    ULONG Lengths[TARGET_INFO_STRINGS], Chars, Index, Size, Magic = TARGET_INFO_MAGIC;
    USHORT ByteLength;
    WCHAR *Out, *Cursor;

    TargetStrings(InTargetInfo, Strings);
    Chars = EncodedLength(TARGET_INFO_HEADER_SIZE) + EncodedLength(InTargetInfo->CredTypeCount * sizeof(DWORD)) +
            EncodedLength(TARGET_INFO_SIZE_SIZE);
    for (Index = 0; Index < TARGET_INFO_STRINGS; Index++)
    {
        Lengths[Index] = Strings[Index] ? (ULONG)wcslen(Strings[Index]) : 0;
        if (Lengths[Index] * sizeof(WCHAR) > 0xffff)
            return STATUS_INVALID_PARAMETER;
        Chars += Lengths[Index];
    }
    Size = Chars * sizeof(WCHAR);

    memcpy(Header, &Magic, sizeof(ULONG));
    memcpy(Header + sizeof(ULONG), &InTargetInfo->Flags, sizeof(ULONG));
    memcpy(Header + 2 * sizeof(ULONG), &InTargetInfo->CredTypeCount, sizeof(ULONG));
    for (Index = 0; Index < TARGET_INFO_STRINGS; Index++)
    {
        ByteLength = (USHORT)(Lengths[Index] * sizeof(WCHAR));
        memcpy(Header + 3 * sizeof(ULONG) + Index * sizeof(USHORT), &ByteLength, sizeof(USHORT));
    }

    if (!(Out = malloc(Size)))
        return STATUS_NO_MEMORY;
    Cursor = Encode(Out, Header, sizeof(Header));
    Cursor = Encode(Cursor, (const BYTE *)InTargetInfo->CredTypes, InTargetInfo->CredTypeCount * sizeof(DWORD));
    for (Index = 0; Index < TARGET_INFO_STRINGS; Index++)
    {
        memcpy(Cursor, Strings[Index], Lengths[Index] * sizeof(WCHAR));
        Cursor += Lengths[Index];
    }
    Encode(Cursor, (const BYTE *)&Size, sizeof(Size));
    *Buffer = (PUSHORT)Out;
    *BufferSize = Size;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
CredUnmarshalTargetInfo(
    _In_reads_bytes_(BufferSize) PUSHORT Buffer,
    _In_ ULONG BufferSize,
    _Outptr_opt_ PCREDENTIAL_TARGET_INFORMATIONW *RetTargetInfo,
    _Out_opt_ PULONG RetActualSize)
{
    BYTE Header[TARGET_INFO_HEADER_SIZE];
    USHORT Lengths[TARGET_INFO_STRINGS];
    ULONG Size, Magic, Flags, Count, HeaderChars, TypesChars, SizeChars, StringChars = 0, Index;
    const WCHAR *Blob, *Strings;
    PCREDENTIAL_TARGET_INFORMATIONW Info;
    PWSTR *Fields[TARGET_INFO_STRINGS];
    BYTE *Cursor;
    SIZE_T AllocationSize;

    SizeChars = EncodedLength(TARGET_INFO_SIZE_SIZE);
    HeaderChars = EncodedLength(TARGET_INFO_HEADER_SIZE);
    if (!Buffer || BufferSize % sizeof(WCHAR) || BufferSize < (HeaderChars + SizeChars) * sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;
    if (!Decode((BYTE *)&Size, sizeof(Size), (const WCHAR *)Buffer + BufferSize / sizeof(WCHAR) - SizeChars) ||
        Size % sizeof(WCHAR) || Size > BufferSize || Size < (HeaderChars + SizeChars) * sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;

    Blob = (const WCHAR *)((const BYTE *)Buffer + BufferSize - Size);
    if (!Decode(Header, sizeof(Header), Blob))
        return STATUS_INVALID_PARAMETER;
    memcpy(&Magic, Header, sizeof(ULONG));
    memcpy(&Flags, Header + sizeof(ULONG), sizeof(ULONG));
    memcpy(&Count, Header + 2 * sizeof(ULONG), sizeof(ULONG));
    if (Magic != TARGET_INFO_MAGIC || Count > (Size / sizeof(WCHAR)))
        return STATUS_INVALID_PARAMETER;
    for (Index = 0; Index < TARGET_INFO_STRINGS; Index++)
    {
        memcpy(&Lengths[Index], Header + 3 * sizeof(ULONG) + Index * sizeof(USHORT), sizeof(USHORT));
        if (Lengths[Index] % sizeof(WCHAR))
            return STATUS_INVALID_PARAMETER;
        StringChars += Lengths[Index] / sizeof(WCHAR);
    }
    TypesChars = EncodedLength(Count * sizeof(DWORD));
    if (HeaderChars + TypesChars + StringChars + SizeChars != Size / sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;

    AllocationSize = sizeof(*Info) + Count * sizeof(DWORD) + (StringChars + TARGET_INFO_STRINGS) * sizeof(WCHAR);
    if (!(Info = calloc(1, AllocationSize)))
        return STATUS_NO_MEMORY;
    Cursor = (BYTE *)(Info + 1);
    Info->Flags = Flags;
    Info->CredTypeCount = Count;
    if (Count)
    {
        Info->CredTypes = (LPDWORD)Cursor;
        if (!Decode(Cursor, Count * sizeof(DWORD), Blob + HeaderChars))
        {
            free(Info);
            return STATUS_INVALID_PARAMETER;
        }
        Cursor += Count * sizeof(DWORD);
    }
    Fields[0] = &Info->TargetName;
    Fields[1] = &Info->NetbiosServerName;
    Fields[2] = &Info->DnsServerName;
    Fields[3] = &Info->NetbiosDomainName;
    Fields[4] = &Info->DnsDomainName;
    Fields[5] = &Info->DnsTreeName;
    Fields[6] = &Info->PackageName;
    Strings = Blob + HeaderChars + TypesChars;
    for (Index = 0; Index < TARGET_INFO_STRINGS; Index++)
    {
        if (!Lengths[Index])
            continue;
        *Fields[Index] = (PWSTR)Cursor;
        memcpy(Cursor, Strings, Lengths[Index]);
        Cursor += Lengths[Index] + sizeof(WCHAR);
        Strings += Lengths[Index] / sizeof(WCHAR);
    }

    if (RetTargetInfo)
        *RetTargetInfo = Info;
    else
        free(Info);
    if (RetActualSize)
        *RetActualSize = Size;
    return STATUS_SUCCESS;
}
