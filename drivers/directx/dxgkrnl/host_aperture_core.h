/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Record of the CPU host-aperture runs a segment shows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#ifndef _DXGK_HOST_APERTURE_CORE_H_
#define _DXGK_HOST_APERTURE_CORE_H_

#include <ntddk.h>

typedef struct _DXGK_HOST_APERTURE_RUN_RECORD
{
    LIST_ENTRY ListEntry;
    ULONG FirstPage;
    ULONG PageCount;
    ULONGLONG FirstSegmentPage;
    HANDLE hAllocation;
} DXGK_HOST_APERTURE_RUN_RECORD, *PDXGK_HOST_APERTURE_RUN_RECORD;

typedef struct _DXGK_HOST_APERTURE_REGISTRY
{
    LIST_ENTRY Runs;
    ULONG RunCount;
} DXGK_HOST_APERTURE_REGISTRY, *PDXGK_HOST_APERTURE_REGISTRY;

typedef NTSTATUS (NTAPI *PDXGK_HOST_APERTURE_MAP_ROUTINE)(
    _In_ PVOID Context,
    _In_opt_ HANDLE hAllocation,
    _In_ ULONG FirstPage,
    _In_ ULONG PageCount,
    _In_ ULONGLONG FirstSegmentPage);

/* The caller serializes every call on one registry with the lock that guards the window. */
VOID DxgkHostApertureCoreInitialize(_Out_ PDXGK_HOST_APERTURE_REGISTRY Registry);
VOID DxgkHostApertureCoreInsert(_Inout_ PDXGK_HOST_APERTURE_REGISTRY Registry, _Inout_ PDXGK_HOST_APERTURE_RUN_RECORD Record);
PDXGK_HOST_APERTURE_RUN_RECORD DxgkHostApertureCoreRemove(_Inout_ PDXGK_HOST_APERTURE_REGISTRY Registry, _In_ ULONG FirstPage);
PDXGK_HOST_APERTURE_RUN_RECORD DxgkHostApertureCorePop(_Inout_ PDXGK_HOST_APERTURE_REGISTRY Registry);
NTSTATUS DxgkHostApertureCoreMapAll(
    _In_ PDXGK_HOST_APERTURE_REGISTRY Registry,
    _In_ ULONG ChunkPages,
    _In_ PDXGK_HOST_APERTURE_MAP_ROUTINE MapRoutine,
    _In_ PVOID Context);

#endif /* _DXGK_HOST_APERTURE_CORE_H_ */
