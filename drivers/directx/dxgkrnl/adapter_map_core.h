/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Testable adapter MapMemory range and owner validation
 */

#ifndef _DXGK_ADAPTER_MAP_CORE_H_
#define _DXGK_ADAPTER_MAP_CORE_H_

#include <ntddk.h>

/* A device-specific partial descriptor carries DataSize bytes of data after it */
FORCEINLINE
PCM_PARTIAL_RESOURCE_DESCRIPTOR
DxgkNextPartialResource(
    _In_ const CM_PARTIAL_RESOURCE_DESCRIPTOR *Partial)
{
    const UCHAR *Next = (const UCHAR *)(Partial + 1);

    if (Partial->Type == CmResourceTypeDeviceSpecific)
        Next += Partial->u.DeviceSpecificData.DataSize;
    return (PCM_PARTIAL_RESOURCE_DESCRIPTOR)Next;
}

/* The next full descriptor of a resource list follows the last partial descriptor of this one */
FORCEINLINE
PCM_FULL_RESOURCE_DESCRIPTOR
DxgkNextFullResource(
    _In_ const CM_FULL_RESOURCE_DESCRIPTOR *Full)
{
    const CM_PARTIAL_RESOURCE_DESCRIPTOR *Partial = Full->PartialResourceList.PartialDescriptors;
    ULONG Index;

    for (Index = 0; Index < Full->PartialResourceList.Count; Index++)
        Partial = DxgkNextPartialResource(Partial);
    return (PCM_FULL_RESOURCE_DESCRIPTOR)Partial;
}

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

typedef enum _DXGK_POST_LOCATION
{
    DxgkPostLocationUnknown = 0,
    DxgkPostLocationMatch,
    DxgkPostLocationMismatch
} DXGK_POST_LOCATION;

DXGK_POST_LOCATION
DxgkAdapterPostLocation(
    _In_ BOOLEAN FirmwareKnown,
    _In_ ULONG FirmwareSegment,
    _In_ ULONG FirmwareBus,
    _In_ ULONG FirmwareAddress,
    _In_ BOOLEAN AdapterKnown,
    _In_ ULONG AdapterBus,
    _In_ ULONG AdapterAddress);

BOOLEAN
DxgkAdapterIsPostDevice(
    _In_opt_ PCM_RESOURCE_LIST TranslatedResources,
    _In_ PHYSICAL_ADDRESS FrameBufferBase,
    _In_ ULONGLONG FrameBufferLength,
    _In_ BOOLEAN AcpiEnumerated,
    _In_ DXGK_POST_LOCATION Location);

BOOLEAN
DxgkAdapterMapOwnerMatches(
    _In_ PVOID OwnerAdapter,
    _In_opt_ PVOID OwnerProcess,
    _In_ PVOID CallerAdapter,
    _In_opt_ PVOID CallerProcess);

#endif /* _DXGK_ADAPTER_MAP_CORE_H_ */
