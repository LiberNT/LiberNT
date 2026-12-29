/*
 * PROJECT:     LiberNT app package signatures
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finds the signed parts of a package file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxsip.h"
#include <zlib.h>

#define NDEBUG
#include <debug.h>

#define ZIP_LOCAL_MAGIC 0x04034B50
#define ZIP_CENTRAL_MAGIC 0x02014B50
#define ZIP_END64_MAGIC 0x06064B50
#define ZIP_LOCATOR_MAGIC 0x07064B50
#define ZIP_END_MAGIC 0x06054B50
#define ZIP_LOCAL_SIZE 30
#define ZIP_CENTRAL_SIZE 46
#define ZIP_STORED 0
#define ZIP_DEFLATED 8

#define DIRECTORY_MAXIMUM_SIZE (256 * 1024 * 1024)
#define SIGNATURE_MAXIMUM_SIZE (16 * 1024 * 1024)
#define BUFFER_SIZE 0x10000
#define COMMENT_MAXIMUM_SIZE MAXWORD
#define APPX_ZIP_VERSION 45
#define ZIP_VERSION 20
/* Encryption (three flags) and sizes after the data */
#define ZIP_REFUSED_FLAGS 0x2049

static const PCSTR PartNames[AppxPartMaximum] =
{
    "AppxSignature.p7x",
    "AppxBlockMap.xml",
    "[Content_Types].xml",
    "AppxManifest.xml",
    "AppxMetadata/AppxBundleManifest.xml",
};

static USHORT Get16(_In_reads_(2) const BYTE *Data) { return Data[0] | (Data[1] << 8); }
static ULONG Get32(_In_reads_(4) const BYTE *Data) { return Get16(Data) | ((ULONG)Get16(Data + 2) << 16); }
static ULONGLONG Get64(_In_reads_(8) const BYTE *Data) { return Get32(Data) | ((ULONGLONG)Get32(Data + 4) << 32); }

static
VOID
Put64(
    _Out_writes_(8) PBYTE Data,
    _In_ ULONGLONG Value)
{
    ULONG Index;

    for (Index = 0; Index < 8; Index++, Value >>= 8)
        Data[Index] = (BYTE)Value;
}

static
BOOL
BadPackage(VOID)
{
    SetLastError(ERROR_BAD_FORMAT);
    return FALSE;
}

static
BOOL
ReadAt(
    _In_ HANDLE File,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    LARGE_INTEGER Position;
    DWORD Read;

    Position.QuadPart = Offset;
    if (!SetFilePointerEx(File, Position, NULL, FILE_BEGIN) || !ReadFile(File, Buffer, Size, &Read, NULL))
        return FALSE;
    return Read == Size || BadPackage();
}

BOOL
AppxHashRange(
    _In_ HANDLE File,
    _In_ ULONGLONG Size,
    _In_ HCRYPTHASH Hash)
{
    ULONGLONG Offset = 0;
    PBYTE Buffer;
    ULONG Length;
    BOOL Success = TRUE;

    Buffer = HeapAlloc(GetProcessHeap(), 0, BUFFER_SIZE);
    if (!Buffer)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    for (; Success && Offset < Size; Offset += Length)
    {
        Length = (ULONG)min(Size - Offset, BUFFER_SIZE);
        Success = ReadAt(File, Offset, Buffer, Length) && CryptHashData(Hash, Buffer, Length, 0);
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Success;
}

/* No digest covers this record: no comment, disk or attributes, and an extra field only for an offset over 4 GB */
static
BOOL
IsPlainRecord(
    _In_reads_(ZIP_CENTRAL_SIZE) const BYTE *Record,
    _In_ ULONGLONG HeaderOffset)
{
    const BOOL Large = HeaderOffset >= MAXDWORD;

    return Get16(Record + 6) == (Large ? APPX_ZIP_VERSION : ZIP_VERSION) && Get16(Record + 30) == (Large ? 4 + 8 : 0) &&
           !Get64(Record + 32) && !Get16(Record + 40);
}

/* The ZIP64 field holds only the values that are at their limit in the record, in this order */
static
BOOL
ReadLargeValues(
    _In_reads_(Size) const BYTE *Extra,
    _In_ ULONG Size,
    _Inout_ PAPPX_ENTRY Entry)
{
    PULONGLONG Values[] = { &Entry->Size, &Entry->PackedSize, &Entry->HeaderOffset };
    ULONG Index, Length, Position;

    for (Index = 0; Index < ARRAYSIZE(Values) && *Values[Index] != MAXDWORD; Index++);
    if (Index == ARRAYSIZE(Values))
        return TRUE;
    while (Size >= 4)
    {
        Length = Get16(Extra + 2);
        if (Length > Size - 4)
            return FALSE;
        if (Get16(Extra) == 1)
        {
            for (Position = 0; Index < ARRAYSIZE(Values); Index++)
            {
                if (*Values[Index] != MAXDWORD)
                    continue;
                if (Length - Position < 8)
                    return FALSE;
                *Values[Index] = Get64(Extra + 4 + Position);
                Position += 8;
            }
            return TRUE;
        }
        Extra += 4 + Length;
        Size -= 4 + Length;
    }
    return FALSE;
}

static
BOOL
ReadDirectory(
    _Inout_ PAPPX_PACKAGE Package)
{
    const BYTE *Record;
    APPX_ENTRY Entry;
    ULONGLONG Count;
    ULONG Offset = 0, Left, NameSize, ExtraSize, Part;

    for (Count = 0; Count < Package->EntryCount; Count++)
    {
        ASSERT(Offset <= Package->DirectorySize);
        Record = Package->Directory + Offset;
        Left = Package->DirectorySize - Offset;
        if (Left < ZIP_CENTRAL_SIZE || Get32(Record) != ZIP_CENTRAL_MAGIC)
            return FALSE;
        NameSize = Get16(Record + 28);
        ExtraSize = Get16(Record + 30);
        if (Get16(Record + 4) != APPX_ZIP_VERSION)
            Package->Canonical = FALSE;
        Entry.Present = TRUE;
        Entry.Method = Get16(Record + 10);
        Entry.RecordOffset = Offset;
        Entry.RecordSize = ZIP_CENTRAL_SIZE + NameSize + ExtraSize + Get16(Record + 32);
        Entry.PackedSize = Get32(Record + 20);
        Entry.Size = Get32(Record + 24);
        Entry.HeaderOffset = Get32(Record + 42);
        if (Entry.RecordSize > Left ||
            !ReadLargeValues(Record + ZIP_CENTRAL_SIZE + NameSize, ExtraSize, &Entry) ||
            Entry.HeaderOffset >= Package->DirectoryOffset ||
            Entry.PackedSize > Package->DirectoryOffset - Entry.HeaderOffset)
        {
            return FALSE;
        }
        if (!Count && Entry.HeaderOffset)
            Package->Canonical = FALSE;
        for (Part = 0; Part < AppxPartMaximum; Part++)
        {
            if (NameSize == strlen(PartNames[Part]) && !_strnicmp((PCSTR)Record + ZIP_CENTRAL_SIZE, PartNames[Part], NameSize))
            {
                if (Package->Parts[Part].Present)
                    return FALSE;
                Package->Parts[Part] = Entry;
                if (Part == AppxPartSignature && (!IsPlainRecord(Record, Entry.HeaderOffset) || Count + 1 != Package->EntryCount))
                    Package->Canonical = FALSE;
            }
        }
        Offset += Entry.RecordSize;
    }
    return Offset == Package->DirectorySize;
}

/* The end record is the last one with the magic number, whatever follows it */
static
BOOL
FindEndRecord(
    _In_ HANDLE File,
    _In_ ULONGLONG FileSize,
    _Out_ PULONGLONG Offset)
{
    const ULONG Size = (ULONG)min(FileSize, COMMENT_MAXIMUM_SIZE + APPX_END_SIZE);
    PBYTE Buffer;
    ULONG Left;
    BOOL Success;

    if (Size < APPX_END_SIZE)
        return BadPackage();
    Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Buffer)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Success = ReadAt(File, FileSize - Size, Buffer, Size);
    if (Success)
    {
        for (Left = Size - APPX_END_SIZE + 1; Left && Get32(Buffer + Left - 1) != ZIP_END_MAGIC; Left--);
        *Offset = FileSize - Size + Left - 1;
        Success = Left || BadPackage();
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    return Success;
}

static
BOOL
ReadTail(
    _Inout_ PAPPX_PACKAGE Package,
    _Out_ PULONGLONG DirectorySize)
{
    const BYTE *Tail = Package->Tail, *Locator = Tail + APPX_END64_SIZE, *Last = Locator + APPX_LOCATOR_SIZE;
    LARGE_INTEGER FileSize;
    ULONGLONG End;

    if (!GetFileSizeEx(Package->File, &FileSize) || !FindEndRecord(Package->File, FileSize.QuadPart, &End) ||
        !ReadAt(Package->File, End, Package->Tail + sizeof(Package->Tail) - APPX_END_SIZE, APPX_END_SIZE))
    {
        return FALSE;
    }
    Package->EntryCount = Get16(Last + 10);
    *DirectorySize = Get32(Last + 12);
    Package->DirectoryOffset = Get32(Last + 16);
    if (End >= sizeof(Package->Tail) - APPX_END_SIZE &&
        !ReadAt(Package->File, End - (Last - Tail), Package->Tail, (ULONG)(Last - Tail)))
    {
        return FALSE;
    }
    if (Get32(Locator) == ZIP_LOCATOR_MAGIC)
    {
        End -= Last - Tail;
        if (Get32(Tail) != ZIP_END64_MAGIC || Get64(Tail + 4) != APPX_END64_SIZE - 12 || Get64(Tail + 16) ||
            Get64(Tail + 24) != Get64(Tail + 32) || Get32(Locator + 4) || Get64(Locator + 8) != End || Get32(Locator + 16) != 1)
        {
            return BadPackage();
        }
        Package->Canonical = End + sizeof(Package->Tail) == FileSize.QuadPart && !Get32(Last + 4) && !Get16(Last + 20) &&
                             Get32(Last + 8) == MAXDWORD && *DirectorySize == MAXDWORD && Package->DirectoryOffset == MAXDWORD;
        Package->EntryCount = Get64(Tail + 32);
        *DirectorySize = Get64(Tail + 40);
        Package->DirectoryOffset = Get64(Tail + 48);
    }
    return (Package->DirectoryOffset <= End && *DirectorySize == End - Package->DirectoryOffset) || BadPackage();
}

BOOL
AppxOpenPackage(
    _In_ HANDLE File,
    _Out_ PAPPX_PACKAGE Package)
{
    ULONGLONG DirectorySize;
    DWORD Error;

    ZeroMemory(Package, sizeof(*Package));
    Package->File = File;
    if (!ReadTail(Package, &DirectorySize))
        return FALSE;
    if (DirectorySize > DIRECTORY_MAXIMUM_SIZE)
    {
        SetLastError(ERROR_FILE_TOO_LARGE);
        return FALSE;
    }
    Package->DirectorySize = (ULONG)DirectorySize;
    Package->Directory = HeapAlloc(GetProcessHeap(), 0, Package->DirectorySize + 1);
    if (!Package->Directory)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!ReadAt(File, Package->DirectoryOffset, Package->Directory, Package->DirectorySize))
        Error = GetLastError();
    else
        Error = ReadDirectory(Package) ? ERROR_SUCCESS : ERROR_BAD_FORMAT;
    if (Error != ERROR_SUCCESS)
    {
        AppxClosePackage(Package);
        SetLastError(Error);
        return FALSE;
    }
    return TRUE;
}

VOID
AppxClosePackage(
    _Inout_ PAPPX_PACKAGE Package)
{
    HeapFree(GetProcessHeap(), 0, Package->Directory);
    Package->Directory = NULL;
}

/* The local header repeats the record. Other flags or another time are no error here, AppxSignatureIsLast refuses them. */
static
BOOL
FindSignatureData(
    _In_ const APPX_PACKAGE *Package,
    _Out_ PULONGLONG Offset,
    _Out_ PBOOL Repeated)
{
    const APPX_ENTRY *Entry = &Package->Parts[AppxPartSignature];
    const ULONG NameSize = (ULONG)strlen(PartNames[AppxPartSignature]);
    const BYTE *Record = Package->Directory + Entry->RecordOffset;
    BYTE Header[ZIP_LOCAL_SIZE + sizeof("AppxSignature.p7x") - 1];

    ASSERT(Entry->HeaderOffset < Package->DirectoryOffset);
    if (!ReadAt(Package->File, Entry->HeaderOffset, Header, sizeof(Header)))
        return FALSE;
    *Offset = Entry->HeaderOffset + sizeof(Header) + Get16(Header + 28);
    *Repeated = Get16(Header + 6) == Get16(Record + 8) && Get32(Header + 10) == Get32(Record + 12);
    return (Get32(Header) == ZIP_LOCAL_MAGIC && !(Get16(Header + 6) & ZIP_REFUSED_FLAGS) &&
            Get16(Header + 4) == Get16(Record + 6) && Get16(Header + 8) == Entry->Method &&
            Get32(Header + 14) == Get32(Record + 16) && Get32(Header + 18) == Entry->PackedSize &&
            Get32(Header + 22) == Entry->Size && Get16(Header + 26) == NameSize &&
            !memcmp(Header + ZIP_LOCAL_SIZE, Record + ZIP_CENTRAL_SIZE, NameSize) &&
            *Offset <= Package->DirectoryOffset && Entry->PackedSize <= Package->DirectoryOffset - *Offset) || BadPackage();
}

static
voidpf
InflateAllocate(
    voidpf Context,
    uInt Count,
    uInt Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Count * Size);
}

static void InflateFree(voidpf Context, voidpf Memory) { HeapFree(GetProcessHeap(), 0, Memory); }

static
BOOL
Inflate(
    _In_reads_(PackedSize) const BYTE *Packed,
    _In_ ULONG PackedSize,
    _Out_writes_(Size) PBYTE Data,
    _In_ ULONG Size)
{
    z_stream Stream = { 0 };
    INT Status;

    Stream.zalloc = InflateAllocate;
    Stream.zfree = InflateFree;
    Stream.next_in = (z_const Bytef *)Packed;
    Stream.avail_in = PackedSize;
    Stream.next_out = Data;
    Stream.avail_out = Size;
    if (inflateInit2(&Stream, -MAX_WBITS) != Z_OK)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Status = inflate(&Stream, Z_FINISH);
    inflateEnd(&Stream);
    return (Status == Z_STREAM_END && !Stream.avail_in && !Stream.avail_out) || BadPackage();
}

BOOL
AppxReadSignature(
    _In_ const APPX_PACKAGE *Package,
    _Outptr_result_bytebuffer_(*Size) PBYTE *Data,
    _Out_ PULONG Size)
{
    const APPX_ENTRY *Entry = &Package->Parts[AppxPartSignature];
    const ULONG PackedSize = (ULONG)Entry->PackedSize;
    PBYTE Packed;
    ULONGLONG Offset;
    BOOL Repeated, Success;

    ASSERT(Entry->Present);
    if (!Entry->Size || Entry->Size > SIGNATURE_MAXIMUM_SIZE || Entry->PackedSize > SIGNATURE_MAXIMUM_SIZE ||
        (Entry->Method != ZIP_DEFLATED && (Entry->Method != ZIP_STORED || Entry->Size != Entry->PackedSize)))
    {
        return BadPackage();
    }
    if (!FindSignatureData(Package, &Offset, &Repeated))
        return FALSE;
    *Size = (ULONG)Entry->Size;
    *Data = HeapAlloc(GetProcessHeap(), 0, *Size);
    Packed = Entry->Method == ZIP_STORED ? *Data : HeapAlloc(GetProcessHeap(), 0, PackedSize + 1);
    if (!*Data || !Packed)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        Success = FALSE;
    }
    else
    {
        Success = ReadAt(Package->File, Offset, Packed, PackedSize) &&
                  (Packed == *Data || Inflate(Packed, PackedSize, *Data, *Size)) &&
                  (crc32(0, *Data, *Size) == Get32(Package->Directory + Entry->RecordOffset + 16) || BadPackage());
    }
    if (Packed != *Data)
        HeapFree(GetProcessHeap(), 0, Packed);
    if (!Success)
        HeapFree(GetProcessHeap(), 0, *Data);
    return Success;
}

/* No digest covers the entry of the signature, so nothing else can hide between its start and the directory */
BOOL
AppxSignatureIsLast(
    _In_ const APPX_PACKAGE *Package)
{
    const APPX_ENTRY *Entry = &Package->Parts[AppxPartSignature];
    ULONGLONG Offset;
    BOOL Repeated;

    ASSERT(Entry->Present);
    if (!FindSignatureData(Package, &Offset, &Repeated))
        return FALSE;
    if (Repeated && Offset == Entry->HeaderOffset + ZIP_LOCAL_SIZE + strlen(PartNames[AppxPartSignature]) &&
        Offset + Entry->PackedSize == Package->DirectoryOffset)
    {
        return TRUE;
    }
    SetLastError(TRUST_E_BAD_DIGEST);
    return FALSE;
}

/* The records as they were before the signature was added */
VOID
AppxUnsignedTail(
    _In_ const APPX_PACKAGE *Package,
    _Out_writes_(APPX_TAIL_SIZE) PBYTE Tail)
{
    const APPX_ENTRY *Entry = &Package->Parts[AppxPartSignature];
    const ULONGLONG Count = Package->EntryCount - 1;
    const ULONG Size = Package->DirectorySize - Entry->RecordSize;

    ASSERT(Package->Canonical);
    ASSERT(Entry->Present);
    ASSERT(Package->EntryCount != 0);
    ASSERT(Entry->RecordSize <= Package->DirectorySize);
    CopyMemory(Tail, Package->Tail, APPX_TAIL_SIZE);
    Put64(Tail + 24, Count);
    Put64(Tail + 32, Count);
    Put64(Tail + 40, Size);
    Put64(Tail + 48, Entry->HeaderOffset);
    Put64(Tail + APPX_END64_SIZE + 8, Entry->HeaderOffset + Size);
}
