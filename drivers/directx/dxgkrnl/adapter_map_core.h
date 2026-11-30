/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Testable adapter MapMemory range and owner validation
 */

#ifndef _DXGK_ADAPTER_MAP_CORE_H_
#define _DXGK_ADAPTER_MAP_CORE_H_

#include <ntddk.h>

BOOLEAN
DxgkAdapterMapRangeAssigned(
    _In_opt_ PCM_RESOURCE_LIST TranslatedResources,
    _In_ PHYSICAL_ADDRESS TranslatedAddress,
    _In_ ULONG Length,
    _In_ BOOLEAN InIoSpace,
    _In_ BOOLEAN RequireAssigned);

BOOLEAN
DxgkAdapterHasMemoryResources(
    _In_opt_ PCM_RESOURCE_LIST TranslatedResources);

BOOLEAN
DxgkAdapterIsPostDevice(
    _In_opt_ PCM_RESOURCE_LIST TranslatedResources,
    _In_ PHYSICAL_ADDRESS FrameBufferBase,
    _In_ ULONGLONG FrameBufferLength,
    _In_ BOOLEAN AcpiEnumerated);

BOOLEAN
DxgkAdapterMapOwnerMatches(
    _In_ PVOID OwnerAdapter,
    _In_opt_ PVOID OwnerProcess,
    _In_ PVOID CallerAdapter,
    _In_opt_ PVOID CallerProcess);

#endif /* _DXGK_ADAPTER_MAP_CORE_H_ */
