/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive two EC clients and an independent interpreter during a stalled transfer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define AML_HOST_CONTROLLER_LOCKS
#define AML_HOST_NOTIFICATIONS
#include "aml_host.h"
#include "event.h"
#include "ec.h"
#include <oprghdlr.h>

#define BUS_EC_LIMIT 500
static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
static BOOLEAN FirmwareHeld, Refuse, Contend;
static PEER Reader;
static NTSTATUS ReadPeer(PVOID Parameter);
static PWORK_QUEUE_ITEM Items[4];
static ULONG Count, Runs;

BOOLEAN FASTCALL
ExfAcquireRundownProtection(PEX_RUNDOWN_REF Ref)
{
    HOST_CHECK(Ref->Count == EX_RUNDOWN_ACTIVE);
    return FALSE;
}

VOID NTAPI
ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Type)
{
    HOST_CHECK(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    HOST_CHECK(Count < RTL_NUMBER_OF(Items));
    Items[Count++] = Item;
}

AML_EVENT_STATUS
AmlAcquireGlobalLock(AML_EVENTS *Events, unsigned Timeout, uint32_t *Sequence)
{
    HOST_CHECK(LbpAmlOwned() && !FirmwareHeld);
    if (Contend)
    {
        ULONG Depth = LbpSuspendAml();
        Contend = FALSE;
        StartPeer(&Reader, ReadPeer, NULL);
        HOST_CHECK(!Reader.Done && Blocked == 1);
        LbpResumeAml(Depth);
        return AmlEventTimeout;
    }
    if (Refuse)
        return AmlEventTimeout;
    FirmwareHeld = TRUE;
    *Sequence = 21;
    return AmlEventSuccess;
}

AML_EVENT_STATUS
AmlReleaseGlobalLock(AML_EVENTS *Events, uint32_t Sequence)
{
    HOST_CHECK(FirmwareHeld && Sequence == 21 && LbpAmlOwned());
    FirmwareHeld = FALSE;
    return AmlEventSuccess;
}

#include "event_locks.h"

static int
Access(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Data)
{
    HOST_CHECK(FirmwareHeld && LbpLockHeld && Node->Space == 3 && !Offset);
    return LbpAccessController(Node, 7, Width, Write, Data);
}

static int
ReadLocked(void)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Value;
    int Success;

    LbpOpenContext(&Context, &Heap);
    Context.Access = Access;
    Success = AmlEvaluate(&Context, Firmware("\\_SB.ECRG.FLAG"), NULL, 0, &Value);
    if (Success)
        HOST_CHECK(Value.Kind == AmlInteger && Value.Number == 0x55);
    LbpFreeHeap(&Heap);
    HOST_CHECK(!FirmwareHeld && !LbpLockHeld && LbpAmlOwned());
    return Success;
}

static NTSTATUS
ReadPeer(PVOID Parameter)
{
    int Success;

    LbpAcquireAml();
    Success = ReadLocked();
    LbpReleaseAml();
    return Success ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static AML_NODE Region;
static ULONG Stage, Transfers, Calls;
static BOOLEAN Fail;

static NTSTATUS
RunPeer(PVOID Parameter)
{
    uint64_t Data = 0;
    AML_VALUE Value;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(AmlEvaluate(&Context, Firmware("\\_SB.ECSH.TEMP"), NULL, 0, &Value));
    HOST_CHECK(Value.Kind == AmlInteger && Value.Number == 0x0B74);
    LbpFreeHeap(&Heap);
    HOST_CHECK(LbpAccessController(&Region, 7, 1, 0, &Data) && Data == 0x55);
    LbpReleaseAml();
    return STATUS_SUCCESS;
}

static int
ReadEc(void *Context, int Command, uint8_t *Value)
{
    HOST_CHECK(!LbpAmlOwned());
    if (Command)
        *Value = Stage == 2 ? 1 : !Calls ? 2 : 0;
    else
    {
        HOST_CHECK(Stage == 2);
        *Value = 0x55;
        Stage = 0;
        ++Transfers;
    }
    return 1;
}

static int
WriteEc(void *Context, int Command, uint8_t Value)
{
    HOST_CHECK(!LbpAmlOwned());
    HOST_CHECK((!Stage && Command && Value == 0x80) || (Stage == 1 && !Command && Value == 7));
    ++Stage;
    return 1;
}

static int
PauseEc(void *Context, unsigned Attempt)
{
    HOST_CHECK(!LbpAmlOwned() && !Attempt);
    ++Calls;
    if (Fail)
        return 0;
    StartPeer(&Reader, RunPeer, NULL);
    HOST_CHECK(!Reader.Done && Blocked == 1 && !Transfers && !Stage);
    HOST_CHECK(LbpSerialCalls == 2);
    return 1;
}

static VOID
Run(PVOID Parameter)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && LbpNotificationsPending());
    HOST_CHECK((ULONG_PTR)Parameter == Runs);
    ++Runs;
}

static VOID
TestWork(VOID)
{
    BUS_WORK Work[3] = {0};
    uintptr_t Saved;
    KIRQL Irql;

    Saved = LbpLockEvents();
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL);
    LbpUnlockEvents(Saved);
    LbpEventInterrupt.Type = CmResourceTypeInterrupt;
    LbpEventInterrupt.u.Interrupt.Level = 7;
    Saved = LbpLockEvents();
    HOST_CHECK(KeGetCurrentIrql() == 7);
    LbpUnlockEvents(Saved);
    KeInitializeEvent(&LbpEventIdle, NotificationEvent, TRUE);
    ExInitializeWorkItem(&LbpNotifyItem, LbpNotifyWorker, NULL);
    ExInitializeWorkItem(&Work[2].Item, LbpEventWorker, &Work[2]);
    LbpQueueWork(&Work[0], 1, Run, NULL);
    LbpQueueWork(&Work[1], 1, Run, (PVOID)1);
    HOST_CHECK(Count == 1 && LbpNotificationsPending());
    KeRaiseIrql(7, &Irql);
    LbpQueueWork(&Work[2], 0, Run, (PVOID)2);
    HOST_CHECK(KeGetCurrentIrql() == 7);
    KeLowerIrql(Irql);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    LbpEventDeferred(NULL, NULL, NULL, NULL);
    KeLowerIrql(Irql);
    HOST_CHECK(Count == 2 && LbpPendingWork == 3 && !Runs);
    for (ULONG I = 0; I < Count; ++I)
        Items[I]->WorkerRoutine(Items[I]->Parameter);
    HOST_CHECK(!LbpNotifyActive && !LbpNotificationsPending() && Runs == 3);
    HOST_CHECK(IsListEmpty(&LbpWorkQueue) && IsListEmpty(&LbpNotifyQueue));
}

int
main(void)
{
    static const EC_HOST Protocol = {ReadEc, WriteEc, PauseEc};
    BUS_CONTROLLER Controller = {.Protocol = {&Protocol, NULL}};
    uint64_t Data = 0;
    uint32_t Sequence = 0;
    ULONG Depth;
    uint8_t Query;

    LoadFirmware(TEST_AML);
    TestWork();
    KeInitializeMutex(&Controller.Transfer, 0);
    LbpControllers = &Controller;
    LbpEventBus = &Bus;
    LbpEvents = (PVOID)&Bus;
    ExInitializeRundownProtection(&LbpEventRundown);
    LbpAcquireAml();
    HOST_CHECK(LbpAccessController(&Region, 7, 1, 0, &Data) && Data == 0x55);
    HOST_CHECK(LbpAmlOwned() && Data == 0x55);
    LbpReleaseAml();
    HOST_CHECK(JoinPeer(&Reader) == STATUS_SUCCESS && Transfers == 2 && Calls == 1);
    LbpAcquireAml();
    HOST_CHECK(!LbpSerialCalls && !LbpEventRundown.Count);
    Controller.Locked = TRUE;
    Refuse = TRUE;
    HOST_CHECK(!LbpLockController(&Controller, TRUE, &Sequence));
    HOST_CHECK(!FirmwareHeld && !LbpEventRundown.Count && LbpAmlOwned());
    Refuse = FALSE;
    Depth = LbpLockController(&Controller, TRUE, &Sequence);
    HOST_CHECK(Depth && FirmwareHeld && !LbpAmlOwned());
    HOST_CHECK(EcQuery(&Controller.Protocol, &Query) && !Query);
    LbpUnlockController(&Controller, Depth, TRUE, Sequence);
    HOST_CHECK(!FirmwareHeld && !LbpEventRundown.Count && LbpAmlOwned());
    HOST_CHECK(ReadLocked() && Transfers == 3);
    Calls = 0;
    Fail = TRUE;
    HOST_CHECK(!ReadLocked());
    HOST_CHECK(!FirmwareHeld && !LbpSerialCalls && !LbpEventRundown.Count && LbpAmlOwned());
    Refuse = TRUE;
    HOST_CHECK(!ReadLocked() && Calls == 1);
    Refuse = FALSE;
    Firmware("\\_SB.ECRG.FLAG")->Flags |= 0x10;
    Contend = TRUE;
    HOST_CHECK(!ReadLocked());
    LbpReleaseAml();
    HOST_CHECK(JoinPeer(&Reader) == STATUS_SUCCESS && Transfers == 4);
    LbpAcquireAml();
    HOST_CHECK(!LbpSerialCalls && !LbpEventRundown.Count && IsListEmpty(&LbpWaiters));
    Bus.AmlStopping = TRUE;
    HOST_CHECK(!ReadLocked() && Calls == 1);
    Bus.AmlStopping = FALSE;
    ExWaitForRundownProtectionRelease(&LbpEventRundown);
    HOST_CHECK(!ReadLocked() && Calls == 1);
    HOST_CHECK(!LbpSerialCalls && LbpEventRundown.Count == EX_RUNDOWN_ACTIVE && LbpAmlOwned());
    LbpReleaseAml();
    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}
