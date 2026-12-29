/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A copy between memory and a segment names the page size and the page table of both sides
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define SEGMENT_VA    0x1A00000ULL
#define SEGMENT_TABLE 0x218000ULL
#define SYSTEM_VA     0x230000ULL
#define SYSTEM_TABLE  0x200000ULL

static BOOLEAN Pages64K;
static DXGKRNL_PAGING_OP Moved;
static ULONG Moves, Mapped, Unmapped;

BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER a, DXGKRNL_PAGING_OP_TYPE Type) { return TRUE; }
BOOLEAN DxgkGpuVaPagingScratchAvailable(PDXGKRNL_ADAPTER a) { return TRUE; }

NTSTATUS
DxgkGpuVaMapPagingScratch(PDXGKRNL_ADAPTER a, ULONG SegmentId, ULONGLONG SegmentOffset, PMDL Mdl, ULONGLONG Bytes,
                          D3DGPU_VIRTUAL_ADDRESS *OutVa, D3DGPU_VIRTUAL_ADDRESS *OutPageTableVa, PBOOLEAN Out64KBPages)
{
    HOST_CHECK((SegmentId == 0) == (Mdl != NULL));
    Mapped++;
    *OutVa = SegmentId != 0 ? SEGMENT_VA : SYSTEM_VA;
    *OutPageTableVa = SegmentId != 0 ? SEGMENT_TABLE : SYSTEM_TABLE;
    *Out64KBPages = SegmentId != 0 && Pages64K;
    return STATUS_SUCCESS;
}

VOID
DxgkGpuVaUnmapPagingScratch(PDXGKRNL_ADAPTER a, D3DGPU_VIRTUAL_ADDRESS Address)
{
    HOST_CHECK(Address == SEGMENT_VA || Address == SYSTEM_VA);
    Unmapped++;
}

NTSTATUS
DxgkPagingExecuteSynchronous(PDXGKRNL_ADAPTER a, PDXGKRNL_DEVICE d, CONST DXGKRNL_PAGING_OP *Op)
{
    Moved = *Op;
    Moves++;
    return STATUS_SUCCESS;
}

int
main(void)
{
    /* Recorded on Windows 11 with a driver that has and has not the legacy behaviour */
    static const struct
    {
        BOOLEAN Legacy, Pages64K, ToSegment;
        BOOLEAN Source64K, Destination64K;
        ULONGLONG SourceTable, DestinationTable;
    } Rows[] =
    {
        { FALSE, FALSE, FALSE, FALSE, FALSE, 0, 0 },
        { FALSE, FALSE, TRUE, FALSE, FALSE, 0, 0 },
        { FALSE, TRUE, FALSE, FALSE, FALSE, 0, 0 },
        { FALSE, TRUE, TRUE, FALSE, FALSE, 0, 0 },
        { TRUE, FALSE, FALSE, FALSE, FALSE, SEGMENT_TABLE, SYSTEM_TABLE },
        { TRUE, FALSE, TRUE, FALSE, FALSE, SYSTEM_TABLE, SEGMENT_TABLE },
        { TRUE, TRUE, FALSE, TRUE, FALSE, SEGMENT_TABLE, SYSTEM_TABLE },
        { TRUE, TRUE, TRUE, FALSE, TRUE, SYSTEM_TABLE, SEGMENT_TABLE },
    };
    static DXGKRNL_ADAPTER Adapter;
    static DXGKRNL_DEVICE Device;
    static DXGKVMM_ALLOCATION Allocation;
    static MDL Mdl;
    ULONG Row;

    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.PagingSystemDevice = &Device;
    Device.hMiniportDevice = &Device;
    Allocation.MiniportHandle = &Allocation;
    Allocation.SegmentId = 1;
    Allocation.Size = 0x100000;
    for (Row = 0; Row < ARRAYSIZE(Rows); Row++)
    {
        Adapter.GpuMmuCaps.LegacyBehaviors.SourcePageTableVaInTransfer = Rows[Row].Legacy;
        Pages64K = Rows[Row].Pages64K;
        Moves = Mapped = Unmapped = 0;
        HOST_CHECK(DxgkpVidMmTransferVirtual(&Adapter, &Allocation, &Mdl, Rows[Row].ToSegment) == STATUS_SUCCESS);
        HOST_CHECK(Moves == 1 && Mapped == 2 && Unmapped == 2);
        HOST_CHECK_MSG(Moved.Type == DxgkPagingOpTransferVirtual && Moved.TransferSize == Allocation.Size &&
                       Moved.SourceVirtualAddress == (Rows[Row].ToSegment ? SYSTEM_VA : SEGMENT_VA) &&
                       Moved.DestinationGpuVirtualAddress == (Rows[Row].ToSegment ? SEGMENT_VA : SYSTEM_VA), "row %u copies something else", Row);
        HOST_CHECK_MSG(Moved.Source64KBPages == Rows[Row].Source64K && Moved.Destination64KBPages == Rows[Row].Destination64K,
                       "row %u: 64 KB pages at the source %u, at the destination %u", Row, Moved.Source64KBPages, Moved.Destination64KBPages);
        HOST_CHECK_MSG(Moved.SourcePageTableVa == Rows[Row].SourceTable && Moved.DestinationPageTableVa == Rows[Row].DestinationTable,
                       "row %u: tables %#llx and %#llx", Row, Moved.SourcePageTableVa, Moved.DestinationPageTableVa);
    }
    return HOST_CHECK_DONE();
}
