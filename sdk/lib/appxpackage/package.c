/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens packages and reads their files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"

#define FILE_CONTENT_TYPES L"[Content_Types].xml"
/* The end of a compressed file: an empty last block after the ones the block map lists */
#define DEFLATE_END_SIZE 2
/* Deflate adds 5 bytes for every 16 KB or so it cannot compress; anything far above is not a block */
#define COMPRESSED_BLOCK_MAX (2 * APPX_BLOCK_SIZE)

struct _APPX_PACKAGE
{
    LONG References;
    BOOL Bundle;
    BOOL Opened;
    APPX_SOURCE Source;
    IStream *Stream;
    PAPPX_PACKAGE Parent;
    SRWLOCK StreamLock;
    APPX_POOL Pool;
    APPX_PACKAGE_LAYOUT Layout;
    ULONG Count;
    PAPPX_ENTRY Entries;
    PAPPX_ENTRY *Names;
    PAPPX_BLOCK_MAP Map;
    PAPPX_MANIFEST Manifest;
    PAPPX_BUNDLE_MANIFEST BundleManifest;
};

static
HRESULT
ReadFromStream(
    _In_ PVOID Context,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    PAPPX_PACKAGE Package = Context;
    LARGE_INTEGER Position;
    ULONG Read;
    HRESULT hr;

    Position.QuadPart = Offset;
    AcquireSRWLockExclusive(&Package->StreamLock);
    hr = IStream_Seek(Package->Stream, Position, STREAM_SEEK_SET, NULL);
    while (SUCCEEDED(hr) && Size)
    {
        Read = 0;
        hr = IStream_Read(Package->Stream, Buffer, Size, &Read);
        if (SUCCEEDED(hr) && (!Read || Read > Size))
            hr = APPX_E_CORRUPT_CONTENT;
        if (SUCCEEDED(hr))
        {
            Buffer = (PBYTE)Buffer + Read;
            Size -= Read;
        }
    }
    ReleaseSRWLockExclusive(&Package->StreamLock);
    return SUCCEEDED(hr) ? S_OK : hr;
}

static
HRESULT
ReadFromHandle(
    _In_ PVOID Context,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    OVERLAPPED Overlapped = { 0 };
    DWORD Read;

    Overlapped.Offset = (DWORD)Offset;
    Overlapped.OffsetHigh = (DWORD)(Offset >> 32);
    if (!ReadFile(Context, Buffer, Size, &Read, &Overlapped))
        return HRESULT_FROM_WIN32(GetLastError());
    return Read == Size ? S_OK : APPX_E_CORRUPT_CONTENT;
}

static
int
__cdecl
CompareEntries(
    const void *First,
    const void *Second)
{
    const APPX_ENTRY *Left = *(const PAPPX_ENTRY *)First, *Right = *(const PAPPX_ENTRY *)Second;

    return CompareStringOrdinal(Left->File.Name, -1, Right->File.Name, -1, TRUE) - CSTR_EQUAL;
}

static
int
__cdecl
CompareKey(
    const void *Key,
    const void *Item)
{
    return CompareStringOrdinal(Key, -1, (*(const PAPPX_ENTRY *)Item)->File.Name, -1, TRUE) - CSTR_EQUAL;
}

static
PAPPX_ENTRY
FindEntry(
    _In_ PAPPX_PACKAGE Package,
    _In_ PCWSTR Name)
{
    PAPPX_ENTRY *Found = bsearch(Name, Package->Names, Package->Count, sizeof(PAPPX_ENTRY), CompareKey);

    return Found ? *Found : NULL;
}

static
HRESULT
SortNames(
    _Inout_ PAPPX_PACKAGE Package)
{
    ULONG Index;

    Package->Names = AppxPoolAllocate(&Package->Pool, Package->Count * sizeof(PAPPX_ENTRY));
    if (!Package->Names)
        return E_OUTOFMEMORY;
    for (Index = 0; Index < Package->Count; Index++)
        Package->Names[Index] = &Package->Entries[Index];
    AppxSort(Package->Names, Package->Count, sizeof(PAPPX_ENTRY), CompareEntries);
    for (Index = 1; Index < Package->Count; Index++)
    {
        if (!CompareEntries(&Package->Names[Index - 1], &Package->Names[Index]))
            return APPX_E_CORRUPT_CONTENT;
    }
    return S_OK;
}

static
HRESULT
LoadEntry(
    _In_ PAPPX_PACKAGE Package,
    _Inout_ PAPPX_ENTRY Entry,
    _Outptr_ PBYTE *Data)
{
    BYTE Hash[sizeof(Entry->Hash)];
    PBYTE Packed, Plain;
    ULONG Size;
    HRESULT hr;

    *Data = NULL;
    if (Entry->File.Size > APPX_LOAD_MAX || Entry->File.CompressedSize > APPX_LOAD_MAX)
        return APPX_E_CORRUPT_CONTENT;
    Size = (ULONG)Entry->File.Size;
    Packed = AppxAllocate((SIZE_T)Entry->File.CompressedSize + 1);
    if (!Packed)
        return E_OUTOFMEMORY;
    hr = AppxSourceRead(&Package->Source, Entry->DataOffset, Packed, (ULONG)Entry->File.CompressedSize);
    if (SUCCEEDED(hr) && Entry->File.Compressed)
    {
        Plain = AppxAllocate((SIZE_T)Size + 1);
        hr = Plain ? AppxInflate(Packed, (ULONG)Entry->File.CompressedSize, Plain, Size, TRUE) : E_OUTOFMEMORY;
        AppxFree(Packed);
        Packed = Plain;
    }
    if (SUCCEEDED(hr) && AppxCrc(Packed, Size) != Entry->Crc)
        hr = APPX_E_CORRUPT_CONTENT;
    if (SUCCEEDED(hr) && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, Packed, Size, Hash, sizeof(Hash)) < 0)
        hr = E_FAIL;
    /* Whoever checks the signature has to see the block map that was used, even if the source changes */
    if (SUCCEEDED(hr) && Entry->Hashed && memcmp(Hash, Entry->Hash, sizeof(Hash)))
        hr = APPX_E_CORRUPT_CONTENT;
    if (SUCCEEDED(hr) && !Package->Opened)
    {
        CopyMemory(Entry->Hash, Hash, sizeof(Hash));
        Entry->Hashed = TRUE;
    }
    if (FAILED(hr))
        AppxFree(Packed);
    else
        *Data = Packed;
    return hr;
}

static
HRESULT
CheckMapFile(
    _In_ const APPX_ENTRY *Entry,
    _In_ const APPX_BLOCK_MAP_FILE *Map)
{
    const APPX_BLOCK *Last;
    ULONG Index;

    /* TODO: a block that needs the data of the one before it, which Windows reads and no known tool writes */
    if (Map->Size != Entry->File.Size || Map->HeaderSize != Entry->HeaderSize)
        return APPX_E_INVALID_BLOCKMAP;
    if (!Map->BlockCount)
        return S_OK;
    if (!Map->Blocks[0].CompressedSize)
        return Entry->File.Compressed ? APPX_E_INVALID_BLOCKMAP : S_OK;
    for (Index = 0; Index < Map->BlockCount; Index++)
    {
        if (Entry->File.Compressed ? Map->Blocks[Index].CompressedSize > COMPRESSED_BLOCK_MAX :
                                     Map->Blocks[Index].CompressedSize != min(APPX_BLOCK_SIZE, Map->Size - (ULONGLONG)Index * APPX_BLOCK_SIZE))
        {
            return APPX_E_INVALID_BLOCKMAP;
        }
    }
    if (!Entry->File.Compressed)
        return S_OK;
    Last = &Map->Blocks[Map->BlockCount - 1];
    return Last->Offset + Last->CompressedSize + DEFLATE_END_SIZE == Entry->File.CompressedSize ? S_OK : APPX_E_INVALID_BLOCKMAP;
}

static
BOOL
HasExtension(
    _In_ PCWSTR Name,
    _In_ PCWSTR Extension)
{
    PCWSTR Dot = wcsrchr(Name, L'.');

    return Dot && !_wcsicmp(Dot + 1, Extension);
}

static
int
CompareParts(
    _In_ PCWSTR Left,
    _In_ PCWSTR Right,
    _Out_ PBOOL Inside)
{
    SIZE_T LeftSize, RightSize;
    int Result;

    *Inside = FALSE;
    for (;;)
    {
        LeftSize = wcscspn(Left, L"\\");
        RightSize = wcscspn(Right, L"\\");
        Result = CompareStringOrdinal(Left, (int)LeftSize, Right, (int)RightSize, TRUE) - CSTR_EQUAL;
        if (Result)
            return Result;
        if (!Left[LeftSize] || !Right[RightSize])
        {
            *Inside = !Left[LeftSize] && Right[RightSize];
            return Left[LeftSize] ? 1 : Right[RightSize] ? -1 : 0;
        }
        Left += LeftSize + 1;
        Right += RightSize + 1;
    }
}

static
int
__cdecl
CompareFolders(
    const void *First,
    const void *Second)
{
    BOOL Inside;

    return CompareParts((*(const PAPPX_ENTRY *)First)->File.Name, (*(const PAPPX_ENTRY *)Second)->File.Name, &Inside);
}

/* No file may be the folder of another. Sorted by folder, what is in it comes right after it. */
static
HRESULT
CheckFolders(
    _In_ PAPPX_PACKAGE Package)
{
    PAPPX_ENTRY *Sorted;
    BOOL Inside = FALSE;
    ULONG Index;

    Sorted = AppxAllocate(Package->Count * sizeof(*Sorted));
    if (!Sorted)
        return E_OUTOFMEMORY;
    CopyMemory(Sorted, Package->Names, Package->Count * sizeof(*Sorted));
    AppxSort(Sorted, Package->Count, sizeof(*Sorted), CompareFolders);
    for (Index = 1; Index < Package->Count && !Inside; Index++)
        CompareParts(Sorted[Index - 1]->File.Name, Sorted[Index]->File.Name, &Inside);
    AppxFree(Sorted);
    return Inside ? APPX_E_INVALID_BLOCKMAP : S_OK;
}

static
HRESULT
LinkBlockMap(
    _Inout_ PAPPX_PACKAGE Package)
{
    PAPPX_ENTRY Entry;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < Package->Map->FileCount; Index++)
    {
        Entry = FindEntry(Package, Package->Map->Files[Index].Name);
        if (!Entry || Entry->File.Map)
            return APPX_E_INVALID_BLOCKMAP;
        hr = CheckMapFile(Entry, &Package->Map->Files[Index]);
        if (FAILED(hr))
            return hr;
        Entry->File.Map = &Package->Map->Files[Index];
        Entry->File.Name = Entry->File.Map->Name;
    }
    for (Index = 0; Index < Package->Count; Index++)
    {
        Entry = &Package->Entries[Index];
        if (!Entry->File.ContentType && Entry->File.Map)
            return APPX_E_INVALID_BLOCKMAP;
        if (Entry->File.Map || !_wcsicmp(Entry->File.Name, APPX_FILE_BLOCK_MAP) || !_wcsicmp(Entry->File.Name, APPX_FILE_SIGNATURE) ||
            !_wcsicmp(Entry->File.Name, FILE_CONTENT_TYPES) || !_wcsicmp(Entry->File.Name, APPX_FILE_CODE_INTEGRITY))
        {
            continue;
        }
        if (!Package->Bundle || Entry->File.Compressed || !Entry->File.ContentType ||
            (!HasExtension(Entry->File.Name, L"msix") && !HasExtension(Entry->File.Name, L"appx")))
        {
            return APPX_E_INVALID_BLOCKMAP;
        }
        Entry->Nested = TRUE;
    }
    return CheckFolders(Package);
}

static
PCWSTR
FindContentType(
    _In_ const APPX_ARRAY *Types,
    _In_ PCWSTR Name)
{
    APPX_CONTENT_TYPE Key = { Name, NULL, TRUE }, *Found;

    Found = bsearch(&Key, Types->Data, Types->Count, sizeof(Key), AppxCompareTypes);
    if (Found)
        return Found->Type;
    Key.Name = wcsrchr(Name, L'.');
    if (!Key.Name)
        return NULL;
    Key.Name++;
    Key.Override = FALSE;
    Found = bsearch(&Key, Types->Data, Types->Count, sizeof(Key), AppxCompareTypes);
    return Found ? Found->Type : NULL;
}

static
HRESULT
CheckBundle(
    _In_ PAPPX_PACKAGE Package)
{
    const APPX_BUNDLE_PACKAGE *Item;
    PAPPX_ENTRY Entry;
    ULONG Index;

    for (Index = 0; Index < Package->BundleManifest->PackageCount; Index++)
    {
        Item = &Package->BundleManifest->Packages[Index];
        Entry = FindEntry(Package, Item->FileName);
        if (!Entry || Entry->File.Bundled || Entry->File.Compressed || Entry->DataOffset != Item->Offset || Entry->File.Size != Item->Size)
            return APPX_E_INVALID_MANIFEST;
        Entry->File.Bundled = Item;
    }
    return S_OK;
}

static
HRESULT
LoadPackage(
    _Inout_ PAPPX_PACKAGE Package)
{
    PAPPX_ENTRY Types, Map, Manifest, Signature;
    APPX_ARRAY Entries, TypeList;
    IStream *Stream;
    ULONG Index;
    HRESULT hr;

    hr = AppxZipReadDirectory(&Package->Source, &Package->Pool, &Entries, &Package->Layout);
    if (FAILED(hr))
        return hr;
    Package->Count = Entries.Count;
    Package->Entries = Entries.Data;
    hr = SortNames(Package);
    if (FAILED(hr))
        return hr;

    Types = FindEntry(Package, FILE_CONTENT_TYPES);
    Map = FindEntry(Package, APPX_FILE_BLOCK_MAP);
    Manifest = FindEntry(Package, Package->Bundle ? APPX_FILE_BUNDLE_MANIFEST : APPX_FILE_MANIFEST);
    if (!Types || !Map)
        return APPX_E_MISSING_REQUIRED_FILE;
    Signature = FindEntry(Package, APPX_FILE_SIGNATURE);
    if (Signature)
    {
        Package->Layout.SignatureOffset = Signature->HeaderOffset;
        Package->Layout.SignatureSize = Signature->HeaderSize + Signature->File.CompressedSize;
    }

    hr = AppxStreamCreate(Package, &Types->File, &Stream);
    if (SUCCEEDED(hr))
    {
        hr = AppxContentTypesParse(Stream, &Package->Pool, &TypeList);
        IStream_Release(Stream);
    }
    if (FAILED(hr))
        return hr;
    for (Index = 0; Index < Package->Count; Index++)
        Package->Entries[Index].File.ContentType = FindContentType(&TypeList, Package->Entries[Index].File.Name);
    AppxArrayFree(&TypeList);

    hr = AppxStreamCreate(Package, &Map->File, &Stream);
    if (SUCCEEDED(hr))
    {
        hr = AppxBlockMapParse(Stream, &Package->Map);
        IStream_Release(Stream);
    }
    if (SUCCEEDED(hr))
        hr = Manifest ? LinkBlockMap(Package) : APPX_E_MISSING_REQUIRED_FILE;
    if (FAILED(hr))
        return hr;

    if (Manifest->File.Size > APPX_MANIFEST_MAX)
        return APPX_E_INVALID_MANIFEST;
    hr = AppxStreamCreate(Package, &Manifest->File, &Stream);
    if (SUCCEEDED(hr))
    {
        hr = Package->Bundle ? AppxBundleManifestParse(Stream, &Package->BundleManifest) : AppxManifestParse(Stream, &Package->Manifest);
        IStream_Release(Stream);
    }
    return SUCCEEDED(hr) && Package->Bundle ? CheckBundle(Package) : hr;
}

static
HRESULT
OpenPackage(
    _In_ const APPX_SOURCE *Source,
    _In_opt_ IStream *Stream,
    _In_opt_ PAPPX_PACKAGE Parent,
    _In_ BOOL Bundle,
    _Outptr_ PAPPX_PACKAGE *Package)
{
    PAPPX_PACKAGE New;
    HRESULT hr;

    *Package = NULL;
    New = AppxAllocate(sizeof(*New));
    if (!New)
        return E_OUTOFMEMORY;
    ZeroMemory(New, sizeof(*New));
    New->References = 1;
    New->Bundle = Bundle;
    New->Source = *Source;
    InitializeSRWLock(&New->StreamLock);
    if (Stream)
    {
        New->Source.Context = New;
        New->Stream = Stream;
        IStream_AddRef(Stream);
    }
    if (Parent)
    {
        New->Parent = Parent;
        AppxPackageReference(Parent);
    }
    hr = LoadPackage(New);
    New->Opened = TRUE;
    if (FAILED(hr))
        AppxPackageRelease(New);
    else
        *Package = New;
    return hr;
}

HRESULT
AppxPackageOpenStream(
    _In_ IStream *Stream,
    _In_ BOOL Bundle,
    _Outptr_ PAPPX_PACKAGE *Package)
{
    APPX_SOURCE Source = { ReadFromStream };
    LARGE_INTEGER Zero = { 0 };
    ULARGE_INTEGER End;
    HRESULT hr;

    *Package = NULL;
    hr = IStream_Seek(Stream, Zero, STREAM_SEEK_END, &End);
    if (FAILED(hr))
        return hr;
    if (End.QuadPart > MAXLONGLONG)
        return APPX_E_CORRUPT_CONTENT;
    Source.Size = End.QuadPart;
    return OpenPackage(&Source, Stream, NULL, Bundle, Package);
}

HRESULT
AppxPackageOpenHandle(
    _In_ HANDLE File,
    _In_ BOOL Bundle,
    _Outptr_ PAPPX_PACKAGE *Package)
{
    APPX_SOURCE Source = { ReadFromHandle, File };
    LARGE_INTEGER Size;

    *Package = NULL;
    if (!GetFileSizeEx(File, &Size))
        return HRESULT_FROM_WIN32(GetLastError());
    Source.Size = Size.QuadPart;
    return OpenPackage(&Source, NULL, NULL, Bundle, Package);
}

static
BOOL
IsSameIdentity(
    _In_ const APPX_IDENTITY *First,
    _In_ const APPX_IDENTITY *Second)
{
    return !_wcsicmp(First->Name, Second->Name) && !wcscmp(First->Publisher, Second->Publisher) && First->Version == Second->Version &&
           !wcscmp(First->Architecture, Second->Architecture) &&
           !_wcsicmp(First->ResourceId ? First->ResourceId : L"", Second->ResourceId ? Second->ResourceId : L"");
}

HRESULT
AppxPackageOpenNested(
    _In_ PAPPX_PACKAGE Bundle,
    _In_ const APPX_PACKAGE_FILE *File,
    _Outptr_ PAPPX_PACKAGE *Package)
{
    const APPX_ENTRY *Entry = CONTAINING_RECORD(File, APPX_ENTRY, File);
    APPX_SOURCE Source = Bundle->Source;
    HRESULT hr;

    *Package = NULL;
    if (!File->Bundled)
        return E_INVALIDARG;
    Source.Offset += Entry->DataOffset;
    Source.Size = File->Size;
    hr = OpenPackage(&Source, NULL, Bundle, FALSE, Package);
    if (SUCCEEDED(hr) && !IsSameIdentity(&(*Package)->Manifest->Identity, &File->Bundled->Identity))
    {
        AppxPackageRelease(*Package);
        *Package = NULL;
        hr = APPX_E_INVALID_MANIFEST;
    }
    return hr;
}

VOID
AppxPackageReference(
    _In_ PAPPX_PACKAGE Package)
{
    LONG References = InterlockedIncrement(&Package->References);

    assert(References > 1);
    UNREFERENCED_PARAMETER(References);
}

VOID
AppxPackageRelease(
    _In_opt_ PAPPX_PACKAGE Package)
{
    PAPPX_PACKAGE Parent;
    LONG References;

    while (Package)
    {
        References = InterlockedDecrement(&Package->References);
        assert(References >= 0);
        if (References)
            return;
        Parent = Package->Parent;
        AppxManifestFree(Package->Manifest);
        AppxBundleManifestFree(Package->BundleManifest);
        AppxBlockMapFree(Package->Map);
        AppxPoolFree(&Package->Pool);
        AppxFree(Package->Entries);
        if (Package->Stream)
            IStream_Release(Package->Stream);
        AppxFree(Package);
        Package = Parent;
    }
}

ULONG
AppxPackageCountFiles(
    _In_ PAPPX_PACKAGE Package)
{
    return Package->Count;
}

const APPX_PACKAGE_FILE *
AppxPackageGetFile(
    _In_ PAPPX_PACKAGE Package,
    _In_ ULONG Index)
{
    return Index < Package->Count ? &Package->Names[Index]->File : NULL;
}

const APPX_PACKAGE_FILE *
AppxPackageFindFile(
    _In_ PAPPX_PACKAGE Package,
    _In_ PCWSTR Name)
{
    PAPPX_ENTRY Entry = FindEntry(Package, Name);

    return Entry ? &Entry->File : NULL;
}

const APPX_BLOCK_MAP *
AppxPackageGetBlockMap(
    _In_ PAPPX_PACKAGE Package)
{
    return Package->Map;
}

const APPX_MANIFEST *
AppxPackageGetManifest(
    _In_ PAPPX_PACKAGE Package)
{
    return Package->Manifest;
}

const APPX_BUNDLE_MANIFEST *
AppxPackageGetBundleManifest(
    _In_ PAPPX_PACKAGE Package)
{
    return Package->BundleManifest;
}

VOID
AppxPackageGetLayout(
    _In_ PAPPX_PACKAGE Package,
    _Out_ PAPPX_PACKAGE_LAYOUT Layout)
{
    *Layout = Package->Layout;
}

static
HRESULT
ReadBlock(
    _In_ PAPPX_PACKAGE Package,
    _In_ const APPX_ENTRY *Entry,
    _In_ ULONG Index,
    _Out_writes_bytes_(Size) PBYTE Block,
    _In_ ULONG Size,
    _Out_writes_bytes_(COMPRESSED_BLOCK_MAX) PBYTE Packed)
{
    const APPX_BLOCK *Item = &Entry->File.Map->Blocks[Index];
    HRESULT hr;

    if (Entry->File.Compressed)
    {
        assert(Item->CompressedSize <= COMPRESSED_BLOCK_MAX);
        hr = AppxSourceRead(&Package->Source, Entry->DataOffset + Item->Offset, Packed, Item->CompressedSize);
        if (SUCCEEDED(hr))
            hr = AppxInflate(Packed, Item->CompressedSize, Block, Size, FALSE);
    }
    else
    {
        hr = AppxSourceRead(&Package->Source, Entry->DataOffset + Item->Offset, Block, Size);
    }
    return SUCCEEDED(hr) ? AppxBlockCheck(Package->Map, Item, Block, Size) : hr;
}

HRESULT
AppxPackageReadFile(
    _In_ PAPPX_PACKAGE Package,
    _In_ const APPX_PACKAGE_FILE *File,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_to_(Size, *Read) PVOID Buffer,
    _In_ ULONG Size,
    _Out_ PULONG Read)
{
    PAPPX_ENTRY Entry = CONTAINING_RECORD(File, APPX_ENTRY, File);
    ULONG BlockSize, Start, Length;
    PBYTE Memory;
    HRESULT hr = S_OK;

    *Read = 0;
    if (Offset >= File->Size || !Size)
        return S_OK;
    Size = (ULONG)min(Size, File->Size - Offset);

    if (!File->Map)
    {
        if (Entry->Nested)
        {
            hr = AppxSourceRead(&Package->Source, Entry->DataOffset + Offset, Buffer, Size);
        }
        else
        {
            hr = LoadEntry(Package, Entry, &Memory);
            if (SUCCEEDED(hr))
            {
                CopyMemory(Buffer, Memory + Offset, Size);
                AppxFree(Memory);
            }
        }
        if (SUCCEEDED(hr))
            *Read = Size;
        return hr;
    }

    Memory = AppxAllocate(APPX_BLOCK_SIZE + COMPRESSED_BLOCK_MAX);
    if (!Memory)
        return E_OUTOFMEMORY;
    while (*Read < Size)
    {
        Start = (ULONG)(Offset % APPX_BLOCK_SIZE);
        BlockSize = (ULONG)min(APPX_BLOCK_SIZE, File->Size - (Offset - Start));
        Length = min(BlockSize - Start, Size - *Read);
        hr = ReadBlock(Package, Entry, (ULONG)(Offset / APPX_BLOCK_SIZE), Memory, BlockSize, Memory + APPX_BLOCK_SIZE);
        if (FAILED(hr))
            break;
        CopyMemory((PBYTE)Buffer + *Read, Memory + Start, Length);
        *Read += Length;
        Offset += Length;
    }
    AppxFree(Memory);
    return hr;
}

HRESULT
AppxPackageOpenFile(
    _In_ PAPPX_PACKAGE Package,
    _In_ const APPX_PACKAGE_FILE *File,
    _Outptr_ IStream **Stream)
{
    return AppxStreamCreate(Package, File, Stream);
}
