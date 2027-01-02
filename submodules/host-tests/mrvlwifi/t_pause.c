/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport pause completes every send, the one in flight and one racing the pause
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "card.h"
#include <hostthreads.h>

static KEVENT InSend, SendGo, PauseBlocked, AtQueueLock, QueueGo;
static ULONG CompletedAtPause;
static CARD_SEND SendA, SendB;

static VOID Set(PKEVENT Event) { KeSetEvent(Event, IO_NO_INCREMENT, FALSE); }
static VOID Wait(PKEVENT Event) { KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL); }

static VOID Reset(VOID)
{
    PKEVENT Events[] = { &InSend, &SendGo, &PauseBlocked, &AtQueueLock, &QueueGo };
    ULONG i;

    CardReset();
    CardInitSend(&SendA);
    CardInitSend(&SendB);
    for (i = 0; i < RTL_NUMBER_OF(Events); i++)
        KeInitializeEvent(Events[i], NotificationEvent, FALSE);
    CompletedAtPause = 0;
}

static VOID NTAPI ServiceThread(PVOID Context) { MrvlIoServiceOnce(&Adapter); }

static VOID Blocked(PVOID Object)
{
    HOST_CHECK(Object == &Adapter.CmdLock);
    Set(&PauseBlocked);
}

static VOID NTAPI PauseThread(PVOID Context)
{
    HostThreadBlocks = Blocked;
    HOST_CHECK(MrvlMiniportPauseEx(&Adapter, NULL) == NDIS_STATUS_SUCCESS);
    CompletedAtPause = Card.SendsCompleted;
}

static VOID SendStops(VOID)
{
    Set(&InSend);
    Wait(&SendGo);
}

/* The service thread has dequeued a send and is writing it to the card when the pause starts: the pause completes
 * only after that send is completed. */
static VOID TestInFlightSend(VOID)
{
    PHOST_THREAD Service, Pause;
    PVOID Either[2];

    Reset();
    Card.OnDataWrite = SendStops;
    MrvlIoQueueSend(&Adapter, &SendA.Nbl, 0);
    Service = HostStartThread(ServiceThread, NULL);
    Wait(&InSend);
    Pause = HostStartThread(PauseThread, NULL);
    Either[0] = &PauseBlocked;
    Either[1] = Pause;
    HOST_CHECK(KeWaitForMultipleObjects(2, Either, WaitAny, Executive, KernelMode, FALSE, NULL, NULL) == STATUS_WAIT_0);
    Set(&SendGo);
    HostJoinThread(Service);
    HostJoinThread(Pause);
    HOST_CHECK(CompletedAtPause == 1);
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(NET_BUFFER_LIST_STATUS(&SendA.Nbl) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&Adapter.TxQueue));
}

static VOID QueueStops(PKSPIN_LOCK SpinLock)
{
    HOST_CHECK(SpinLock == &Adapter.TxLock);
    Set(&AtQueueLock);
    Wait(&QueueGo);
}

static VOID NTAPI QueueThread(PVOID Context)
{
    HostThreadTakesSpinLock = QueueStops;
    MrvlMiniportSendNetBufferLists(&Adapter, &SendB.Nbl, NDIS_DEFAULT_PORT_NUMBER, 0);
}

/* A send call has passed the entry of MrvlIoQueueSend when the pause runs to its end: the send is rejected with
 * NDIS_STATUS_PAUSED instead of staying queued on a paused adapter. */
static VOID TestSendRacingPause(VOID)
{
    PHOST_THREAD Queue;

    Reset();
    Queue = HostStartThread(QueueThread, NULL);
    Wait(&AtQueueLock);
    HOST_CHECK(MrvlMiniportPauseEx(&Adapter, NULL) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Card.SendsCompleted == 0);
    Set(&QueueGo);
    HostJoinThread(Queue);
    HOST_CHECK(Card.SendsCompleted == 1);
    HOST_CHECK(NET_BUFFER_LIST_STATUS(&SendB.Nbl) == NDIS_STATUS_PAUSED);
    HOST_CHECK(IsListEmpty(&Adapter.TxQueue));
}

/* A frame held for reordering keeps the receive side busy: the pause drops it instead of waiting for it forever. */
static VOID TestPauseDropsHeldFrames(VOID)
{
    BOOLEAN Got;

    Reset();
    CardLock();
    MrvlReorderStart(&Adapter.Reorder, 3, 0x123, 32);
    CardUnlock();
    CardOfferSequence(3, 0x124);
    HOST_CHECK(CardDrain(&Got) == STATUS_SUCCESS);
    HOST_CHECK(Adapter.Reorder.Buffered == 1);
    HOST_CHECK(KeReadStateEvent(&Adapter.RxDrained) == 0);
    HOST_CHECK(MrvlMiniportPauseEx(&Adapter, NULL) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.Reorder.Buffered == 0);
    HOST_CHECK(Card.IndicatedCount == 0);
    CardReleaseRx();
}

static ULONG HaltCommands;
static PVOID HaltThread;

static VOID HaltCommand(USHORT Command, USHORT Sequence, const UCHAR *Body, ULONG BodyLength)
{
    HaltCommands++;
    HOST_CHECK(Adapter.Halting == 1);
    HOST_CHECK(Adapter.ServiceThread == HaltThread && !HostThreadEnded(HaltThread));
    HOST_CHECK(Command == MRVL_CMD_802_11_PS_MODE_ENH);
    HOST_CHECK(BodyLength == MRVL_PS_DISABLE_BODY_LENGTH && Body[0] == 0xFE && Body[1] == 0x00);
    CardPushResponse(Command, Sequence, 0, NULL, 0, FALSE);
}

/* Halt turns power saving off while the service thread still runs: the command wakes a sleeping card, so the teardown
 * that follows reaches an awake card. */
static VOID TestHaltLeavesPowerSave(BOOLEAN Asleep)
{
    Reset();
    HOST_CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_SUCCESS);
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_MAX_PSP;
    Adapter.PsState = Asleep ? MRVL_PS_ASLEEP : MRVL_PS_AWAKE;
    Card.Asleep = Card.WakesOnDelay = Asleep;
    Card.OnCommand = HaltCommand;
    HaltCommands = 0;
    HOST_CHECK(MrvlIoStart(&Adapter) == STATUS_SUCCESS);
    HaltThread = Adapter.ServiceThread;
    MrvlMiniportHaltEx(&Adapter, NdisHaltDeviceInstanceDeInitialized);
    CardAdapter = NULL;
    HOST_CHECK(HaltCommands == 1);
    HOST_CHECK(HostThreadEnded(HaltThread));
    HOST_CHECK(Card.WakeWrites == (Asleep ? 1 : 0));
    HOST_CHECK(!Card.Asleep && Card.AsleepAccesses == 0);
    HOST_CHECK(Card.Callback == NULL && !Card.FunctionInterrupt && Card.HostIntMask == 0);
    /* The adapter and its five buffers were there before the count started */
    HOST_CHECK_MSG(HostPoolFrees == HostPoolAllocations + 6, "%u allocations, %u freed", HostPoolAllocations, HostPoolFrees);
}

int main(void)
{
    TestInFlightSend();
    TestSendRacingPause();
    TestPauseDropsHeldFrames();
    TestHaltLeavesPowerSave(FALSE);
    TestHaltLeavesPowerSave(TRUE);
    return HOST_CHECK_DONE();
}
