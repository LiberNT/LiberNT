/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Directory streams and their file identifier descriptors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

NTSTATUS
UdfsReadDirectory(
    _In_ PUDFS_VCB Vcb,
    _In_ const UDFS_ICB *Icb,
    _Out_ PUCHAR *Data,
    _Out_ PULONG Length)
{
    PUCHAR Buffer;
    NTSTATUS Status;

    *Data = NULL;
    *Length = 0;
    if (Icb->FileType != UDF_ICB_FILE_TYPE_DIRECTORY) return STATUS_NOT_A_DIRECTORY;
    if (Icb->InformationLength > UDFS_MAX_DIRECTORY) return STATUS_FILE_CORRUPT_ERROR;
    if (Icb->InformationLength == 0) return STATUS_SUCCESS;

    Buffer = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Icb->InformationLength, TAG_UDFS_IO);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = UdfsReadIcbData(Vcb, Icb, 0, Buffer, (ULONG)Icb->InformationLength);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_UDFS_IO);
        return Status;
    }

    *Data = Buffer;
    *Length = (ULONG)Icb->InformationLength;
    return STATUS_SUCCESS;
}

static
USHORT
UdfsNameCrc(
    _In_reads_(Count) const WCHAR *Name,
    _In_ USHORT Count)
{
    UCHAR Bytes[2 * UDFS_MAX_NAME];
    USHORT Index;

    ASSERT(Count <= UDFS_MAX_NAME);
    for (Index = 0; Index < Count; Index++)
    {
        Bytes[Index * 2] = (UCHAR)(Name[Index] >> 8);
        Bytes[Index * 2 + 1] = (UCHAR)Name[Index];
    }
    return UdfsCrc(Bytes, Count * 2);
}

static
BOOLEAN
UdfsIllegalLongCharacter(
    _In_ WCHAR Char)
{
    return Char < 0x20 || wcschr(L"\\/:*?\"<>|", Char) != NULL;
}

static
VOID
UdfsTranslateLongName(
    _Inout_ PUDFS_DIRENT Entry)
{
    static const WCHAR Hex[] = L"0123456789ABCDEF";
    WCHAR Original[UDFS_MAX_NAME], Extension[5];
    USHORT Count = Entry->Name.Length / sizeof(WCHAR), Index, Out = 0, ExtensionIndex = 0, NewExtensionIndex = 0;
    USHORT ExtensionLength = 0, Crc;
    BOOLEAN NeedsCrc = FALSE, HasExtension = FALSE;
    WCHAR Char;

    ASSERT(Count <= UDFS_MAX_NAME);
    RtlCopyMemory(Original, Entry->NameBuffer, Count * sizeof(WCHAR));

    for (Index = 0; Index < Count; Index++)
    {
        Char = Original[Index];
        if (UdfsIllegalLongCharacter(Char))
        {
            NeedsCrc = TRUE;
            Char = L'_';
            while (Index + 1 < Count && UdfsIllegalLongCharacter(Original[Index + 1])) Index++;
        }
        if (Char == L'.' && Count - Index - 1 <= RTL_NUMBER_OF(Extension))
        {
            HasExtension = (Count != Index + 1);
            ExtensionIndex = Index;
            NewExtensionIndex = Out;
        }
        if (Out < UDFS_MAX_NAME)
            Entry->NameBuffer[Out++] = Char;
        else
            NeedsCrc = TRUE;
    }
    if (!NeedsCrc)
    {
        Entry->Name.Length = Out * sizeof(WCHAR);
        return;
    }

    if (HasExtension)
    {
        USHORT Longest;

        for (Index = 0; Index < RTL_NUMBER_OF(Extension) && ExtensionIndex + Index + 1 < Count; Index++)
        {
            Char = Original[ExtensionIndex + Index + 1];
            if (UdfsIllegalLongCharacter(Char))
            {
                Char = L'_';
                while (ExtensionIndex + Index + 2 < Count && UdfsIllegalLongCharacter(Original[ExtensionIndex + Index + 2]))
                    Index++;
            }
            Extension[ExtensionLength++] = Char;
        }
        Longest = UDFS_MAX_NAME - 5 - ExtensionLength - 1;
        Out = (Out > Longest) ? Longest : NewExtensionIndex;
    }
    else if (Out > UDFS_MAX_NAME - 5)
    {
        Out = UDFS_MAX_NAME - 5;
    }

    Crc = UdfsNameCrc(Original, Count);
    Entry->NameBuffer[Out++] = L'#';
    Entry->NameBuffer[Out++] = Hex[(Crc >> 12) & 0xF];
    Entry->NameBuffer[Out++] = Hex[(Crc >> 8) & 0xF];
    Entry->NameBuffer[Out++] = Hex[(Crc >> 4) & 0xF];
    Entry->NameBuffer[Out++] = Hex[Crc & 0xF];
    if (HasExtension)
    {
        Entry->NameBuffer[Out++] = L'.';
        for (Index = 0; Index < ExtensionLength; Index++) Entry->NameBuffer[Out++] = Extension[Index];
    }
    ASSERT(Out <= UDFS_MAX_NAME);
    Entry->Name.Length = Out * sizeof(WCHAR);
}

NTSTATUS
UdfsNextDirent(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ ULONGLONG Offset,
    _Out_ PUDFS_DIRENT Entry)
{
    const UDF_FILE_IDENTIFIER_DESCRIPTOR *Fid;
    ULONG Fixed = FIELD_OFFSET(UDF_FILE_IDENTIFIER_DESCRIPTOR, Data), Size;
    USHORT NameLength;
    NTSTATUS Status;

    RtlZeroMemory(Entry, FIELD_OFFSET(UDFS_DIRENT, NameBuffer));
    Entry->Name.Buffer = Entry->NameBuffer;
    Entry->Name.MaximumLength = sizeof(Entry->NameBuffer);
    Entry->OriginalName.Buffer = Entry->OriginalBuffer;
    Entry->OriginalName.MaximumLength = sizeof(Entry->OriginalBuffer);

    if (Offset >= Length) return STATUS_NO_MORE_ENTRIES;
    if (Length - Offset < Fixed) return STATUS_FILE_CORRUPT_ERROR;

    Fid = (const UDF_FILE_IDENTIFIER_DESCRIPTOR *)(Data + Offset);
    if (Fid->Tag.Identifier != UDF_TAG_FID) return STATUS_CRC_ERROR;
    Size = (Fixed + Fid->ImplementationUseLength + Fid->FileIdentifierLength + 3) & ~3UL;
    if (Size > Length - Offset) return STATUS_FILE_CORRUPT_ERROR;
    if (Fid->Tag.CrcLength > Size - sizeof(UDF_TAG)) return STATUS_CRC_ERROR;
    if (UdfsCrc((const UCHAR *)Fid + sizeof(UDF_TAG), Fid->Tag.CrcLength) != Fid->Tag.Crc) return STATUS_CRC_ERROR;

    Entry->Next = Offset + Size;
    Entry->Icb = Fid->Icb.Location;
    Entry->Characteristics = Fid->FileCharacteristics;

    if (Fid->FileIdentifierLength != 0)
    {
        Status = UdfsDecodeCs0(Fid->Data + Fid->ImplementationUseLength, Fid->FileIdentifierLength, Entry->NameBuffer,
                               UDFS_MAX_NAME, &NameLength);
        if (!NT_SUCCESS(Status)) return Status;
        Entry->Name.Length = NameLength;
        RtlCopyMemory(Entry->OriginalBuffer, Entry->NameBuffer, NameLength);
        Entry->OriginalName.Length = NameLength;
        UdfsTranslateLongName(Entry);
    }
    return STATUS_SUCCESS;
}

NTSTATUS
UdfsLookup(
    _In_ PUDFS_VCB Vcb,
    _In_ PUDFS_FCB Directory,
    _In_ PCUNICODE_STRING Name,
    _Out_ PUDFS_DIRENT Entry)
{
    PUCHAR Data;
    ULONG Length;
    ULONGLONG Offset = 0;
    NTSTATUS Status;

    Status = UdfsReadDirectory(Vcb, &Directory->Icb, &Data, &Length);
    if (!NT_SUCCESS(Status)) return Status;

    for (;;)
    {
        Status = UdfsNextDirent(Data, Length, Offset, Entry);
        if (!NT_SUCCESS(Status)) break;
        Offset = Entry->Next;
        if (Entry->Characteristics & (UDF_FID_DELETED | UDF_FID_PARENT)) continue;
        if (RtlEqualUnicodeString(&Entry->Name, Name, TRUE)) break;
    }

    if (Data != NULL) ExFreePoolWithTag(Data, TAG_UDFS_IO);
    return (Status == STATUS_NO_MORE_ENTRIES) ? STATUS_OBJECT_NAME_NOT_FOUND : Status;
}

ULONG
UdfsAttributes(
    _In_ const UDFS_ICB *Icb,
    _In_ UCHAR Characteristics)
{
    ULONG Attributes = FILE_ATTRIBUTE_READONLY;

    if (Icb->FileType == UDF_ICB_FILE_TYPE_DIRECTORY) Attributes |= FILE_ATTRIBUTE_DIRECTORY;
    if (Characteristics & UDF_FID_HIDDEN) Attributes |= FILE_ATTRIBUTE_HIDDEN;
    return Attributes;
}

ULONGLONG
UdfsFileId(
    _In_ const UDF_LB_ADDR *Location)
{
    return ((ULONGLONG)Location->Partition << 32) | Location->Block;
}

static
BOOLEAN
UdfsIllegalDosCharacter(
    _In_ WCHAR Char)
{
    return Char < 0x20 || wcschr(L"\\/:*?\"<>|+,;=[]", Char) != NULL;
}

static
USHORT
UdfsDosPart(
    _In_reads_(Count) const WCHAR *Name,
    _In_ USHORT Count,
    _Out_writes_(Capacity) PWCHAR Out,
    _In_ USHORT Capacity,
    _Inout_ PBOOLEAN NeedsCrc)
{
    USHORT Index, Used = 0, Seen = 0;

    for (Index = 0; Index < Count; Index++)
    {
        WCHAR Char = Name[Index];

        if (Char == L' ' || Char == L'.')
        {
            *NeedsCrc = TRUE;
            continue;
        }
        if (UdfsIllegalDosCharacter(Char))
        {
            *NeedsCrc = TRUE;
            Char = L'_';
        }
        if (Used < Capacity) Out[Used++] = RtlUpcaseUnicodeChar(Char);
        Seen++;
    }
    if (Seen > Capacity) *NeedsCrc = TRUE;
    return Used;
}

VOID
UdfsShortName(
    _In_ PCUNICODE_STRING Name,
    _Out_writes_(12) PWCHAR ShortName,
    _Out_ PCCHAR ShortNameLength)
{
    static const WCHAR Digits[] = L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ#_~-@";
    UNICODE_STRING Copy = *Name;
    BOOLEAN Spaces = FALSE, NeedsCrc = FALSE, HasDot;
    USHORT Count = Name->Length / sizeof(WCHAR), Dot, BaseLength, ExtensionLength, Out, Crc, Index;
    WCHAR Base[8], Extension[3];

    *ShortNameLength = 0;
    if (Count == 0 || Count > UDFS_MAX_NAME) return;
    if (RtlIsNameLegalDOS8Dot3(&Copy, NULL, &Spaces) && !Spaces) return;

    for (Dot = Count; Dot > 0 && Name->Buffer[Dot - 1] != L'.'; Dot--);
    HasDot = (Dot != 0 && Dot != Count);
    BaseLength = UdfsDosPart(Name->Buffer, HasDot ? Dot - 1 : Count, Base, RTL_NUMBER_OF(Base), &NeedsCrc);
    ExtensionLength = HasDot ? UdfsDosPart(Name->Buffer + Dot, Count - Dot, Extension, RTL_NUMBER_OF(Extension), &NeedsCrc) : 0;
    if (!HasDot && Dot == Count) NeedsCrc = TRUE;

    Out = 0;
    if (NeedsCrc)
    {
        Crc = UdfsNameCrc(Name->Buffer, Count);
        for (Index = 0; Index < min(BaseLength, 4); Index++) ShortName[Out++] = Base[Index];
        ShortName[Out++] = L'#';
        ShortName[Out++] = Digits[Crc / (41 * 41)];
        ShortName[Out++] = Digits[(Crc / 41) % 41];
        ShortName[Out++] = Digits[Crc % 41];
    }
    else
    {
        for (Index = 0; Index < BaseLength; Index++) ShortName[Out++] = Base[Index];
    }
    if (ExtensionLength)
    {
        ShortName[Out++] = L'.';
        for (Index = 0; Index < ExtensionLength; Index++) ShortName[Out++] = Extension[Index];
    }
    *ShortNameLength = (CCHAR)(Out * sizeof(WCHAR));
}
