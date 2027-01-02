/*
 * PROJECT:     LiberNT package reader
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations of the package reader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#define WIN32_NO_STATUS
#include <assert.h>
#include <limits.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <objbase.h>
#include <strsafe.h>
#include <xmllite.h>
#include <appxpackage.h>

#define APPX_LOAD_MAX (64 * 1024 * 1024)

/* Large manifests take many times their size once they are read */
#define APPX_MANIFEST_MAX (8 * 1024 * 1024)

#define APPX_NAME_LENGTH_MIN 3
#define APPX_NAME_LENGTH_MAX 50
#define APPX_RESOURCE_LENGTH_MAX 30

typedef struct _APPX_POOL_CHUNK
{
    struct _APPX_POOL_CHUNK *Next;
    SIZE_T Used;
    SIZE_T Size;
} APPX_POOL_CHUNK, *PAPPX_POOL_CHUNK;

typedef struct _APPX_POOL
{
    PAPPX_POOL_CHUNK Chunks;
} APPX_POOL, *PAPPX_POOL;

typedef HRESULT (*PAPPX_READ_ROUTINE)(_In_ PVOID Context, _In_ ULONGLONG Offset, _Out_writes_bytes_(Size) PVOID Buffer, _In_ ULONG Size);

typedef struct _APPX_SOURCE
{
    PAPPX_READ_ROUTINE Read;
    PVOID Context;
    ULONGLONG Offset;
    ULONGLONG Size;
} APPX_SOURCE, *PAPPX_SOURCE;

typedef struct _APPX_ENTRY
{
    APPX_PACKAGE_FILE File;
    ULONGLONG HeaderOffset;
    ULONGLONG DataOffset;
    ULONG HeaderSize;
    ULONG Crc;
    BOOL Nested;
    BOOL Hashed;
    BYTE Hash[32];
} APPX_ENTRY, *PAPPX_ENTRY;

typedef struct _APPX_CONTENT_TYPE
{
    PCWSTR Name;
    PCWSTR Type;
    BOOL Override;
} APPX_CONTENT_TYPE, *PAPPX_CONTENT_TYPE;

typedef int (__cdecl *PAPPX_COMPARE)(const void *First, const void *Second);

typedef struct _APPX_ARRAY
{
    PVOID Data;
    ULONG Count;
    ULONG Capacity;
} APPX_ARRAY, *PAPPX_ARRAY;

typedef struct _APPX_XML
{
    IXmlReader *Reader;
    HRESULT Invalid;
    PCWSTR Name;
    PCWSTR Namespace;
    UINT Depth;
    BOOL Empty;
} APPX_XML, *PAPPX_XML;

PVOID AppxAllocate(_In_ SIZE_T Size);
VOID AppxFree(_In_opt_ PVOID Memory);
PVOID AppxPoolAllocate(_Inout_ PAPPX_POOL Pool, _In_ SIZE_T Size);
PWSTR AppxPoolString(_Inout_ PAPPX_POOL Pool, _In_reads_(Length) PCWSTR Text, _In_ SIZE_T Length);
PVOID AppxPoolCopy(_Inout_ PAPPX_POOL Pool, _In_reads_bytes_(Size) const VOID *Data, _In_ SIZE_T Size);
VOID AppxPoolFree(_Inout_ PAPPX_POOL Pool);
PVOID AppxArrayAdd(_Inout_ PAPPX_ARRAY Array, _In_ SIZE_T ItemSize);
VOID AppxArrayFree(_Inout_ PAPPX_ARRAY Array);
VOID AppxSort(_Inout_ PVOID Data, _In_ SIZE_T Count, _In_ SIZE_T Size, _In_ PAPPX_COMPARE Compare);

HRESULT AppxXmlOpen(_Out_ PAPPX_XML Xml, _In_ IStream *Stream, _In_ HRESULT Invalid);
VOID AppxXmlClose(_Inout_ PAPPX_XML Xml);
HRESULT AppxXmlNext(_Inout_ PAPPX_XML Xml);
HRESULT AppxXmlValue(_In_ PAPPX_XML Xml, _In_ PCWSTR Name, _In_ BOOL Required, _Outptr_result_maybenull_ PCWSTR *Text, _Out_ PUINT Length);
HRESULT AppxXmlString(_In_ PAPPX_XML Xml, _In_ PCWSTR Name, _In_ BOOL Required, _Inout_ PAPPX_POOL Pool, _Outptr_result_maybenull_ PCWSTR *Value);
HRESULT AppxXmlNumber(_In_ PAPPX_XML Xml, _In_ PCWSTR Name, _In_ BOOL Required, _In_ ULONGLONG Maximum, _Out_ PULONGLONG Value);
HRESULT AppxXmlVersion(_In_ PAPPX_XML Xml, _In_ PCWSTR Name, _In_ BOOL Required, _Out_ PULONGLONG Value);
HRESULT AppxXmlText(_Inout_ PAPPX_XML Xml, _Inout_ PAPPX_POOL Pool, _Outptr_ PCWSTR *Value);
HRESULT AppxXmlIdentity(_In_ PAPPX_XML Xml, _In_ PCWSTR Architecture, _Inout_ PAPPX_POOL Pool, _Inout_ PAPPX_IDENTITY Identity, _Out_opt_ PULONG Index);
BOOL AppxParseVersionText(_In_ PCWSTR Text, _In_ ULONG PartsMin, _Out_ PULONGLONG Version);

HRESULT AppxZipReadDirectory(_In_ const APPX_SOURCE *Source, _Inout_ PAPPX_POOL Pool, _Out_ PAPPX_ARRAY Entries, _Out_ PAPPX_PACKAGE_LAYOUT Layout);
HRESULT AppxSourceRead(_In_ const APPX_SOURCE *Source, _In_ ULONGLONG Offset, _Out_writes_bytes_(Size) PVOID Buffer, _In_ ULONG Size);

/* S_FALSE and no name for what is not the name of a part */
HRESULT AppxNameFromPart(_In_ PCWSTR Part, _Inout_ PAPPX_POOL Pool, _Outptr_result_maybenull_ PCWSTR *Result);
BOOL AppxIsIdentifier(_In_ PCWSTR Name, _In_ SIZE_T LengthMin, _In_ SIZE_T LengthMax);
HRESULT AppxNameFromZip(_In_reads_(Length) const BYTE *Name, _In_ ULONG Length, _Inout_ PAPPX_POOL Pool, _Outptr_result_maybenull_ PCWSTR *Result);

HRESULT AppxInflate(_In_reads_bytes_(InputSize) const VOID *Input, _In_ ULONG InputSize, _Out_writes_bytes_(OutputSize) PVOID Output, _In_ ULONG OutputSize, _In_ BOOL Last);
ULONG AppxCrc(_In_reads_bytes_(Size) const VOID *Data, _In_ ULONG Size);

HRESULT AppxStreamCreate(_In_ PAPPX_PACKAGE Package, _In_ const APPX_PACKAGE_FILE *File, _Outptr_ IStream **Stream);
int __cdecl AppxCompareTypes(const void *First, const void *Second);
HRESULT AppxContentTypesParse(_In_ IStream *Stream, _Inout_ PAPPX_POOL Pool, _Out_ PAPPX_ARRAY Types);
