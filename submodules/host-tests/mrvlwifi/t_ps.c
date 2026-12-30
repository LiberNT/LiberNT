/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport power save: PS_MODE_ENH bodies, sleep confirm, host wake, no card access while asleep
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>

#include "t_pre.h"

#define NTAPI
#define _Out_opt_
#define _Out_writes_bytes_to_opt_(x, y)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_IO_TIMEOUT ((NTSTATUS)0xC00000B5)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define NDIS_STATUS_SUCCESS ((NDIS_STATUS)0)
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define NDIS_STATUS_INVALID_DATA ((NDIS_STATUS)0xC0010015L)
#define NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL 1
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
/* windot11.h */
#define DOT11_POWER_SAVING_NO_POWER_SAVING 0
#define DOT11_POWER_SAVING_FAST_PSP 8
#define DOT11_POWER_SAVING_MAX_PSP 16
#define DOT11_POWER_SAVING_MAXIMUM_LEVEL 24
typedef int NDIS_STATUS;
typedef long long LONG64;
typedef unsigned char KIRQL;
typedef const char *PCSTR;
typedef void *NDIS_HANDLE;
enum { Executive, KernelMode };

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY H) { H->Flink = H->Blink = H; }
static int IsListEmpty(PLIST_ENTRY H) { return H->Flink == H; }
static void InsertTailList(PLIST_ENTRY H, PLIST_ENTRY E) { E->Blink = H->Blink; E->Flink = H; H->Blink->Flink = E; H->Blink = E; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY H) { PLIST_ENTRY E = H->Flink; H->Flink = E->Flink; E->Flink->Blink = H; return E; }

typedef struct _NET_BUFFER { struct _NET_BUFFER *Next; } NET_BUFFER, *PNET_BUFFER;
typedef struct _NET_BUFFER_LIST
{
    struct _NET_BUFFER_LIST *Next;
    PNET_BUFFER FirstNb;
    PVOID MiniportReserved[2];
    NDIS_STATUS Status;
} NET_BUFFER_LIST, *PNET_BUFFER_LIST;
#define NET_BUFFER_LIST_NEXT_NBL(n) ((n)->Next)
#define NET_BUFFER_LIST_FIRST_NB(n) ((n)->FirstNb)
#define NET_BUFFER_LIST_STATUS(n) ((n)->Status)
#define NET_BUFFER_NEXT_NB(b) ((b)->Next)
#define MRVL_NBL_LINK(_Nbl) ((PLIST_ENTRY)&(_Nbl)->MiniportReserved[0])

typedef struct { int Held; } KSPIN_LOCK, KMUTEX;
typedef struct { int Signaled; } KEVENT;

#include "fwdl.h"
#include "cmd.h"
#include "port.h"
#include "ps.h"
#include "mrvlwifi_ps_defs.h"

typedef struct _MRVL_SDIO { BOOLEAN InterruptRegistered; } MRVL_SDIO, *PMRVL_SDIO;

typedef struct _MRVL_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    MRVL_SDIO Sdio;
    ULONG IoPort;
    KMUTEX CmdLock;
    USHORT CmdSequence;
    PUCHAR CmdBuffer;
    PUCHAR RespBuffer;
    KSPIN_LOCK TxLock;
    LIST_ENTRY TxQueue;
    KEVENT ServiceWake;
    volatile LONG CardInterruptPending;
    LONG Halting;
    NTSTATUS LastIoStatus;
    LONG64 TxOkCount;
    LONG64 TxErrCount;
    struct { ULONG Buffered; } Reorder;
    volatile LONG ReorderPending;
    volatile LONG PsState;
    ULONGLONG PsWakeStart;
    ULONG PowerSavingLevel;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

#define MRVL_CMD_LOCK_HELD(_Adapter) ((_Adapter)->CmdLock.Held == 1)

/* Every card and bus operation appends one letter, so each test checks the order the driver used:
 * d drain, a acknowledge, C sleep confirm, W HOST_POWER_UP write, X other command, s send, i indicate, e events. */
static char Trace[64];
static ULONG TraceLength;
static void Note(char C) { if (TraceLength + 1 < sizeof(Trace)) { Trace[TraceLength++] = C; Trace[TraceLength] = 0; } }
static void ClearTrace(void) { Trace[0] = 0; TraceLength = 0; }

static MRVL_ADAPTER Adapter;
static UCHAR CmdBuffer[MRVL_CMD_WIRE_MAX];
static UCHAR RespBuffer[MRVL_FW_SCRATCH_SIZE];
static KIRQL CurrentIrql = PASSIVE_LEVEL;
static ULONGLONG Now;

static KIRQL KeGetCurrentIrql(void) { return CurrentIrql; }
static ULONGLONG KeQueryInterruptTime(void) { return Now; }
static void KeAcquireSpinLock(KSPIN_LOCK *L, KIRQL *Old) { CHECK(L->Held == 0); L->Held = 1; *Old = PASSIVE_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *L, KIRQL Old) { (void)Old; CHECK(L->Held == 1); L->Held = 0; }
static NTSTATUS KeWaitForSingleObject(KMUTEX *M, int R, int Mode, BOOLEAN A, PVOID T)
{
    (void)R; (void)Mode; (void)A; (void)T;
    CHECK(M->Held == 0);
    M->Held = 1;
    return STATUS_SUCCESS;
}
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait) { (void)Wait; CHECK(M->Held == 1); M->Held = 0; return 0; }
static LONG KeSetEvent(KEVENT *E, int Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; E->Signaled = 1; return 0; }
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement64(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

/* Fake card: the packets it holds for the host, in order, one per drain like the control port. It sleeps once the host has read the response to an accepted
 * sleep confirm, and wakes on the HOST_POWER_UP write (at the next poll delay when WakesOnDelay, else when the test
 * calls CardWake), raising its interrupt with a PS_AWAKE event. Any read or command write while it sleeps counts in
 * AsleepAccesses: the driver must never touch the card's registers then. */
typedef struct { UCHAR Type; USHORT Id; USHORT Result; USHORT Seq; BOOLEAN Sleeps; } CARD_PACKET;
static CARD_PACKET Queue[8];
static ULONG QueueCount;
static BOOLEAN CardAsleep, WakesOnDelay, WakeRequested, AnswerConfirm, SleepBeforeResponse;
static USHORT ConfirmResult, CommandResult;
static NTSTATUS WakeWriteStatus;
static ULONG Acks, Drains, Delays, WakeWrites, Sends, Completions, AsleepAccesses, Responses, Confirms, Commands, OtherEvents;
static NDIS_STATUS LastCompleteStatus;
static UCHAR Confirm[16];
static ULONG ConfirmWire;
static USHORT LastCmd;
static UCHAR LastBody[64];
static ULONG LastBodyLength;

static void Push(UCHAR Type, USHORT Id, USHORT Result, USHORT Seq, BOOLEAN Sleeps)
{
    CHECK(QueueCount < 8);
    Queue[QueueCount].Type = Type;
    Queue[QueueCount].Id = Id;
    Queue[QueueCount].Result = Result;
    Queue[QueueCount].Seq = Seq;
    Queue[QueueCount].Sleeps = Sleeps;
    QueueCount++;
}

static VOID MrvlIoCardInterrupt(PVOID Context, ULONG InterruptType);
static void Fire(void) { CurrentIrql = DISPATCH_LEVEL; MrvlIoCardInterrupt(&Adapter, 0); CurrentIrql = PASSIVE_LEVEL; }
static void CardEvent(USHORT Id) { Push(MRVL_SDIO_TYPE_EVENT, Id, 0, 0, FALSE); Fire(); }
static void CardWake(void) { CardAsleep = FALSE; CardEvent(MRVL_EVENT_PS_AWAKE); }

static VOID MrvlPsHandleEvent(PMRVL_ADAPTER Adapter, ULONG EventId);
static VOID MrvlIoHandleEvent(PMRVL_ADAPTER A, const UCHAR *Packet, ULONG Length)
{
    ULONG Id = Packet[4] | (Packet[5] << 8);

    (void)Length;
    CHECK(A->CmdLock.Held == 1);
    if (Id == MRVL_EVENT_PS_SLEEP || Id == MRVL_EVENT_PS_AWAKE)
        MrvlPsHandleEvent(A, Id);
    else
        OtherEvents++;
}

static VOID MrvlIoHandleControl(PMRVL_ADAPTER Adapter, ULONG Length, PBOOLEAN GotResponse);
static NTSTATUS MrvlIoDrain(PMRVL_ADAPTER A, PBOOLEAN Got)
{
    ULONG i;

    CHECK(A->CmdLock.Held == 1);
    *Got = FALSE;
    Drains++;
    Note('d');
    if (CardAsleep)
    {
        AsleepAccesses++;
        return STATUS_IO_DEVICE_ERROR;
    }
    if (QueueCount != 0)
    {
        CARD_PACKET P = Queue[0];
        ULONG Size = P.Type == MRVL_SDIO_TYPE_CMD ? MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN : MRVL_SDIO_HDR_LEN + 4;
        BOOLEAN Before = *Got;

        memset(A->RespBuffer, 0, MRVL_FW_SCRATCH_SIZE);
        A->RespBuffer[0] = (UCHAR)Size;
        A->RespBuffer[2] = P.Type;
        A->RespBuffer[4] = (UCHAR)P.Id;
        A->RespBuffer[5] = (UCHAR)(P.Id >> 8);
        if (P.Type == MRVL_SDIO_TYPE_CMD)
        {
            A->RespBuffer[6] = (UCHAR)(Size - MRVL_SDIO_HDR_LEN);
            A->RespBuffer[8] = (UCHAR)P.Seq;
            A->RespBuffer[10] = (UCHAR)P.Result;
            A->RespBuffer[11] = (UCHAR)(P.Result >> 8);
        }
        MrvlIoHandleControl(A, MRVL_SDIO_BLOCK_SIZE, Got);
        if (*Got && !Before)
            Responses++;
        if (P.Sleeps && P.Result == 0)
            CardAsleep = TRUE;
        QueueCount--;
        for (i = 0; i < QueueCount; i++)
            Queue[i] = Queue[i + 1];
    }
    return STATUS_SUCCESS;
}

static NTSTATUS StubWritePort(PVOID Context, ULONG Port, const UCHAR *Buffer, ULONG Length)
{
    USHORT Cmd = Le16(Buffer + 4);

    (void)Context;
    CHECK(Adapter.CmdLock.Held == 1);
    CHECK(Port == Adapter.IoPort + MRVL_CTRL_PORT);
    CHECK(Buffer == Adapter.CmdBuffer);
    if (CardAsleep)
    {
        AsleepAccesses++;
        return STATUS_IO_DEVICE_ERROR;
    }
    if (Cmd == MRVL_CMD_802_11_PS_MODE_ENH && Le16(Buffer + 12) == MRVL_PS_ACTION_SLEEP_CONFIRM)
    {
        Note('C');
        Confirms++;
        memcpy(Confirm, Buffer, sizeof(Confirm));
        ConfirmWire = Length;
        if (AnswerConfirm)
        {
            Push(MRVL_SDIO_TYPE_CMD, MRVL_CMD_802_11_PS_MODE_ENH | MRVL_CMD_RET_BIT, ConfirmResult, Le16(Buffer + 8), TRUE);
            Fire();
        }
        return STATUS_SUCCESS;
    }
    Note('X');
    Commands++;
    LastCmd = Cmd;
    LastBodyLength = Le16(Buffer) - MRVL_SDIO_HDR_LEN - MRVL_HOSTCMD_HDR_LEN;
    CHECK(LastBodyLength <= sizeof(LastBody));
    memcpy(LastBody, Buffer + MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN, LastBodyLength);
    if (SleepBeforeResponse)
        Push(MRVL_SDIO_TYPE_EVENT, MRVL_EVENT_PS_SLEEP, 0, 0, FALSE);
    Push(MRVL_SDIO_TYPE_CMD, Cmd | MRVL_CMD_RET_BIT, CommandResult, Le16(Buffer + 8), FALSE);
    return STATUS_SUCCESS;
}
static NTSTATUS StubWriteReg(PVOID Context, ULONG Register, UCHAR Value)
{
    (void)Context;
    CHECK(Adapter.CmdLock.Held == 1);
    CHECK(Register == MRVL_REG_CONFIGURATION);
    CHECK(Value == MRVL_CONFIGURATION_HOST_POWER_UP);
    Note('W');
    WakeWrites++;
    if (!NT_SUCCESS(WakeWriteStatus))
        return WakeWriteStatus;
    if (CardAsleep && WakesOnDelay)
        WakeRequested = TRUE;
    return STATUS_SUCCESS;
}
static VOID StubDelay(PVOID Context, ULONG Microseconds)
{
    (void)Context;
    CHECK(Microseconds == MRVL_CMD_POLL_DELAY_US);
    Delays++;
    if (WakeRequested)
    {
        WakeRequested = FALSE;
        CardWake();
    }
}
static const MRVL_SDIO_OPS MrvlSdioOps = { NULL, StubWriteReg, StubWritePort, StubDelay };

static VOID MrvlSdioAcknowledgeInterrupt(PMRVL_SDIO Sdio)
{
    CHECK(Sdio->InterruptRegistered);
    Note('a');
    Acks++;
}
static void NdisMSendNetBufferListsComplete(NDIS_HANDLE H, PNET_BUFFER_LIST Nbl, ULONG Flags)
{
    (void)H; (void)Flags;
    Completions++;
    LastCompleteStatus = NET_BUFFER_LIST_STATUS(Nbl);
}
static NDIS_STATUS MrvlIoSendOne(PMRVL_ADAPTER A, PNET_BUFFER Nb)
{
    (void)Nb;
    CHECK(!CardAsleep);
    CHECK(A->PsState == MRVL_PS_AWAKE);
    Note('s');
    Sends++;
    return NDIS_STATUS_SUCCESS;
}
static VOID MrvlIoWake(PMRVL_ADAPTER A) { KeSetEvent(&A->ServiceWake, IO_NO_INCREMENT, FALSE); }
static VOID MrvlReorderExpire(PVOID R, ULONGLONG T) { (void)R; (void)T; CHECK(0); }
static VOID MrvlIoReorderUpdated(PMRVL_ADAPTER A) { (void)A; CHECK(0); }
static VOID MrvlIoIndicateRx(PMRVL_ADAPTER A) { CHECK(A->CmdLock.Held == 0); Note('i'); }
static VOID MrvlIoProcessEvents(PMRVL_ADAPTER A) { CHECK(A->CmdLock.Held == 0); Note('e'); }

static NTSTATUS MrvlCmdExchange(PMRVL_ADAPTER Adapter, USHORT CmdId, const UCHAR *Body, ULONG BodyLength,
                                PUCHAR Response, ULONG ResponseCapacity, PULONG ResponseLength);

#include "mrvlwifi_ps_cmd.h"
#include "mrvlwifi_ps_code.h"
#include "mrvlwifi_ps_io.h"
#include "mrvlwifi_ps_chip.h"

static NET_BUFFER Nb;
static NET_BUFFER_LIST Nbls[4];
static ULONG NblsUsed;

static void Reset(LONG State)
{
    memset(&Adapter, 0, sizeof(Adapter));
    Adapter.CmdBuffer = CmdBuffer;
    Adapter.RespBuffer = RespBuffer;
    Adapter.IoPort = 0x10000;
    Adapter.Sdio.InterruptRegistered = TRUE;
    Adapter.PsState = State;
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_MAX_PSP;
    InitializeListHead(&Adapter.TxQueue);
    ClearTrace();
    QueueCount = 0;
    CardAsleep = State == MRVL_PS_ASLEEP || State == MRVL_PS_WAKING;
    WakesOnDelay = WakeRequested = SleepBeforeResponse = FALSE;
    AnswerConfirm = TRUE;
    ConfirmResult = CommandResult = 0;
    WakeWriteStatus = STATUS_SUCCESS;
    Acks = Drains = Delays = WakeWrites = Sends = Completions = AsleepAccesses = Responses = Confirms = Commands = OtherEvents = 0;
    LastCompleteStatus = NDIS_STATUS_SUCCESS;
    memset(Confirm, 0, sizeof(Confirm));
    LastCmd = 0;
    LastBodyLength = 0;
    NblsUsed = 0;
    Now = 1000000;
}

static void QueueSend(void)
{
    PNET_BUFFER_LIST Nbl = &Nbls[NblsUsed++];

    memset(Nbl, 0, sizeof(*Nbl));
    Nbl->FirstNb = &Nb;
    InsertTailList(&Adapter.TxQueue, MRVL_NBL_LINK(Nbl));
}

static void Service(const char *Expected)
{
    ClearTrace();
    MrvlIoServiceOnce(&Adapter);
    if (strcmp(Trace, Expected) != 0)
        printf("trace '%s', expected '%s'\n", Trace, Expected);
    CHECK(strcmp(Trace, Expected) == 0);
    CHECK(Adapter.CmdLock.Held == 0);
}

/* PS_MODE_ENH bodies (mwifiex fw.h, cmdevt.c, init.c): enable is EN_AUTO_PS with the station PS bitmap and the
 * PS_PARAM TLV (null packet interval, multiple DTIMs, beacon miss timeout, listen interval, ad hoc wake period, mode,
 * delay to PS) at mwifiex's defaults; disable is DIS_AUTO_PS with the same bitmap and no TLV. */
static void TestBuild(void)
{
    static const UCHAR Enable[MRVL_PS_ENABLE_BODY_LENGTH] = {
        0xFF, 0x00, 0x10, 0x00, 0x72, 0x01, 0x0E, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0xE8, 0x03 };
    static const UCHAR Disable[MRVL_PS_DISABLE_BODY_LENGTH] = { 0xFE, 0x00, 0x10, 0x00 };
    static const ULONG Valid[] = { 0, 8, 16, 24 };
    static const ULONG Invalid[] = { 1, 7, 9, 15, 17, 23, 25, 32, 0x80000000U, 0xFFFFFFFFU };
    UCHAR Body[MRVL_PS_ENABLE_BODY_LENGTH + 4];
    ULONG i;

    memset(Body, 0xEE, sizeof(Body));
    CHECK(MrvlPsBuildMode(TRUE, Body) == MRVL_PS_ENABLE_BODY_LENGTH);
    CHECK(memcmp(Body, Enable, sizeof(Enable)) == 0);
    CHECK(Body[MRVL_PS_ENABLE_BODY_LENGTH] == 0xEE);

    memset(Body, 0xEE, sizeof(Body));
    CHECK(MrvlPsBuildMode(FALSE, Body) == MRVL_PS_DISABLE_BODY_LENGTH);
    CHECK(memcmp(Body, Disable, sizeof(Disable)) == 0);
    CHECK(Body[MRVL_PS_DISABLE_BODY_LENGTH] == 0xEE);

    for (i = 0; i < sizeof(Valid) / sizeof(Valid[0]); i++)
        CHECK(MrvlPsValidLevel(Valid[i]));
    for (i = 0; i < sizeof(Invalid) / sizeof(Invalid[0]); i++)
        CHECK(!MrvlPsValidLevel(Invalid[i]));
}

/* PS_SLEEP: the driver answers with the 12-byte sleep confirm (PS_MODE_ENH, action SLEEP_CONFIRM, response needed) on
 * the control port. The response to it is not a command response; result 0 puts the card to sleep, after which a
 * service pass with no card interrupt reads nothing. */
static void TestSleep(void)
{
    Reset(MRVL_PS_AWAKE);
    CardEvent(MRVL_EVENT_PS_SLEEP);
    Service("daCie");
    CHECK(Adapter.PsState == MRVL_PS_SLEEP_CONFIRM);
    CHECK(Confirms == 1);
    CHECK(Le16(Confirm) == MRVL_SDIO_HDR_LEN + MRVL_HOSTCMD_HDR_LEN + MRVL_PS_SLEEP_CONFIRM_BODY_LENGTH);
    CHECK(Le16(Confirm + 2) == MRVL_SDIO_TYPE_CMD);
    CHECK(Le16(Confirm + 4) == MRVL_CMD_802_11_PS_MODE_ENH);
    CHECK(Le16(Confirm + 6) == MRVL_HOSTCMD_HDR_LEN + MRVL_PS_SLEEP_CONFIRM_BODY_LENGTH);
    CHECK(Le16(Confirm + 8) == 1);
    CHECK(Le16(Confirm + 10) == 0);
    CHECK(Le16(Confirm + 12) == MRVL_PS_ACTION_SLEEP_CONFIRM);
    CHECK(Le16(Confirm + 14) == MRVL_PS_RESP_NEEDED);
    CHECK(ConfirmWire % MRVL_SDIO_BLOCK_SIZE == 0);
    CHECK(Adapter.CmdSequence == 1);

    Service("daie");
    CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    CHECK(CardAsleep);
    CHECK(Responses == 0);
    CHECK(Acks == 2);

    Service("ie");
    CHECK(AsleepAccesses == 0);
    CHECK(WakeWrites == 0);
    CHECK(Adapter.PsState == MRVL_PS_ASLEEP);

    /* The firmware refuses the confirm: the card stays awake and is read again. */
    Reset(MRVL_PS_AWAKE);
    ConfirmResult = 1;
    CardEvent(MRVL_EVENT_PS_SLEEP);
    Service("daCie");
    Service("daie");
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    CHECK(!CardAsleep);
    Service("die");
    CHECK(Responses == 0);
    CHECK(AsleepAccesses == 0);

    /* Until the card answers the confirm it may already sleep: no read and no second confirm without its interrupt. */
    Reset(MRVL_PS_PRE_SLEEP);
    AnswerConfirm = FALSE;
    Service("dCie");
    CHECK(Adapter.PsState == MRVL_PS_SLEEP_CONFIRM);
    Service("ie");
    CHECK(Confirms == 1);

    /* PS_AWAKE cancels a pre-sleep, as in mwifiex: no confirm follows. */
    Reset(MRVL_PS_PRE_SLEEP);
    CardEvent(MRVL_EVENT_PS_AWAKE);
    Service("daie");
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    CHECK(Confirms == 0);
}

/* A send while the card sleeps writes HOST_POWER_UP once and waits for the card's interrupt, with no read in between;
 * that interrupt means the card is awake, and the send goes out in the same pass. */
static void TestSendWakes(void)
{
    Reset(MRVL_PS_ASLEEP);
    QueueSend();
    Service("Wie");
    CHECK(Adapter.PsState == MRVL_PS_WAKING);
    CHECK(Adapter.PsWakeStart == Now);
    CHECK(Completions == 0);

    QueueSend();
    Service("ie");
    CHECK(WakeWrites == 1);
    CHECK(Completions == 0);

    CardWake();
    Service("dassie");
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    CHECK(Completions == 2);
    CHECK(LastCompleteStatus == NDIS_STATUS_SUCCESS);
    CHECK(AsleepAccesses == 0);

    /* With nothing to send, a sleeping card is left alone. */
    Reset(MRVL_PS_ASLEEP);
    Service("ie");
    CHECK(WakeWrites == 0);

    /* The wake write fails: the sends fail, the card is still asleep and the next send tries again. */
    Reset(MRVL_PS_ASLEEP);
    WakeWriteStatus = STATUS_IO_DEVICE_ERROR;
    QueueSend();
    Service("Wie");
    CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    CHECK(Completions == 1);
    CHECK(LastCompleteStatus == NDIS_STATUS_FAILURE);
    WakeWriteStatus = STATUS_SUCCESS;
    QueueSend();
    Service("Wie");
    CHECK(Adapter.PsState == MRVL_PS_WAKING);
    CHECK(AsleepAccesses == 0);
}

/* A card that does not wake within mwifiex's 3 s: the waiting sends fail and the next send writes HOST_POWER_UP again.
 * The service thread polls while a wake is pending, so the deadline is seen without a card interrupt. */
static void TestWakeTimeout(void)
{
    Reset(MRVL_PS_ASLEEP);
    CHECK(!MrvlIoNeedsPoll(&Adapter));
    QueueSend();
    Service("Wie");
    CHECK(MrvlIoNeedsPoll(&Adapter));
    Now += MRVL_PS_WAKE_TIMEOUT_100NS - 1;
    Service("ie");
    CHECK(Completions == 0);
    Now += 1;
    Service("ie");
    CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    CHECK(Completions == 1);
    CHECK(LastCompleteStatus == NDIS_STATUS_FAILURE);
    CHECK(!MrvlIoNeedsPoll(&Adapter));

    QueueSend();
    Service("Wie");
    CHECK(WakeWrites == 2);
    CHECK(Adapter.PsState == MRVL_PS_WAKING);
    CHECK(AsleepAccesses == 0);

    Reset(MRVL_PS_AWAKE);
    CHECK(!MrvlIoNeedsPoll(&Adapter));
    Adapter.ReorderPending = 1;
    CHECK(MrvlIoNeedsPoll(&Adapter));
}

/* After PS_SLEEP nothing is sent before the confirm, as in mwifiex: the card goes to sleep, then is woken for the
 * waiting send. */
static void TestPreSleepHoldsSends(void)
{
    Reset(MRVL_PS_AWAKE);
    QueueSend();
    CardEvent(MRVL_EVENT_PS_SLEEP);
    Service("daCie");
    CHECK(Completions == 0);
    Service("daWie");
    CHECK(Adapter.PsState == MRVL_PS_WAKING);
    CHECK(Completions == 0);
    CardWake();
    Service("dasie");
    CHECK(Completions == 1);
    CHECK(LastCompleteStatus == NDIS_STATUS_SUCCESS);
    CHECK(AsleepAccesses == 0);
}

/* A command to a sleeping card wakes it first and is written only once the card's interrupt arrived; one to a card
 * in pre-sleep confirms the sleep first, as mwifiex does. */
static void TestExchangeWakes(void)
{
    UCHAR Body[4] = { 1, 2, 3, 4 };

    Reset(MRVL_PS_ASLEEP);
    WakesOnDelay = TRUE;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    CHECK(strcmp(Trace, "WdaXdi") == 0);
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    CHECK(Commands == 1);
    CHECK(Responses == 1);
    CHECK(Acks == 1);
    CHECK(Adapter.CardInterruptPending == 0);
    CHECK(AsleepAccesses == 0);
    CHECK(Adapter.CmdLock.Held == 0);

    Reset(MRVL_PS_PRE_SLEEP);
    WakesOnDelay = TRUE;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    CHECK(strcmp(Trace, "CdaWdaXdi") == 0);
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    CHECK(Commands == 1);
    CHECK(Responses == 1);
    CHECK(AsleepAccesses == 0);

    /* An awake card costs nothing extra. */
    Reset(MRVL_PS_AWAKE);
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    CHECK(strcmp(Trace, "Xdi") == 0);
    CHECK(Delays == 0);

    /* PS_SLEEP read while polling for the response: the service thread is woken to confirm it. */
    Reset(MRVL_PS_AWAKE);
    SleepBeforeResponse = TRUE;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_SUCCESS);
    CHECK(Adapter.PsState == MRVL_PS_PRE_SLEEP);
    CHECK(Adapter.ServiceWake.Signaled == 1);
    CHECK(Confirms == 0);
}

/* The card does not wake: the command is never written, STATUS_IO_TIMEOUT after the command's own timeout, and the
 * card is taken as asleep again so the next request writes HOST_POWER_UP again. */
static void TestExchangeWakeTimeout(void)
{
    UCHAR Body[4] = { 1, 2, 3, 4 };

    Reset(MRVL_PS_ASLEEP);
    CHECK(MrvlCmdExchangeTimeout(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL, 100) == STATUS_IO_TIMEOUT);
    CHECK(Commands == 0);
    CHECK(WakeWrites == 1);
    CHECK(Delays == 100 / (MRVL_CMD_POLL_DELAY_US / 1000));
    CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    CHECK(Adapter.CmdLock.Held == 0);
    CHECK(AsleepAccesses == 0);

    /* The wake write itself fails: its status, nothing written. */
    Reset(MRVL_PS_ASLEEP);
    WakeWriteStatus = STATUS_IO_DEVICE_ERROR;
    CHECK(MrvlCmdExchange(&Adapter, MRVL_CMD_MAC_CONTROL, Body, sizeof(Body), NULL, 0, NULL) == STATUS_IO_DEVICE_ERROR);
    CHECK(Commands == 0);
    CHECK(Adapter.PsState == MRVL_PS_ASLEEP);
    CHECK(Adapter.CmdLock.Held == 0);
}

/* OID_DOT11_POWER_MGMT_REQUEST levels: only the four windot11.h levels are accepted; the firmware is told only when
 * power saving turns on or off, and a failed command keeps the level. */
static void TestSetLevel(void)
{
    static const UCHAR Enable[MRVL_PS_ENABLE_BODY_LENGTH] = {
        0xFF, 0x00, 0x10, 0x00, 0x72, 0x01, 0x0E, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0xE8, 0x03 };
    static const UCHAR Disable[MRVL_PS_DISABLE_BODY_LENGTH] = { 0xFE, 0x00, 0x10, 0x00 };
    static const ULONG Invalid[] = { 1, 7, 9, 17, 25, 32, 0xFFFFFFFFU };
    ULONG i;

    Reset(MRVL_PS_AWAKE);
    Adapter.PowerSavingLevel = DOT11_POWER_SAVING_NO_POWER_SAVING;
    CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_MAX_PSP) == NDIS_STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_PS_MODE_ENH);
    CHECK(LastBodyLength == sizeof(Enable));
    CHECK(memcmp(LastBody, Enable, sizeof(Enable)) == 0);
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAX_PSP);

    CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_FAST_PSP) == NDIS_STATUS_SUCCESS);
    CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_MAXIMUM_LEVEL) == NDIS_STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);

    for (i = 0; i < sizeof(Invalid) / sizeof(Invalid[0]); i++)
        CHECK(MrvlPsSetLevel(&Adapter, Invalid[i]) == NDIS_STATUS_INVALID_DATA);
    CHECK(Commands == 1);
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_MAXIMUM_LEVEL);

    /* Turning it off wakes a sleeping card first. */
    Adapter.PsState = MRVL_PS_ASLEEP;
    CardAsleep = TRUE;
    WakesOnDelay = TRUE;
    ClearTrace();
    CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_NO_POWER_SAVING) == NDIS_STATUS_SUCCESS);
    CHECK(strcmp(Trace, "WdaXdi") == 0);
    CHECK(Commands == 2);
    CHECK(LastBodyLength == sizeof(Disable));
    CHECK(memcmp(LastBody, Disable, sizeof(Disable)) == 0);
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(Adapter.PsState == MRVL_PS_AWAKE);
    CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_NO_POWER_SAVING) == NDIS_STATUS_SUCCESS);
    CHECK(Commands == 2);
    CHECK(AsleepAccesses == 0);

    /* The firmware refuses: failure, level kept. */
    CommandResult = 1;
    CHECK(MrvlPsSetLevel(&Adapter, DOT11_POWER_SAVING_FAST_PSP) == NDIS_STATUS_FAILURE);
    CHECK(Commands == 3);
    CHECK(Adapter.PowerSavingLevel == DOT11_POWER_SAVING_NO_POWER_SAVING);
}

int main(void)
{
    TestBuild();
    TestSleep();
    TestSendWakes();
    TestWakeTimeout();
    TestPreSleepHoldsSends();
    TestExchangeWakes();
    TestExchangeWakeTimeout();
    TestSetLevel();
    printf("mrvlwifi.ps: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
