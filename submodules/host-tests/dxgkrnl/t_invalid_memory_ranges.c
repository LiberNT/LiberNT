/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Nothing is placed in the ranges a miniport reports as invalid in a memory segment
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

VOID DxgkGpuVaReapRetiredPageTables(PDXGKRNL_ADAPTER Adapter, BOOLEAN Force) { }

#define MAX_PINS 16

typedef struct _PIN
{
    ULONG Segment;
    ULONGLONG Offset, Size, Cookie;
    ULONG Flags;
} PIN;

/* The page tables of segment 3 lie in the last part of segment 1 */
static DXGK_SEGMENTDESCRIPTOR4 Layout[3];
static DXGK_MEMORYRANGE Reported[3][2];
static NTSTATUS RangeStatus;
static ULONG RangeQueries;

static PIN Pins[MAX_PINS];
static ULONG PinCount;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;

static NTSTATUS APIENTRY
QueryAdapterInfo(IN_CONST_HANDLE Context, IN_CONST_PDXGKARG_QUERYADAPTERINFO Query)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Context);
    if (Query->Type == DXGKQAITYPE_QUERYSEGMENT4)
    {
        DXGK_QUERYSEGMENTOUT4 *Out = Query->pOutputData;

        if (Out->pSegmentDescriptor == NULL)
        {
            Out->NbSegment = RTL_NUMBER_OF(Layout);
            return STATUS_SUCCESS;
        }
        for (Index = 0; Index < RTL_NUMBER_OF(Layout); Index++)
            RtlCopyMemory(Out->pSegmentDescriptor + Index * Out->SegmentDescriptorStride, &Layout[Index], sizeof(Layout[Index]));
        return STATUS_SUCCESS;
    }
    if (Query->Type == DXGKQAITYPE_SEGMENTMEMORYSTATE)
    {
        const DXGK_SEGMENTMEMORYSTATE *State = Query->pInputData;

        RangeQueries++;
        HOST_CHECK_MSG(Query->InputDataSize == sizeof(*State), "the query passes one segment memory state");
        HOST_CHECK_MSG(State->DriverSegmentId < RTL_NUMBER_OF(Layout), "segments are numbered from zero");
        HOST_CHECK_MSG(State->PhysicalAdapterIndex == 0, "the only physical adapter is asked");
        HOST_CHECK_MSG(State->NumInvalidMemoryRanges == Layout[State->DriverSegmentId].NumInvalidMemoryRanges, "every reported range is asked for");
        if (NT_SUCCESS(RangeStatus))
            RtlCopyMemory(State->pMemoryRanges, Reported[State->DriverSegmentId], State->NumInvalidMemoryRanges * sizeof(DXGK_MEMORYRANGE));
        return RangeStatus;
    }
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS NTAPI
SetSegment(PVOID Handle, ULONG Segment, const DXGMMS2_VIDMM_SEGMENT_DESC_V1 *Desc)
{
    UNREFERENCED_PARAMETER(Handle);
    HOST_CHECK_MSG(Desc->Size == Layout[Segment].Size, "a memory segment keeps its whole size");
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
ReserveFixed(PVOID Handle, ULONG Segment, ULONGLONG Offset, const DXGMMS2_VIDMM_RESERVE_INFO_V1 *Info)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Handle);
    for (Index = 0; Index < PinCount; Index++)
    {
        HOST_CHECK_MSG(Pins[Index].Cookie != Info->OwnerCookie, "every placement has an owner of its own");
        if (Pins[Index].Segment == Segment && Pins[Index].Offset < Offset + Info->Size && Offset < Pins[Index].Offset + Pins[Index].Size)
            return STATUS_CONFLICTING_ADDRESSES;
    }
    ASSERT(PinCount < MAX_PINS);
    Pins[PinCount++] = (PIN){ Segment, Offset, Info->Size, Info->OwnerCookie, Info->Flags };
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Release(PVOID Handle, ULONG Segment, ULONGLONG Cookie)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Handle);
    for (Index = 0; Index < PinCount; Index++)
    {
        if (Pins[Index].Segment == Segment && Pins[Index].Cookie == Cookie)
        {
            Pins[Index] = Pins[--PinCount];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NOT_FOUND;
}

static NTSTATUS NTAPI
QueryStatus(PVOID Handle, ULONG Segment, DXGMMS2_VIDMM_SEGMENT_STATUS_V1 *Status)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(Handle);
    Status->Size = Status->CommitLimit = Layout[Segment].Size;
    for (Index = 0; Index < PinCount; Index++)
    {
        if (Pins[Index].Segment == Segment)
        {
            Status->UsedSize += Pins[Index].Size;
            Status->PlacementCount++;
        }
    }
    return STATUS_SUCCESS;
}

static VOID NTAPI
Stop(PVOID Handle)
{
    UNREFERENCED_PARAMETER(Handle);
}

static BOOLEAN
Pinned(ULONG Segment, ULONGLONG Offset, ULONGLONG Size)
{
    ULONG Index;

    for (Index = 0; Index < PinCount; Index++)
    {
        if (Pins[Index].Segment == Segment && Pins[Index].Offset == Offset && Pins[Index].Size == Size)
            return (Pins[Index].Flags & DXGMMS2_VIDMM_RANGE_PINNED) != 0;
    }
    return FALSE;
}

static VOID
Reset(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Miniport, sizeof(Miniport));
    RtlZeroMemory(Layout, sizeof(Layout));
    RtlZeroMemory(Reported, sizeof(Reported));
    RangeStatus = STATUS_SUCCESS;
    RangeQueries = 0;
    PinCount = 0;

    Layout[0].BaseAddress.QuadPart = 0x8000000000LL;
    Layout[0].Size = 0x10000000;
    Layout[1].BaseAddress.QuadPart = 0x8010000000LL;
    Layout[1].Size = 0x170000000ULL;
    Layout[1].CommitLimit = 0x15BDFE000ULL;
    Layout[1].NumInvalidMemoryRanges = 2;
    Layout[2].BaseAddress.QuadPart = 0x816BDFE000LL;
    Layout[2].Size = 0x10000000;
    Reported[1][0].SegmentOffset = 0x100000;
    Reported[1][0].SizeInBytes = 0x4000;
    Reported[1][1].SegmentOffset = 0x15BDFE000ULL;
    Reported[1][1].SizeInBytes = 0x170000000ULL - 0x15BDFE000ULL;

    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION_WDDM2_7;
    Miniport.InitData.s.DxgkDdiQueryAdapterInfo = QueryAdapterInfo;
    Miniport.InitData.s.DxgkDdiCreateAllocation = (PVOID)(ULONG_PTR)1;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    KeInitializeEvent(&Adapter.VidMmDestroyWorkersDrainedEvent, NotificationEvent, TRUE);
    ExInitializeFastMutex(&Adapter.RetiredBackingLock);
    InitializeListHead(&Adapter.RetiredBackingListHead);
    Adapter.Mms2VidMmValid = 1;
    Adapter.Mms2VidMmInterface.SetSegment = SetSegment;
    Adapter.Mms2VidMmInterface.ReserveFixedPlacement = ReserveFixed;
    Adapter.Mms2VidMmInterface.ReleasePlacement = Release;
    Adapter.Mms2VidMmInterface.QuerySegmentStatus = QueryStatus;
    Adapter.Mms2VidMmInterface.Stop = Stop;
}

static VOID
Refused(PCSTR Name, NTSTATUS Expected)
{
    NTSTATUS Status = DxgkVidMmInitializeAdapter(&Adapter);

    HOST_CHECK_MSG(Status == Expected, Name);
    HOST_CHECK_MSG(Adapter.Segments == NULL && Adapter.SegmentCount == 0, "a refused segment table is not published");
}

int main(void)
{
    D3DKMT_QUERYSTATISTICS_SEGMENT_INFORMATION Information;

    Reset();
    HOST_CHECK_MSG(DxgkVidMmInitializeAdapter(&Adapter) == STATUS_SUCCESS, "the segments are accepted");
    HOST_CHECK_MSG(RangeQueries == 1, "only the segment that reports invalid ranges is asked for them");
    HOST_CHECK_MSG(DxgkVidMmPublishSegments(&Adapter) == STATUS_SUCCESS, "the segments are published");
    HOST_CHECK_MSG(PinCount == 2, "only the reported ranges are withheld");
    HOST_CHECK_MSG(Pinned(1, 0x100000, 0x4000), "a range inside the segment is withheld");
    HOST_CHECK_MSG(Pinned(1, 0x15BDFE000ULL, 0x14202000), "the range that holds another segment is withheld");

    HOST_CHECK_MSG(DxgkVidMmQuerySegmentStatistics(&Adapter, 1, &Information) == STATUS_SUCCESS, "the segment has statistics");
    HOST_CHECK_MSG(Information.CommitLimit == 0x15BDFE000ULL - 0x4000, "the commit limit leaves the invalid memory out");
    HOST_CHECK_MSG(Information.BytesCommitted == 0, "invalid memory is not committed memory");
    HOST_CHECK_MSG(Information.Memory.AllocsCommitted == 0, "an invalid range is not an allocation");

    DxgkVidMmTeardownAdapter(&Adapter);
    HOST_CHECK_MSG(PinCount == 0, "the ranges are released with the adapter");
    HOST_CHECK_MSG(Adapter.Segments == NULL, "the segments are gone");

    Reset();
    Reported[1][1].SizeInBytes += PAGE_SIZE;
    Refused("a range past the end of the segment is refused", STATUS_INVALID_PARAMETER);
    Reset();
    Reported[1][1].SizeInBytes = MAXULONGLONG;
    Refused("a range whose end overflows is refused", STATUS_INVALID_PARAMETER);
    Reset();
    Reported[1][0].SegmentOffset = Layout[1].Size;
    Refused("a range that starts at the end of the segment is refused", STATUS_INVALID_PARAMETER);
    Reset();
    Reported[1][0].SizeInBytes = 0;
    Refused("an empty range is refused", STATUS_INVALID_PARAMETER);
    Reset();
    RangeStatus = STATUS_UNSUCCESSFUL;
    Refused("a miniport that cannot name its invalid ranges does not start", STATUS_UNSUCCESSFUL);
    return HOST_CHECK_DONE();
}
