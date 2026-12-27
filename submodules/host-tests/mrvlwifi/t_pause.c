/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport pause completes every send, the one in flight and one racing the pause
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define VOID void
#define NTAPI
#define _In_
#define _Inout_
#define _Out_
#define FALSE 0
#define TRUE 1
#define NULL_STATUS 0
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define NDIS_STATUS_SUCCESS ((NDIS_STATUS)0)
#define NDIS_STATUS_FAILURE ((NDIS_STATUS)0xC0000001)
#define NDIS_STATUS_PAUSED ((NDIS_STATUS)0xC023002A)
#define NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL 1
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define DPRINT1(...) ((void)0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define MRVL_PS_AWAKE 0 /* ps.h */
#define DOT11_POWER_SAVING_NO_POWER_SAVING 0 /* windot11.h */
typedef int NTSTATUS, NDIS_STATUS, LONG, BOOLEAN, *PBOOLEAN;
typedef unsigned int ULONG;
typedef long long LONG64;
typedef unsigned char KIRQL;
typedef void *PVOID, *NDIS_HANDLE, *PNDIS_MINIPORT_PAUSE_PARAMETERS;
typedef enum { NdisHaltDeviceDisabled, NdisHaltDeviceInstanceDeInitialized } NDIS_HALT_ACTION;

static int Failures;
static int Checks;
static pthread_mutex_t CheckLock = PTHREAD_MUTEX_INITIALIZER;
#define CHECK(c) do { int Ok_ = (c); pthread_mutex_lock(&CheckLock); Checks++; if (!Ok_) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } pthread_mutex_unlock(&CheckLock); } while (0)
#define ASSERT(c) CHECK(c)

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

typedef struct { pthread_mutex_t M; } KSPIN_LOCK, KMUTEX;
typedef struct { int Signaled; } KEVENT;
enum { Executive, KernelMode };

typedef struct _MRVL_SDIO { BOOLEAN InterruptRegistered; } MRVL_SDIO, *PMRVL_SDIO;

typedef struct _MRVL_ADAPTER
{
    NDIS_HANDLE MiniportAdapterHandle;
    MRVL_SDIO Sdio;
    volatile LONG CardInterruptPending;
    KMUTEX CmdLock;
    KSPIN_LOCK TxLock;
    LIST_ENTRY TxQueue;
    KEVENT RxDrained;
    LONG Paused;
    LONG Halting;
    NTSTATUS LastIoStatus;
    LONG64 TxOkCount;
    LONG64 TxErrCount;
    struct { ULONG Buffered; } Reorder;
    volatile LONG ReorderPending;
    volatile LONG PsState;
    KSPIN_LOCK WorkItemLock;
    KEVENT WorkItemsDrainedEvent;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

/* Explicit rendezvous points: the test waits only on these, never on time. */
static pthread_mutex_t SyncLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t SyncCond = PTHREAD_COND_INITIALIZER;
static int InSend, SendGo, PauseBlocked, PauseReturned, AtQueueLock, QueueGo, Completed, CompletedAtPause;
static NDIS_STATUS LastCompleteStatus;
static __thread int IsPauseThread, IsQueueThread;

static void Signal(int *Flag) { pthread_mutex_lock(&SyncLock); *Flag = 1; pthread_cond_broadcast(&SyncCond); pthread_mutex_unlock(&SyncLock); }
static void WaitFor(int *Flag) { pthread_mutex_lock(&SyncLock); while (!*Flag) pthread_cond_wait(&SyncCond, &SyncLock); pthread_mutex_unlock(&SyncLock); }
static void WaitEither(int *A, int *B) { pthread_mutex_lock(&SyncLock); while (!*A && !*B) pthread_cond_wait(&SyncCond, &SyncLock); pthread_mutex_unlock(&SyncLock); }

static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static void KeAcquireSpinLock(KSPIN_LOCK *L, KIRQL *Old)
{
    if (IsQueueThread && !AtQueueLock)
    {
        Signal(&AtQueueLock);
        WaitFor(&QueueGo);
    }
    pthread_mutex_lock(&L->M);
    *Old = PASSIVE_LEVEL;
}
static void KeReleaseSpinLock(KSPIN_LOCK *L, KIRQL Old) { (void)Old; pthread_mutex_unlock(&L->M); }
static NTSTATUS WaitMutex(KMUTEX *M)
{
    if (pthread_mutex_trylock(&M->M) != 0)
    {
        if (IsPauseThread)
            Signal(&PauseBlocked);
        pthread_mutex_lock(&M->M);
    }
    return STATUS_SUCCESS;
}
static NTSTATUS WaitEvent(KEVENT *E) { CHECK(E->Signaled); return STATUS_SUCCESS; }
#define KeWaitForSingleObject(o, r, m, a, t) _Generic((o), KMUTEX *: WaitMutex, KEVENT *: WaitEvent)(o)
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait) { (void)Wait; pthread_mutex_unlock(&M->M); return 0; }
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement64(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)

static void NdisMSendNetBufferListsComplete(NDIS_HANDLE H, PNET_BUFFER_LIST Nbl, ULONG Flags)
{
    (void)H; (void)Flags;
    CHECK(Nbl->Next == NULL);
    pthread_mutex_lock(&SyncLock);
    Completed++;
    LastCompleteStatus = Nbl->Status;
    pthread_cond_broadcast(&SyncCond);
    pthread_mutex_unlock(&SyncLock);
}

static VOID MrvlIoWake(PMRVL_ADAPTER A) { (void)A; }
static unsigned long long KeQueryInterruptTime(void) { return 0; }
static VOID MrvlReorderExpire(PVOID R, unsigned long long Now) { (void)R; (void)Now; CHECK(0); }
static VOID MrvlIoReorderUpdated(PMRVL_ADAPTER A) { (void)A; CHECK(0); }

/* A reordered frame held behind a hole counts as outstanding: the reorder reset discards it, which drains the receive side. */
static ULONG ResetReorderCalls;
static VOID MrvlIoResetReorder(PMRVL_ADAPTER A)
{
    WaitMutex(&A->CmdLock);
    ResetReorderCalls++;
    A->Reorder.Buffered = 0;
    A->RxDrained.Signaled = 1;
    KeReleaseMutex(&A->CmdLock, FALSE);
}
static VOID MrvlSdioAcknowledgeInterrupt(PMRVL_SDIO Sdio) { (void)Sdio; CHECK(0); }
static VOID MrvlPsInterrupted(PMRVL_ADAPTER A) { (void)A; }
static BOOLEAN MrvlPsCardAwake(PMRVL_ADAPTER A) { (void)A; return TRUE; }
static NTSTATUS MrvlPsServiceLocked(PMRVL_ADAPTER A, BOOLEAN SendPending, unsigned long long Now) { (void)A; (void)SendPending; (void)Now; return STATUS_SUCCESS; }
static VOID MrvlIoIndicateRx(PMRVL_ADAPTER A) { (void)A; }
static VOID MrvlIoProcessEvents(PMRVL_ADAPTER A) { (void)A; }
static NTSTATUS MrvlIoDrain(PMRVL_ADAPTER A, PBOOLEAN Got) { (void)A; *Got = FALSE; return STATUS_SUCCESS; }
static NDIS_STATUS MrvlIoSendOne(PMRVL_ADAPTER A, PNET_BUFFER Nb)
{
    (void)A; (void)Nb;
    Signal(&InSend);
    WaitFor(&SendGo);
    return NDIS_STATUS_SUCCESS;
}

/* Halt steps in the order the driver took them: p power saving level, t service thread stopped, f adapter freed. */
static char HaltTrace[8];
static ULONG HaltTraceLength;
static ULONG PowerSavingLevelSet;
static void HaltNote(char C) { if (HaltTraceLength + 1 < sizeof(HaltTrace)) { HaltTrace[HaltTraceLength++] = C; HaltTrace[HaltTraceLength] = 0; } }
static NDIS_STATUS MrvlPsSetLevel(PMRVL_ADAPTER A, ULONG Level)
{
    CHECK(A->Halting == 1);
    HaltNote('p');
    PowerSavingLevelSet = Level;
    return NDIS_STATUS_SUCCESS;
}
static VOID MrvlIoStop(PMRVL_ADAPTER A) { (void)A; HaltNote('t'); }
static VOID MrvlFreeAdapter(PMRVL_ADAPTER A) { (void)A; HaltNote('f'); }

#include "mrvlwifi_io_send_code.h"
#include "mrvlwifi_pause_code.h"

static MRVL_ADAPTER Adapter;
static NET_BUFFER Nb;
static NET_BUFFER_LIST NblA, NblB;

static void Reset(void)
{
    memset(&Adapter, 0, sizeof(Adapter));
    pthread_mutex_init(&Adapter.CmdLock.M, NULL);
    pthread_mutex_init(&Adapter.TxLock.M, NULL);
    InitializeListHead(&Adapter.TxQueue);
    Adapter.RxDrained.Signaled = 1;
    memset(&NblA, 0, sizeof(NblA));
    memset(&NblB, 0, sizeof(NblB));
    NblA.FirstNb = &Nb;
    NblB.FirstNb = &Nb;
    pthread_mutex_init(&Adapter.WorkItemLock.M, NULL);
    ResetReorderCalls = 0;
    HaltTrace[0] = 0;
    HaltTraceLength = 0;
    PowerSavingLevelSet = ~0U;
    InSend = SendGo = PauseBlocked = PauseReturned = AtQueueLock = QueueGo = Completed = CompletedAtPause = 0;
}

static void *ServiceThread(void *P) { (void)P; MrvlIoServiceOnce(&Adapter); return NULL; }
static void *PauseThread(void *P)
{
    (void)P;
    NDIS_STATUS Status;

    IsPauseThread = 1;
    Status = MrvlMiniportPauseEx(&Adapter, NULL);
    CHECK(Status == NDIS_STATUS_SUCCESS);
    pthread_mutex_lock(&SyncLock);
    CompletedAtPause = Completed;
    pthread_mutex_unlock(&SyncLock);
    Signal(&PauseReturned);
    return NULL;
}
static void *QueueThread(void *P) { (void)P; IsQueueThread = 1; MrvlIoQueueSend(&Adapter, &NblB, 0); return NULL; }

/* The service thread has dequeued a send and is writing it to the card when the pause starts: the pause completes
 * only after that send is completed. */
static void TestInFlightSend(void)
{
    pthread_t S, P;

    Reset();
    MrvlIoQueueSend(&Adapter, &NblA, 0);
    pthread_create(&S, NULL, ServiceThread, NULL);
    WaitFor(&InSend);
    pthread_create(&P, NULL, PauseThread, NULL);
    WaitEither(&PauseBlocked, &PauseReturned);
    Signal(&SendGo);
    pthread_join(S, NULL);
    pthread_join(P, NULL);
    CHECK(CompletedAtPause == 1);
    CHECK(Completed == 1);
    CHECK(NblA.Status == NDIS_STATUS_SUCCESS);
    CHECK(IsListEmpty(&Adapter.TxQueue));
}

/* A send call has passed the entry of MrvlIoQueueSend when the pause runs to its end: the send is rejected with
 * NDIS_STATUS_PAUSED instead of staying queued on a paused adapter. */
static void TestSendRacingPause(void)
{
    pthread_t Q, P;

    Reset();
    pthread_create(&Q, NULL, QueueThread, NULL);
    WaitFor(&AtQueueLock);
    pthread_create(&P, NULL, PauseThread, NULL);
    pthread_join(P, NULL);
    Signal(&QueueGo);
    pthread_join(Q, NULL);
    CHECK(Completed == 1);
    CHECK(NblB.Status == NDIS_STATUS_PAUSED);
    CHECK(IsListEmpty(&Adapter.TxQueue));
}

/* A frame held for reordering keeps the receive side busy: the pause drops it instead of waiting for it forever. */
static void TestPauseDropsHeldFrames(void)
{
    Reset();
    Adapter.Reorder.Buffered = 1;
    Adapter.RxDrained.Signaled = 0;
    CHECK(MrvlMiniportPauseEx(&Adapter, NULL) == NDIS_STATUS_SUCCESS);
    CHECK(ResetReorderCalls == 1);
    CHECK(Adapter.Reorder.Buffered == 0);
}

/* Halt turns power saving off while the service thread still runs: the command wakes a sleeping card, so the teardown
 * that follows reaches an awake card. */
static void TestHaltLeavesPowerSave(void)
{
    Reset();
    Adapter.WorkItemsDrainedEvent.Signaled = 1;
    MrvlMiniportHaltEx(&Adapter, NdisHaltDeviceInstanceDeInitialized);
    CHECK(strcmp(HaltTrace, "ptf") == 0);
    CHECK(PowerSavingLevelSet == DOT11_POWER_SAVING_NO_POWER_SAVING);
    CHECK(ResetReorderCalls == 1);
}

int main(void)
{
    TestInFlightSend();
    TestSendRacingPause();
    TestPauseDropsHeldFrames();
    TestHaltLeavesPowerSave();
    printf("mrvlwifi pause: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
