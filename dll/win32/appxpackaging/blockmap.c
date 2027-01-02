/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Block maps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackaging_p.h"

typedef struct _BLOCK_MAP_READER
{
    COM_OBJECT Object;
    IStream *Stream;
    const APPX_BLOCK_MAP *Map;
    PAPPX_BLOCK_MAP Parsed;
} BLOCK_MAP_READER, *PBLOCK_MAP_READER;

typedef struct _BLOCK_MAP_FILE
{
    COM_OBJECT Object;
    const APPX_BLOCK_MAP *Map;
    const APPX_BLOCK_MAP_FILE *File;
} BLOCK_MAP_FILE, *PBLOCK_MAP_FILE;

typedef struct _BLOCK_MAP_BLOCK
{
    COM_OBJECT Object;
    const APPX_BLOCK *Block;
    ULONG HashSize;
    ULONG Size;
} BLOCK_MAP_BLOCK, *PBLOCK_MAP_BLOCK;

static
ULONG
GetBlockSize(
    _In_ const APPX_BLOCK_MAP_FILE *File,
    _In_ ULONG Index)
{
    assert(Index < File->BlockCount);
    return (ULONG)min(APPX_BLOCK_SIZE, File->Size - (ULONGLONG)Index * APPX_BLOCK_SIZE);
}

static
HRESULT
WINAPI
Block_GetHash(
    IAppxBlockMapBlock *iface,
    UINT32 *Size,
    BYTE **Hash)
{
    PBLOCK_MAP_BLOCK Block = (PBLOCK_MAP_BLOCK)iface;

    if (!Size || !Hash)
        return E_POINTER;
    *Hash = CoTaskMemAlloc(Block->HashSize);
    if (!*Hash)
        return E_OUTOFMEMORY;
    CopyMemory(*Hash, Block->Block->Hash, Block->HashSize);
    *Size = Block->HashSize;
    return S_OK;
}

static
HRESULT
WINAPI
Block_GetCompressedSize(
    IAppxBlockMapBlock *iface,
    UINT32 *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = ((PBLOCK_MAP_BLOCK)iface)->Size;
    return S_OK;
}

static const IAppxBlockMapBlockVtbl BlockTable =
{
    OBJECT_METHODS(IAppxBlockMapBlock),
    Block_GetHash,
    Block_GetCompressedSize
};

static
HRESULT
CreateBlock(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    PBLOCK_MAP_FILE File = CONTAINING_RECORD(Owner, BLOCK_MAP_FILE, Object);
    PBLOCK_MAP_BLOCK New;

    New = ObjectCreate(sizeof(*New), &BlockTable, &IID_IAppxBlockMapBlock, Owner);
    if (!New)
        return E_OUTOFMEMORY;
    New->Block = &File->File->Blocks[Index];
    New->HashSize = File->Map->HashSize;
    New->Size = New->Block->CompressedSize ? New->Block->CompressedSize : GetBlockSize(File->File, Index);
    *Item = New;
    return S_OK;
}

static
HRESULT
WINAPI
File_GetBlocks(
    IAppxBlockMapFile *iface,
    IAppxBlockMapBlocksEnumerator **Blocks)
{
    return EnumeratorCreate(iface, &IID_IAppxBlockMapBlocksEnumerator, ((PBLOCK_MAP_FILE)iface)->File->BlockCount, CreateBlock, (PVOID *)Blocks);
}

static
HRESULT
WINAPI
File_GetLocalFileHeaderSize(
    IAppxBlockMapFile *iface,
    UINT32 *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = ((PBLOCK_MAP_FILE)iface)->File->HeaderSize;
    return S_OK;
}

static
HRESULT
WINAPI
File_GetName(
    IAppxBlockMapFile *iface,
    LPWSTR *Name)
{
    return StringReturn(((PBLOCK_MAP_FILE)iface)->File->Name, Name);
}

static
HRESULT
WINAPI
File_GetUncompressedSize(
    IAppxBlockMapFile *iface,
    UINT64 *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = ((PBLOCK_MAP_FILE)iface)->File->Size;
    return S_OK;
}

static
HRESULT
ReadFully(
    _In_ IStream *Stream,
    _Out_writes_bytes_to_(Size, *Length) PBYTE Buffer,
    _In_ ULONG Size,
    _Out_ PULONG Length)
{
    ULONG Read;
    HRESULT hr;

    for (*Length = 0; *Length < Size; *Length += Read)
    {
        Read = 0;
        hr = IStream_Read(Stream, Buffer + *Length, Size - *Length, &Read);
        if (FAILED(hr))
            return hr;
        if (!Read)
            break;
    }
    return S_OK;
}

static
HRESULT
WINAPI
File_ValidateFileHash(
    IAppxBlockMapFile *iface,
    IStream *Stream,
    BOOL *Valid)
{
    PBLOCK_MAP_FILE File = (PBLOCK_MAP_FILE)iface;
    LARGE_INTEGER Start = { 0 };
    BOOL Same = TRUE;
    ULONG Index, Length;
    PBYTE Buffer;
    HRESULT hr;

    if (!Stream || !Valid)
        return E_POINTER;
    Buffer = HeapAlloc(GetProcessHeap(), 0, APPX_BLOCK_SIZE);
    if (!Buffer)
        return E_OUTOFMEMORY;
    hr = IStream_Seek(Stream, Start, STREAM_SEEK_SET, NULL);
    for (Index = 0; SUCCEEDED(hr) && Same && Index < File->File->BlockCount; Index++)
    {
        hr = ReadFully(Stream, Buffer, GetBlockSize(File->File, Index), &Length);
        if (FAILED(hr))
            break;
        Same = Length == GetBlockSize(File->File, Index);
        if (Same)
            hr = AppxBlockCheck(File->Map, &File->File->Blocks[Index], Buffer, Length);
        if (hr == APPX_E_BLOCK_HASH_INVALID)
        {
            Same = FALSE;
            hr = S_OK;
        }
    }
    if (SUCCEEDED(hr) && Same)
    {
        hr = ReadFully(Stream, Buffer, 1, &Length);
        Same = !Length;
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    if (SUCCEEDED(hr))
        *Valid = Same;
    return SUCCEEDED(hr) ? S_OK : hr;
}

static const IAppxBlockMapFileVtbl FileTable =
{
    OBJECT_METHODS(IAppxBlockMapFile),
    File_GetBlocks,
    File_GetLocalFileHeaderSize,
    File_GetName,
    File_GetUncompressedSize,
    File_ValidateFileHash
};

static
HRESULT
FileCreate(
    _In_ PBLOCK_MAP_READER Reader,
    _In_ const APPX_BLOCK_MAP_FILE *File,
    _Outptr_ PVOID *Item)
{
    PBLOCK_MAP_FILE New;

    New = ObjectCreate(sizeof(*New), &FileTable, &IID_IAppxBlockMapFile, Reader);
    if (!New)
        return E_OUTOFMEMORY;
    New->Map = Reader->Map;
    New->File = File;
    *Item = New;
    return S_OK;
}

static
HRESULT
CreateFileAt(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    PBLOCK_MAP_READER Reader = CONTAINING_RECORD(Owner, BLOCK_MAP_READER, Object);

    return FileCreate(Reader, &Reader->Map->Files[Index], Item);
}

static
HRESULT
WINAPI
Reader_GetFile(
    IAppxBlockMapReader *iface,
    LPCWSTR Name,
    IAppxBlockMapFile **File)
{
    PBLOCK_MAP_READER Reader = (PBLOCK_MAP_READER)iface;
    const APPX_BLOCK_MAP_FILE *Found;

    if (!Name || !File)
        return E_POINTER;
    Found = AppxBlockMapFindFile(Reader->Map, Name);
    return Found ? FileCreate(Reader, Found, (PVOID *)File) : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

static
HRESULT
WINAPI
Reader_GetFiles(
    IAppxBlockMapReader *iface,
    IAppxBlockMapFilesEnumerator **Files)
{
    return EnumeratorCreate(iface, &IID_IAppxBlockMapFilesEnumerator, ((PBLOCK_MAP_READER)iface)->Map->FileCount, CreateFileAt, (PVOID *)Files);
}

static
HRESULT
WINAPI
Reader_GetHashMethod(
    IAppxBlockMapReader *iface,
    IUri **Method)
{
    if (!Method)
        return E_POINTER;
    return CreateUri(((PBLOCK_MAP_READER)iface)->Map->HashMethod, Uri_CREATE_CANONICALIZE, 0, Method);
}

static
HRESULT
WINAPI
Reader_GetStream(
    IAppxBlockMapReader *iface,
    IStream **Stream)
{
    return StreamReopen(((PBLOCK_MAP_READER)iface)->Stream, Stream);
}

static const IAppxBlockMapReaderVtbl ReaderTable =
{
    OBJECT_METHODS(IAppxBlockMapReader),
    Reader_GetFile,
    Reader_GetFiles,
    Reader_GetHashMethod,
    Reader_GetStream
};

static
VOID
ReaderDestroy(
    _Inout_ PVOID Object)
{
    PBLOCK_MAP_READER Reader = Object;

    AppxBlockMapFree(Reader->Parsed);
    IStream_Release(Reader->Stream);
}

HRESULT
BlockMapReaderCreate(
    _In_ IStream *Stream,
    _In_opt_ const APPX_BLOCK_MAP *Map,
    _In_opt_ PVOID Owner,
    _Outptr_ IAppxBlockMapReader **Reader)
{
    PAPPX_BLOCK_MAP Parsed = NULL;
    PBLOCK_MAP_READER New;
    HRESULT hr;

    if (!Map)
    {
        hr = AppxBlockMapParse(Stream, &Parsed);
        if (FAILED(hr))
            return hr;
        Map = Parsed;
    }
    New = ObjectCreate(sizeof(*New), &ReaderTable, &IID_IAppxBlockMapReader, Owner);
    if (!New)
    {
        AppxBlockMapFree(Parsed);
        return E_OUTOFMEMORY;
    }
    New->Object.Destroy = ReaderDestroy;
    New->Stream = Stream;
    IStream_AddRef(Stream);
    New->Map = Map;
    New->Parsed = Parsed;
    *Reader = (IAppxBlockMapReader *)New;
    return S_OK;
}
