/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A detached AHCI channel has no polling timer or DPC left, even when its DPC was about to re-arm it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/pciidex/chipset/ahci_generic.c"
#include "drivers/storage/ide/pciidex/chipset/ahci_io.c"
#include <hostrt.h>
#include <pthread.h>

static ATA_CONTROLLER Controller;
static CHANNEL_DATA_AHCI Channel;
static UCHAR Interrupt[64];
static UCHAR Hba[0x1100], Port[0x80];
static int DpcRunning, DpcHeld;
static __thread BOOLEAN IsDpcThread;
static int Flushes, Disables;

static VOID NTAPI EnableInterrupts(PVOID ChannelContext, BOOLEAN Enable)
{
    Disables += !Enable;
}

/* The DPC stops where it has decided to re-arm and let go of the interrupt lock, until a DPC flush waits for it */
VOID NTAPI KeReleaseInterruptSpinLock(PKINTERRUPT InterruptObject, KIRQL OldIrql)
{
    KeLowerIrql(OldIrql);
    if (!IsDpcThread)
        return;
    __atomic_store_n(&DpcHeld, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&DpcHeld, __ATOMIC_ACQUIRE))
        YieldProcessor();
}

KIRQL NTAPI KeAcquireInterruptSpinLock(PKINTERRUPT InterruptObject)
{
    return KfRaiseIrql(HIGH_LEVEL);
}

static VOID FinishDpc(VOID)
{
    __atomic_store_n(&DpcHeld, 0, __ATOMIC_RELEASE);
    while (__atomic_load_n(&DpcRunning, __ATOMIC_ACQUIRE))
        YieldProcessor();
}

VOID NTAPI KeFlushQueuedDpcs(VOID)
{
    Flushes++;
    FinishDpc();
}

static VOID RunDpc(VOID)
{
    KIRQL OldIrql = KfRaiseIrql(DISPATCH_LEVEL);

    Channel.PollingTimerDpc.DeferredRoutine(&Channel.PollingTimerDpc, &Channel, NULL, NULL);
    KeLowerIrql(OldIrql);
}

static void *DpcThread(void *Context)
{
    IsDpcThread = TRUE;
    RunDpc();
    __atomic_store_n(&DpcRunning, 0, __ATOMIC_RELEASE);
    return NULL;
}

static VOID Reset(ULONG ActiveSlots)
{
    RtlZeroMemory(&Channel, sizeof(Channel));
    Channel.Controller = &Controller;
    Channel.IoBase = Port;
    Channel.EnableInterrupts = EnableInterrupts;
    Channel.ActiveSlotsBitmap = ActiveSlots;
    KeInitializeTimer(&Channel.PollingTimer);
    KeInitializeDpc(&Channel.PollingTimerDpc, AtaAhciPollingTimerDpc, &Channel);
    Flushes = Disables = 0;
}

int main(void)
{
    pthread_t Thread;

    Controller.Flags = CTRL_FLAG_IS_AHCI;
    Controller.InterruptObject = (PKINTERRUPT)Interrupt;
    Controller.IoBase = Hba;

    Reset(0);
    AtaAhciQueuePollingTimer(&Channel);
    HOST_CHECK_MSG(HostTimerSet(&Channel.PollingTimer), "the polling timer was not armed");
    AtaAhciAttachChannel(&Channel, FALSE);
    HOST_CHECK_MSG(Disables == 1, "the detach did not turn the channel's interrupts off");
    HOST_CHECK_MSG(!HostTimerSet(&Channel.PollingTimer) && Flushes, "a detached channel kept its polling timer armed");

    Reset(1);
    DpcRunning = 1;
    pthread_create(&Thread, NULL, DpcThread, NULL);
    while (!__atomic_load_n(&DpcHeld, __ATOMIC_ACQUIRE))
        YieldProcessor();
    AtaAhciAttachChannel(&Channel, FALSE);
    HOST_CHECK_MSG(!__atomic_load_n(&DpcRunning, __ATOMIC_ACQUIRE), "the detach returned while the polling DPC ran");
    FinishDpc();
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(!HostTimerSet(&Channel.PollingTimer), "a polling DPC armed the timer of the channel detached meanwhile");

    KeCancelTimer(&Channel.PollingTimer);
    RunDpc();
    HOST_CHECK_MSG(!HostTimerSet(&Channel.PollingTimer), "a polling DPC after the detach armed the timer again");

    AtaAhciAttachChannel(&Channel, TRUE);
    RunDpc();
    HOST_CHECK_MSG(HostTimerSet(&Channel.PollingTimer), "an attached channel with active slots is not polled");
    return HOST_CHECK_DONE();
}
