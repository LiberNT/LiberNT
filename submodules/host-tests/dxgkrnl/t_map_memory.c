/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Kernel-mode MapMemory accepts ranges outside adapter resources while user-mode mappings still require an assigned range
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/adapter_map_core.c"
#include <hostrt.h>

int main(void)
{
    CM_RESOURCE_LIST Resources;
    PHYSICAL_ADDRESS Vbios, Assigned, Negative, Overflow;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Memory;

    RtlZeroMemory(&Resources, sizeof(Resources));
    Resources.Count = 1;
    Resources.List[0].PartialResourceList.Count = 1;
    Memory = &Resources.List[0].PartialResourceList.PartialDescriptors[0];
    Memory->Type = CmResourceTypeMemory;
    Memory->u.Memory.Start.QuadPart = 0xC0000000ULL;
    Memory->u.Memory.Length = 0x10000000;
    Vbios.QuadPart = 0xC0000;
    Assigned.QuadPart = 0xC0000000ULL;
    Negative.QuadPart = -1;
    Overflow.QuadPart = (LONGLONG)MAXULONGLONG;

    HOST_CHECK_MSG(DxgkAdapterMapRangeAssigned(&Resources, Vbios, 0x40, FALSE, FALSE), "kernel-mode mapping of the VBIOS range is allowed");
    HOST_CHECK_MSG(!DxgkAdapterMapRangeAssigned(NULL, Vbios, 0x40, FALSE, FALSE), "a kernel-mode mapping with no resources still needs a valid adapter");
    HOST_CHECK_MSG(!DxgkAdapterMapRangeAssigned(&Resources, Negative, 0x40, FALSE, FALSE), "a negative physical address is rejected");
    HOST_CHECK_MSG(!DxgkAdapterMapRangeAssigned(&Resources, Overflow, 0x40, FALSE, FALSE), "an overflowing range is rejected");
    HOST_CHECK_MSG(!DxgkAdapterMapRangeAssigned(&Resources, Vbios, 0x40, FALSE, TRUE), "user-mode mapping outside the assigned resources is rejected");
    HOST_CHECK_MSG(DxgkAdapterMapRangeAssigned(&Resources, Assigned, 0x40, FALSE, TRUE), "user-mode mapping inside the assigned resources is allowed");
    return HOST_CHECK_DONE();
}
