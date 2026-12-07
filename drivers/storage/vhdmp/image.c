/*
 * PROJECT:     LiberNT VHD Loopback Controller
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     ISO, VHD and VHDX image formats
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "vhdmp.h"

#define NDEBUG
#include <debug.h>

#define VHD_SECTOR 512
#define VHD_FIXED 2
#define VHD_DYNAMIC 3
#define VHD_DIFFERENCING 4
#define VHD_UNUSED 0xFFFFFFFF
#define VHD_DEFAULT_BLOCK (2 * VHDMP_MB)
#define VHD_EPOCH 125911584000000000LL

#define VHDX_HEADER1 (64 * 1024)
#define VHDX_HEADER2 (128 * 1024)
#define VHDX_REGION1 (192 * 1024)
#define VHDX_REGION2 (256 * 1024)
#define VHDX_HEADER_SIZE 4096
#define VHDX_REGION_SIZE (64 * 1024)
#define VHDX_LOG_SECTOR 4096
#define VHDX_PAYLOAD_NOT_PRESENT 0
#define VHDX_PAYLOAD_UNDEFINED 1
#define VHDX_PAYLOAD_ZERO 2
#define VHDX_PAYLOAD_UNMAPPED 3
#define VHDX_PAYLOAD_FULLY_PRESENT 6
#define VHDX_PAYLOAD_PARTIALLY_PRESENT 7
#define VHDX_SB_NOT_PRESENT 0
#define VHDX_SB_PRESENT 6
#define VHDX_CHUNK_SECTORS (1ULL << 23)
#define VHDX_MAX_SIZE (64ULL * 1024 * 1024 * 1024 * 1024)

static const GUID VhdxBatRegion = { 0x2DC27766, 0xF623, 0x4200, { 0x9D, 0x64, 0x11, 0x5E, 0x9B, 0xFD, 0x4A, 0x08 } };
static const GUID VhdxMetadataRegion = { 0x8B7CA206, 0x4790, 0x4B9A, { 0xB8, 0xFE, 0x57, 0x5F, 0x05, 0x0F, 0x88, 0x6E } };
static const GUID VhdxFileParameters = { 0xCAA16737, 0xFA36, 0x4D43, { 0xB3, 0xB6, 0x33, 0xF0, 0xAA, 0x44, 0xE7, 0x6B } };
static const GUID VhdxVirtualDiskSize = { 0x2FA54224, 0xCD1B, 0x4876, { 0xB2, 0x11, 0x5D, 0xBE, 0xD8, 0x3B, 0xF4, 0xB8 } };
static const GUID VhdxVirtualDiskId = { 0xBECA12AB, 0xB2E6, 0x4523, { 0x93, 0xEF, 0xC3, 0x09, 0xE0, 0x00, 0xC7, 0x46 } };
static const GUID VhdxLogicalSectorSize = { 0x8141BF1D, 0xA96F, 0x4709, { 0xBA, 0x47, 0xF2, 0x33, 0xA8, 0xFA, 0xAB, 0x5F } };
static const GUID VhdxPhysicalSectorSize = { 0xCDA348C7, 0x445D, 0x4471, { 0x9C, 0xC9, 0xE9, 0x88, 0x52, 0x51, 0xC5, 0x56 } };
static const GUID VhdxParentLocator = { 0xA8D35F2D, 0xB30B, 0x454D, { 0xAB, 0xF7, 0xD3, 0xD8, 0x48, 0x34, 0xAB, 0x0C } };
static const GUID VhdxLocatorType = { 0xB04AEFB7, 0xD19E, 0x4A81, { 0xB7, 0x89, 0x25, 0xB8, 0xE9, 0x44, 0x59, 0x13 } };
static const WCHAR VhdxCreator[] = L"LiberNT Virtual Disk Service";

static ULONG Crc32cTable[256];
static volatile LONG Crc32cReady;

static ULONG GetBe32(const UCHAR *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }
static ULONG64 GetBe64(const UCHAR *p) { return ((ULONG64)GetBe32(p) << 32) | GetBe32(p + 4); }
static VOID PutBe16(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 8); p[1] = (UCHAR)v; }
static VOID PutBe32(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 24); p[1] = (UCHAR)(v >> 16); p[2] = (UCHAR)(v >> 8); p[3] = (UCHAR)v; }
static VOID PutBe64(PUCHAR p, ULONG64 v) { PutBe32(p, (ULONG)(v >> 32)); PutBe32(p + 4, (ULONG)v); }
static ULONG GetLe16(const UCHAR *p) { return p[0] | ((ULONG)p[1] << 8); }
static ULONG GetLe32(const UCHAR *p) { return p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24); }
static ULONG64 GetLe64(const UCHAR *p) { return GetLe32(p) | ((ULONG64)GetLe32(p + 4) << 32); }
static VOID PutLe16(PUCHAR p, ULONG v) { p[0] = (UCHAR)v; p[1] = (UCHAR)(v >> 8); }
static VOID PutLe32(PUCHAR p, ULONG v) { PutLe16(p, v & 0xFFFF); PutLe16(p + 2, v >> 16); }
static VOID PutLe64(PUCHAR p, ULONG64 v) { PutLe32(p, (ULONG)v); PutLe32(p + 4, (ULONG)(v >> 32)); }
static ULONG64 AlignUp(ULONG64 Value, ULONG64 Alignment) { return (Value + Alignment - 1) & ~(Alignment - 1); }

static
BOOLEAN
RangeInFile(
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ ULONG64 FileSize)
{
    return Offset <= FileSize && Length <= FileSize - Offset;
}

static
ULONG
Crc32c(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ SIZE_T Length)
{
    ULONG Crc = 0xFFFFFFFF, Value, Bit, Index;

    if (!Crc32cReady)
    {
        for (Index = 0; Index < 256; Index++)
        {
            Value = Index;
            for (Bit = 0; Bit < 8; Bit++)
                Value = (Value & 1) ? (Value >> 1) ^ 0x82F63B78 : Value >> 1;
            Crc32cTable[Index] = Value;
        }
        InterlockedExchange(&Crc32cReady, 1);
    }
    while (Length--)
        Crc = Crc32cTable[(Crc ^ *Data++) & 0xFF] ^ (Crc >> 8);
    return ~Crc;
}

static
ULONG
VhdChecksum(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _In_ ULONG ChecksumOffset)
{
    ULONG Sum = 0, Index;

    for (Index = 0; Index < Length; Index++)
    {
        if (Index < ChecksumOffset || Index >= ChecksumOffset + 4)
            Sum += Data[Index];
    }
    return ~Sum;
}

static
NTSTATUS
FileRead(
    _In_ HANDLE File,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PVOID Buffer)
{
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER ByteOffset;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Length)
        return STATUS_SUCCESS;
    ByteOffset.QuadPart = (LONGLONG)Offset;
    Status = ZwReadFile(File, NULL, NULL, NULL, &Iosb, Buffer, Length, &ByteOffset, NULL);
    if (NT_SUCCESS(Status) && Iosb.Information != Length)
        Status = STATUS_END_OF_FILE;
    return Status;
}

static
NTSTATUS
FileWrite(
    _In_ HANDLE File,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) const VOID *Buffer)
{
    IO_STATUS_BLOCK Iosb;
    LARGE_INTEGER ByteOffset;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Length)
        return STATUS_SUCCESS;
    ByteOffset.QuadPart = (LONGLONG)Offset;
    Status = ZwWriteFile(File, NULL, NULL, NULL, &Iosb, (PVOID)Buffer, Length, &ByteOffset, NULL);
    if (NT_SUCCESS(Status) && Iosb.Information != Length)
        Status = STATUS_DISK_FULL;
    return Status;
}

static
NTSTATUS
FileFlush(
    _In_ HANDLE File)
{
    IO_STATUS_BLOCK Iosb;

    PAGED_CODE();
    return ZwFlushBuffersFile(File, &Iosb);
}

static
NTSTATUS
FileSetSize(
    _In_ HANDLE File,
    _In_ ULONG64 Size)
{
    FILE_END_OF_FILE_INFORMATION EndOfFile;
    IO_STATUS_BLOCK Iosb;

    PAGED_CODE();
    EndOfFile.EndOfFile.QuadPart = (LONGLONG)Size;
    return ZwSetInformationFile(File, &Iosb, &EndOfFile, sizeof(EndOfFile), FileEndOfFileInformation);
}

static
NTSTATUS
FileGetSize(
    _In_ HANDLE File,
    _Out_ PULONG64 Size)
{
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    PAGED_CODE();
    Status = ZwQueryInformationFile(File, &Iosb, &Standard, sizeof(Standard), FileStandardInformation);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Standard.Directory || Standard.EndOfFile.QuadPart < 0)
        return STATUS_INVALID_PARAMETER;
    *Size = (ULONG64)Standard.EndOfFile.QuadPart;
    return STATUS_SUCCESS;
}

static
NTSTATUS
FillRange(
    _In_ HANDLE File,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ UCHAR Value)
{
    PUCHAR Fill;
    ULONG Chunk;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    Fill = ExAllocatePoolWithTag(PagedPool, 64 * 1024, TAG_VHDMP);
    if (!Fill)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlFillMemory(Fill, 64 * 1024, Value);
    while (Length && NT_SUCCESS(Status))
    {
        Chunk = (ULONG)min(Length, 64 * 1024);
        Status = FileWrite(File, Offset, Chunk, Fill);
        Offset += Chunk;
        Length -= Chunk;
    }
    ExFreePoolWithTag(Fill, TAG_VHDMP);
    return Status;
}

static
NTSTATUS
NewGuid(
    _Out_ GUID *Guid)
{
    NTSTATUS Status;

    Status = ExUuidCreate(Guid);
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
}

static
VOID
FormatGuid(
    _In_ const GUID *Guid,
    _Out_writes_(39) PWCHAR Text)
{
    RtlStringCchPrintfW(Text, 39, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
                        Guid->Data1, Guid->Data2, Guid->Data3, Guid->Data4[0], Guid->Data4[1], Guid->Data4[2],
                        Guid->Data4[3], Guid->Data4[4], Guid->Data4[5], Guid->Data4[6], Guid->Data4[7]);
}

static
NTSTATUS
SetString(
    _Out_ PUNICODE_STRING Destination,
    _In_reads_bytes_(Length) const VOID *Text,
    _In_ ULONG Length)
{
    RtlInitEmptyUnicodeString(Destination, NULL, 0);
    if (!Length)
        return STATUS_SUCCESS;
    if (Length > MAXUSHORT - sizeof(WCHAR))
        return STATUS_INVALID_PARAMETER;
    Destination->Buffer = ExAllocatePoolWithTag(PagedPool, Length + sizeof(WCHAR), TAG_VHDMP);
    if (!Destination->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Destination->Buffer, Text, Length);
    Destination->Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
    Destination->Length = (USHORT)Length;
    Destination->MaximumLength = (USHORT)(Length + sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
VOID
FreeString(
    _Inout_ PUNICODE_STRING String)
{
    if (String->Buffer)
        ExFreePoolWithTag(String->Buffer, TAG_VHDMP);
    RtlInitEmptyUnicodeString(String, NULL, 0);
}

static
NTSTATUS
AddLocator(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG Kind,
    _In_reads_bytes_(Length) const VOID *Text,
    _In_ ULONG Length)
{
    NTSTATUS Status;

    if (!Length || Image->LocatorCount >= VHDMP_MAX_LOCATORS)
        return STATUS_SUCCESS;
    Status = SetString(&Image->Locator[Image->LocatorCount], Text, Length);
    if (NT_SUCCESS(Status))
        Image->LocatorKind[Image->LocatorCount++] = Kind;
    return Status;
}

static
VOID
VhdGeometry(
    _In_ ULONG64 Size,
    _Out_ PULONG Cylinders,
    _Out_ PULONG Heads,
    _Out_ PULONG SectorsPerTrack)
{
    ULONG64 TotalSectors = Size / VHD_SECTOR, CylinderTimesHeads;

    if (TotalSectors > 65535ULL * 16 * 255)
        TotalSectors = 65535ULL * 16 * 255;
    if (TotalSectors >= 65535ULL * 16 * 63)
    {
        *SectorsPerTrack = 255;
        *Heads = 16;
        CylinderTimesHeads = TotalSectors / 255;
    }
    else
    {
        *SectorsPerTrack = 17;
        CylinderTimesHeads = TotalSectors / 17;
        *Heads = (ULONG)((CylinderTimesHeads + 1023) / 1024);
        if (*Heads < 4)
            *Heads = 4;
        if (CylinderTimesHeads >= *Heads * 1024ULL || *Heads > 16)
        {
            *SectorsPerTrack = 31;
            *Heads = 16;
            CylinderTimesHeads = TotalSectors / 31;
        }
        if (CylinderTimesHeads >= *Heads * 1024ULL)
        {
            *SectorsPerTrack = 63;
            *Heads = 16;
            CylinderTimesHeads = TotalSectors / 63;
        }
    }
    *Cylinders = (ULONG)(CylinderTimesHeads / *Heads);
}

static
ULONG
VhdTimestamp(VOID)
{
    LARGE_INTEGER Now;

    KeQuerySystemTime(&Now);
    if (Now.QuadPart < VHD_EPOCH)
        return 0;
    return (ULONG)((Now.QuadPart - VHD_EPOCH) / 10000000);
}

static
VOID
VhdBuildFooter(
    _Out_writes_bytes_(512) PUCHAR Footer,
    _In_ ULONG Type,
    _In_ ULONG64 Size,
    _In_ const GUID *UniqueId)
{
    ULONG Cylinders, Heads, SectorsPerTrack;

    RtlZeroMemory(Footer, 512);
    RtlCopyMemory(Footer, "conectix", 8);
    PutBe32(Footer + 8, 2);
    PutBe32(Footer + 12, 0x00010000);
    PutBe64(Footer + 16, Type == VHD_FIXED ? 0xFFFFFFFFFFFFFFFFULL : 512);
    PutBe32(Footer + 24, VhdTimestamp());
    RtlCopyMemory(Footer + 28, "win ", 4);
    PutBe32(Footer + 32, 0x000A0000);
    RtlCopyMemory(Footer + 36, "Wi2k", 4);
    PutBe64(Footer + 40, Size);
    PutBe64(Footer + 48, Size);
    VhdGeometry(Size, &Cylinders, &Heads, &SectorsPerTrack);
    PutBe16(Footer + 56, Cylinders);
    Footer[58] = (UCHAR)Heads;
    Footer[59] = (UCHAR)SectorsPerTrack;
    PutBe32(Footer + 60, Type);
    RtlCopyMemory(Footer + 68, UniqueId, 16);
    PutBe32(Footer + 64, VhdChecksum(Footer, 512, 64));
}

static
NTSTATUS
VhdOpen(
    _Inout_ PVHDMP_IMAGE Image)
{
    UCHAR Header[1024];
    PUCHAR Locator, Data;
    ULONG Index, Code, DataLength, BatBytes;
    ULONG64 DataOffset;
    NTSTATUS Status;

    PAGED_CODE();

    if (Image->FileSize < 3 * 512)
        return STATUS_FILE_CORRUPT_ERROR;
    Status = FileRead(Image->FileHandle, Image->FileSize - 512, 512, Image->Footer);
    if (!NT_SUCCESS(Status))
        return Status;
    if (RtlCompareMemory(Image->Footer, "conectix", 8) != 8 ||
        GetBe32(Image->Footer + 64) != VhdChecksum(Image->Footer, 512, 64) ||
        (GetBe32(Image->Footer + 12) >> 16) != 1)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Image->FooterOffset = Image->FileSize - 512;
    Image->VirtualSize = GetBe64(Image->Footer + 48);
    Image->LogicalSectorSize = VHD_SECTOR;
    Image->PhysicalSectorSize = VHD_SECTOR;
    RtlCopyMemory(&Image->Identifier, Image->Footer + 68, sizeof(GUID));
    RtlCopyMemory(&Image->VirtualDiskId, Image->Footer + 68, sizeof(GUID));
    if (!Image->VirtualSize || Image->VirtualSize % VHD_SECTOR)
        return STATUS_FILE_CORRUPT_ERROR;

    switch (GetBe32(Image->Footer + 60))
    {
        case VHD_FIXED:
            Image->Subtype = VHDMP_SUBTYPE_FIXED;
            Image->Is4kAligned = TRUE;
            if (Image->FileSize - 512 < Image->VirtualSize)
                return STATUS_FILE_CORRUPT_ERROR;
            return STATUS_SUCCESS;
        case VHD_DYNAMIC:
            Image->Subtype = VHDMP_SUBTYPE_DYNAMIC;
            break;
        case VHD_DIFFERENCING:
            Image->Subtype = VHDMP_SUBTYPE_DIFFERENCING;
            break;
        default:
            return STATUS_FILE_CORRUPT_ERROR;
    }

    DataOffset = GetBe64(Image->Footer + 16);
    if (DataOffset > Image->FileSize - 512 - sizeof(Header))
        return STATUS_FILE_CORRUPT_ERROR;
    Status = FileRead(Image->FileHandle, DataOffset, sizeof(Header), Header);
    if (!NT_SUCCESS(Status))
        return Status;
    if (RtlCompareMemory(Header, "cxsparse", 8) != 8 || GetBe32(Header + 36) != VhdChecksum(Header, sizeof(Header), 36))
        return STATUS_FILE_CORRUPT_ERROR;

    Image->BatOffset = GetBe64(Header + 16);
    Image->BatEntries = GetBe32(Header + 28);
    Image->BlockSize = GetBe32(Header + 32);
    if (Image->BlockSize < VHD_SECTOR || (Image->BlockSize & (Image->BlockSize - 1)) ||
        (ULONG64)Image->BatEntries * Image->BlockSize < Image->VirtualSize ||
        Image->BatEntries > 0x10000000 || Image->BatOffset % VHD_SECTOR)
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Image->BitmapSize = (ULONG)AlignUp(Image->BlockSize / VHD_SECTOR / 8, VHD_SECTOR);
    BatBytes = (ULONG)AlignUp((ULONG64)Image->BatEntries * 4, VHD_SECTOR);
    if (!RangeInFile(Image->BatOffset, BatBytes, Image->FileSize))
        return STATUS_FILE_CORRUPT_ERROR;
    Image->Bat = ExAllocatePoolWithTag(PagedPool, BatBytes, TAG_VHDMP);
    if (!Image->Bat)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = FileRead(Image->FileHandle, Image->BatOffset, BatBytes, Image->Bat);
    if (!NT_SUCCESS(Status))
        return Status;
    Image->Is4kAligned = TRUE;
    for (Index = 0; Index < Image->BatEntries; Index++)
    {
        Image->Bat[Index] = GetBe32((PUCHAR)&Image->Bat[Index]);
        if (Image->Bat[Index] != VHD_UNUSED && ((ULONG64)Image->Bat[Index] * VHD_SECTOR + Image->BitmapSize) % 4096)
            Image->Is4kAligned = FALSE;
    }

    if (Image->Subtype != VHDMP_SUBTYPE_DIFFERENCING)
        return STATUS_SUCCESS;

    RtlCopyMemory(&Image->ParentIdentifier, Header + 40, sizeof(GUID));
    Image->ParentTimestamp = GetBe32(Header + 56);
    Image->HasParent = TRUE;
    Image->NeedsParent = TRUE;
    for (Index = 0; Index < 8; Index++)
    {
        Locator = Header + 576 + Index * 24;
        Code = GetBe32(Locator);
        DataLength = GetBe32(Locator + 8);
        DataOffset = GetBe64(Locator + 16);
        if ((Code != 0x57327275 && Code != 0x57326B75) || !DataLength || DataLength > 65536 || DataLength & 1 ||
            !RangeInFile(DataOffset, DataLength, Image->FileSize))
        {
            continue;
        }
        Data = ExAllocatePoolWithTag(PagedPool, DataLength, TAG_VHDMP);
        if (!Data)
            return STATUS_INSUFFICIENT_RESOURCES;
        Status = FileRead(Image->FileHandle, DataOffset, DataLength, Data);
        if (NT_SUCCESS(Status))
            Status = AddLocator(Image, Code == 0x57327275 ? VHDMP_LOCATOR_RELATIVE : VHDMP_LOCATOR_ABSOLUTE, Data, DataLength);
        ExFreePoolWithTag(Data, TAG_VHDMP);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    return STATUS_SUCCESS;
}

static
BOOLEAN
VhdxHeaderValid(
    _In_reads_bytes_(VHDX_HEADER_SIZE) PUCHAR Header)
{
    UCHAR Copy[16];
    ULONG Checksum;

    if (RtlCompareMemory(Header, "head", 4) != 4)
        return FALSE;
    Checksum = GetLe32(Header + 4);
    RtlCopyMemory(Copy, Header + 4, 4);
    RtlZeroMemory(Header + 4, 4);
    Checksum = (Crc32c(Header, VHDX_HEADER_SIZE) == Checksum);
    RtlCopyMemory(Header + 4, Copy, 4);
    return (BOOLEAN)Checksum;
}

static
NTSTATUS
VhdxWriteHeaders(
    _Inout_ PVHDMP_IMAGE Image)
{
    UCHAR Header[VHDX_HEADER_SIZE];
    ULONG Pass;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Image->Writable);

    for (Pass = 0; Pass < 2; Pass++)
    {
        RtlCopyMemory(Header, Image->Header, sizeof(Header));
        PutLe64(Header + 8, Image->HeaderSequence + 1);
        PutLe32(Header + 4, 0);
        PutLe32(Header + 4, Crc32c(Header, sizeof(Header)));
        Status = FileWrite(Image->FileHandle, Image->HeaderSlot ? VHDX_HEADER1 : VHDX_HEADER2, sizeof(Header), Header);
        if (NT_SUCCESS(Status))
            Status = FileFlush(Image->FileHandle);
        if (!NT_SUCCESS(Status))
            return Status;
        Image->HeaderSlot ^= 1;
        Image->HeaderSequence++;
        RtlCopyMemory(Image->Header, Header, sizeof(Header));
    }
    return STATUS_SUCCESS;
}

static
BOOLEAN
VhdxEntryValid(
    _In_ PUCHAR Log,
    _In_ ULONG LogLength,
    _In_ ULONG Position,
    _In_ const UCHAR *LogGuid,
    _Out_ PULONG EntryLength,
    _Out_ PULONG64 Sequence)
{
    PUCHAR Entry = Log + Position, Descriptor, Data;
    ULONG Length, Count, Index, Checksum, DataIndex = 0;
    ULONG64 Seq;
    BOOLEAN Valid;

    if (Position + 64 > LogLength || RtlCompareMemory(Entry, "loge", 4) != 4)
        return FALSE;
    Length = GetLe32(Entry + 8);
    Seq = GetLe64(Entry + 16);
    Count = GetLe32(Entry + 24);
    if (!Length || Length % VHDX_LOG_SECTOR || Length > LogLength - Position || !Seq ||
        RtlCompareMemory(Entry + 32, LogGuid, 16) != 16 || GetLe32(Entry + 12) % VHDX_LOG_SECTOR)
    {
        return FALSE;
    }
    if (64 + (ULONG64)Count * 32 > Length)
        return FALSE;
    Checksum = GetLe32(Entry + 4);
    PutLe32(Entry + 4, 0);
    Valid = (Crc32c(Entry, Length) == Checksum);
    PutLe32(Entry + 4, Checksum);
    if (!Valid)
        return FALSE;

    Data = Entry + AlignUp(64 + (ULONG64)Count * 32, VHDX_LOG_SECTOR);
    for (Index = 0; Index < Count; Index++)
    {
        Descriptor = Entry + 64 + Index * 32;
        if (GetLe64(Descriptor + 24) != Seq)
            return FALSE;
        if (RtlCompareMemory(Descriptor, "desc", 4) == 4)
        {
            if (Data + (DataIndex + 1) * VHDX_LOG_SECTOR > Entry + Length)
                return FALSE;
            if (RtlCompareMemory(Data + DataIndex * VHDX_LOG_SECTOR, "data", 4) != 4 ||
                GetLe32(Data + DataIndex * VHDX_LOG_SECTOR + 4) != (ULONG)(Seq >> 32) ||
                GetLe32(Data + DataIndex * VHDX_LOG_SECTOR + 4092) != (ULONG)Seq)
            {
                return FALSE;
            }
            DataIndex++;
        }
        else if (RtlCompareMemory(Descriptor, "zero", 4) != 4)
        {
            return FALSE;
        }
    }
    *EntryLength = Length;
    *Sequence = Seq;
    return TRUE;
}

static
NTSTATUS
VhdxApplyUpdate(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_reads_bytes_opt_(VHDX_LOG_SECTOR) const UCHAR *Data)
{
    PAGED_CODE();
    ASSERT(Image->Writable);

    if (Data)
        return FileWrite(Image->FileHandle, Offset, VHDX_LOG_SECTOR, Data);
    return FillRange(Image->FileHandle, Offset, VHDX_LOG_SECTOR, 0);
}

static
NTSTATUS
VhdxReplayEntry(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ PUCHAR Entry)
{
    UCHAR Sector[VHDX_LOG_SECTOR];
    PUCHAR Descriptor, Data;
    ULONG Count, Index, DataIndex = 0;
    ULONG64 Offset, Length;
    NTSTATUS Status = STATUS_SUCCESS;

    Count = GetLe32(Entry + 24);
    Data = Entry + AlignUp(64 + (ULONG64)Count * 32, VHDX_LOG_SECTOR);
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        Descriptor = Entry + 64 + Index * 32;
        Offset = GetLe64(Descriptor + 16);
        if (Offset % VHDX_LOG_SECTOR)
            return STATUS_FILE_CORRUPT_ERROR;
        if (RtlCompareMemory(Descriptor, "desc", 4) == 4)
        {
            RtlCopyMemory(Sector, Descriptor + 8, 8);
            RtlCopyMemory(Sector + 8, Data + DataIndex * VHDX_LOG_SECTOR + 8, 4084);
            RtlCopyMemory(Sector + 4092, Descriptor + 4, 4);
            Status = VhdxApplyUpdate(Image, Offset, Sector);
            DataIndex++;
        }
        else
        {
            Length = GetLe64(Descriptor + 8);
            if (Length % VHDX_LOG_SECTOR || Length > 256ULL * VHDMP_MB)
                return STATUS_FILE_CORRUPT_ERROR;
            for (; Length && NT_SUCCESS(Status); Length -= VHDX_LOG_SECTOR, Offset += VHDX_LOG_SECTOR)
                Status = VhdxApplyUpdate(Image, Offset, NULL);
        }
    }
    return Status;
}

static
NTSTATUS
VhdxReplayLog(
    _Inout_ PVHDMP_IMAGE Image)
{
    ULONG Slots, Start, Position, Count, Length, Index, Tail, BestTail = 0, BestCount = 0;
    ULONG64 Sequence, LastSequence, BestSequence = 0, Flushed = 0, Last = 0;
    PUCHAR LogGuid = Image->Header + 48, Log;
    PULONG Run;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Image->Writable);

    if (!Image->LogLength || Image->LogLength % VHDMP_MB || Image->LogLength > 256 * VHDMP_MB ||
        Image->LogOffset % VHDMP_MB || !RangeInFile(Image->LogOffset, Image->LogLength, Image->FileSize))
    {
        return STATUS_FILE_CORRUPT_ERROR;
    }
    Slots = Image->LogLength / VHDX_LOG_SECTOR;
    Log = ExAllocatePoolWithTag(PagedPool, Image->LogLength, TAG_VHDMP);
    Run = ExAllocatePoolWithTag(PagedPool, Slots * sizeof(ULONG), TAG_VHDMP);
    if (!Log || !Run)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    Status = FileRead(Image->FileHandle, Image->LogOffset, Image->LogLength, Log);
    if (!NT_SUCCESS(Status))
        goto Done;

    for (Start = 0; Start < Image->LogLength;)
    {
        Count = 0;
        LastSequence = 0;
        Position = Start;
        while (Count < Slots && VhdxEntryValid(Log, Image->LogLength, Position, LogGuid, &Length, &Sequence) &&
               (!Count || Sequence == LastSequence + 1))
        {
            Run[Count++] = Position;
            LastSequence = Sequence;
            Position = (Position + Length) % Image->LogLength;
            if (Position == Start)
                break;
        }
        if (!Count)
        {
            Start += VHDX_LOG_SECTOR;
            continue;
        }
        Tail = GetLe32(Log + Run[Count - 1] + 12);
        for (Index = 0; Index < Count && Run[Index] != Tail; Index++);
        if (Index < Count && LastSequence > BestSequence)
        {
            BestSequence = LastSequence;
            BestTail = Tail;
            BestCount = Count - Index;
            Flushed = GetLe64(Log + Run[Count - 1] + 48);
            Last = GetLe64(Log + Run[Count - 1] + 56);
        }
        if (Run[Count - 1] < Start)
            break;
        Start = Run[Count - 1] + GetLe32(Log + Run[Count - 1] + 8);
    }

    if (!BestCount || Image->FileSize < Flushed)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Position = BestTail;
    for (Index = 0; Index < BestCount && NT_SUCCESS(Status); Index++)
    {
        Status = VhdxReplayEntry(Image, Log + Position);
        Position = (Position + GetLe32(Log + Position + 8)) % Image->LogLength;
    }
    if (!NT_SUCCESS(Status))
        goto Done;

    if (Image->FileSize < Last)
    {
        Status = FileSetSize(Image->FileHandle, Last);
        if (NT_SUCCESS(Status))
            Image->FileSize = Last;
    }
    if (NT_SUCCESS(Status))
    {
        Status = FileFlush(Image->FileHandle);
        if (NT_SUCCESS(Status))
        {
            RtlZeroMemory(Image->Header + 48, 16);
            Status = NewGuid((GUID *)(Image->Header + 16));
        }
        if (NT_SUCCESS(Status))
        {
            Image->FileWriteGuidChanged = TRUE;
            Status = VhdxWriteHeaders(Image);
        }
    }

Done:
    if (Run)
        ExFreePoolWithTag(Run, TAG_VHDMP);
    if (Log)
        ExFreePoolWithTag(Log, TAG_VHDMP);
    return Status;
}

static
ULONG
VhdxPayloadIndex(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Block)
{
    return (ULONG)(Block + Block / Image->ChunkRatio);
}

static
ULONG
VhdxBitmapIndex(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Block)
{
    return (ULONG)((Block / Image->ChunkRatio) * (Image->ChunkRatio + 1) + Image->ChunkRatio);
}

static
NTSTATUS
VhdxParseLocator(
    _Inout_ PVHDMP_IMAGE Image,
    _In_reads_bytes_(Length) PUCHAR Data,
    _In_ ULONG Length)
{
    static const struct { PCWSTR Key; ULONG Kind; } Keys[] =
    {
        { L"relative_path", VHDMP_LOCATOR_RELATIVE },
        { L"volume_path", VHDMP_LOCATOR_VOLUME },
        { L"absolute_win32_path", VHDMP_LOCATOR_ABSOLUTE },
    };
    UNICODE_STRING Key, Value;
    ULONG Count, Index, Pass, KeyOffset, ValueOffset, KeyLength, ValueLength;
    BOOLEAN Linkage = FALSE;
    NTSTATUS Status;

    if (Length < 20 || RtlCompareMemory(Data, &VhdxLocatorType, sizeof(GUID)) != sizeof(GUID))
        return STATUS_FILE_CORRUPT_ERROR;
    Count = GetLe16(Data + 18);
    if (20 + (ULONG64)Count * 12 > Length)
        return STATUS_FILE_CORRUPT_ERROR;

    for (Pass = 0; Pass <= RTL_NUMBER_OF(Keys); Pass++)
    {
        for (Index = 0; Index < Count; Index++)
        {
            KeyOffset = GetLe32(Data + 20 + Index * 12);
            ValueOffset = GetLe32(Data + 24 + Index * 12);
            KeyLength = GetLe16(Data + 28 + Index * 12);
            ValueLength = GetLe16(Data + 30 + Index * 12);
            if (!KeyLength || !ValueLength || (KeyLength | ValueLength | KeyOffset | ValueOffset) & 1 ||
                (ULONG64)KeyOffset + KeyLength > Length || (ULONG64)ValueOffset + ValueLength > Length)
            {
                return STATUS_FILE_CORRUPT_ERROR;
            }
            Key.Buffer = (PWCH)(Data + KeyOffset);
            Key.Length = Key.MaximumLength = (USHORT)KeyLength;
            Value.Buffer = (PWCH)(Data + ValueOffset);
            Value.Length = Value.MaximumLength = (USHORT)ValueLength;
            if (Pass == RTL_NUMBER_OF(Keys))
            {
                UNICODE_STRING Name = RTL_CONSTANT_STRING(L"parent_linkage");

                if (RtlEqualUnicodeString(&Key, &Name, FALSE) &&
                    NT_SUCCESS(RtlGUIDFromString(&Value, &Image->ParentIdentifier)))
                {
                    Linkage = TRUE;
                }
                continue;
            }
            {
                UNICODE_STRING Name;

                RtlInitUnicodeString(&Name, Keys[Pass].Key);
                if (!RtlEqualUnicodeString(&Key, &Name, FALSE))
                    continue;
            }
            Status = AddLocator(Image, Keys[Pass].Kind, Value.Buffer, Value.Length);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }
    return Linkage ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR;
}

static
NTSTATUS
VhdxOpen(
    _Inout_ PVHDMP_IMAGE Image)
{
    UCHAR First[VHDX_HEADER_SIZE], Second[VHDX_HEADER_SIZE];
    PUCHAR Region = NULL, Metadata = NULL, Entry, Item;
    ULONG Index, Count, Checksum, Offset, Length, Flags, Found = 0, BatBytes;
    ULONG64 MetadataOffset = 0, PayloadBlocks, BitmapBlocks, RegionOffset;
    ULONG MetadataLength = 0;
    BOOLEAN FirstValid, SecondValid;
    NTSTATUS Status;

    PAGED_CODE();

    if (Image->FileSize < 4 * VHDMP_MB)
        return STATUS_FILE_CORRUPT_ERROR;
    Status = FileRead(Image->FileHandle, 0, 8, First);
    if (!NT_SUCCESS(Status))
        return Status;
    if (RtlCompareMemory(First, "vhdxfile", 8) != 8)
        return STATUS_FILE_CORRUPT_ERROR;

    Status = FileRead(Image->FileHandle, VHDX_HEADER1, sizeof(First), First);
    if (NT_SUCCESS(Status))
        Status = FileRead(Image->FileHandle, VHDX_HEADER2, sizeof(Second), Second);
    if (!NT_SUCCESS(Status))
        return Status;
    FirstValid = VhdxHeaderValid(First);
    SecondValid = VhdxHeaderValid(Second);
    if (!FirstValid && !SecondValid)
        return STATUS_FILE_CORRUPT_ERROR;
    if (FirstValid && (!SecondValid || GetLe64(First + 8) >= GetLe64(Second + 8)))
    {
        RtlCopyMemory(Image->Header, First, sizeof(First));
        Image->HeaderSlot = 0;
    }
    else
    {
        RtlCopyMemory(Image->Header, Second, sizeof(Second));
        Image->HeaderSlot = 1;
    }
    Image->HeaderSequence = GetLe64(Image->Header + 8);
    if (GetLe16(Image->Header + 66) != 1)
        return STATUS_FILE_CORRUPT_ERROR;
    Image->LogLength = GetLe32(Image->Header + 68);
    Image->LogOffset = GetLe64(Image->Header + 72);
    RtlCopyMemory(&Image->Identifier, Image->Header + 32, sizeof(GUID));

    for (Index = 0; Index < 16 && !Image->Header[48 + Index]; Index++);
    if (Index < 16)
    {
        if (!Image->Writable)
            return STATUS_ACCESS_DENIED;
        if (GetLe16(Image->Header + 64) != 0)
            return STATUS_FILE_CORRUPT_ERROR;
        Status = VhdxReplayLog(Image);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    Region = ExAllocatePoolWithTag(PagedPool, VHDX_REGION_SIZE, TAG_VHDMP);
    Metadata = ExAllocatePoolWithTag(PagedPool, VHDX_REGION_SIZE, TAG_VHDMP);
    if (!Region || !Metadata)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    for (Index = 0; Index < 2; Index++)
    {
        RegionOffset = Index ? VHDX_REGION2 : VHDX_REGION1;
        Status = FileRead(Image->FileHandle, RegionOffset, VHDX_REGION_SIZE, Region);
        if (!NT_SUCCESS(Status))
            goto Done;
        Checksum = GetLe32(Region + 4);
        PutLe32(Region + 4, 0);
        if (RtlCompareMemory(Region, "regi", 4) == 4 && Crc32c(Region, VHDX_REGION_SIZE) == Checksum &&
            GetLe32(Region + 8) <= 2047)
        {
            break;
        }
    }
    if (Index == 2)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Count = GetLe32(Region + 8);
    for (Index = 0; Index < Count; Index++)
    {
        Entry = Region + 16 + Index * 32;
        if (RtlCompareMemory(Entry, &VhdxBatRegion, sizeof(GUID)) == sizeof(GUID))
        {
            Image->BatRegionOffset = GetLe64(Entry + 16);
            Image->BatRegionLength = GetLe32(Entry + 24);
            Found |= 1;
        }
        else if (RtlCompareMemory(Entry, &VhdxMetadataRegion, sizeof(GUID)) == sizeof(GUID))
        {
            MetadataOffset = GetLe64(Entry + 16);
            MetadataLength = GetLe32(Entry + 24);
            if (MetadataLength < VHDX_REGION_SIZE)
            {
                Status = STATUS_FILE_CORRUPT_ERROR;
                goto Done;
            }
            Found |= 2;
        }
        else if (GetLe32(Entry + 28) & 1)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            goto Done;
        }
    }
    if (Found != 3 || Image->BatRegionOffset % VHDMP_MB || MetadataOffset % VHDMP_MB ||
        !RangeInFile(Image->BatRegionOffset, Image->BatRegionLength, Image->FileSize) ||
        !RangeInFile(MetadataOffset, VHDX_REGION_SIZE, Image->FileSize))
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Status = FileRead(Image->FileHandle, MetadataOffset, VHDX_REGION_SIZE, Metadata);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (RtlCompareMemory(Metadata, "metadata", 8) != 8 || GetLe16(Metadata + 10) > 2047)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    Count = GetLe16(Metadata + 10);
    Found = 0;
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        UCHAR Value[16];

        Entry = Metadata + 32 + Index * 32;
        Offset = GetLe32(Entry + 16);
        Length = GetLe32(Entry + 20);
        Flags = GetLe32(Entry + 24);
        if ((Length && Offset < VHDX_REGION_SIZE) || (ULONG64)Offset + Length > MetadataLength ||
            !RangeInFile(MetadataOffset + Offset, Length, Image->FileSize))
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        if (Flags & 1)
            continue;
        RtlZeroMemory(Value, sizeof(Value));
        if (RtlCompareMemory(Entry, &VhdxParentLocator, sizeof(GUID)) == sizeof(GUID))
        {
            Item = ExAllocatePoolWithTag(PagedPool, max(Length, 1), TAG_VHDMP);
            if (!Item)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            Status = FileRead(Image->FileHandle, MetadataOffset + Offset, Length, Item);
            if (NT_SUCCESS(Status))
                Status = VhdxParseLocator(Image, Item, Length);
            ExFreePoolWithTag(Item, TAG_VHDMP);
            Found |= 32;
            continue;
        }
        if (Length > sizeof(Value))
        {
            if (Flags & 4)
                Status = STATUS_FILE_CORRUPT_ERROR;
            continue;
        }
        Status = FileRead(Image->FileHandle, MetadataOffset + Offset, Length, Value);
        if (!NT_SUCCESS(Status))
            break;
        if (RtlCompareMemory(Entry, &VhdxFileParameters, sizeof(GUID)) == sizeof(GUID) && Length >= 8)
        {
            Image->BlockSize = GetLe32(Value);
            Image->LeaveAllocated = (GetLe32(Value + 4) & 1) != 0;
            Image->HasParent = (GetLe32(Value + 4) & 2) != 0;
            Found |= 1;
        }
        else if (RtlCompareMemory(Entry, &VhdxVirtualDiskSize, sizeof(GUID)) == sizeof(GUID) && Length >= 8)
        {
            Image->VirtualSize = GetLe64(Value);
            Found |= 2;
        }
        else if (RtlCompareMemory(Entry, &VhdxVirtualDiskId, sizeof(GUID)) == sizeof(GUID) && Length >= 16)
        {
            RtlCopyMemory(&Image->VirtualDiskId, Value, sizeof(GUID));
            Found |= 4;
        }
        else if (RtlCompareMemory(Entry, &VhdxLogicalSectorSize, sizeof(GUID)) == sizeof(GUID) && Length >= 4)
        {
            Image->LogicalSectorSize = GetLe32(Value);
            Found |= 8;
        }
        else if (RtlCompareMemory(Entry, &VhdxPhysicalSectorSize, sizeof(GUID)) == sizeof(GUID) && Length >= 4)
        {
            Image->PhysicalSectorSize = GetLe32(Value);
            Found |= 16;
        }
        else if (Flags & 4)
        {
            Status = STATUS_FILE_CORRUPT_ERROR;
        }
    }
    if (!NT_SUCCESS(Status))
        goto Done;
    if ((Found & 31) != 31 || (Image->HasParent && !(Found & 32)) ||
        Image->BlockSize < VHDMP_MB || Image->BlockSize > 256 * VHDMP_MB || (Image->BlockSize & (Image->BlockSize - 1)) ||
        (Image->LogicalSectorSize != 512 && Image->LogicalSectorSize != 4096) ||
        (Image->PhysicalSectorSize != 512 && Image->PhysicalSectorSize != 4096) ||
        !Image->VirtualSize || Image->VirtualSize % Image->LogicalSectorSize || Image->VirtualSize > VHDX_MAX_SIZE)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }

    Image->ChunkRatio = (ULONG)((VHDX_CHUNK_SECTORS * Image->LogicalSectorSize) / Image->BlockSize);
    PayloadBlocks = (Image->VirtualSize + Image->BlockSize - 1) / Image->BlockSize;
    BitmapBlocks = (PayloadBlocks + Image->ChunkRatio - 1) / Image->ChunkRatio;
    if (Image->HasParent)
        Image->BatXEntries = (ULONG)(BitmapBlocks * (Image->ChunkRatio + 1));
    else
        Image->BatXEntries = (ULONG)(PayloadBlocks + (PayloadBlocks - 1) / Image->ChunkRatio);
    BatBytes = (ULONG)AlignUp((ULONG64)Image->BatXEntries * 8, VHDX_LOG_SECTOR);
    if (BatBytes > Image->BatRegionLength)
    {
        Status = STATUS_FILE_CORRUPT_ERROR;
        goto Done;
    }
    Image->BatX = ExAllocatePoolWithTag(PagedPool, BatBytes, TAG_VHDMP);
    if (!Image->BatX)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    Status = FileRead(Image->FileHandle, Image->BatRegionOffset, BatBytes, (PUCHAR)Image->BatX);
    if (!NT_SUCCESS(Status))
        goto Done;
    for (Index = 0; Index < Image->BatXEntries; Index++)
        Image->BatX[Index] = GetLe64((PUCHAR)&Image->BatX[Index]);

    if (Image->HasParent)
        Image->Subtype = VHDMP_SUBTYPE_DIFFERENCING;
    else
        Image->Subtype = Image->LeaveAllocated ? VHDMP_SUBTYPE_FIXED : VHDMP_SUBTYPE_DYNAMIC;
    Image->Is4kAligned = TRUE;
    if (Image->HasParent)
        Image->NeedsParent = TRUE;

Done:
    if (Region)
        ExFreePoolWithTag(Region, TAG_VHDMP);
    if (Metadata)
        ExFreePoolWithTag(Metadata, TAG_VHDMP);
    return Status;
}

ULONG
VhdmpImageProbeType(
    _In_ PFILE_OBJECT FileObject)
{
    UCHAR Signature[8];
    HANDLE File;
    ULONG64 Size;
    ULONG Type = 0;

    PAGED_CODE();

    if (!NT_SUCCESS(ObOpenObjectByPointer(FileObject, OBJ_KERNEL_HANDLE, NULL, FILE_READ_DATA | SYNCHRONIZE,
                                          *IoFileObjectType, KernelMode, &File)))
    {
        return 0;
    }
    if (NT_SUCCESS(FileGetSize(File, &Size)) && Size >= 512)
    {
        if (NT_SUCCESS(FileRead(File, 0, 8, Signature)) && RtlCompareMemory(Signature, "vhdxfile", 8) == 8)
            Type = VHDMP_DEVICE_VHDX;
        else if (NT_SUCCESS(FileRead(File, Size - 512, 8, Signature)) && RtlCompareMemory(Signature, "conectix", 8) == 8)
            Type = VHDMP_DEVICE_VHD;
    }
    ZwClose(File);
    return Type;
}

NTSTATUS
VhdmpImageOpen(
    _In_ PFILE_OBJECT FileObject,
    _In_ ULONG DeviceId,
    _In_ BOOLEAN Writable,
    _In_opt_ PCUNICODE_STRING Path,
    _Out_ PVHDMP_IMAGE *Result)
{
    PVHDMP_IMAGE Image;
    NTSTATUS Status;

    PAGED_CODE();

    *Result = NULL;
    Image = ExAllocatePoolZero(NonPagedPool, sizeof(*Image), TAG_VHDMP);
    if (!Image)
        return STATUS_INSUFFICIENT_RESOURCES;
    Image->RefCount = 1;
    ExInitializeFastMutex(&Image->Lock);
    Image->DeviceId = DeviceId;
    Image->Writable = Writable;
    Status = ObOpenObjectByPointer(FileObject, OBJ_KERNEL_HANDLE, NULL,
                                   FILE_READ_DATA | (Writable ? FILE_WRITE_DATA : 0) | SYNCHRONIZE,
                                   *IoFileObjectType, KernelMode, &Image->FileHandle);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Image, TAG_VHDMP);
        return Status;
    }
    ObReferenceObject(FileObject);
    Image->FileObject = FileObject;

    if (Path)
        Status = SetString(&Image->Path, Path->Buffer, Path->Length);
    if (NT_SUCCESS(Status))
        Status = FileGetSize(Image->FileHandle, &Image->FileSize);
    if (NT_SUCCESS(Status))
    {
        switch (DeviceId)
        {
            case VHDMP_DEVICE_ISO:
                Image->Is4kAligned = TRUE;
                Image->VirtualSize = Image->FileSize & ~2047ULL;
                Image->LogicalSectorSize = 2048;
                Image->PhysicalSectorSize = 2048;
                break;
            case VHDMP_DEVICE_VHD:
                Status = VhdOpen(Image);
                break;
            case VHDMP_DEVICE_VHDX:
                Status = VhdxOpen(Image);
                break;
            default:
                Status = STATUS_INVALID_PARAMETER;
                break;
        }
    }
    if (!NT_SUCCESS(Status))
    {
        VhdmpImageRelease(Image);
        return Status;
    }
    *Result = Image;
    return STATUS_SUCCESS;
}

VOID
VhdmpImageReference(
    _In_ PVHDMP_IMAGE Image)
{
    ASSERT(Image->RefCount > 0);
    InterlockedIncrement(&Image->RefCount);
}

VOID
VhdmpImageRelease(
    _In_ PVHDMP_IMAGE Image)
{
    ULONG Index;

    PAGED_CODE();
    ASSERT(Image->RefCount > 0);

    if (InterlockedDecrement(&Image->RefCount))
        return;
    if (Image->Parent)
        VhdmpImageRelease(Image->Parent);
    if (Image->FileHandle)
        ZwClose(Image->FileHandle);
    if (Image->FileObject)
        ObDereferenceObject(Image->FileObject);
    if (Image->Bat)
        ExFreePoolWithTag(Image->Bat, TAG_VHDMP);
    if (Image->BatX)
        ExFreePoolWithTag(Image->BatX, TAG_VHDMP);
    for (Index = 0; Index < Image->LocatorCount; Index++)
        FreeString(&Image->Locator[Index]);
    FreeString(&Image->Path);
    FreeString(&Image->ParentPath);
    ExFreePoolWithTag(Image, TAG_VHDMP);
}

VOID
VhdmpImageQuery(
    _In_ PVHDMP_IMAGE Image,
    _Out_ PVHDMP_QUERY_OUTPUT Query)
{
    PAGED_CODE();

    Query->DeviceId = Image->DeviceId;
    Query->Subtype = Image->Subtype;
    Query->VirtualSize = Image->VirtualSize;
    Query->BlockSize = Image->Subtype == VHDMP_SUBTYPE_FIXED ? 0 : Image->BlockSize;
    Query->LogicalSectorSize = Image->LogicalSectorSize;
    Query->PhysicalSectorSize = Image->PhysicalSectorSize;
    Query->HasParent = Image->HasParent;
    Query->ParentResolved = Image->Parent != NULL;
    Query->ParentTimestamp = Image->ParentTimestamp;
    Query->VirtualDiskId = Image->VirtualDiskId;
    Query->ParentIdentifier = Image->ParentIdentifier;
    ExAcquireFastMutex(&Image->Lock);
    Query->FileSize = Image->FileSize;
    Query->Is4kAligned = Image->Is4kAligned;
    Query->Identifier = Image->Identifier;
    ExReleaseFastMutex(&Image->Lock);
}

PVHDMP_IMAGE
VhdmpImageUnresolved(
    _In_ PVHDMP_IMAGE Image)
{
    while (Image && !Image->NeedsParent)
        Image = Image->Parent;
    return Image;
}

BOOLEAN
VhdmpImageChainComplete(
    _In_ PVHDMP_IMAGE Image)
{
    return VhdmpImageUnresolved(Image) == NULL;
}

NTSTATUS
VhdmpImageSetParent(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ PVHDMP_IMAGE Parent,
    _In_ PCUNICODE_STRING ParentPath)
{
    PVHDMP_IMAGE Link;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Image->NeedsParent && !Image->Parent);

    for (Link = Parent; Link; Link = Link->Parent)
    {
        if (Link->FileObject->FsContext == Image->FileObject->FsContext)
            return STATUS_VHD_DIFFERENCING_CHAIN_CYCLE_DETECTED;
    }
    for (Link = Image; Link; Link = Link->Parent)
    {
        if (Link->FileObject->FsContext == Parent->FileObject->FsContext)
            return STATUS_VHD_DIFFERENCING_CHAIN_CYCLE_DETECTED;
    }
    if (RtlCompareMemory(&Parent->Identifier, &Image->ParentIdentifier, sizeof(GUID)) != sizeof(GUID))
        return STATUS_VHD_CHILD_PARENT_ID_MISMATCH;
    if (Parent->VirtualSize != Image->VirtualSize || Parent->LogicalSectorSize != Image->LogicalSectorSize)
        return STATUS_VHD_CHILD_PARENT_SIZE_MISMATCH;
    Status = SetString(&Image->ParentPath, ParentPath->Buffer, ParentPath->Length);
    if (!NT_SUCCESS(Status))
        return Status;
    VhdmpImageReference(Parent);
    Image->Parent = Parent;
    Image->NeedsParent = FALSE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
ReadParent(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PUCHAR Buffer)
{
    if (Image->Parent)
        return VhdmpImageRead(Image->Parent, Offset, Length, Buffer);
    RtlZeroMemory(Buffer, Length);
    return STATUS_SUCCESS;
}

static
BOOLEAN
BitmapTest(
    _In_ const UCHAR *Bitmap,
    _In_ ULONG Bit,
    _In_ BOOLEAN MsbFirst)
{
    return MsbFirst ? (Bitmap[Bit / 8] & (0x80 >> (Bit % 8))) != 0 : (Bitmap[Bit / 8] & (1 << (Bit % 8))) != 0;
}

static
VOID
BitmapSet(
    _Inout_ PUCHAR Bitmap,
    _In_ ULONG Bit,
    _In_ BOOLEAN MsbFirst)
{
    if (MsbFirst)
        Bitmap[Bit / 8] |= (UCHAR)(0x80 >> (Bit % 8));
    else
        Bitmap[Bit / 8] |= (UCHAR)(1 << (Bit % 8));
}

static
NTSTATUS
ReadMixed(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 DataOffset,
    _In_ const UCHAR *Bitmap,
    _In_ ULONG FirstBit,
    _In_ BOOLEAN MsbFirst,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PUCHAR Buffer)
{
    ULONG Sector = Image->LogicalSectorSize, Count = Length / Sector, Index, Run;
    BOOLEAN Present;
    NTSTATUS Status = STATUS_SUCCESS;

    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index += Run)
    {
        Present = BitmapTest(Bitmap, FirstBit + Index, MsbFirst);
        for (Run = 1; Index + Run < Count && BitmapTest(Bitmap, FirstBit + Index + Run, MsbFirst) == Present; Run++);
        if (Present)
            Status = FileRead(Image->FileHandle, DataOffset + (ULONG64)Index * Sector, Run * Sector, Buffer + Index * Sector);
        else
            Status = ReadParent(Image, Offset + (ULONG64)Index * Sector, Run * Sector, Buffer + Index * Sector);
    }
    return Status;
}

static
NTSTATUS
VhdRead(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PUCHAR Buffer)
{
    ULONG64 Block, Within, Entry, BitmapOffset;
    ULONG Chunk, FirstBit, BitmapStart, BitmapLength;
    PUCHAR Bitmap;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Image->Subtype == VHDMP_SUBTYPE_FIXED)
        return FileRead(Image->FileHandle, Offset, Length, Buffer);

    while (Length && NT_SUCCESS(Status))
    {
        Block = Offset / Image->BlockSize;
        Within = Offset % Image->BlockSize;
        Chunk = (ULONG)min(Length, Image->BlockSize - Within);
        Entry = Block < Image->BatEntries ? Image->Bat[Block] : VHD_UNUSED;
        if (Entry == VHD_UNUSED)
        {
            if (Image->Subtype == VHDMP_SUBTYPE_DIFFERENCING)
                Status = ReadParent(Image, Offset, Chunk, Buffer);
            else
                RtlZeroMemory(Buffer, Chunk);
        }
        else if (Image->Subtype == VHDMP_SUBTYPE_DYNAMIC)
        {
            Status = FileRead(Image->FileHandle, Entry * VHD_SECTOR + Image->BitmapSize + Within, Chunk, Buffer);
        }
        else
        {
            FirstBit = (ULONG)(Within / VHD_SECTOR);
            BitmapStart = (FirstBit / 8) & ~(VHD_SECTOR - 1);
            BitmapLength = (ULONG)AlignUp((FirstBit + Chunk / VHD_SECTOR + 7) / 8, VHD_SECTOR) - BitmapStart;
            BitmapOffset = Entry * VHD_SECTOR + BitmapStart;
            Bitmap = ExAllocatePoolWithTag(PagedPool, BitmapLength, TAG_VHDMP);
            if (!Bitmap)
                return STATUS_INSUFFICIENT_RESOURCES;
            Status = FileRead(Image->FileHandle, BitmapOffset, BitmapLength, Bitmap);
            if (NT_SUCCESS(Status))
                Status = ReadMixed(Image, Entry * VHD_SECTOR + Image->BitmapSize + Within, Bitmap, FirstBit - BitmapStart * 8,
                                   TRUE, Offset, Chunk, Buffer);
            ExFreePoolWithTag(Bitmap, TAG_VHDMP);
        }
        Offset += Chunk;
        Buffer += Chunk;
        Length -= Chunk;
    }
    return Status;
}

static
NTSTATUS
VhdxRead(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PUCHAR Buffer)
{
    ULONG64 Block, Within, Entry, BitmapEntry, ChunkSector, BitmapOffset;
    ULONG Chunk, State, FirstBit, BitmapStart, BitmapLength;
    PUCHAR Bitmap;
    NTSTATUS Status = STATUS_SUCCESS;

    while (Length && NT_SUCCESS(Status))
    {
        Block = Offset / Image->BlockSize;
        Within = Offset % Image->BlockSize;
        Chunk = (ULONG)min(Length, Image->BlockSize - Within);
        Entry = Image->BatX[VhdxPayloadIndex(Image, Block)];
        State = (ULONG)(Entry & 7);
        if (State == VHDX_PAYLOAD_FULLY_PRESENT)
        {
            Status = FileRead(Image->FileHandle, (Entry >> 20) * VHDMP_MB + Within, Chunk, Buffer);
        }
        else if (State == VHDX_PAYLOAD_PARTIALLY_PRESENT && Image->HasParent)
        {
            BitmapEntry = Image->BatX[VhdxBitmapIndex(Image, Block)];
            if ((BitmapEntry & 7) != VHDX_SB_PRESENT)
                return STATUS_FILE_CORRUPT_ERROR;
            ChunkSector = (Offset / Image->LogicalSectorSize) % VHDX_CHUNK_SECTORS;
            FirstBit = (ULONG)ChunkSector;
            BitmapStart = (FirstBit / 8) & ~(VHD_SECTOR - 1);
            BitmapLength = (ULONG)AlignUp((FirstBit + Chunk / Image->LogicalSectorSize + 7) / 8, VHD_SECTOR) - BitmapStart;
            BitmapOffset = (BitmapEntry >> 20) * VHDMP_MB + BitmapStart;
            Bitmap = ExAllocatePoolWithTag(PagedPool, BitmapLength, TAG_VHDMP);
            if (!Bitmap)
                return STATUS_INSUFFICIENT_RESOURCES;
            Status = FileRead(Image->FileHandle, BitmapOffset, BitmapLength, Bitmap);
            if (NT_SUCCESS(Status))
                Status = ReadMixed(Image, (Entry >> 20) * VHDMP_MB + Within, Bitmap, FirstBit - BitmapStart * 8, FALSE,
                                   Offset, Chunk, Buffer);
            ExFreePoolWithTag(Bitmap, TAG_VHDMP);
        }
        else if (State == VHDX_PAYLOAD_NOT_PRESENT && Image->HasParent)
        {
            Status = ReadParent(Image, Offset, Chunk, Buffer);
        }
        else
        {
            RtlZeroMemory(Buffer, Chunk);
        }
        Offset += Chunk;
        Buffer += Chunk;
        Length -= Chunk;
    }
    return Status;
}

NTSTATUS
VhdmpImageRead(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _Out_writes_bytes_(Length) PUCHAR Buffer)
{
    PAGED_CODE();

    if (Offset > Image->VirtualSize || Length > Image->VirtualSize - Offset)
        return STATUS_INVALID_PARAMETER;
    switch (Image->DeviceId)
    {
        case VHDMP_DEVICE_VHD:
            return VhdRead(Image, Offset, Length, Buffer);
        case VHDMP_DEVICE_VHDX:
            return VhdxRead(Image, Offset, Length, Buffer);
        default:
            return FileRead(Image->FileHandle, Offset, Length, Buffer);
    }
}

static
NTSTATUS
VhdAllocateBlock(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG Block)
{
    UCHAR Sector[VHD_SECTOR];
    ULONG64 BlockOffset, DataEnd, NewFooter, BatSector;
    PUCHAR Bitmap;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    BlockOffset = Image->FooterOffset;
    DataEnd = BlockOffset + Image->BitmapSize + Image->BlockSize;
    NewFooter = AlignUp(DataEnd + Image->BitmapSize, 4096) - Image->BitmapSize;
    ASSERT(Image->BitmapSize >= VHD_SECTOR && !(Image->BitmapSize % VHD_SECTOR));
    ASSERT(Block < Image->BatEntries && Image->Bat[Block] == VHD_UNUSED);
    Status = FileSetSize(Image->FileHandle, NewFooter + 512);
    if (!NT_SUCCESS(Status))
        return Status;
    ExAcquireFastMutex(&Image->Lock);
    Image->FileSize = NewFooter + 512;
    if ((BlockOffset + Image->BitmapSize) % 4096)
        Image->Is4kAligned = FALSE;
    ExReleaseFastMutex(&Image->Lock);

    Bitmap = ExAllocatePoolWithTag(PagedPool, Image->BitmapSize, TAG_VHDMP);
    if (!Bitmap)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlFillMemory(Bitmap, Image->BitmapSize, Image->Subtype == VHDMP_SUBTYPE_DYNAMIC ? 0xFF : 0x00);
    Status = FileWrite(Image->FileHandle, BlockOffset, Image->BitmapSize, Bitmap);
    ExFreePoolWithTag(Bitmap, TAG_VHDMP);
    if (NT_SUCCESS(Status))
        Status = FileWrite(Image->FileHandle, NewFooter, 512, Image->Footer);
    if (NT_SUCCESS(Status))
        Status = FileFlush(Image->FileHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    Image->FooterOffset = NewFooter;

    Image->Bat[Block] = (ULONG)(BlockOffset / VHD_SECTOR);
    BatSector = (Block * 4) & ~(ULONG64)(VHD_SECTOR - 1);
    for (Index = 0; Index < VHD_SECTOR / 4; Index++)
    {
        ULONG Entry = (ULONG)(BatSector / 4) + Index;

        PutBe32(Sector + Index * 4, Entry < Image->BatEntries ? Image->Bat[Entry] : VHD_UNUSED);
    }
    Status = FileWrite(Image->FileHandle, Image->BatOffset + BatSector, VHD_SECTOR, Sector);
    if (NT_SUCCESS(Status))
        Status = FileFlush(Image->FileHandle);
    return Status;
}

static
NTSTATUS
UpdateBitmap(
    _In_ HANDLE File,
    _In_ ULONG64 BitmapBase,
    _In_ ULONG FirstBit,
    _In_ ULONG Count,
    _In_ BOOLEAN MsbFirst)
{
    ULONG Start = (FirstBit / 8) & ~(VHD_SECTOR - 1);
    ULONG Length = (ULONG)AlignUp((FirstBit + Count + 7) / 8, VHD_SECTOR) - Start, Index;
    PUCHAR Bitmap;
    NTSTATUS Status;

    Bitmap = ExAllocatePoolWithTag(PagedPool, Length, TAG_VHDMP);
    if (!Bitmap)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = FileRead(File, BitmapBase + Start, Length, Bitmap);
    if (NT_SUCCESS(Status))
    {
        for (Index = 0; Index < Count; Index++)
            BitmapSet(Bitmap, FirstBit - Start * 8 + Index, MsbFirst);
        Status = FileWrite(File, BitmapBase + Start, Length, Bitmap);
    }
    ExFreePoolWithTag(Bitmap, TAG_VHDMP);
    return Status;
}

static
NTSTATUS
VhdWrite(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) const UCHAR *Buffer)
{
    ULONG64 Within;
    ULONG Block, Chunk;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Image->Subtype == VHDMP_SUBTYPE_FIXED)
        return FileWrite(Image->FileHandle, Offset, Length, Buffer);

    while (Length && NT_SUCCESS(Status))
    {
        Block = (ULONG)(Offset / Image->BlockSize);
        Within = Offset % Image->BlockSize;
        Chunk = (ULONG)min(Length, Image->BlockSize - Within);
        if (Block >= Image->BatEntries)
            return STATUS_INVALID_PARAMETER;
        if (Image->Bat[Block] == VHD_UNUSED)
            Status = VhdAllocateBlock(Image, Block);
        if (NT_SUCCESS(Status))
            Status = FileWrite(Image->FileHandle, (ULONG64)Image->Bat[Block] * VHD_SECTOR + Image->BitmapSize + Within, Chunk, Buffer);
        if (NT_SUCCESS(Status) && Image->Subtype == VHDMP_SUBTYPE_DIFFERENCING)
            Status = UpdateBitmap(Image->FileHandle, (ULONG64)Image->Bat[Block] * VHD_SECTOR, (ULONG)(Within / VHD_SECTOR),
                                  Chunk / VHD_SECTOR, TRUE);
        Offset += Chunk;
        Buffer += Chunk;
        Length -= Chunk;
    }
    return Status;
}

static
NTSTATUS
VhdxPrepareWrite(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ BOOLEAN DataChange)
{
    BOOLEAN Update = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    if (!Image->FileWriteGuidChanged)
    {
        Status = NewGuid((GUID *)(Image->Header + 16));
        if (!NT_SUCCESS(Status))
            return Status;
        Image->FileWriteGuidChanged = TRUE;
        Update = TRUE;
    }
    if (DataChange && !Image->DataWriteGuidChanged)
    {
        Status = NewGuid((GUID *)(Image->Header + 32));
        if (!NT_SUCCESS(Status))
            return Status;
        ExAcquireFastMutex(&Image->Lock);
        RtlCopyMemory(&Image->Identifier, Image->Header + 32, sizeof(GUID));
        ExReleaseFastMutex(&Image->Lock);
        Image->DataWriteGuidChanged = TRUE;
        Update = TRUE;
    }
    return Update ? VhdxWriteHeaders(Image) : STATUS_SUCCESS;
}

static
NTSTATUS
VhdxLogBat(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG FirstEntry,
    _In_ ULONG SecondEntry)
{
    ULONG64 Offsets[2], Sequence;
    ULONG Count, Index, Entry, Length, Item;
    PUCHAR Log, Descriptor, Data, Sector;
    NTSTATUS Status;

    PAGED_CODE();

    Offsets[0] = (FirstEntry * 8ULL) & ~(ULONG64)(VHDX_LOG_SECTOR - 1);
    Offsets[1] = (SecondEntry * 8ULL) & ~(ULONG64)(VHDX_LOG_SECTOR - 1);
    Count = (Offsets[0] == Offsets[1]) ? 1 : 2;

    if (!Image->LogActive)
    {
        Status = NewGuid((GUID *)(Image->Header + 48));
        if (NT_SUCCESS(Status))
            Status = VhdxWriteHeaders(Image);
        if (!NT_SUCCESS(Status))
            return Status;
        Image->LogActive = TRUE;
        Image->LogSequence = 0;
    }

    Length = VHDX_LOG_SECTOR * (1 + Count);
    ASSERT(Length <= Image->LogLength);
    Log = ExAllocatePoolZero(PagedPool, Length, TAG_VHDMP);
    Sector = ExAllocatePoolWithTag(PagedPool, VHDX_LOG_SECTOR, TAG_VHDMP);
    if (!Log || !Sector)
    {
        if (Log)
            ExFreePoolWithTag(Log, TAG_VHDMP);
        if (Sector)
            ExFreePoolWithTag(Sector, TAG_VHDMP);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Sequence = ++Image->LogSequence;
    RtlCopyMemory(Log, "loge", 4);
    PutLe32(Log + 8, Length);
    PutLe32(Log + 12, 0);
    PutLe64(Log + 16, Sequence);
    PutLe32(Log + 24, Count);
    RtlCopyMemory(Log + 32, Image->Header + 48, 16);
    PutLe64(Log + 48, Image->FileSize);
    PutLe64(Log + 56, AlignUp(Image->FileSize, VHDMP_MB));
    for (Index = 0; Index < Count; Index++)
    {
        for (Item = 0; Item < VHDX_LOG_SECTOR / 8; Item++)
        {
            Entry = (ULONG)(Offsets[Index] / 8) + Item;
            PutLe64(Sector + Item * 8, Entry < Image->BatXEntries ? Image->BatX[Entry] : 0);
        }
        Descriptor = Log + 64 + Index * 32;
        Data = Log + VHDX_LOG_SECTOR * (1 + Index);
        RtlCopyMemory(Descriptor, "desc", 4);
        RtlCopyMemory(Descriptor + 4, Sector + 4092, 4);
        RtlCopyMemory(Descriptor + 8, Sector, 8);
        PutLe64(Descriptor + 16, Image->BatRegionOffset + Offsets[Index]);
        PutLe64(Descriptor + 24, Sequence);
        RtlCopyMemory(Data, "data", 4);
        PutLe32(Data + 4, (ULONG)(Sequence >> 32));
        RtlCopyMemory(Data + 8, Sector + 8, 4084);
        PutLe32(Data + 4092, (ULONG)Sequence);
    }
    PutLe32(Log + 4, Crc32c(Log, Length));

    Status = FileWrite(Image->FileHandle, Image->LogOffset, Length, Log);
    if (NT_SUCCESS(Status))
        Status = FileFlush(Image->FileHandle);
    for (Index = 0; Index < Count && NT_SUCCESS(Status); Index++)
    {
        Data = Log + VHDX_LOG_SECTOR * (1 + Index);
        RtlCopyMemory(Sector, Log + 64 + Index * 32 + 8, 8);
        RtlCopyMemory(Sector + 8, Data + 8, 4084);
        RtlCopyMemory(Sector + 4092, Log + 64 + Index * 32 + 4, 4);
        Status = FileWrite(Image->FileHandle, Image->BatRegionOffset + Offsets[Index], VHDX_LOG_SECTOR, Sector);
    }
    if (NT_SUCCESS(Status))
        Status = FileFlush(Image->FileHandle);
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Image->Header + 48, 16);
        Status = VhdxWriteHeaders(Image);
        if (NT_SUCCESS(Status))
            Image->LogActive = FALSE;
    }
    ExFreePoolWithTag(Sector, TAG_VHDMP);
    ExFreePoolWithTag(Log, TAG_VHDMP);
    return Status;
}

static
NTSTATUS
VhdxAllocate(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG Size,
    _Out_ PULONG64 Offset)
{
    ULONG64 Start = AlignUp(Image->FileSize, VHDMP_MB);
    NTSTATUS Status;

    PAGED_CODE();

    ASSERT(Start >= Image->FileSize);
    Status = FileSetSize(Image->FileHandle, Start + Size);
    if (!NT_SUCCESS(Status))
        return Status;
    ExAcquireFastMutex(&Image->Lock);
    Image->FileSize = Start + Size;
    ExReleaseFastMutex(&Image->Lock);
    *Offset = Start;
    return STATUS_SUCCESS;
}

static
NTSTATUS
VhdxWrite(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) const UCHAR *Buffer)
{
    ULONG64 Block, Within, BlockOffset, BitmapOffset;
    ULONG Chunk, PayloadIndex, BitmapIndex, State;
    NTSTATUS Status;

    Status = VhdxPrepareWrite(Image, TRUE);
    while (Length && NT_SUCCESS(Status))
    {
        Block = Offset / Image->BlockSize;
        Within = Offset % Image->BlockSize;
        Chunk = (ULONG)min(Length, Image->BlockSize - Within);
        PayloadIndex = VhdxPayloadIndex(Image, Block);
        State = (ULONG)(Image->BatX[PayloadIndex] & 7);

        if (State != VHDX_PAYLOAD_FULLY_PRESENT && State != VHDX_PAYLOAD_PARTIALLY_PRESENT)
        {
            BitmapIndex = PayloadIndex;
            if (Image->HasParent && State == VHDX_PAYLOAD_NOT_PRESENT)
            {
                BitmapIndex = VhdxBitmapIndex(Image, Block);
                if ((Image->BatX[BitmapIndex] & 7) != VHDX_SB_PRESENT)
                {
                    Status = VhdxAllocate(Image, VHDMP_MB, &BitmapOffset);
                    if (!NT_SUCCESS(Status))
                        break;
                    Image->BatX[BitmapIndex] = VHDX_SB_PRESENT | ((BitmapOffset / VHDMP_MB) << 20);
                }
            }
            Status = VhdxAllocate(Image, Image->BlockSize, &BlockOffset);
            if (NT_SUCCESS(Status))
                Status = FileFlush(Image->FileHandle);
            if (!NT_SUCCESS(Status))
                break;
            Image->BatX[PayloadIndex] = ((Image->HasParent && State == VHDX_PAYLOAD_NOT_PRESENT) ?
                                         VHDX_PAYLOAD_PARTIALLY_PRESENT : VHDX_PAYLOAD_FULLY_PRESENT) |
                                        ((BlockOffset / VHDMP_MB) << 20);
            Status = VhdxLogBat(Image, PayloadIndex, BitmapIndex);
            if (!NT_SUCCESS(Status))
                break;
            State = (ULONG)(Image->BatX[PayloadIndex] & 7);
        }

        Status = FileWrite(Image->FileHandle, (Image->BatX[PayloadIndex] >> 20) * VHDMP_MB + Within, Chunk, Buffer);
        if (NT_SUCCESS(Status) && State == VHDX_PAYLOAD_PARTIALLY_PRESENT)
        {
            BitmapIndex = VhdxBitmapIndex(Image, Block);
            Status = UpdateBitmap(Image->FileHandle, (Image->BatX[BitmapIndex] >> 20) * VHDMP_MB,
                                  (ULONG)((Offset / Image->LogicalSectorSize) % VHDX_CHUNK_SECTORS),
                                  Chunk / Image->LogicalSectorSize, FALSE);
        }
        Offset += Chunk;
        Buffer += Chunk;
        Length -= Chunk;
    }
    return Status;
}

NTSTATUS
VhdmpImageWrite(
    _Inout_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG Length,
    _In_reads_bytes_(Length) const UCHAR *Buffer)
{
    PAGED_CODE();

    if (!Image->Writable)
        return STATUS_MEDIA_WRITE_PROTECTED;
    if (Offset > Image->VirtualSize || Length > Image->VirtualSize - Offset ||
        Offset % Image->LogicalSectorSize || Length % Image->LogicalSectorSize)
    {
        return STATUS_INVALID_PARAMETER;
    }
    switch (Image->DeviceId)
    {
        case VHDMP_DEVICE_VHD:
            return VhdWrite(Image, Offset, Length, Buffer);
        case VHDMP_DEVICE_VHDX:
            return VhdxWrite(Image, Offset, Length, Buffer);
        default:
            return STATUS_MEDIA_WRITE_PROTECTED;
    }
}

static
BOOLEAN
BlockAllocated(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Block)
{
    ULONG State;

    if (Image->DeviceId == VHDMP_DEVICE_VHD)
        return Block < Image->BatEntries && Image->Bat[Block] != VHD_UNUSED;
    ASSERT(Image->DeviceId == VHDMP_DEVICE_VHDX);
    State = (ULONG)(Image->BatX[VhdxPayloadIndex(Image, Block)] & 7);
    return State == VHDX_PAYLOAD_FULLY_PRESENT || State == VHDX_PAYLOAD_PARTIALLY_PRESENT;
}

static
BOOLEAN
ChainAllocated(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset)
{
    for (; Image; Image = Image->Parent)
    {
        if (Image->DeviceId == VHDMP_DEVICE_ISO || Image->Subtype == VHDMP_SUBTYPE_FIXED)
            return TRUE;
        if (BlockAllocated(Image, Offset / Image->BlockSize))
            return TRUE;
        if (Image->Subtype != VHDMP_SUBTYPE_DIFFERENCING)
            return FALSE;
    }
    return FALSE;
}

NTSTATUS
VhdmpImageQueryAllocation(
    _In_ PVHDMP_IMAGE Image,
    _In_ ULONG64 Offset,
    _In_ ULONG64 MaxLength,
    _Out_ PBOOLEAN Allocated,
    _Out_ PULONG64 Run)
{
    PVHDMP_IMAGE Link;
    ULONG64 Granule = MAXULONG64, Next;
    BOOLEAN State;

    PAGED_CODE();

    if (!MaxLength || Offset >= Image->VirtualSize || MaxLength > Image->VirtualSize - Offset)
        return STATUS_INVALID_PARAMETER;
    for (Link = Image; Link; Link = Link->Parent)
    {
        if (Link->DeviceId != VHDMP_DEVICE_ISO && Link->Subtype != VHDMP_SUBTYPE_FIXED && Link->BlockSize < Granule)
            Granule = Link->BlockSize;
    }
    *Allocated = State = ChainAllocated(Image, Offset);
    if (Granule == MAXULONG64)
    {
        *Run = MaxLength;
        return STATUS_SUCCESS;
    }
    ASSERT(Granule);
    Next = (Offset / Granule + 1) * Granule;
    while (Next < Offset + MaxLength && ChainAllocated(Image, Next) == State)
        Next += Granule;
    *Run = min(Next, Offset + MaxLength) - Offset;
    return STATUS_SUCCESS;
}

NTSTATUS
VhdmpImageFlush(
    _In_ PVHDMP_IMAGE Image)
{
    PAGED_CODE();

    if (!Image->Writable)
        return STATUS_SUCCESS;
    return FileFlush(Image->FileHandle);
}

static
NTSTATUS
VhdCreate(
    _In_ HANDLE File,
    _In_ PVHDMP_CREATE_INPUT Input,
    _In_opt_ PVHDMP_IMAGE Parent,
    _In_opt_ PCUNICODE_STRING Absolute,
    _In_opt_ PCUNICODE_STRING Relative)
{
    UCHAR Footer[512], Header[1024];
    ULONG Type, Entries, Index, BlockSize, AbsoluteSpace = 0, AbsoluteLength = 0, RelativeLength = 0;
    ULONG64 Size, BatOffset, BatBytes, Position, FooterOffset, AbsoluteOffset = 0, RelativeOffset = 0;
    NTSTATUS Status;

    PAGED_CODE();

    Size = Parent ? Parent->VirtualSize : Input->VirtualSize;
    Type = Input->Subtype == VHDMP_SUBTYPE_FIXED ? VHD_FIXED : (Parent ? VHD_DIFFERENCING : VHD_DYNAMIC);
    VhdBuildFooter(Footer, Type, Size, &Input->UniqueId);

    if (Type == VHD_FIXED)
    {
        Status = FileSetSize(File, Size + 512);
        if (NT_SUCCESS(Status))
            Status = FileWrite(File, Size, 512, Footer);
        return Status;
    }

    BlockSize = Input->BlockSize ? Input->BlockSize : VHD_DEFAULT_BLOCK;
    Entries = (ULONG)((Size + BlockSize - 1) / BlockSize);
    BatBytes = AlignUp((ULONG64)Entries * 4, 4096);
    RtlZeroMemory(Header, sizeof(Header));
    RtlCopyMemory(Header, "cxsparse", 8);
    PutBe64(Header + 8, 0xFFFFFFFFFFFFFFFFULL);
    PutBe32(Header + 24, 0x00010000);
    PutBe32(Header + 28, Entries);
    PutBe32(Header + 32, BlockSize);

    if (Parent)
    {
        AbsoluteLength = Absolute ? Absolute->Length : 0;
        RelativeLength = Relative ? Relative->Length : 0;
        RtlCopyMemory(Header + 40, &Parent->Identifier, 16);
        for (Index = 0; Index < AbsoluteLength / sizeof(WCHAR) && Index < 256; Index++)
            PutBe16(Header + 64 + Index * 2, Absolute->Buffer[Index]);
        AbsoluteOffset = 4096;
        AbsoluteSpace = (ULONG)AlignUp(max(AbsoluteLength, 1), 4096);
        BatOffset = AbsoluteOffset + AbsoluteSpace;
        RelativeOffset = BatOffset + BatBytes;
        Position = RelativeOffset + 65536;
        if (AbsoluteLength)
        {
            RtlCopyMemory(Header + 576, "W2ku", 4);
            PutBe32(Header + 580, AbsoluteSpace);
            PutBe32(Header + 584, AbsoluteLength);
            PutBe64(Header + 592, AbsoluteOffset);
        }
        if (RelativeLength)
        {
            RtlCopyMemory(Header + 600, "W2ru", 4);
            PutBe32(Header + 604, 65536);
            PutBe32(Header + 608, RelativeLength);
            PutBe64(Header + 616, RelativeOffset);
        }
    }
    else
    {
        BatOffset = 1536;
        Position = BatOffset + BatBytes;
    }
    PutBe64(Header + 16, BatOffset);
    PutBe32(Header + 36, VhdChecksum(Header, sizeof(Header), 36));
    FooterOffset = AlignUp(Position + VHD_SECTOR, 4096) - VHD_SECTOR;

    Status = FileSetSize(File, FooterOffset + 512);
    if (NT_SUCCESS(Status))
        Status = FileWrite(File, 0, 512, Footer);
    if (NT_SUCCESS(Status))
        Status = FileWrite(File, 512, sizeof(Header), Header);
    if (NT_SUCCESS(Status) && Parent && AbsoluteLength)
        Status = FileWrite(File, AbsoluteOffset, AbsoluteLength, Absolute->Buffer);
    if (NT_SUCCESS(Status) && Parent && RelativeLength)
        Status = FileWrite(File, RelativeOffset, RelativeLength, Relative->Buffer);
    if (NT_SUCCESS(Status))
        Status = FillRange(File, BatOffset, BatBytes, 0xFF);
    if (NT_SUCCESS(Status))
        Status = FileWrite(File, FooterOffset, 512, Footer);
    return Status;
}

static
ULONG
PutLocatorPair(
    _Inout_ PUCHAR Item,
    _In_ ULONG Index,
    _Inout_ PULONG Position,
    _In_ PCWSTR Key,
    _In_reads_bytes_(ValueLength) const WCHAR *Value,
    _In_ ULONG ValueLength)
{
    ULONG KeyLength = (ULONG)(wcslen(Key) * sizeof(WCHAR));

    PutLe32(Item + 20 + Index * 12, *Position);
    PutLe32(Item + 24 + Index * 12, *Position + KeyLength);
    PutLe16(Item + 28 + Index * 12, KeyLength);
    PutLe16(Item + 30 + Index * 12, ValueLength);
    RtlCopyMemory(Item + *Position, Key, KeyLength);
    RtlCopyMemory(Item + *Position + KeyLength, Value, ValueLength);
    *Position += KeyLength + ValueLength;
    return Index + 1;
}

static
NTSTATUS
VhdxCreate(
    _In_ HANDLE File,
    _In_ PVHDMP_CREATE_INPUT Input,
    _In_opt_ PVHDMP_IMAGE Parent,
    _In_opt_ PCUNICODE_STRING Absolute,
    _In_opt_ PCUNICODE_STRING Relative,
    _In_opt_ PCUNICODE_STRING Volume)
{
    WCHAR Linkage[39], Zero[39];
    GUID FileWriteGuid, ZeroGuid = { 0 };
    ULONG64 Size, PayloadBlocks, BitmapBlocks, Entries, BatLength, FileSize, Index;
    ULONG BlockSize, Logical, Physical, ChunkRatio, Count, ItemCount, Pair;
    ULONG64 Position;
    PUCHAR Buffer, Region, Metadata, Item, Bat;
    NTSTATUS Status;

    PAGED_CODE();

    Size = Parent ? Parent->VirtualSize : Input->VirtualSize;
    Logical = Parent ? Parent->LogicalSectorSize : (Input->LogicalSectorSize ? Input->LogicalSectorSize : 512);
    Physical = Parent ? Parent->PhysicalSectorSize : (Input->PhysicalSectorSize ? Input->PhysicalSectorSize : 4096);
    BlockSize = Input->BlockSize;
    if (!BlockSize)
        BlockSize = (Parent || Input->Subtype == VHDMP_SUBTYPE_FIXED) ? 2 * VHDMP_MB : 32 * VHDMP_MB;
    ChunkRatio = (ULONG)((VHDX_CHUNK_SECTORS * Logical) / BlockSize);
    PayloadBlocks = (Size + BlockSize - 1) / BlockSize;
    BitmapBlocks = (PayloadBlocks + ChunkRatio - 1) / ChunkRatio;
    Entries = Parent ? BitmapBlocks * (ChunkRatio + 1) : PayloadBlocks + (PayloadBlocks - 1) / ChunkRatio;
    BatLength = AlignUp(Entries * 8, VHDMP_MB);
    if (BatLength > MAXULONG)
        return STATUS_INVALID_PARAMETER;
    FileSize = 3 * VHDMP_MB + BatLength + (Input->Subtype == VHDMP_SUBTYPE_FIXED && !Parent ? PayloadBlocks * BlockSize : 0);

    Status = NewGuid(&FileWriteGuid);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = FileSetSize(File, FileSize);
    if (!NT_SUCCESS(Status))
        return Status;

    Buffer = ExAllocatePoolZero(PagedPool, 64 * 1024, TAG_VHDMP);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Buffer, "vhdxfile", 8);
    RtlCopyMemory(Buffer + 8, VhdxCreator, sizeof(VhdxCreator));
    Status = FileWrite(File, 0, 64 * 1024, Buffer);

    for (Index = 0; Index < 2 && NT_SUCCESS(Status); Index++)
    {
        RtlZeroMemory(Buffer, VHDX_HEADER_SIZE);
        RtlCopyMemory(Buffer, "head", 4);
        PutLe64(Buffer + 8, Index + 1);
        RtlCopyMemory(Buffer + 16, &FileWriteGuid, 16);
        RtlCopyMemory(Buffer + 32, &Input->UniqueId, 16);
        PutLe16(Buffer + 66, 1);
        PutLe32(Buffer + 68, VHDMP_MB);
        PutLe64(Buffer + 72, VHDMP_MB);
        PutLe32(Buffer + 4, Crc32c(Buffer, VHDX_HEADER_SIZE));
        Status = FileWrite(File, Index ? VHDX_HEADER2 : VHDX_HEADER1, VHDX_HEADER_SIZE, Buffer);
    }

    Region = Buffer;
    for (Index = 0; Index < 2 && NT_SUCCESS(Status); Index++)
    {
        RtlZeroMemory(Region, VHDX_REGION_SIZE);
        RtlCopyMemory(Region, "regi", 4);
        PutLe32(Region + 8, 2);
        RtlCopyMemory(Region + 16, &VhdxBatRegion, 16);
        PutLe64(Region + 32, 3 * VHDMP_MB);
        PutLe32(Region + 40, (ULONG)BatLength);
        PutLe32(Region + 44, 1);
        RtlCopyMemory(Region + 48, &VhdxMetadataRegion, 16);
        PutLe64(Region + 64, 2 * VHDMP_MB);
        PutLe32(Region + 72, VHDMP_MB);
        PutLe32(Region + 76, 1);
        PutLe32(Region + 4, Crc32c(Region, VHDX_REGION_SIZE));
        Status = FileWrite(File, Index ? VHDX_REGION2 : VHDX_REGION1, VHDX_REGION_SIZE, Region);
    }
    if (NT_SUCCESS(Status))
        Status = FillRange(File, VHDMP_MB, VHDMP_MB, 0);
    ExFreePoolWithTag(Buffer, TAG_VHDMP);
    if (!NT_SUCCESS(Status))
        return Status;

    Metadata = ExAllocatePoolZero(PagedPool, 2 * VHDX_REGION_SIZE, TAG_VHDMP);
    if (!Metadata)
        return STATUS_INSUFFICIENT_RESOURCES;
    Count = Parent ? 6 : 5;
    RtlCopyMemory(Metadata, "metadata", 8);
    PutLe16(Metadata + 10, Count);
    Item = Metadata + VHDX_REGION_SIZE;
#define PUT_ENTRY(n, guid, off, len, flags) \
    RtlCopyMemory(Metadata + 32 + (n) * 32, &(guid), 16); \
    PutLe32(Metadata + 48 + (n) * 32, (off)); \
    PutLe32(Metadata + 52 + (n) * 32, (len)); \
    PutLe32(Metadata + 56 + (n) * 32, (flags))
    PUT_ENTRY(0, VhdxFileParameters, 65536, 8, 4);
    PUT_ENTRY(1, VhdxVirtualDiskSize, 65544, 8, 6);
    PUT_ENTRY(2, VhdxLogicalSectorSize, 65552, 4, 6);
    PUT_ENTRY(3, VhdxPhysicalSectorSize, 65556, 4, 6);
    PUT_ENTRY(4, VhdxVirtualDiskId, 65560, 16, 6);
    PutLe32(Item, BlockSize);
    PutLe32(Item + 4, Parent ? 2 : (Input->Subtype == VHDMP_SUBTYPE_FIXED ? 1 : 0));
    PutLe64(Item + 8, Size);
    PutLe32(Item + 16, Logical);
    PutLe32(Item + 20, Physical);
    RtlCopyMemory(Item + 24, &Input->UniqueId, 16);
    if (Parent)
    {
        PUCHAR Locator = Item + 40;

        FormatGuid(&Parent->Identifier, Linkage);
        FormatGuid(&ZeroGuid, Zero);
        RtlCopyMemory(Locator, &VhdxLocatorType, 16);
        ULONG LocatorLength;

        ItemCount = 2 + (Absolute && Absolute->Length ? 1 : 0) + (Relative && Relative->Length ? 1 : 0) +
                    (Volume && Volume->Length ? 1 : 0);
        PutLe16(Locator + 18, ItemCount);
        LocatorLength = 20 + ItemCount * 12;
        Pair = PutLocatorPair(Locator, 0, &LocatorLength, L"parent_linkage", Linkage, 38 * sizeof(WCHAR));
        if (Absolute && Absolute->Length)
            Pair = PutLocatorPair(Locator, Pair, &LocatorLength, L"absolute_win32_path", Absolute->Buffer, Absolute->Length);
        if (Relative && Relative->Length)
            Pair = PutLocatorPair(Locator, Pair, &LocatorLength, L"relative_path", Relative->Buffer, Relative->Length);
        if (Volume && Volume->Length)
            Pair = PutLocatorPair(Locator, Pair, &LocatorLength, L"volume_path", Volume->Buffer, Volume->Length);
        Pair = PutLocatorPair(Locator, Pair, &LocatorLength, L"parent_linkage2", Zero, 38 * sizeof(WCHAR));
        ASSERT(Pair == ItemCount);
        ASSERT(40 + LocatorLength <= VHDX_REGION_SIZE);
        PUT_ENTRY(5, VhdxParentLocator, 65576, LocatorLength, 4);
    }
#undef PUT_ENTRY
    Status = FileWrite(File, 2 * VHDMP_MB, 2 * VHDX_REGION_SIZE, Metadata);
    ExFreePoolWithTag(Metadata, TAG_VHDMP);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Input->Subtype == VHDMP_SUBTYPE_FIXED && !Parent)
    {
        Bat = ExAllocatePoolWithTag(PagedPool, VHDMP_MB, TAG_VHDMP);
        if (!Bat)
            return STATUS_INSUFFICIENT_RESOURCES;
        for (Position = 0, Index = 0; Position < BatLength && NT_SUCCESS(Status); Position += VHDMP_MB)
        {
            RtlZeroMemory(Bat, VHDMP_MB);
            for (; Index < PayloadBlocks; Index++)
            {
                ULONG64 Entry = Index + Index / ChunkRatio;

                ASSERT(Entry * 8 >= Position);
                if (Entry * 8 >= Position + VHDMP_MB)
                    break;
                PutLe64(Bat + (Entry * 8 - Position), VHDX_PAYLOAD_FULLY_PRESENT |
                                                      (((3 * VHDMP_MB + BatLength + Index * BlockSize) / VHDMP_MB) << 20));
            }
            Status = FileWrite(File, 3 * VHDMP_MB + Position, VHDMP_MB, Bat);
        }
        ExFreePoolWithTag(Bat, TAG_VHDMP);
    }
    if (NT_SUCCESS(Status))
        Status = FileFlush(File);
    return Status;
}

NTSTATUS
VhdmpImageCreate(
    _In_ PFILE_OBJECT FileObject,
    _In_ PVHDMP_CREATE_INPUT Input,
    _In_opt_ PVHDMP_IMAGE Parent,
    _In_opt_ PCUNICODE_STRING ParentAbsolutePath,
    _In_opt_ PCUNICODE_STRING ParentRelativePath,
    _In_opt_ PCUNICODE_STRING ParentVolumePath)
{
    HANDLE File;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObOpenObjectByPointer(FileObject, OBJ_KERNEL_HANDLE, NULL, FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE,
                                   *IoFileObjectType, KernelMode, &File);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Input->DeviceId == VHDMP_DEVICE_VHD)
        Status = VhdCreate(File, Input, Parent, ParentAbsolutePath, ParentRelativePath);
    else if (Input->DeviceId == VHDMP_DEVICE_VHDX)
        Status = VhdxCreate(File, Input, Parent, ParentAbsolutePath, ParentRelativePath, ParentVolumePath);
    else
        Status = STATUS_INVALID_PARAMETER;
    if (NT_SUCCESS(Status))
        Status = FileFlush(File);
    ZwClose(File);
    return Status;
}
