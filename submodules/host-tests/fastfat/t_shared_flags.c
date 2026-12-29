/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The flag words that FastFAT changes from several contexts change only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/fastfat/fatprocs.h"
#include <hostatomic.h>
#include "drivers/filesystems/fastfat/verfysup.c"
#undef BugCheckFileId
#undef Dbg
#include "drivers/filesystems/fastfat/deviosup.c"
#include <hostrt.h>

FAT_DATA FatData;
static int EjectRequests;

BOOLEAN NTAPI CcIsThereDirtyData(PVPB Vpb)
{
    return FALSE;
}

PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                         ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                         BOOLEAN InternalDeviceIoControl, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    EjectRequests++;
    return NULL;
}

VOID NTAPI IoAcquireVpbSpinLock(PKIRQL Irql)
{
    *Irql = KfRaiseIrql(DISPATCH_LEVEL);
}

VOID NTAPI IoReleaseVpbSpinLock(KIRQL Irql)
{
    KeLowerIrql(Irql);
}

static VOID Check(const char *Change, ULONG Flags, ULONG Expected)
{
    HOST_CHECK_MSG(Flags == Expected, "%s left the flags at 0x%X", Change, (unsigned)Flags);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another context", Change);
}

int main(void)
{
    static VCB Vcb;
    static VPB Mounted, Other;
    static DEVICE_OBJECT Device;
    static IRP_CONTEXT IrpContext;
    const ULONG PendingState = VCB_STATE_FLAG_VOLUME_DIRTY | VCB_STATE_FLAG_LOCKED;
    BOOLEAN Marked;

    Mounted.RealDevice = &Device;
    Device.Vpb = &Mounted;
    Vcb.Vpb = &Mounted;
    Vcb.VcbState = PendingState;

    KeInitializeTimer(&Vcb.CleanVolumeTimer);
    KeInitializeDpc(&Vcb.CleanVolumeDpc, FatCleanVolumeDpc, &Vcb);
    HostPoolFailAfter = 0;
    HostIrql = DISPATCH_LEVEL;
    FatCleanVolumeDpc(&Vcb.CleanVolumeDpc, &Vcb, NULL, NULL);
    HostIrql = PASSIVE_LEVEL;
    HOST_CHECK(HostPoolFailAfter == -1);
    HOST_CHECK(HostQueuedWorkItems() == 0);
    HOST_CHECK(Vcb.VcbState == PendingState);
    HOST_CHECK(HostTimerSet(&Vcb.CleanVolumeTimer));

    HostAtomicWatch((PVOID)&Vcb.VcbState);
    if (HostTimerSet(&Vcb.CleanVolumeTimer))
    {
        HostExpireTimer(&Vcb.CleanVolumeTimer);
        HostRunDpc(&Vcb.CleanVolumeDpc);
    }
    Check("queuing cleanup before the flush completes", Vcb.VcbState, PendingState);
    HOST_CHECK_MSG(HostQueuedWorkItems() == 1, "the clean-volume DPC queued %u work items", (unsigned)HostQueuedWorkItems());

    HostAtomicWatch(&Device.Flags);
    Marked = FatMarkDevForVerifyIfVcbMounted(&Vcb);
    Check("marking a mounted volume's device", Device.Flags, DO_VERIFY_VOLUME);
    HOST_CHECK(Marked);

    Device.Vpb = &Other;
    HostAtomicWatch((PVOID)&Vcb.VcbState);
    Marked = FatMarkDevForVerifyIfVcbMounted(&Vcb);
    Check("marking a volume that left its device", Vcb.VcbState, PendingState | VCB_STATE_VPB_NOT_ON_DEVICE);
    HOST_CHECK(!Marked);

    FatToggleMediaEjectDisable(&IrpContext, &Vcb, TRUE);
    FatToggleMediaEjectDisable(&IrpContext, &Vcb, TRUE);
    Check("preventing the removal twice", Vcb.VcbState,
          PendingState | VCB_STATE_VPB_NOT_ON_DEVICE | VCB_STATE_FLAG_REMOVAL_PREVENTED);
    HOST_CHECK_MSG(EjectRequests == 1, "preventing the removal twice sent %d requests", EjectRequests);
    FatToggleMediaEjectDisable(&IrpContext, &Vcb, FALSE);
    Check("allowing the removal", Vcb.VcbState, PendingState | VCB_STATE_VPB_NOT_ON_DEVICE);
    HOST_CHECK_MSG(EjectRequests == 2, "allowing the removal sent %d requests", EjectRequests - 1);
    return HOST_CHECK_DONE();
}
