/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Segment space is placed, found and released without walking every placement
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntddk.h>

/* Every list or tree entry the core looks at counts as a step */
static ULONG Steps;
#undef CONTAINING_RECORD
#define CONTAINING_RECORD(Address, Type, Field) (Steps++, (Type *)((PCHAR)(Address) - FIELD_OFFSET(Type, Field)))
#include "drivers/directx/dxgmms2/vidmm_core.c"
#include <hostrt.h>

#define PLACEMENTS 4000
#define SEGMENT_SIZE (1ULL << 34)
#define OWNERS 200
#define STEP_LIMIT 64

typedef struct _PLACED
{
    ULONGLONG Offset, Size;
    BOOLEAN Live;
} PLACED;

static DXGMMS2_VIDMM_CORE Core;
static DXGMMS2_VIDMM_RANGE Pool[64];
static PLACED Model[OWNERS + 1];
static ULONGLONG Seed = 88172645463325252ULL;

static ULONG
Random(ULONG Limit)
{
    Seed ^= Seed << 13;
    Seed ^= Seed >> 7;
    Seed ^= Seed << 17;
    return (ULONG)(Seed % Limit);
}

static ULONGLONG
Cookie(ULONG Owner)
{
    return 0xFFFF800000000000ULL + (ULONGLONG)Owner * 0x340;
}

static BOOLEAN
ModelFree(ULONGLONG Offset, ULONGLONG Size, ULONGLONG Limit)
{
    ULONG i;

    if (Offset > Limit || Size > Limit - Offset)
        return FALSE;
    for (i = 1; i <= OWNERS; i++)
    {
        if (Model[i].Live && Model[i].Offset < Offset + Size && Offset < Model[i].Offset + Model[i].Size)
            return FALSE;
    }
    return TRUE;
}

static BOOLEAN
ModelPlace(ULONGLONG Size, ULONGLONG Alignment, ULONGLONG Limit, PULONGLONG Offset)
{
    ULONGLONG Candidate;
    ULONG i;

    *Offset = ModelFree(0, Size, Limit) ? 0 : MAXULONGLONG;
    for (i = 1; i <= OWNERS; i++)
    {
        Candidate = (Model[i].Offset + Model[i].Size + Alignment - 1) & ~(Alignment - 1);
        if (Model[i].Live && Candidate < *Offset && ModelFree(Candidate, Size, Limit))
            *Offset = Candidate;
    }
    return *Offset != MAXULONGLONG;
}

static VOID
CheckSegment(VOID)
{
    PDXGMMS2_VIDMM_SEGMENT Segment = &Core.Segments[1];
    ULONGLONG Last = 0, Used = 0;
    ULONG i, Count = 0, Live = 0;
    PLIST_ENTRY Entry;

    for (Entry = Segment->RangeList.Flink; Entry != &Segment->RangeList; Entry = Entry->Flink, Count++)
    {
        PDXGMMS2_VIDMM_RANGE Range = CONTAINING_RECORD(Entry, DXGMMS2_VIDMM_RANGE, Entry);

        i = (ULONG)((Range->OwnerCookie - Cookie(0)) / 0x340);
        HOST_CHECK(Range->Offset >= Last);
        HOST_CHECK_MSG(Model[i].Live && Model[i].Offset == Range->Offset && Model[i].Size == Range->AlignedSize, "owner %u", i);
        Last = Range->Offset + Range->AlignedSize;
        Used += Range->AlignedSize;
    }
    for (i = 1; i <= OWNERS; i++)
        Live += Model[i].Live;
    HOST_CHECK_MSG(Count == Live && Segment->RangeCount == Live && Core.LiveRangeCount == Live, "%u listed, %u counted, %u live", Count,
                   Segment->RangeCount, Live);
    HOST_CHECK(Segment->UsedSize == Used);
}

static VOID
SetSegment(ULONGLONG Size, ULONGLONG CommitLimit)
{
    ULONGLONG Cookies[DXGMMS2_VIDMM_MAX_RELEASE_BATCH];
    DXGMMS2_VIDMM_SEGMENT_DESC_V1 Desc;

    while (Dxgmms2VidMmCoreReleaseAll(&Core, Cookies, RTL_NUMBER_OF(Cookies)) != 0);
    RtlZeroMemory(Model, sizeof(Model));
    CheckSegment();
    RtlZeroMemory(&Desc, sizeof(Desc));
    Desc.Size = Size;
    Desc.CommitLimit = CommitLimit;
    HOST_CHECK(Dxgmms2VidMmCoreSetSegment(&Core, 1, &Desc) == STATUS_SUCCESS);
}

static BOOLEAN
PlaceOwner(ULONG Owner, ULONGLONG Alignment, ULONGLONG Size, ULONGLONG Limit)
{
    DXGMMS2_VIDMM_RESERVE_INFO_V1 Info;
    ULONGLONG Offset, Expected;
    NTSTATUS Status;
    BOOLEAN Fits;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.OwnerCookie = Cookie(Owner);
    Info.Alignment = Alignment;
    if (Random(8) == 0)
    {
        Model[Owner].Size = Info.Size = 0x1000ULL * (1 + Random(16));
        Offset = Expected = 0x1000ULL * Random((ULONG)(Size >> 12));
        Fits = ModelFree(Expected, Info.Size, Limit);
        Status = Dxgmms2VidMmCoreReserveFixed(&Core, 1, Expected, &Info);
        HOST_CHECK_MSG(NT_SUCCESS(Status) == Fits, "fixed placement at %#llx: 0x%08X", Expected, Status);
    }
    else
    {
        Info.Size = 1 + Random(0x60000);
        Model[Owner].Size = (Info.Size + Alignment - 1) & ~(Alignment - 1);
        Fits = ModelPlace(Model[Owner].Size, Alignment, Limit, &Expected);
        Status = Dxgmms2VidMmCoreReserve(&Core, 1, &Info, &Offset);
        HOST_CHECK_MSG(Status == (Fits ? STATUS_SUCCESS : STATUS_NO_MEMORY), "placement: 0x%08X, fits %d", Status, Fits);
        HOST_CHECK_MSG(!Fits || Offset == Expected, "placed at %#llx, the lowest fit is %#llx", Offset, Expected);
    }
    Model[Owner].Offset = Offset;
    Model[Owner].Live = NT_SUCCESS(Status);
    return Model[Owner].Live;
}

static VOID
TestAgainstModel(ULONGLONG Size, ULONGLONG CommitLimit)
{
    ULONGLONG Offset, Limit = CommitLimit ? CommitLimit : Size;
    ULONG Step, i, Placed = 0, Refused = 0, Moved = 0;

    SetSegment(Size, CommitLimit);
    for (Step = 0; Step < 30000 && HostCheckFailures == 0; Step++)
    {
        ULONGLONG Alignment = 0x1000ULL << Random(6);

        i = 1 + Random(OWNERS);
        if (!Model[i].Live)
        {
            if (PlaceOwner(i, Alignment, Size, Limit))
                Placed++;
            else
                Refused++;
        }
        else if (Random(6) == 0)
        {
            if (NT_SUCCESS(Dxgmms2VidMmCoreRelocate(&Core, 1, Cookie(i), Alignment, Model[i].Offset, Model[i].Size, &Offset)))
            {
                HOST_CHECK(ModelFree(Offset, Model[i].Size, Limit));
                Model[i].Offset = Offset;
                Moved++;
            }
        }
        else
        {
            HOST_CHECK(Dxgmms2VidMmCoreSetRangeState(&Core, 1, Cookie(i), 5, 0) == STATUS_SUCCESS);
            HOST_CHECK(!NT_SUCCESS(Dxgmms2VidMmCoreRelease(&Core, 0, Cookie(i))));
            HOST_CHECK(Dxgmms2VidMmCoreRelease(&Core, 1, Cookie(i)) == STATUS_SUCCESS);
            HOST_CHECK(Dxgmms2VidMmCoreRelease(&Core, 1, Cookie(i)) == STATUS_NOT_FOUND);
            Model[i].Live = FALSE;
        }
        CheckSegment();
    }
    HOST_CHECK_MSG(Placed > 1000 && Refused > 100 && Moved > 100, "%u placed, %u refused, %u moved", Placed, Refused, Moved);
}

static VOID
TestPlacementSteps(VOID)
{
    static ULONGLONG Offsets[PLACEMENTS];
    DXGMMS2_VIDMM_RESERVE_INFO_V1 Info;
    ULONG i, k, Worst[3] = { 0 };
    ULONGLONG Offset;

    SetSegment(SEGMENT_SIZE, 0);
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = Info.Alignment = 0x10000;
    for (i = 0; i < PLACEMENTS; i++)
    {
        Info.OwnerCookie = Cookie(i);
        HOST_CHECK(Dxgmms2VidMmCoreReserve(&Core, 1, &Info, &Offsets[i]) == STATUS_SUCCESS);
    }
    for (i = 0; i < 1000; i++)
    {
        k = Random(PLACEMENTS);
        Steps = 0;
        HOST_CHECK(Dxgmms2VidMmCoreSetRangeState(&Core, 1, Cookie(k), 1, 0) == STATUS_SUCCESS);
        Worst[0] = max(Worst[0], Steps);
        Steps = 0;
        HOST_CHECK(Dxgmms2VidMmCoreRelease(&Core, 1, Cookie(k)) == STATUS_SUCCESS);
        Worst[1] = max(Worst[1], Steps);
        Info.OwnerCookie = Cookie(k);
        Steps = 0;
        HOST_CHECK(Dxgmms2VidMmCoreReserve(&Core, 1, &Info, &Offset) == STATUS_SUCCESS && Offset == Offsets[k]);
        Worst[2] = max(Worst[2], Steps);
    }
    HOST_CHECK_MSG(Worst[0] <= STEP_LIMIT, "setting the state looked at %u entries", Worst[0]);
    HOST_CHECK_MSG(Worst[1] <= STEP_LIMIT, "a release looked at %u entries", Worst[1]);
    HOST_CHECK_MSG(Worst[2] <= STEP_LIMIT, "a placement looked at %u entries", Worst[2]);
}

/* Free places of the requested size that all start between two aligned offsets, and one behind them that fits */
static VOID
TestUnalignedGaps(ULONG Gaps)
{
    DXGMMS2_VIDMM_RESERVE_INFO_V1 Info;
    ULONGLONG Offset;
    ULONG i;

    SetSegment(SEGMENT_SIZE, 0);
    RtlZeroMemory(&Info, sizeof(Info));
    for (i = 0; i <= Gaps; i++)
    {
        Info.OwnerCookie = Cookie(i);
        Info.Size = i == 0 ? 0x1000 : 0x10000;
        Info.Alignment = 0x1000;
        HOST_CHECK(Dxgmms2VidMmCoreReserveFixed(&Core, 1, i == 0 ? 0 : i * 0x20000ULL - 0xF000, &Info) == STATUS_SUCCESS);
    }
    Info.OwnerCookie = Cookie(Gaps + 1);
    Info.Size = Info.Alignment = 0x10000;
    Steps = 0;
    HOST_CHECK(Dxgmms2VidMmCoreReserve(&Core, 1, &Info, &Offset) == STATUS_SUCCESS && Offset == Gaps * 0x20000ULL + 0x10000);
    HOST_CHECK_MSG(Steps <= Gaps + STEP_LIMIT, "a placement behind %u unaligned gaps looked at %u entries", Gaps, Steps);
}

int
main(void)
{
    Dxgmms2VidMmCoreInitialize(&Core, Pool, RTL_NUMBER_OF(Pool));
    HOST_CHECK(Dxgmms2VidMmCoreStart(&Core, 2) == STATUS_SUCCESS);
    TestAgainstModel(0x1800000, 0);
    TestAgainstModel(0x1800000, 0x1000800);
    TestPlacementSteps();
    TestUnalignedGaps(256);
    TestUnalignedGaps(4096);
    Dxgmms2VidMmCoreStop(&Core);
    HOST_CHECK_MSG(Core.OverflowRangeCount == 0 && HostPoolAllocations == HostPoolFrees, "%u records are left", Core.OverflowRangeCount);
    return HOST_CHECK_DONE();
}
