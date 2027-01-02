/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations of the package API tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#define WIN32_NO_STATUS
#include <apitest.h>
#include <limits.h>
#include <stdio.h>
#include <objbase.h>
#include <ntstatus.h>
#include <bcrypt.h>
#include <zlib.h>
#include <appxpackaging.h>

#define BLOCK_SIZE 0x10000

#define ADD_STORED 1
#define ADD_TARGET 2
#define ADD_MANIFEST 4

typedef enum _DEFECT
{
    DefectNone,
    DefectHash,
    DefectData,
    DefectBlockSize,
    DefectMapSize,
    DefectMapSizeHuge,
    DefectFewBlocks,
    DefectNotMapped,
    DefectNotStored,
    DefectMapCrc,
    DefectBlockMapText,
    DefectNoBlockMap,
    DefectNoContentTypes,
    DefectNoManifest,
    DefectManifestOnlyMapped,
    DefectEncrypted,
    DefectMethod,
    DefectLocalName,
    DefectSize,
    DefectPackedSize,
    DefectHeaderOffset,
    DefectHeaderOffset64,
    DefectDuplicate,
    DefectDirectoryOffset,
    DefectDirectorySize,
    DefectDirectoryCount,
    DefectEndOffset,
    DefectTruncated,
} DEFECT;

typedef struct _BUFFER
{
    PBYTE Data;
    ULONG Size;
    ULONG Capacity;
} BUFFER, *PBUFFER;

typedef struct _PACKAGE
{
    DEFECT Defect;
    BOOL Zip32;
    BUFFER Output;
    BUFFER Directory;
    BUFFER Map;
    ULONG Count;
    ULONGLONG ZeroOffset;
    ULONGLONG ZeroCount;
} PACKAGE, *PPACKAGE;

VOID Append(_Inout_ PBUFFER Buffer, _In_reads_bytes_(Size) const VOID *Data, _In_ ULONG Size);
VOID PackageStart(_Out_ PPACKAGE Package, _In_ DEFECT Defect);
ULONGLONG PackageAdd(_Inout_ PPACKAGE Package, _In_ PCSTR Name, _In_opt_ PCSTR MapName, _In_reads_bytes_opt_(Size) const VOID *Data,
                     _In_ ULONGLONG Size, _In_ ULONG Flags);
VOID PackageFinish(_Inout_ PPACKAGE Package, _In_ PCSTR ContentTypes);
VOID PackageFree(_Inout_ PPACKAGE Package);
IStream *PackageOpen(_In_ PPACKAGE Package);
