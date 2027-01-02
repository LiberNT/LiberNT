/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define COBJMACROS
#define WIN32_NO_STATUS
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <appmodel.h>
#include <strsafe.h>
#include <appxpackaging.h>
#include <appxpackage.h>

typedef struct _COM_OBJECT
{
    const VOID *Table;
    LONG References;
    const IID *Iid;
    /* Kept for as long as the object, which points into it */
    struct _COM_OBJECT *Owner;
    VOID (*Destroy)(_Inout_ PVOID Object);
} COM_OBJECT, *PCOM_OBJECT;

typedef HRESULT (*PCREATE_ITEM)(_In_ PCOM_OBJECT Owner, _In_ ULONG Index, _Outptr_ PVOID *Item);

HRESULT WINAPI ObjectQueryInterface(PVOID iface, REFIID Iid, PVOID *Object);
ULONG WINAPI ObjectAddRef(PVOID iface);
ULONG WINAPI ObjectRelease(PVOID iface);

#define OBJECT_METHODS(Interface) \
    (HRESULT (WINAPI *)(Interface *, REFIID, void **))ObjectQueryInterface, \
    (ULONG (WINAPI *)(Interface *))ObjectAddRef, \
    (ULONG (WINAPI *)(Interface *))ObjectRelease

VOID ModuleReference(_In_ LONG Change);

PVOID ObjectCreate(_In_ SIZE_T Size, _In_ const VOID *Table, _In_ const IID *Iid, _In_opt_ PVOID Owner);
HRESULT EnumeratorCreate(_In_ PVOID Owner, _In_ const IID *Iid, _In_ ULONG Count, _In_ PCREATE_ITEM CreateItem, _Outptr_ PVOID *Enumerator);
HRESULT StringReturn(_In_opt_ PCWSTR Text, _Outptr_result_maybenull_ PWSTR *Result);
HRESULT StreamReopen(_In_ IStream *Stream, _Outptr_ IStream **Result);
HRESULT StreamCopy(_In_ IStream *Stream, _Outptr_ IStream **Copy);

HRESULT BlockMapReaderCreate(_In_ IStream *Stream, _In_opt_ const APPX_BLOCK_MAP *Map, _In_opt_ PVOID Owner, _Outptr_ IAppxBlockMapReader **Reader);

HRESULT PackageIdCreate(_In_ const APPX_IDENTITY *Identity, _In_ PVOID Owner, _Outptr_ IAppxManifestPackageId **PackageId);
HRESULT ManifestReaderCreate(_In_ IStream *Stream, _In_opt_ const APPX_MANIFEST *Manifest, _In_opt_ PVOID Owner, _Outptr_ IAppxManifestReader **Reader);

HRESULT BundleManifestReaderCreate(_In_ IStream *Stream, _In_opt_ const APPX_BUNDLE_MANIFEST *Manifest, _In_opt_ PVOID Owner, _Outptr_ IAppxBundleManifestReader **Reader);

HRESULT PackageReaderCreate(_In_ IStream *Stream, _In_ BOOL Bundle, _Outptr_ PVOID *Reader);
