/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The one-second dirty-marker throttle survives an intervening clean transition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/fatprocs.h"
#include "drivers/filesystems/fastfat/cachesup.c"
#include <hostrt.h>

FAT_DATA FatData;
static ULONG Pins, Marks, Prevents;

VOID NTAPI CcSetDirtyPinnedData(PVOID Bcb, PLARGE_INTEGER Lsn)
{
    Pins++;
}

VOID FatMarkVolume(PIRP_CONTEXT IrpContext, PVCB Vcb, FAT_VOLUME_STATE State)
{
    HOST_CHECK(State == VolumeDirty);
    Marks++;
}

NTSTATUS FatToggleMediaEjectDisable(PIRP_CONTEXT IrpContext, PVCB Vcb, BOOLEAN Prevent)
{
    HOST_CHECK(Prevent);
    Prevents++;
    return STATUS_SUCCESS;
}

int main(void)
{
    static VCB Vcb;
    static IRP_CONTEXT Context;
    static UCHAR Bcb;
    const ULONG Unchanged = VCB_STATE_FLAG_REMOVABLE_MEDIA | VCB_STATE_FLAG_HOTPLUGGABLE;

    KeInitializeSpinLock(&FatData.GeneralSpinLock);
    KeInitializeTimer(&Vcb.CleanVolumeTimer);
    Vcb.AllocationSupport.FatIndexBitSize = 32;
    Vcb.VcbState = Unchanged;
    HostSetSystemTime(50000000);
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    HOST_CHECK(Vcb.VcbState == (Unchanged | VCB_STATE_FLAG_VOLUME_DIRTY));
    HOST_CHECK(HostTimerSet(&Vcb.CleanVolumeTimer));
    HOST_CHECK(Marks == 1 && Prevents == 1);
    HostSetSystemTime(51000000);
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    HOST_CHECK(Marks == 1 && Prevents == 1);
    HOST_CHECK(Vcb.LastFatMarkVolumeDirtyCall.QuadPart == 50000000);

    KeCancelTimer(&Vcb.CleanVolumeTimer);
    FatInterlockedClearFlag(Vcb.VcbState, VCB_STATE_FLAG_VOLUME_DIRTY);
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    HOST_CHECK(Pins == 3);
    HOST_CHECK(Vcb.VcbState == Unchanged);
    HOST_CHECK(Marks == 1 && Prevents == 1);
    HOST_CHECK(!HostTimerSet(&Vcb.CleanVolumeTimer));
    HOST_CHECK(Vcb.LastFatMarkVolumeDirtyCall.QuadPart == 50000000);

    HostSetSystemTime(61000001);
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    HOST_CHECK(Pins == 4);
    HOST_CHECK(Vcb.VcbState == (Unchanged | VCB_STATE_FLAG_VOLUME_DIRTY));
    HOST_CHECK(Marks == 2 && Prevents == 2);
    HOST_CHECK(HostTimerSet(&Vcb.CleanVolumeTimer));
    HOST_CHECK(Vcb.LastFatMarkVolumeDirtyCall.QuadPart == 61000001);

    KeCancelTimer(&Vcb.CleanVolumeTimer);
    HostSetSystemTime(72000000);
    Vcb.VcbState = Unchanged | VCB_STATE_FLAG_MOUNTED_DIRTY;
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    HOST_CHECK(Marks == 2 && Prevents == 3);
    HOST_CHECK(FlagOn(Vcb.VcbState, VCB_STATE_FLAG_VOLUME_DIRTY));
    HOST_CHECK(HostTimerSet(&Vcb.CleanVolumeTimer));

    KeCancelTimer(&Vcb.CleanVolumeTimer);
    Vcb.VcbState = Unchanged;
    Context.Flags = IRP_CONTEXT_FLAG_DISABLE_DIRTY;
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    Context.Flags = 0;
    Vcb.AllocationSupport.FatIndexBitSize = 12;
    FatSetDirtyBcb(&Context, &Bcb, &Vcb, FALSE);
    HOST_CHECK(Vcb.VcbState == Unchanged);
    HOST_CHECK(!HostTimerSet(&Vcb.CleanVolumeTimer));
    HOST_CHECK(Pins == 7);
    return HOST_CHECK_DONE();
}
