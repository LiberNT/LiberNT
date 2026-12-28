/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Directory of the ZIP file that holds a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

#define ZIP_LOCAL_SIGNATURE 0x04034b50
#define ZIP_CENTRAL_SIGNATURE 0x02014b50
#define ZIP_END_SIGNATURE 0x06054b50
#define ZIP64_END_SIGNATURE 0x06064b50
#define ZIP64_LOCATOR_SIGNATURE 0x07064b50

#define ZIP_LOCAL_SIZE 30
#define ZIP_CENTRAL_SIZE 46
#define ZIP_END_SIZE 22
#define ZIP64_END_SIZE 56
#define ZIP64_LOCATOR_SIZE 20

#define ZIP_FLAG_ENCRYPTED 0x0001
#define ZIP_FLAG_STRONG_ENCRYPTION 0x0040
#define ZIP_FLAG_MASKED 0x2000
#define ZIP_STORED 0
#define ZIP_DEFLATED 8
#define ZIP64_EXTRA 0x0001

#define ZIP_COMMENT_MAX 0xFFFF
#define ZIP_DIRECTORY_MAX (64 * 1024 * 1024)

static
USHORT
Le16(
    _In_reads_bytes_(2) const BYTE *Data)
{
    return (USHORT)(Data[0] | Data[1] << 8);
}

static
ULONG
Le32(
    _In_reads_bytes_(4) const BYTE *Data)
{
    return Le16(Data) | (ULONG)Le16(Data + 2) << 16;
}

static
ULONGLONG
Le64(
    _In_reads_bytes_(8) const BYTE *Data)
{
    return Le32(Data) | (ULONGLONG)Le32(Data + 4) << 32;
}

HRESULT
AppxSourceRead(
    _In_ const APPX_SOURCE *Source,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    if (Offset > Source->Size || Size > Source->Size - Offset)
        return APPX_E_CORRUPT_CONTENT;
    return Size ? Source->Read(Source->Context, Source->Offset + Offset, Buffer, Size) : S_OK;
}

static
HRESULT
FindDirectory(
    _In_ const APPX_SOURCE *Source,
    _Out_ PULONGLONG Offset,
    _Out_ PULONGLONG Size,
    _Out_ PULONGLONG Count)
{
    BYTE Locator[ZIP64_LOCATOR_SIZE], End64[ZIP64_END_SIZE];
    ULONGLONG End, EndOffset = 0;
    ULONG TailSize, Index;
    PBYTE Tail, Record = NULL;
    HRESULT hr;

    TailSize = (ULONG)min(Source->Size, ZIP_END_SIZE + ZIP_COMMENT_MAX);
    if (TailSize < ZIP_END_SIZE)
        return APPX_E_CORRUPT_CONTENT;
    Tail = AppxAllocate(TailSize);
    if (!Tail)
        return E_OUTOFMEMORY;
    hr = AppxSourceRead(Source, Source->Size - TailSize, Tail, TailSize);
    if (SUCCEEDED(hr))
    {
        for (Index = TailSize - ZIP_END_SIZE + 1; Index-- > 0 && !Record;)
        {
            if (Le32(Tail + Index) == ZIP_END_SIGNATURE && Index + ZIP_END_SIZE + Le16(Tail + Index + 20) <= TailSize)
                Record = Tail + Index;
        }
        hr = APPX_E_CORRUPT_CONTENT;
    }
    if (Record && !Le16(Record + 4) && !Le16(Record + 6) && Le16(Record + 8) == Le16(Record + 10))
    {
        hr = S_OK;
        EndOffset = Source->Size - TailSize + (Record - Tail);
        *Count = Le16(Record + 10);
        *Size = Le32(Record + 12);
        *Offset = Le32(Record + 16);
    }
    AppxFree(Tail);
    if (FAILED(hr))
        return hr;

    End = EndOffset;
    if (*Count == USHRT_MAX || *Size == ULONG_MAX || *Offset == ULONG_MAX)
    {
        if (EndOffset < ZIP64_LOCATOR_SIZE + ZIP64_END_SIZE)
            return APPX_E_CORRUPT_CONTENT;
        hr = AppxSourceRead(Source, EndOffset - ZIP64_LOCATOR_SIZE, Locator, sizeof(Locator));
        if (FAILED(hr))
            return hr;
        End = Le64(Locator + 8);
        if (Le32(Locator) != ZIP64_LOCATOR_SIGNATURE || Le32(Locator + 4) || Le32(Locator + 16) != 1 ||
            End > EndOffset - ZIP64_LOCATOR_SIZE - ZIP64_END_SIZE)
        {
            return APPX_E_CORRUPT_CONTENT;
        }
        hr = AppxSourceRead(Source, End, End64, sizeof(End64));
        if (FAILED(hr))
            return hr;
        if (Le32(End64) != ZIP64_END_SIGNATURE || Le64(End64 + 4) != EndOffset - ZIP64_LOCATOR_SIZE - End - 12 ||
            Le32(End64 + 16) || Le32(End64 + 20) || Le64(End64 + 24) != Le64(End64 + 32))
        {
            return APPX_E_CORRUPT_CONTENT;
        }
        *Count = Le64(End64 + 32);
        *Size = Le64(End64 + 40);
        *Offset = Le64(End64 + 48);
    }
    /* Nothing may hide between the directory and its end record */
    if (*Offset > End || *Size != End - *Offset || *Size > ZIP_DIRECTORY_MAX || *Count > *Size / ZIP_CENTRAL_SIZE)
        return APPX_E_CORRUPT_CONTENT;
    return S_OK;
}

static
HRESULT
ReadZip64Extra(
    _In_reads_bytes_(Size) const BYTE *Extra,
    _In_ ULONG Size,
    _Inout_ PAPPX_ENTRY Entry)
{
    PULONGLONG Fields[3];
    ULONG Count = 0, Index, Length;

    if (Entry->File.Size == ULONG_MAX)
        Fields[Count++] = &Entry->File.Size;
    if (Entry->File.CompressedSize == ULONG_MAX)
        Fields[Count++] = &Entry->File.CompressedSize;
    if (Entry->HeaderOffset == ULONG_MAX)
        Fields[Count++] = &Entry->HeaderOffset;
    while (Count && Size >= 4)
    {
        Length = Le16(Extra + 2);
        if (Length > Size - 4)
            break;
        if (Le16(Extra) == ZIP64_EXTRA)
        {
            if (Length < Count * 8)
                break;
            for (Index = 0; Index < Count; Index++)
                *Fields[Index] = Le64(Extra + 4 + Index * 8);
            return S_OK;
        }
        Extra += 4 + Length;
        Size -= 4 + Length;
    }
    return Count ? APPX_E_CORRUPT_CONTENT : S_OK;
}

static
HRESULT
ReadLocalHeader(
    _In_ const APPX_SOURCE *Source,
    _In_ ULONGLONG DirectoryOffset,
    _In_reads_bytes_(ZIP_CENTRAL_SIZE) const BYTE *Central,
    _Inout_ PAPPX_ENTRY Entry)
{
    ULONG NameLength = Le16(Central + 28);
    PBYTE Header;
    HRESULT hr;

    if (Entry->HeaderOffset > DirectoryOffset || DirectoryOffset - Entry->HeaderOffset < ZIP_LOCAL_SIZE + NameLength)
        return APPX_E_CORRUPT_CONTENT;
    Header = AppxAllocate(ZIP_LOCAL_SIZE + NameLength);
    if (!Header)
        return E_OUTOFMEMORY;
    hr = AppxSourceRead(Source, Entry->HeaderOffset, Header, ZIP_LOCAL_SIZE + NameLength);
    if (SUCCEEDED(hr))
    {
        Entry->HeaderSize = ZIP_LOCAL_SIZE + NameLength + Le16(Header + 28);
        Entry->DataOffset = Entry->HeaderOffset + Entry->HeaderSize;
        if (Le32(Header) != ZIP_LOCAL_SIGNATURE || Le16(Header + 6) != Le16(Central + 8) || Le16(Header + 8) != Le16(Central + 10) ||
            Le16(Header + 26) != NameLength || memcmp(Header + ZIP_LOCAL_SIZE, Central + ZIP_CENTRAL_SIZE, NameLength) ||
            Entry->DataOffset > DirectoryOffset || Entry->File.CompressedSize > DirectoryOffset - Entry->DataOffset)
        {
            hr = APPX_E_CORRUPT_CONTENT;
        }
    }
    AppxFree(Header);
    return hr;
}

static
int
__cdecl
CompareOffsets(
    const void *First,
    const void *Second)
{
    const APPX_ENTRY *Left = First, *Right = Second;

    return Left->HeaderOffset < Right->HeaderOffset ? -1 : Left->HeaderOffset > Right->HeaderOffset;
}

static
HRESULT
ReadEntries(
    _In_ const APPX_SOURCE *Source,
    _In_ ULONGLONG DirectoryOffset,
    _In_reads_bytes_(Size) const BYTE *Directory,
    _In_ ULONG Size,
    _In_ ULONGLONG Count,
    _Inout_ PAPPX_POOL Pool,
    _Inout_ PAPPX_ARRAY Entries)
{
    ULONG NameLength, ExtraLength, RecordSize, Index, Named = 0;
    PAPPX_ENTRY Sorted;
    PAPPX_ENTRY Entry;
    HRESULT hr;

    while (Size)
    {
        if (Size < ZIP_CENTRAL_SIZE || Le32(Directory) != ZIP_CENTRAL_SIGNATURE)
            return APPX_E_CORRUPT_CONTENT;
        NameLength = Le16(Directory + 28);
        ExtraLength = Le16(Directory + 30);
        RecordSize = ZIP_CENTRAL_SIZE + NameLength + ExtraLength + Le16(Directory + 32);
        if (RecordSize > Size || Le16(Directory + 34) || (Le16(Directory + 10) != ZIP_STORED && Le16(Directory + 10) != ZIP_DEFLATED) ||
            (Le16(Directory + 8) & (ZIP_FLAG_ENCRYPTED | ZIP_FLAG_STRONG_ENCRYPTION | ZIP_FLAG_MASKED)))
        {
            return APPX_E_CORRUPT_CONTENT;
        }
        Entry = AppxArrayAdd(Entries, sizeof(*Entry));
        if (!Entry)
            return E_OUTOFMEMORY;
        Entry->File.Compressed = Le16(Directory + 10) == ZIP_DEFLATED;
        Entry->File.CompressedSize = Le32(Directory + 20);
        Entry->File.Size = Le32(Directory + 24);
        Entry->HeaderOffset = Le32(Directory + 42);
        Entry->Crc = Le32(Directory + 16);
        hr = ReadZip64Extra(Directory + ZIP_CENTRAL_SIZE + NameLength, ExtraLength, Entry);
        if (SUCCEEDED(hr) && !Entry->File.Compressed && Entry->File.Size != Entry->File.CompressedSize)
            hr = APPX_E_CORRUPT_CONTENT;
        if (SUCCEEDED(hr))
            hr = AppxNameFromZip(Directory + ZIP_CENTRAL_SIZE, NameLength, Pool, &Entry->File.Name);
        if (SUCCEEDED(hr))
            hr = ReadLocalHeader(Source, DirectoryOffset, Directory, Entry);
        if (FAILED(hr))
            return hr;
        Directory += RecordSize;
        Size -= RecordSize;
    }
    if (Entries->Count != Count)
        return APPX_E_CORRUPT_CONTENT;

    /* Files that share data make a small package expand without end */
    AppxSort(Entries->Data, Entries->Count, sizeof(APPX_ENTRY), CompareOffsets);
    Sorted = Entries->Data;
    for (Index = 1; Index < Entries->Count; Index++)
    {
        if (Sorted[Index].HeaderOffset < Sorted[Index - 1].DataOffset + Sorted[Index - 1].File.CompressedSize)
            return APPX_E_CORRUPT_CONTENT;
    }
    /* A folder, or what is not the name of a part: nothing gives access to it, and the block map cannot list it */
    for (Index = 0; Index < Entries->Count; Index++)
    {
        if (Sorted[Index].File.Name)
            Sorted[Named++] = Sorted[Index];
    }
    Entries->Count = Named;
    return S_OK;
}

HRESULT
AppxZipReadDirectory(
    _In_ const APPX_SOURCE *Source,
    _Inout_ PAPPX_POOL Pool,
    _Out_ PAPPX_ARRAY Entries,
    _Out_ PAPPX_PACKAGE_LAYOUT Layout)
{
    ULONGLONG Offset, Size, Count;
    PBYTE Directory;
    HRESULT hr;

    ZeroMemory(Entries, sizeof(*Entries));
    ZeroMemory(Layout, sizeof(*Layout));
    hr = FindDirectory(Source, &Offset, &Size, &Count);
    if (FAILED(hr))
        return hr;
    Layout->DirectoryOffset = Offset;
    Layout->DirectorySize = Size;
    Layout->PackageSize = Source->Size;
    Directory = AppxAllocate((SIZE_T)Size);
    if (!Directory)
        return E_OUTOFMEMORY;
    hr = AppxSourceRead(Source, Offset, Directory, (ULONG)Size);
    if (SUCCEEDED(hr))
        hr = ReadEntries(Source, Offset, Directory, (ULONG)Size, Count, Pool, Entries);
    AppxFree(Directory);
    if (FAILED(hr))
        AppxArrayFree(Entries);
    return hr;
}
