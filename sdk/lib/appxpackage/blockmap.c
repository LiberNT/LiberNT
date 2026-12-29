/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Block map of a package: the hash of every 64 KB of its files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackage_p.h"
#include <ntstatus.h>
#include <bcrypt.h>

#define BLOCK_MAP_NAMESPACE L"http://schemas.microsoft.com/appx/2010/blockmap"

typedef struct _BLOCK_MAP
{
    APPX_BLOCK_MAP Map;
    APPX_POOL Pool;
} BLOCK_MAP, *PBLOCK_MAP;

static
BOOL
DecodeHash(
    _In_ PCWSTR Text,
    _Out_writes_bytes_(Size) PBYTE Hash,
    _In_ ULONG Size)
{
    ULONG Bits = 0, Count = 0, Value, Written = 0;
    WCHAR Character;

    for (; (Character = *Text) != UNICODE_NULL && Character != L'='; Text++)
    {
        if (Character >= L'A' && Character <= L'Z')
            Value = Character - L'A';
        else if (Character >= L'a' && Character <= L'z')
            Value = Character - L'a' + 26;
        else if (Character >= L'0' && Character <= L'9')
            Value = Character - L'0' + 52;
        else if (Character == L'+' || Character == L'/')
            Value = Character == L'+' ? 62 : 63;
        else
            return FALSE;
        Bits = Bits << 6 | Value;
        if (++Count % 4 != 1)
        {
            if (Written == Size)
                return FALSE;
            Hash[Written++] = (BYTE)(Bits >> (6 - 2 * ((Count - 1) % 4)));
        }
    }
    for (; *Text == L'='; Text++)
        Count++;
    return !*Text && Written == Size && Count % 4 == 0;
}

static
HRESULT
ReadRoot(
    _In_ PAPPX_XML Xml,
    _Inout_ PBLOCK_MAP Map)
{
    static const struct
    {
        PCWSTR Method;
        ULONG Size;
    } Methods[] =
    {
        { L"http://www.w3.org/2001/04/xmlenc#sha256", 32 },
        { L"http://www.w3.org/2001/04/xmldsig-more#sha384", 48 },
        { L"http://www.w3.org/2001/04/xmlenc#sha512", 64 },
    };
    ULONG Index;
    HRESULT hr;

    hr = AppxXmlString(Xml, L"HashMethod", TRUE, &Map->Pool, &Map->Map.HashMethod);
    if (FAILED(hr))
        return hr;
    for (Index = 0; Index < ARRAYSIZE(Methods); Index++)
    {
        if (!wcscmp(Map->Map.HashMethod, Methods[Index].Method))
        {
            Map->Map.HashSize = Methods[Index].Size;
            return S_OK;
        }
    }
    return Xml->Invalid;
}

static
HRESULT
ReadFileElement(
    _In_ PAPPX_XML Xml,
    _Inout_ PBLOCK_MAP Map,
    _Inout_ PAPPX_ARRAY Files)
{
    PAPPX_BLOCK_MAP_FILE File;
    ULONGLONG HeaderSize;
    HRESULT hr;

    File = AppxArrayAdd(Files, sizeof(*File));
    if (!File)
        return E_OUTOFMEMORY;
    hr = AppxXmlString(Xml, L"Name", TRUE, &Map->Pool, &File->Name);
    if (SUCCEEDED(hr))
        hr = AppxXmlNumber(Xml, L"Size", TRUE, MAXLONGLONG, &File->Size);
    if (SUCCEEDED(hr))
        hr = AppxXmlNumber(Xml, L"LfhSize", TRUE, ULONG_MAX, &HeaderSize);
    if (SUCCEEDED(hr))
        File->HeaderSize = (ULONG)HeaderSize;
    return hr;
}

static
HRESULT
ReadBlockElement(
    _In_ PAPPX_XML Xml,
    _Inout_ PBLOCK_MAP Map,
    _Inout_ PAPPX_ARRAY Blocks)
{
    const APPX_BLOCK *Previous = NULL;
    PAPPX_BLOCK Block;
    ULONGLONG Size;
    PCWSTR Text;
    UINT Length;
    HRESULT hr;

    Block = AppxArrayAdd(Blocks, sizeof(*Block));
    if (!Block)
        return E_OUTOFMEMORY;
    if (Blocks->Count > 1)
        Previous = Block - 1;
    hr = AppxXmlNumber(Xml, L"Size", FALSE, ULONG_MAX, &Size);
    if (FAILED(hr))
        return hr;
    if ((hr == S_OK && !Size) || (Previous && !Previous->CompressedSize != !Size))
        return Xml->Invalid;
    Block->CompressedSize = (ULONG)Size;
    if (Previous)
        Block->Offset = Previous->Offset + (Size ? Previous->CompressedSize : APPX_BLOCK_SIZE);
    hr = AppxXmlValue(Xml, L"Hash", TRUE, &Text, &Length);
    if (SUCCEEDED(hr) && !DecodeHash(Text, Block->Hash, Map->Map.HashSize))
        hr = Xml->Invalid;
    IXmlReader_MoveToElement(Xml->Reader);
    return hr;
}

static
HRESULT
FinishFile(
    _Inout_ PBLOCK_MAP Map,
    _Inout_ PAPPX_ARRAY Files,
    _Inout_ PAPPX_ARRAY Blocks)
{
    PAPPX_BLOCK_MAP_FILE File;

    if (!Files->Count)
        return S_OK;
    File = (PAPPX_BLOCK_MAP_FILE)Files->Data + Files->Count - 1;
    if (Blocks->Count != File->Size / APPX_BLOCK_SIZE + !!(File->Size % APPX_BLOCK_SIZE))
        return APPX_E_INVALID_BLOCKMAP;
    File->BlockCount = Blocks->Count;
    File->Blocks = AppxPoolCopy(&Map->Pool, Blocks->Data, Blocks->Count * sizeof(APPX_BLOCK));
    Blocks->Count = 0;
    return File->Blocks ? S_OK : E_OUTOFMEMORY;
}

static
int
__cdecl
CompareFiles(
    const void *First,
    const void *Second)
{
    const APPX_BLOCK_MAP_FILE *Left = First, *Right = Second;

    return CompareStringOrdinal(Left->Name, -1, Right->Name, -1, TRUE) - CSTR_EQUAL;
}

static
HRESULT
FinishMap(
    _Inout_ PBLOCK_MAP Map,
    _Inout_ PAPPX_ARRAY Array)
{
    PAPPX_BLOCK_MAP_FILE Files = Array->Data;
    ULONG Index;

    if (!Array->Count)
        return APPX_E_INVALID_BLOCKMAP;
    AppxSort(Files, Array->Count, sizeof(*Files), CompareFiles);
    for (Index = 1; Index < Array->Count; Index++)
    {
        if (!CompareFiles(&Files[Index - 1], &Files[Index]))
            return APPX_E_INVALID_BLOCKMAP;
    }
    Map->Map.FileCount = Array->Count;
    Map->Map.Files = AppxPoolCopy(&Map->Pool, Files, Array->Count * sizeof(*Files));
    if (!Map->Map.Files)
        return E_OUTOFMEMORY;
    if (!AppxBlockMapFindFile(&Map->Map, APPX_FILE_MANIFEST) && !AppxBlockMapFindFile(&Map->Map, APPX_FILE_BUNDLE_MANIFEST))
        return APPX_E_INVALID_BLOCKMAP;
    return S_OK;
}

HRESULT
AppxBlockMapParse(
    _In_ IStream *Stream,
    _Outptr_ PAPPX_BLOCK_MAP *Map)
{
    APPX_ARRAY Files = { 0 }, Blocks = { 0 };
    PBLOCK_MAP New;
    APPX_XML Xml;
    HRESULT hr;

    *Map = NULL;
    New = AppxAllocate(sizeof(*New));
    if (!New)
        return E_OUTOFMEMORY;
    ZeroMemory(New, sizeof(*New));
    hr = AppxXmlOpen(&Xml, Stream, APPX_E_INVALID_BLOCKMAP);
    if (FAILED(hr))
    {
        AppxFree(New);
        return hr;
    }
    while ((hr = AppxXmlNext(&Xml)) == S_OK)
    {
        /* Later schemas add elements of their own namespaces, which a reader may skip */
        if (Xml.Depth && wcscmp(Xml.Namespace, BLOCK_MAP_NAMESPACE))
            continue;
        if (Xml.Depth == 0 && !wcscmp(Xml.Namespace, BLOCK_MAP_NAMESPACE) && !wcscmp(Xml.Name, L"BlockMap"))
        {
            hr = ReadRoot(&Xml, New);
        }
        else if (Xml.Depth == 1 && !wcscmp(Xml.Name, L"File"))
        {
            hr = FinishFile(New, &Files, &Blocks);
            if (SUCCEEDED(hr))
                hr = ReadFileElement(&Xml, New, &Files);
        }
        else if (Xml.Depth == 2 && Files.Count && !wcscmp(Xml.Name, L"Block"))
        {
            hr = ReadBlockElement(&Xml, New, &Blocks);
        }
        else
        {
            hr = Xml.Invalid;
        }
        if (FAILED(hr))
            break;
    }
    AppxXmlClose(&Xml);
    if (SUCCEEDED(hr))
        hr = FinishFile(New, &Files, &Blocks);
    if (SUCCEEDED(hr))
        hr = FinishMap(New, &Files);
    AppxArrayFree(&Files);
    AppxArrayFree(&Blocks);
    if (FAILED(hr))
        AppxBlockMapFree(&New->Map);
    else
        *Map = &New->Map;
    return hr;
}

VOID
AppxBlockMapFree(
    _In_opt_ PAPPX_BLOCK_MAP Map)
{
    PBLOCK_MAP Full;

    if (!Map)
        return;
    Full = CONTAINING_RECORD(Map, BLOCK_MAP, Map);
    AppxPoolFree(&Full->Pool);
    AppxFree(Full);
}

const APPX_BLOCK_MAP_FILE *
AppxBlockMapFindFile(
    _In_ const APPX_BLOCK_MAP *Map,
    _In_ PCWSTR Name)
{
    APPX_BLOCK_MAP_FILE Key = { Name };

    return bsearch(&Key, Map->Files, Map->FileCount, sizeof(Key), CompareFiles);
}

HRESULT
AppxBlockCheck(
    _In_ const APPX_BLOCK_MAP *Map,
    _In_ const APPX_BLOCK *Block,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ ULONG Size)
{
    BCRYPT_ALG_HANDLE Algorithm;
    BYTE Hash[APPX_HASH_MAX];

    Algorithm = Map->HashSize == 32 ? BCRYPT_SHA256_ALG_HANDLE : Map->HashSize == 48 ? BCRYPT_SHA384_ALG_HANDLE : BCRYPT_SHA512_ALG_HANDLE;
    if (BCryptHash(Algorithm, NULL, 0, (PUCHAR)Data, Size, Hash, Map->HashSize) < 0)
        return E_FAIL;
    return memcmp(Hash, Block->Hash, Map->HashSize) ? APPX_E_BLOCK_HASH_INVALID : S_OK;
}
