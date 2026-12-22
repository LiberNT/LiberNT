/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport card interrupt: callback, drain before acknowledge, enable and teardown order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stddef.h>

#include "t_pre.h"

#define NTAPI
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define NDIS_STATUS_SUCCESS ((NDIS_STATUS)0)
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL 1
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define SDBUS_INTTYPE_DEVICE 0
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef int NDIS_STATUS;
typedef long long LONG64;
typedef unsigned char KIRQL;
typedef void *NDIS_HANDLE, *PDEVICE_OBJECT;
typedef VOID (*PSDBUS_CALLBACK_ROUTINE)(PVOID, ULONG);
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
#include "port.h"
#include "ps.h"
#include "mrvlwifi_irq_defs.h"

typedef struct _MRVL_SDIO
{
    BOOLEAN InterruptRegistered;
} MRVL_SDIO, *PMRVL_SDIO;

typedef struct _MRVL_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    PDEVICE_OBJECT Pdo;
    MRVL_SDIO Sdio;
    KMUTEX CmdLock;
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
} MRVL_ADAPTER, *PMRVL_ADAPTER;

/* Every card and bus operation appends one letter, so each test checks the order the driver used. */
static char Trace[64];
static ULONG TraceLength;
static NTSTATUS DrainStatus, RegisterStatus, FunctionStatus, MaskStatus;
static BOOLEAN FunctionInterrupt;
static UCHAR HostIntMask;
static ULONG Acks, Completions;
static PMRVL_ADAPTER InterruptDuringDrain;
static PSDBUS_CALLBACK_ROUTINE RegisteredRoutine;
static PVOID RegisteredContext;

static void Note(char C) { if (TraceLength + 1 < sizeof(Trace)) { Trace[TraceLength++] = C; Trace[TraceLength] = 0; } }

static KIRQL CurrentIrql = PASSIVE_LEVEL;
static KIRQL KeGetCurrentIrql(void) { return CurrentIrql; }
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

static void NdisMSendNetBufferListsComplete(NDIS_HANDLE H, PNET_BUFFER_LIST Nbl, ULONG Flags)
{
    (void)H; (void)Nbl; (void)Flags;
    Completions++;
}

static VOID MrvlIoWake(PMRVL_ADAPTER A) { KeSetEvent(&A->ServiceWake, IO_NO_INCREMENT, FALSE); }
static ULONGLONG KeQueryInterruptTime(void) { return 0; }
static VOID MrvlReorderExpire(PVOID R, ULONGLONG Now) { (void)R; (void)Now; CHECK(0); }
static VOID MrvlIoReorderUpdated(PMRVL_ADAPTER A) { (void)A; CHECK(0); }
static VOID MrvlPsInterrupted(PMRVL_ADAPTER A) { (void)A; }
static BOOLEAN MrvlPsCardAwake(PMRVL_ADAPTER A) { (void)A; return TRUE; }
static NTSTATUS MrvlPsServiceLocked(PMRVL_ADAPTER A, BOOLEAN SendPending, ULONGLONG Now) { (void)A; (void)SendPending; (void)Now; return STATUS_SUCCESS; }
static VOID MrvlIoIndicateRx(PMRVL_ADAPTER A) { (void)A; Note('i'); }
static VOID MrvlIoProcessEvents(PMRVL_ADAPTER A) { (void)A; Note('e'); }
static NDIS_STATUS MrvlIoSendOne(PMRVL_ADAPTER A, PNET_BUFFER Nb) { (void)A; (void)Nb; Note('s'); return NDIS_STATUS_SUCCESS; }
static VOID MrvlIoCardInterrupt(PVOID Context, ULONG InterruptType);
static void Fire(PMRVL_ADAPTER A) { CurrentIrql = DISPATCH_LEVEL; MrvlIoCardInterrupt(A, SDBUS_INTTYPE_DEVICE); CurrentIrql = PASSIVE_LEVEL; }
static NTSTATUS MrvlIoDrain(PMRVL_ADAPTER A, PBOOLEAN Got)
{
    CHECK(A->CmdLock.Held == 1);
    *Got = FALSE;
    Note('d');
    if (InterruptDuringDrain != NULL)
    {
        Fire(InterruptDuringDrain);
    }
    return DrainStatus;
}

static VOID MrvlSdioAcknowledgeInterrupt(PMRVL_SDIO Sdio)
{
    CHECK(Sdio->InterruptRegistered);
    Note('a');
    Acks++;
}
static NTSTATUS MrvlSdioEnableInterrupt(PMRVL_SDIO Sdio, PDEVICE_OBJECT Pdo, PSDBUS_CALLBACK_ROUTINE Routine, PVOID Context)
{
    (void)Pdo;
    Note('r');
    if (!NT_SUCCESS(RegisterStatus))
        return RegisterStatus;
    Sdio->InterruptRegistered = TRUE;
    RegisteredRoutine = Routine;
    RegisteredContext = Context;
    return STATUS_SUCCESS;
}
static VOID MrvlSdioDisableInterrupt(PMRVL_SDIO Sdio)
{
    CHECK(Sdio->InterruptRegistered);
    Note('u');
    Sdio->InterruptRegistered = FALSE;
    RegisteredRoutine = NULL;
    RegisteredContext = NULL;
}
static NTSTATUS MrvlSdioSetFunctionInterrupt(PMRVL_SDIO Sdio, BOOLEAN Enable)
{
    CHECK(Sdio->InterruptRegistered);
    Note(Enable ? 'F' : 'f');
    if (Enable && !NT_SUCCESS(FunctionStatus))
        return FunctionStatus;
    FunctionInterrupt = Enable;
    return STATUS_SUCCESS;
}
static NTSTATUS StubWriteReg(PVOID Context, ULONG Register, UCHAR Value)
{
    (void)Context;
    CHECK(Register == MRVL_REG_HOST_INT_MASK);
    Note(Value != 0 ? 'M' : 'm');
    if (!NT_SUCCESS(MaskStatus))
        return MaskStatus;
    HostIntMask = Value;
    return STATUS_SUCCESS;
}
static const MRVL_SDIO_OPS MrvlSdioOps = { NULL, StubWriteReg, NULL, NULL };

#include "mrvlwifi_irq_io.h"
#include "mrvlwifi_irq_chip.h"

static MRVL_ADAPTER Adapter;

static void Reset(void)
{
    memset(&Adapter, 0, sizeof(Adapter));
    InitializeListHead(&Adapter.TxQueue);
    Trace[0] = 0;
    TraceLength = 0;
    DrainStatus = RegisterStatus = FunctionStatus = MaskStatus = STATUS_SUCCESS;
    FunctionInterrupt = FALSE;
    HostIntMask = 0;
    Acks = Completions = 0;
    InterruptDuringDrain = NULL;
    RegisteredRoutine = NULL;
    RegisteredContext = NULL;
}

/* The bus calls back at DISPATCH_LEVEL: the callback only records the interrupt and wakes the service thread. */
static void TestCallback(void)
{
    Reset();
    Fire(&Adapter);
    CHECK(Adapter.CardInterruptPending == 1);
    CHECK(Adapter.ServiceWake.Signaled == 1);
    CHECK(TraceLength == 0);
}

/* The service thread reads the card (which clears its interrupt status) before it acknowledges, so the bus unmasks
 * the card interrupt only once the card no longer asserts it for the work just done. */
static void TestDrainThenAcknowledge(void)
{
    Reset();
    Adapter.Sdio.InterruptRegistered = TRUE;
    Fire(&Adapter);
    MrvlIoServiceOnce(&Adapter);
    CHECK(strcmp(Trace, "daie") == 0);
    CHECK(Acks == 1);
    CHECK(Adapter.CardInterruptPending == 0);
    CHECK(Adapter.CmdLock.Held == 0);
}

/* A wake for a send, with no card interrupt, acknowledges nothing. */
static void TestNoInterruptNoAcknowledge(void)
{
    NET_BUFFER Nb = { NULL };
    NET_BUFFER_LIST Nbl;

    Reset();
    Adapter.Sdio.InterruptRegistered = TRUE;
    memset(&Nbl, 0, sizeof(Nbl));
    Nbl.FirstNb = &Nb;
    InsertTailList(&Adapter.TxQueue, MRVL_NBL_LINK(&Nbl));
    MrvlIoServiceOnce(&Adapter);
    CHECK(strcmp(Trace, "dsie") == 0);
    CHECK(Acks == 0);
    CHECK(Completions == 1);
}

/* A failed read of the card still acknowledges: otherwise the bus keeps the card interrupt masked for good. */
static void TestAcknowledgeAfterFailedDrain(void)
{
    Reset();
    Adapter.Sdio.InterruptRegistered = TRUE;
    DrainStatus = STATUS_IO_DEVICE_ERROR;
    Fire(&Adapter);
    MrvlIoServiceOnce(&Adapter);
    CHECK(Acks == 1);
    CHECK(Trace[0] == 'd');
    CHECK(Trace[1] == 'a');
    CHECK(Adapter.LastIoStatus == STATUS_IO_DEVICE_ERROR);
}

/* An interrupt that arrives while the card is being read stays pending for the next pass: it is not lost. */
static void TestInterruptDuringDrain(void)
{
    Reset();
    Adapter.Sdio.InterruptRegistered = TRUE;
    Fire(&Adapter);
    Adapter.ServiceWake.Signaled = 0;
    InterruptDuringDrain = &Adapter;
    MrvlIoServiceOnce(&Adapter);
    CHECK(Acks == 1);
    CHECK(Adapter.CardInterruptPending == 1);
    CHECK(Adapter.ServiceWake.Signaled == 1);
    InterruptDuringDrain = NULL;
    MrvlIoServiceOnce(&Adapter);
    CHECK(Acks == 2);
    CHECK(Adapter.CardInterruptPending == 0);
}

/* The callback is registered before the card may raise its interrupt, the function interrupt is enabled on the card
 * (SDP_FUNCTION_INT_ENABLE), and the card raises it for upload and download. */
static void TestEnable(void)
{
    Reset();
    CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_SUCCESS);
    CHECK(strcmp(Trace, "rFM") == 0);
    CHECK(FunctionInterrupt);
    CHECK(HostIntMask == (MRVL_INT_UP_LD | MRVL_INT_DN_LD));
    CHECK(Adapter.Sdio.InterruptRegistered);
    CHECK(RegisteredRoutine == MrvlIoCardInterrupt);
    CHECK(RegisteredContext == &Adapter);

    /* The bus refuses the callback: bring-up fails, the card is never unmasked. */
    Reset();
    RegisterStatus = STATUS_NOT_SUPPORTED;
    CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_NOT_SUPPORTED);
    CHECK(strcmp(Trace, "r") == 0);
    CHECK(HostIntMask == 0);
    CHECK(!Adapter.Sdio.InterruptRegistered);

    /* The bus cannot enable the function interrupt: the callback is taken back, the card is never unmasked. */
    Reset();
    FunctionStatus = STATUS_IO_DEVICE_ERROR;
    CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_IO_DEVICE_ERROR);
    CHECK(strcmp(Trace, "rFu") == 0);
    CHECK(HostIntMask == 0);
    CHECK(!FunctionInterrupt);
    CHECK(!Adapter.Sdio.InterruptRegistered);

    /* The card mask write fails: the callback is taken back. */
    Reset();
    MaskStatus = STATUS_IO_DEVICE_ERROR;
    CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_IO_DEVICE_ERROR);
    CHECK(strcmp(Trace, "rFMmfu") == 0);
    CHECK(!FunctionInterrupt);
    CHECK(!Adapter.Sdio.InterruptRegistered);
}

/* Teardown masks the card first, disables the function interrupt, then takes the callback back; a pending interrupt is dropped; a second teardown or
 * one without a callback touches nothing. */
static void TestDisable(void)
{
    Reset();
    CHECK(MrvlChipEnableInterrupts(&Adapter) == STATUS_SUCCESS);
    Fire(&Adapter);
    Trace[0] = 0;
    TraceLength = 0;
    MrvlChipDisableInterrupts(&Adapter);
    CHECK(strcmp(Trace, "mfu") == 0);
    CHECK(!FunctionInterrupt);
    CHECK(HostIntMask == 0);
    CHECK(!Adapter.Sdio.InterruptRegistered);
    CHECK(Adapter.CardInterruptPending == 0);

    Trace[0] = 0;
    TraceLength = 0;
    MrvlChipDisableInterrupts(&Adapter);
    CHECK(TraceLength == 0);
}

int main(void)
{
    TestCallback();
    TestDrainThenAcknowledge();
    TestNoInterruptNoAcknowledge();
    TestAcknowledgeAfterFailedDrain();
    TestInterruptDuringDrain();
    TestEnable();
    TestDisable();
    printf("mrvlwifi.irq: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
