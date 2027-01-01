/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PATA polling DPC stops once the channel has no polled command left, an aborted one included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/pciidex/chipset/pata_io.c"
#include "drivers/storage/ide/pciidex/channels.h"
#include <hostrt.h>

static CHANNEL_DATA_PATA Channel;
static UCHAR Interrupt[64];
static UCHAR Status;
static int Requeues, StatusReads;

BOOLEAN NTAPI KeInsertQueueDpc(PRKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    HOST_CHECK_MSG(Dpc == &Channel.PollingTimerDpc, "an unexpected DPC %p was queued", Dpc);
    Requeues++;
    return TRUE;
}

KIRQL NTAPI KeAcquireInterruptSpinLock(PKINTERRUPT InterruptObject)
{
    return KfRaiseIrql(HIGH_LEVEL);
}

VOID NTAPI KeReleaseInterruptSpinLock(PKINTERRUPT InterruptObject, KIRQL OldIrql)
{
    KeLowerIrql(OldIrql);
}

static UCHAR NTAPI ReadStatus(PCHANNEL_DATA_PATA ChanData)
{
    StatusReads++;
    return Status;
}

static VOID RunDpc(VOID)
{
    KIRQL OldIrql = KfRaiseIrql(DISPATCH_LEVEL);

    Requeues = StatusReads = 0;
    Channel.PollingTimerDpc.DeferredRoutine(&Channel.PollingTimerDpc, &Channel, NULL, NULL);
    KeLowerIrql(OldIrql);
}

static VOID StartPolledCommand(VOID)
{
    Channel.ActiveSlotsBitmap = 1UL << PATA_CHANNEL_SLOT;
    Channel.CommandFlags = CMD_FLAG_DATA_IN | CMD_FLAG_ATA_PIO_TRANSFER;
    Channel.IsPollingActive = TRUE;
    Status = IDE_STATUS_BUSY;
}

int main(void)
{
    KIRQL OldIrql;

    Channel.InterruptObject = (PKINTERRUPT)Interrupt;
    Channel.ReadStatus = ReadStatus;
    KeInitializeDpc(&Channel.PollingTimerDpc, PataPollingTimerDpc, &Channel);

    StartPolledCommand();
    RunDpc();
    HOST_CHECK_MSG(StatusReads > 0, "the polling DPC did not read the status of the polled command");
    HOST_CHECK_MSG(Requeues == 1, "a busy polled command was queued for polling %d times, expected once", Requeues);

    OldIrql = KfRaiseIrql(HIGH_LEVEL);
    AtaChannelAbort(&Channel, FALSE);
    KeLowerIrql(OldIrql);
    HOST_CHECK_MSG(Channel.ActiveSlotsBitmap == 0, "the abort left the slots 0x%lx active", Channel.ActiveSlotsBitmap);
    RunDpc();
    HOST_CHECK_MSG(Requeues == 0, "the polling DPC queued itself %d times after the command was aborted", Requeues);
    HOST_CHECK_MSG(StatusReads == 0, "the polling DPC polled a channel with no active command");

    StartPolledCommand();
    Channel.CommandFlags |= CMD_FLAG_AWAIT_INTERRUPT;
    RunDpc();
    HOST_CHECK_MSG(Requeues == 0, "the polling DPC queued itself %d times for an interrupt-driven command", Requeues);
    HOST_CHECK_MSG(StatusReads == 0, "the polling DPC polled an interrupt-driven command");

    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "the test left the IRQL at %u", KeGetCurrentIrql());
    return HOST_CHECK_DONE();
}
