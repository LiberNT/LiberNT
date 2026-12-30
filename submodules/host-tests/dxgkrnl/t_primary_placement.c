/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A primary allocation follows the miniport's segment preference; without one its write segments must be CPU-visible
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

static DXGKRNL_SEGMENT Segments[4];
static DXGKRNL_ADAPTER Adapter;

static VOID Segment(ULONG Index, BOOLEAN Aperture, BOOLEAN CpuVisible)
{
    Segments[Index].Flags.Aperture = Aperture;
    Segments[Index].Flags.CpuVisible = CpuVisible;
}

int main(void)
{
    DXGK_ALLOCATIONINFO Info;

    /* The Ryzen 3500U layout: system memory, VRAM the CPU cannot reach, two apertures */
    Segment(0, FALSE, TRUE);
    Segment(1, FALSE, FALSE);
    Segment(2, TRUE, TRUE);
    Segment(3, TRUE, TRUE);
    Adapter.Segments = Segments;
    Adapter.SegmentCount = 4;
    RtlZeroMemory(&Info, sizeof(Info));

    Info.SupportedWriteSegmentSet = 0x3;
    Info.PreferredSegment.Value = 0x2000042;
    HOST_CHECK_MSG(DxgkpVidMmPrimaryPlacementValid(&Adapter, &Info), "a primary preferring VRAM the CPU cannot reach is placed");

    Info.PreferredSegment.Value = 0;
    HOST_CHECK_MSG(!DxgkpVidMmPrimaryPlacementValid(&Adapter, &Info), "without a preference every write segment must be CPU-visible");

    Info.SupportedWriteSegmentSet = 0x5;
    HOST_CHECK_MSG(DxgkpVidMmPrimaryPlacementValid(&Adapter, &Info), "CPU-visible and aperture write segments suffice");

    /* An aperture reaches the allocation's system backing whether or not it claims CPU visibility */
    Segment(2, TRUE, FALSE);
    HOST_CHECK_MSG(DxgkpVidMmPrimaryPlacementValid(&Adapter, &Info), "an aperture write segment is reachable without CpuVisible");
    Segment(2, TRUE, TRUE);

    Info.PreferredSegment.Value = 0x2;
    Info.Flags.Cached = 1;
    HOST_CHECK_MSG(!DxgkpVidMmPrimaryPlacementValid(&Adapter, &Info), "a cached primary is refused");
    return HOST_CHECK_DONE();
}
