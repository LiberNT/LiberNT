/*
 * PROJECT:     LiberNT app package signatures
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Declarations of the package reader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>

typedef enum _APPX_PART
{
    AppxPartSignature,
    AppxPartBlockMap,
    AppxPartContentTypes,
    AppxPartManifest,
    AppxPartBundleManifest,
    AppxPartMaximum
} APPX_PART;

typedef struct _APPX_ENTRY
{
    BOOLEAN Present;
    USHORT Method;
    ULONG RecordOffset;
    ULONG RecordSize;
    ULONGLONG HeaderOffset;
    ULONGLONG PackedSize;
    ULONGLONG Size;
} APPX_ENTRY, *PAPPX_ENTRY;

#define APPX_END64_SIZE 56
#define APPX_LOCATOR_SIZE 20
#define APPX_END_SIZE 22
#define APPX_TAIL_SIZE (APPX_END64_SIZE + APPX_LOCATOR_SIZE + APPX_END_SIZE)

typedef struct _APPX_PACKAGE
{
    HANDLE File;
    PBYTE Directory;
    ULONG DirectorySize;
    ULONGLONG DirectoryOffset;
    ULONGLONG EntryCount;
    BYTE Tail[APPX_TAIL_SIZE];
    /* The file has the only layout that Windows accepts in a signed package */
    BOOLEAN Canonical;
    APPX_ENTRY Parts[AppxPartMaximum];
} APPX_PACKAGE, *PAPPX_PACKAGE;

BOOL AppxOpenPackage(_In_ HANDLE File, _Out_ PAPPX_PACKAGE Package);
VOID AppxClosePackage(_Inout_ PAPPX_PACKAGE Package);
BOOL AppxReadSignature(_In_ const APPX_PACKAGE *Package, _Outptr_result_bytebuffer_(*Size) PBYTE *Data, _Out_ PULONG Size);
BOOL AppxHashRange(_In_ HANDLE File, _In_ ULONGLONG Size, _In_ HCRYPTHASH Hash);
BOOL AppxSignatureIsLast(_In_ const APPX_PACKAGE *Package);
VOID AppxUnsignedTail(_In_ const APPX_PACKAGE *Package, _Out_writes_(APPX_TAIL_SIZE) PBYTE Tail);
