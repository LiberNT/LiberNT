# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Window manager registry, prepared records, body index and admission gate under forced schedules
# COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
source = (root / 'ntos/ex/exwin32reg.c').read_text()
source = source[source.index('#include <debug.h>') + len('#include <debug.h>'):]
header = (root / 'ntos/include/internal/exwin32reg.h').read_text().replace('#pragma once', '')
exh = (root / 'ntos/include/internal/ex.h').read_text()
qstart = exh.index('typedef struct _EX_RETIRE_QUEUE *PEX_RETIRE_QUEUE;')
qend = exh.index(';', exh.index('ExSealRetireQueue(', qstart)) + 1
queue_declarations = exh[qstart:qend]
queue_source = (root / 'ntos/ex/exretire.c').read_text()
queue_source = queue_source[queue_source.index('#include <debug.h>') + len('#include <debug.h>'):]

fixture = r'''
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#define VOID void
#define NTAPI
#define _In_
#define _Out_
#define _In_opt_
#define _Inout_
#define _Outptr_
#define _Outptr_result_maybenull_
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_RETRY ((NTSTATUS)0xC000022DL)
#define STATUS_PROCESS_IS_TERMINATING ((NTSTATUS)0xC000010AL)
#define STATUS_IMAGE_ALREADY_LOADED ((NTSTATUS)0xC000010EL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095L)
#define MAXULONG 0xFFFFFFFFUL
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); fflush(stdout); _exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define PAGED_CODE() CHECK(Irql == PASSIVE_LEVEL)
typedef const char *PCSTR;
static int FailureReports;
static void FakeDprint(const char *Format, ...) { (void)Format; FailureReports++; }
#define DPRINT1 FakeDprint
#define APC_LEVEL 1
#define STATUS_OBJECT_TYPE_MISMATCH ((NTSTATUS)0xC0000024L)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef void *PVOID, *PKTHREAD;
typedef KIRQL *PKIRQL;
typedef void *PEPROCESS, *PETHREAD, *HANDLE, **PHANDLE, *POBJECT_TYPE;
typedef enum { NonPagedPool, PagedPool } POOL_TYPE;
typedef ULONG *PULONG;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef pthread_mutex_t KSPIN_LOCK;
typedef struct { pthread_mutex_t Mutex; pthread_cond_t Cond; LONG Count; int Waiting; } EX_RUNDOWN_REF;
static const char *Scenario = "setup";
static __thread KIRQL Irql;
static __thread int ThreadTag;
static volatile LONG PoolLive, PoolFailAfter = -1;

static KIRQL KeGetCurrentIrql(void) { return Irql; }
static PKTHREAD KeGetCurrentThread(void) { return (PKTHREAD)&ThreadTag; }
static void KeInitializeSpinLock(KSPIN_LOCK *Lock) { pthread_mutex_init(Lock, NULL); }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, PKIRQL Old) { CHECK(Irql <= DISPATCH_LEVEL); pthread_mutex_lock(Lock); *Old = Irql; Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { CHECK(Irql == DISPATCH_LEVEL); Irql = Old; pthread_mutex_unlock(Lock); }
static void (*PoolAllocHook)(void);
static PVOID ExAllocatePoolWithTag(POOL_TYPE Type, size_t Size, ULONG Tag)
{
    POOL_TYPE *Block;
    void (*Hook)(void) = PoolAllocHook;
    (void)Tag;
    CHECK(Irql <= DISPATCH_LEVEL);
    if (Hook != NULL) { PoolAllocHook = NULL; Hook(); }
    if (PoolFailAfter == 0) return NULL;
    if (PoolFailAfter > 0) PoolFailAfter--;
    Block = malloc(Size + 16);
    CHECK(Block != NULL);
    *Block = Type;
    __atomic_add_fetch(&PoolLive, 1, __ATOMIC_SEQ_CST);
    return (char *)Block + 16;
}
static POOL_TYPE PoolTypeOf(PVOID P) { return *(POOL_TYPE *)((char *)P - 16); }
static void ExFreePoolWithTag(PVOID P, ULONG Tag) { (void)Tag; CHECK(P != NULL); __atomic_sub_fetch(&PoolLive, 1, __ATOMIC_SEQ_CST); free((char *)P - 16); }
static void RtlZeroMemory(PVOID Buffer, size_t Length) { memset(Buffer, 0, Length); }
static LONG ReadAcquire(volatile LONG *V) { return __atomic_load_n(V, __ATOMIC_ACQUIRE); }
static LONG InterlockedIncrement(volatile LONG *V) { return __atomic_add_fetch(V, 1, __ATOMIC_SEQ_CST); }
static LONG InterlockedDecrement(volatile LONG *V) { return __atomic_sub_fetch(V, 1, __ATOMIC_SEQ_CST); }
static LONG InterlockedExchange(volatile LONG *V, LONG N) { return __atomic_exchange_n(V, N, __ATOMIC_SEQ_CST); }
static LONG InterlockedCompareExchange(volatile LONG *V, LONG N, LONG C) { __atomic_compare_exchange_n(V, &C, N, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return C; }
static LONG InterlockedOr(volatile LONG *V, LONG N) { return __atomic_fetch_or(V, N, __ATOMIC_SEQ_CST); }
static LONG InterlockedAnd(volatile LONG *V, LONG N) { return __atomic_fetch_and(V, N, __ATOMIC_SEQ_CST); }
static void ExInitializeRundownProtection(EX_RUNDOWN_REF *R) { pthread_mutex_init(&R->Mutex, NULL); pthread_cond_init(&R->Cond, NULL); R->Count = 0; R->Waiting = 0; }
static BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *R)
{
    BOOLEAN Ok;
    CHECK(Irql <= DISPATCH_LEVEL);
    pthread_mutex_lock(&R->Mutex);
    Ok = !R->Waiting;
    if (Ok) R->Count++;
    pthread_mutex_unlock(&R->Mutex);
    return Ok;
}
static void ExReleaseRundownProtection(EX_RUNDOWN_REF *R)
{
    pthread_mutex_lock(&R->Mutex);
    CHECK(R->Count > 0);
    if (--R->Count == 0) pthread_cond_broadcast(&R->Cond);
    pthread_mutex_unlock(&R->Mutex);
}
static void ExWaitForRundownProtectionRelease(EX_RUNDOWN_REF *R)
{
    CHECK(Irql == PASSIVE_LEVEL);
    pthread_mutex_lock(&R->Mutex);
    R->Waiting = 1;
    while (R->Count != 0) pthread_cond_wait(&R->Cond, &R->Mutex);
    pthread_mutex_unlock(&R->Mutex);
}
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry) { Entry->Flink = Head; Entry->Blink = Head->Blink; Head->Blink->Flink = Entry; Head->Blink = Entry; }
static BOOLEAN RemoveEntryList(PLIST_ENTRY Entry) { PLIST_ENTRY F = Entry->Flink, B = Entry->Blink; B->Flink = F; F->Blink = B; return F == B; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head) { PLIST_ENTRY Entry = Head->Flink; RemoveEntryList(Entry); return Entry; }
#define IO_NO_INCREMENT 0
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define ReadAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
typedef KSPIN_LOCK *PKSPIN_LOCK;
typedef BOOLEAN *PBOOLEAN;
typedef struct { pthread_mutex_t Mutex; pthread_cond_t Cond; int Signaled; } KEVENT;
typedef enum { NotificationEvent } EVENT_TYPE;
typedef enum { DelayedWorkQueue } WORK_QUEUE_TYPE;
typedef void (*PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct { LIST_ENTRY List; PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM;
enum { Executive, KernelMode };
static int RetireWorkQueued;
static void KeInitializeEvent(KEVENT *E, EVENT_TYPE T, BOOLEAN S) { (void)T; pthread_mutex_init(&E->Mutex, NULL); pthread_cond_init(&E->Cond, NULL); E->Signaled = S; }
static LONG KeSetEvent(KEVENT *E, LONG I, BOOLEAN W) { (void)I; (void)W; pthread_mutex_lock(&E->Mutex); E->Signaled = 1; pthread_cond_broadcast(&E->Cond); pthread_mutex_unlock(&E->Mutex); return 0; }
static void KeClearEvent(KEVENT *E) { pthread_mutex_lock(&E->Mutex); E->Signaled = 0; pthread_mutex_unlock(&E->Mutex); }
static LONG KeWaitForSingleObject(KEVENT *E, int R, int M, BOOLEAN A, PVOID T) { (void)R; (void)M; (void)A; (void)T; pthread_mutex_lock(&E->Mutex); while (!E->Signaled) pthread_cond_wait(&E->Cond, &E->Mutex); pthread_mutex_unlock(&E->Mutex); return 0; }
static void ExInitializeWorkItem(WORK_QUEUE_ITEM *I, PWORKER_THREAD_ROUTINE R, PVOID P) { I->WorkerRoutine = R; I->Parameter = P; }
static void ExQueueWorkItem(WORK_QUEUE_ITEM *I, WORK_QUEUE_TYPE T) { (void)I; (void)T; RetireWorkQueued++; }
#define STATUS_PENDING ((NTSTATUS)0x00000103L)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225L)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022L)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008L)
#define ReadPointerAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
typedef void (NTAPI *PMM_SESSION_TARGET_ROUTINE)(PVOID Context);
typedef struct _MM_SESSION_TARGET_WAIT { LIST_ENTRY Link; PMM_SESSION_TARGET_ROUTINE Routine; PVOID Context; BOOLEAN Parked; } MM_SESSION_TARGET_WAIT, *PMM_SESSION_TARGET_WAIT;
typedef struct { int Attached; } KAPC_STATE, *PKAPC_STATE;
static NTSTATUS FakeAttachStatus = STATUS_SUCCESS, FakeParkStatus = STATUS_PENDING;
static int FakeAttaches, FakeDetaches, FakeParks, FakeCancels, FakeJoins, FakeAttachedNow;
static PMM_SESSION_TARGET_WAIT FakeParkedWait;
static volatile LONG FakeSessionRefs;
static void MmDereferenceSessionOfRegistry(PVOID S) { CHECK(S != NULL && __atomic_sub_fetch(&FakeSessionRefs, 1, __ATOMIC_SEQ_CST) >= 0); }
static NTSTATUS MmAttachSessionTarget(PVOID S, PKAPC_STATE A, ULONG *G)
{
    CHECK(S != NULL && Irql == PASSIVE_LEVEL && FakeSessionRefs > 0);
    *G = 7;
    if (!NT_SUCCESS(FakeAttachStatus)) return FakeAttachStatus;
    CHECK(!FakeAttachedNow);
    FakeAttaches++; FakeAttachedNow = 1; A->Attached = 1;
    return STATUS_SUCCESS;
}
static void MmDetachSession(PVOID S, PKAPC_STATE A) { CHECK(S != NULL && A->Attached && FakeAttachedNow); FakeDetaches++; FakeAttachedNow = 0; A->Attached = 0; }
static NTSTATUS MmParkSessionTarget(PVOID S, ULONG G, PMM_SESSION_TARGET_WAIT W)
{
    CHECK(S != NULL && G == 7 && W->Routine != NULL && FakeSessionRefs > 0);
    if (FakeParkStatus == STATUS_PENDING) { CHECK(FakeParkedWait == NULL); FakeParkedWait = W; W->Parked = TRUE; FakeParks++; }
    return FakeParkStatus;
}
static BOOLEAN MmCancelSessionTarget(PVOID S, PMM_SESSION_TARGET_WAIT W)
{
    CHECK(S != NULL && FakeSessionRefs > 0);
    FakeCancels++;
    if (FakeParkedWait != W) return FALSE;
    FakeParkedWait = NULL; W->Parked = FALSE;
    return TRUE;
}
static void MmJoinSessionTargets(PVOID S) { CHECK(S != NULL && FakeSessionRefs > 0); FakeJoins++; }
static void FakeFireParkedWait(void) { PMM_SESSION_TARGET_WAIT W = FakeParkedWait; CHECK(W != NULL); FakeParkedWait = NULL; W->Parked = FALSE; W->Routine(W->Context); }
static LONG ObCounts[4096];
extern int Bodies[4096];
static BOOLEAN ObReferenceObjectSafe(PVOID Body)
{
    LONG *C = &ObCounts[(int *)Body - Bodies];
    LONG V = __atomic_load_n(C, __ATOMIC_SEQ_CST);
    while (V > 0) if (__atomic_compare_exchange_n(C, &V, V + 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return TRUE;
    return FALSE;
}
typedef BOOLEAN (NTAPI *POB_HANDLE_PREDICATE)(PVOID Object, PVOID Context);
static PVOID FakeHandleBodies[8];
static int FakeHandleCount;
static int FakeConstructingSearches;
static BOOLEAN ObpFindHandleMatching(PEPROCESS P, POBJECT_TYPE T, POB_HANDLE_PREDICATE Pred, PVOID C, PHANDLE H, PVOID *O)
{
    int I;
    (void)P; (void)T;
    *H = NULL; *O = NULL;
    for (I = 0; I < FakeHandleCount; I++)
        if (Pred(FakeHandleBodies[I], C))
        {
            __atomic_add_fetch(&ObCounts[(int *)FakeHandleBodies[I] - Bodies], 1, __ATOMIC_SEQ_CST);
            *H = (PHANDLE)(uintptr_t)(4 * (I + 1));
            *O = FakeHandleBodies[I];
            return TRUE;
        }
    return FALSE;
}
static BOOLEAN ObpFindConstructingHandleMatching(PEPROCESS P, POBJECT_TYPE T, POB_HANDLE_PREDICATE Pred, PVOID C, PHANDLE H, PVOID *O)
{
    FakeConstructingSearches++;
    return ObpFindHandleMatching(P, T, Pred, C, H, O);
}
static void FakeObZero(PVOID Body);
static volatile LONG FakeProcessRefs;
static int FakeIsBody(PVOID Body) { return (int *)Body >= Bodies && (int *)Body < Bodies + 4096; }
static void ObReferenceObject(PVOID Body)
{
    if (!FakeIsBody(Body)) { __atomic_add_fetch(&FakeProcessRefs, 1, __ATOMIC_SEQ_CST); return; }
    CHECK(__atomic_add_fetch(&ObCounts[(int *)Body - Bodies], 1, __ATOMIC_SEQ_CST) > 1);
}
static void ObDereferenceObject(PVOID Body)
{
    LONG V;
    if (!FakeIsBody(Body)) { CHECK(__atomic_sub_fetch(&FakeProcessRefs, 1, __ATOMIC_SEQ_CST) >= 0); return; }
    V = __atomic_sub_fetch(&ObCounts[(int *)Body - Bodies], 1, __ATOMIC_SEQ_CST);
    CHECK(V >= 0);
    if (V == 0) FakeObZero(Body);
}
struct _EX_RETIRE_QUEUE;
static void (*RetireQueueHook)(struct _EX_RETIRE_QUEUE *Queue, int Point);
static void (*Win32RetireHook)(PVOID Registry, int Point);
#define ExpRetireTestPoint(Queue, Point) (RetireQueueHook != NULL ? RetireQueueHook((Queue), (Point)) : (void)0)
#define ExpWin32RetireTestPoint(Registry, Point) (Win32RetireHook != NULL ? Win32RetireHook((Registry), (Point)) : (void)0)
@QUEUE_DECLARATIONS@
@QUEUE_SOURCE@
@HEADER@
static PVOID FakeCurrentRegistry;
static NTSTATUS FakeLookupStatus = STATUS_SUCCESS;
static PETHREAD PsGetCurrentThread(void) { return (PETHREAD)&ThreadTag; }
static PEPROCESS PsGetThreadProcess(PETHREAD Thread) { (void)Thread; return (PEPROCESS)&Scenario; }
static int FakeAttached;
static BOOLEAN KeIsAttachedProcess(void) { return FakeAttached != 0; }
VOID NTAPI ExReferenceWin32Registry(PEX_WIN32_REGISTRY Registry);
static int ForeignProcessTag;
static PVOID FakeForeignRegistry;
static NTSTATUS FakeForeignStatus = STATUS_SUCCESS;
static NTSTATUS NTAPI MmReferenceProcessWin32Registry(PEPROCESS Process, PEX_WIN32_REGISTRY *Registry, BOOLEAN *Managed)
{
    *Registry = NULL;
    if (Process == (PEPROCESS)&ForeignProcessTag)
    {
        *Managed = TRUE;
        if (FakeForeignStatus != STATUS_SUCCESS) return FakeForeignStatus;
        *Managed = FakeForeignRegistry != NULL;
        if (FakeForeignRegistry != NULL) { ExReferenceWin32Registry(FakeForeignRegistry); *Registry = FakeForeignRegistry; }
        return STATUS_SUCCESS;
    }
    *Managed = FakeCurrentRegistry != NULL || FakeLookupStatus != STATUS_SUCCESS;
    if (FakeLookupStatus != STATUS_SUCCESS)
        return FakeLookupStatus;
    if (FakeCurrentRegistry != NULL)
    {
        ExReferenceWin32Registry(FakeCurrentRegistry);
        *Registry = FakeCurrentRegistry;
    }
    return STATUS_SUCCESS;
}
static int CsrProcessTag, OtherProcessTag;
static PEPROCESS FakeCurrentProcess;
static PEPROCESS PsGetCurrentProcess(void) { return FakeCurrentProcess != NULL ? FakeCurrentProcess : (PEPROCESS)&Scenario; }
static POBJECT_TYPE ExDesktopObjectType = (POBJECT_TYPE)1, ExWindowStationObjectType = (POBJECT_TYPE)2;
static PVOID FakeConstructRegistry;
static NTSTATUS FakeConstructStatus = STATUS_SUCCESS;
static NTSTATUS NTAPI MmReferenceConstructingWin32Registry(PEPROCESS Process, PEX_WIN32_REGISTRY *Registry)
{
    (void)Process;
    *Registry = NULL;
    if (FakeConstructStatus != STATUS_SUCCESS) return FakeConstructStatus;
    if (FakeConstructRegistry != NULL) { ExReferenceWin32Registry(FakeConstructRegistry); *Registry = FakeConstructRegistry; }
    return STATUS_SUCCESS;
}
static int FakeClosedHandles;
static NTSTATUS FakeCloseStatus = STATUS_SUCCESS;
static NTSTATUS NTAPI ObpCloseProcessHandle(PEPROCESS Process, HANDLE Handle, PVOID Object)
{
    int I = (int)((uintptr_t)Handle / 4) - 1;
    PVOID Body;
    (void)Process;
    CHECK(I >= 0 && I < FakeHandleCount);
    Body = FakeHandleBodies[I];
    CHECK(Body == Object);
    if (FakeCloseStatus != STATUS_SUCCESS) return FakeCloseStatus;
    for (; I + 1 < FakeHandleCount; I++) FakeHandleBodies[I] = FakeHandleBodies[I + 1];
    FakeHandleCount--;
    FakeClosedHandles++;
    ObDereferenceObject(Body);
    return STATUS_SUCCESS;
}
@SOURCE@

int Bodies[4096];
static int SessionToken;

static void Reset(const char *Name) { Scenario = Name; PoolFailAfter = -1; CHECK(PoolLive == 0); }

static NTSTATUS FakeClaimWin32Registry(PEX_WIN32_REGISTRY R, PVOID S, ULONG Id)
{
    NTSTATUS Status = ExClaimWin32Registry(R, S, Id);
    if (NT_SUCCESS(Status)) __atomic_add_fetch(&FakeSessionRefs, 1, __ATOMIC_SEQ_CST);
    return Status;
}

static void EnsureRetireActive(void);
static int FixtureKeepInactive;
static PEX_WIN32_REGISTRY Published(void)
{
    PEX_WIN32_REGISTRY R;
    if (!FixtureKeepInactive) EnsureRetireActive();
    CHECK(ExCreateWin32Registry(3, &R) == STATUS_SUCCESS);
    CHECK(FakeClaimWin32Registry(R, &SessionToken, 7) == STATUS_SUCCESS);
    CHECK(ExConsumeWin32Claim(R));
    ExPublishWin32Registry(R);
    return R;
}

static void Retire(PEX_WIN32_REGISTRY R)
{
    ExCloseWin32Registry(R);
    ExWaitWin32RegistryRundown(R);
    ExDetachWin32Registry(R);
}

static PVOID Create(PEX_WIN32_REGISTRY R, int Index, EX_WIN32_OBJECT_TYPE Type)
{
    PEX_WIN32_RECORD Record;
    CHECK(ExPrepareWin32Record(R, Type, &Record) == STATUS_SUCCESS);
    CHECK(ExBindWin32Record(Record, &Bodies[Index]) == STATUS_SUCCESS);
    return &Bodies[Index];
}

static void Expect(void (*Body)(void), const char *Name)
{
    pid_t Child;
    int Status;
    fflush(stdout);
    Child = fork();
    if (Child == 0) { int Null = open("/dev/null", 1); dup2(Null, 1); Scenario = Name; Body(); _exit(0); }
    waitpid(Child, &Status, 0);
    if (!WIFEXITED(Status) || WEXITSTATUS(Status) != 1) { printf("%s: expected an assertion\n", Name); exit(1); }
}

static int RetireDeletes, RetireFrees, RetireDraining;
static int LeakyDeleteBody = -1;
static PVOID RetirePendingFree, RetireLastFree;
static PVOID RetireLastBody;
static void NTAPI NestedRetireDelete(PVOID Body, BOOLEAN Draining);
static int NestedMode;
static void NTAPI FakeRetireDelete(PVOID Body, BOOLEAN Draining);
static void NTAPI DispatchRetireDelete(PVOID Body, BOOLEAN Draining) { if (NestedMode) NestedRetireDelete(Body, Draining); else FakeRetireDelete(Body, Draining); }
static void NTAPI FakeRetireDelete(PVOID Body, BOOLEAN Draining)
{
    CHECK(ExQueryWin32RetireState(Body) == ExWin32RetireClaimed);
    CHECK(RetirePendingFree == NULL);
    CHECK(Draining || FakeAttachedNow);
    RetirePendingFree = Body;
    if (ExQueryWin32Resources(Body) != 0 && (int *)Body - Bodies != LeakyDeleteBody)
        ExClearWin32Resource(Body, ExQueryWin32Resources(Body));
    RetireDeletes++;
    RetireDraining = Draining;
    RetireLastBody = Body;
}
static void NTAPI FakeRetireFree(PVOID Body, BOOLEAN Draining)
{
    CHECK(RetirePendingFree == NULL || (Body == RetirePendingFree && Draining == RetireDraining));
    CHECK(ExQueryWin32RetireState(Body) == ExWin32RetireLive);
    RetirePendingFree = NULL;
    RetireLastFree = Body;
    RetireFrees++;
}
static void EnsureRetireActive(void)
{
    static const EX_WIN32_RETIRE_CALLBACKS Callbacks = { DispatchRetireDelete, FakeRetireFree };
    static int Registered;
    if (!Registered) { ExRegisterWin32RetireCallbacks(&Callbacks); ExActivateWin32Retirement(); Registered = 1; }
}
static void RegisterRetire(void)
{
    EnsureRetireActive();
    RetireDeletes = RetireFrees = RetireDraining = 0;
    RetireWorkQueued = 0;
}
static int SyncWin32Deletes, SyncBodyOnlyFrees;
static void FakeObZero(PVOID Body)
{
    if (ExIsWin32RetirementEnabled() && ExQueueWin32Retirement(Body))
        return;
    if (ExQueryWin32RetireState(Body) == ExWin32RetireBodyOnly)
    {
        ExRetireWin32BodyOnly(Body);
        SyncBodyOnlyFrees++;
        return;
    }
    SyncWin32Deletes++;
    ExUnbindWin32Record(Body);
}
static PEX_RETIRE_QUEUE QueueOf(PEX_WIN32_REGISTRY R);
static PVOID CutoffParent[4096];
static int CutoffReleases;
static PVOID DropDuringRelease;
static void NTAPI FakeReleaseResources(PVOID Body)
{
    ULONG Resources = ExQueryWin32Resources(Body);
    PVOID Parent = CutoffParent[(int *)Body - Bodies];
    if (Body == DropDuringRelease)
    {
        DropDuringRelease = NULL;
        CHECK(ObCounts[(int *)Body - Bodies] == 2);
        ObDereferenceObject(Body);
    }
    CHECK(Irql == PASSIVE_LEVEL && !FakeAttachedNow && Resources != 0);
    CutoffReleases++;
    ExClearWin32Resource(Body, Resources);
    if (Parent != NULL) { CutoffParent[(int *)Body - Bodies] = NULL; ObDereferenceObject(Parent); }
}
static const EX_WIN32_RETIRE_CUTOFF FakeCutoff = { { NULL, FakeReleaseResources, FakeReleaseResources } };
static PEX_WIN32_REGISTRY BeginRetire(PEX_WIN32_REGISTRY R)
{
    ExCloseWin32Registry(R);
    ExWaitWin32RegistryRundown(R);
    ExBeginWin32Retirement(R);
    return R;
}
static void EndRetire(PEX_WIN32_REGISTRY R)
{
    ExEndWin32Retirement(R);
    CHECK(QueueOf(R)->Sealed);
    ExDetachWin32Registry(R);
}
static PVOID CreateCounted(PEX_WIN32_REGISTRY R, int Index, EX_WIN32_OBJECT_TYPE Type, LONG Count, ULONG Resources)
{
    PVOID B = Create(R, Index, Type);
    ObCounts[Index] = Count;
    if (Resources != 0) ExMarkWin32Resource(B, Resources);
    ExSetWin32ObjectLife(B, ExWin32LifeReady);
    return B;
}
static void ExpectOk(void (*Body)(void), const char *Name)
{
    pid_t Child;
    int Status;
    fflush(stdout);
    Child = fork();
    if (Child == 0) { Scenario = Name; Body(); _exit(0); }
    waitpid(Child, &Status, 0);
    if (!WIFEXITED(Status) || WEXITSTATUS(Status) != 0) { printf("%s: failed in its child\n", Name); exit(1); }
}
static void EndWithoutCutoffRefuses(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 70, ExWin32Desktop, 1, 4);
    CutoffReleases = FailureReports = 0;
    CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_NOT_FOUND);
    BeginRetire(R);
    CHECK(!ExEndWin32Retirement(R) && FailureReports == 1);
    CHECK(!QueueOf(R)->Sealed && ExQueryWin32RetireState(B) == ExWin32RetireLive && ExQueryWin32Resources(B) == 4);
    CHECK(CutoffReleases == 0 && RetireDeletes == 0);
}
static void EndWithoutCutoffRefusesResourceFree(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 76, ExWin32Desktop, 1, 0);
    BeginRetire(R);
    CHECK(!ExEndWin32Retirement(R));
    CHECK(!QueueOf(R)->Sealed && ExQueryWin32RetireState(B) == ExWin32RetireLive);
}
static void NTAPI LeakyReleaseDropping(PVOID Body);
static void NTAPI LeakyRelease(PVOID Body)
{
    CutoffReleases++;
    ExClearWin32Resource(Body, ExQueryWin32Resources(Body) & ~0x4u);
}
static void NTAPI LeakyReleaseDropping(PVOID Body)
{
    if (Body == DropDuringRelease)
    {
        DropDuringRelease = NULL;
        CHECK(ObCounts[(int *)Body - Bodies] == 2);
        ObDereferenceObject(Body);
        CHECK(ExQueryWin32RetireState(Body) == ExWin32RetireLive);
    }
    LeakyRelease(Body);
}
static void IncompleteCutoffRefusesSeal(void)
{
    static const EX_WIN32_RETIRE_CUTOFF Leaky = { { NULL, FakeReleaseResources, LeakyRelease } };
    PEX_WIN32_REGISTRY R = Published();
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 73, ExWin32Desktop, 1, 0x4 | 0x2);
    CutoffReleases = SyncBodyOnlyFrees = SyncWin32Deletes = FailureReports = 0;
    BeginRetire(R);
    CHECK(ExCompleteWin32Retirement(&Leaky) == STATUS_UNSUCCESSFUL && FailureReports == 1);
    CHECK(CutoffReleases == 1 && !QueueOf(R)->Sealed && ExQueryWin32Resources(B) == 0x4);
    CHECK(ExQueryWin32RetireState(B) == ExWin32RetireLive);
    CHECK(!ExSealWin32Retirement(R));
    CHECK(!ExEndWin32Retirement(R) && FailureReports == 1);
    ObDereferenceObject(B);
    CHECK(ExQueryWin32RetireState(B) == ExWin32RetireHeld && SyncBodyOnlyFrees == 0 && SyncWin32Deletes == 0);
    CHECK(RetireDeletes == 0 && RetireFrees == 0 && ExQueryWin32Resources(B) == 0x4);
}
static void LeakyReleaseWithLastReference(void)
{
    static const EX_WIN32_RETIRE_CUTOFF Leaky = { { NULL, FakeReleaseResources, LeakyReleaseDropping } };
    PEX_WIN32_REGISTRY R = Published();
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 77, ExWin32Desktop, 1, 0x4 | 0x2);
    CutoffReleases = SyncBodyOnlyFrees = SyncWin32Deletes = 0;
    DropDuringRelease = B;
    BeginRetire(R);
    CHECK(ExCompleteWin32Retirement(&Leaky) == STATUS_UNSUCCESSFUL);
    CHECK(DropDuringRelease == NULL && CutoffReleases == 1 && ObCounts[77] == 0);
    CHECK(ExQueryWin32RetireState(B) == ExWin32RetireHeld && ExQueryWin32Resources(B) == 0x4);
    CHECK(RetireDeletes == 0 && RetireFrees == 0 && SyncBodyOnlyFrees == 0 && SyncWin32Deletes == 0);
    CHECK(!ExSealWin32Retirement(R) && !QueueOf(R)->Sealed && !ExEndWin32Retirement(R));
    CHECK(ExLookupWin32Record(B) != NULL);
}
static PVOID PendingZeroBody;
static void NTAPI LeakyReleasePendingZero(PVOID Body)
{
    if (Body == PendingZeroBody)
    {
        PendingZeroBody = NULL;
        CHECK(ObCounts[(int *)Body - Bodies] == 0);
        FakeObZero(Body);
        CHECK(ExQueryWin32RetireState(Body) == ExWin32RetireQueued);
    }
    LeakyRelease(Body);
}
static void PendingZeroQueuedBeforeUnproved(void)
{
    static const EX_WIN32_RETIRE_CUTOFF Leaky = { { NULL, FakeReleaseResources, LeakyReleasePendingZero } };
    PEX_WIN32_REGISTRY R = Published();
    PEX_WIN32_RECORD Rec;
    LONG RecordRefs, QueueRefs;
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 79, ExWin32Desktop, 0, 0x4 | 0x2);
    Rec = ExLookupWin32Record(B);
    CHECK(Rec != NULL);
    RecordRefs = Rec->References;
    CutoffReleases = SyncBodyOnlyFrees = SyncWin32Deletes = 0;
    PendingZeroBody = B;
    BeginRetire(R);
    QueueRefs = QueueOf(R)->References;
    CHECK(ExCompleteWin32Retirement(&Leaky) == STATUS_UNSUCCESSFUL);
    CHECK(PendingZeroBody == NULL && CutoffReleases == 1 && RetireWorkQueued == 0);
    CHECK(ExQueryWin32RetireState(B) == ExWin32RetireHeld && ExQueryWin32Resources(B) == 0x4);
    CHECK(EXP_WIN32_RECORD_PRIVATE(Rec)->Sweep == ExpWin32SweepUnproved);
    CHECK(EXP_WIN32_RECORD_PRIVATE(Rec)->Entry.State == ExRetireEntryIdle);
    CHECK(Rec->References == RecordRefs && QueueOf(R)->References == QueueRefs);
    CHECK(RetireDeletes == 0 && RetireFrees == 0 && SyncBodyOnlyFrees == 0 && SyncWin32Deletes == 0);
    CHECK(!ExSealWin32Retirement(R) && !QueueOf(R)->Sealed && !ExEndWin32Retirement(R));
    ExDereferenceWin32Record(Rec);
}
#define GATE_OF(B, P) ExCheckWin32StationGate((B), (PEPROCESS)(P))
static void StationGatePhases(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PEX_WIN32_RECORD Prepared;
    LONG Base = FakeProcessRefs;
    PVOID B;
    FakeCurrentRegistry = R;
    B = Create(R, 90, ExWin32WindowStation);
    CHECK(FakeProcessRefs == Base + 1 && ExQueryWin32StationGate(B) == ExWin32GateClassifying);
    CHECK(GATE_OF(B, &Scenario) == STATUS_SUCCESS && GATE_OF(B, &OtherProcessTag) == STATUS_ACCESS_DENIED);
    CHECK(GATE_OF(B, &CsrProcessTag) == STATUS_ACCESS_DENIED && GATE_OF(B, NULL) == STATUS_ACCESS_DENIED);
    ExSetWin32RegistryCsr((PEPROCESS)&CsrProcessTag, TRUE);
    CHECK(FakeProcessRefs == Base + 2 && GATE_OF(B, &CsrProcessTag) == STATUS_SUCCESS);
    ExSetWin32StationGate(B, ExWin32GateStarting);
    CHECK(ExQueryWin32StationGate(B) == ExWin32GateStarting && FakeProcessRefs == Base + 2);
    CHECK(GATE_OF(B, &Scenario) == STATUS_SUCCESS && GATE_OF(B, &CsrProcessTag) == STATUS_SUCCESS);
    CHECK(GATE_OF(B, &OtherProcessTag) == STATUS_ACCESS_DENIED);
    ExSetWin32RegistryCsr((PEPROCESS)&OtherProcessTag, FALSE);
    CHECK(FakeProcessRefs == Base + 2 && GATE_OF(B, &CsrProcessTag) == STATUS_SUCCESS);
    ExSetWin32RegistryCsr((PEPROCESS)&CsrProcessTag, FALSE);
    CHECK(FakeProcessRefs == Base + 1 && GATE_OF(B, &CsrProcessTag) == STATUS_ACCESS_DENIED);
    ExSetWin32RegistryCsr((PEPROCESS)&CsrProcessTag, TRUE);
    ExSetWin32RegistryCsr((PEPROCESS)&OtherProcessTag, TRUE);
    CHECK(FakeProcessRefs == Base + 2 && GATE_OF(B, &OtherProcessTag) == STATUS_SUCCESS);
    CHECK(GATE_OF(B, &CsrProcessTag) == STATUS_ACCESS_DENIED);
    ExSetWin32ObjectLife(B, ExWin32LifeReady);
    CHECK(ExQueryWin32StationGate(B) == ExWin32GateReady && FakeProcessRefs == Base + 1);
    CHECK(GATE_OF(B, &CsrProcessTag) == STATUS_SUCCESS && GATE_OF(B, &ForeignProcessTag) == STATUS_SUCCESS);
    ExSetWin32StationGate(B, ExWin32GateDying);
    CHECK(ExQueryWin32StationGate(B) == ExWin32GateDying && FakeProcessRefs == Base + 1);
    CHECK(GATE_OF(B, &Scenario) == STATUS_ACCESS_DENIED && GATE_OF(B, &OtherProcessTag) == STATUS_ACCESS_DENIED);
    CHECK(GATE_OF(&Bodies[91], &Scenario) == STATUS_INVALID_HANDLE);
    CHECK(ExPrepareWin32Record(R, ExWin32WindowStation, &Prepared) == STATUS_SUCCESS && FakeProcessRefs == Base + 2);
    ExReleasePreparedWin32Record(Prepared);
    CHECK(FakeProcessRefs == Base + 1);
    ExUnbindWin32Record(B);
    Retire(R);
    CHECK(FakeProcessRefs == Base);
    ExDereferenceWin32Registry(R);
    FakeCurrentRegistry = NULL;
    CHECK(PoolLive == 0);
}
static void StationGateFailureAndOrphan(void)
{
    PEX_WIN32_REGISTRY R = Published();
    LONG Base = FakeProcessRefs;
    PVOID B, D, O;
    B = Create(R, 92, ExWin32WindowStation);
    D = Create(R, 93, ExWin32Desktop);
    CHECK(FakeProcessRefs == Base + 1 && ExQueryWin32StationGate(D) == ExWin32GateNone);
    ExSetWin32ObjectLife(B, ExWin32LifeFailed);
    CHECK(ExQueryWin32StationGate(B) == ExWin32GateDying && FakeProcessRefs == Base);
    CHECK(GATE_OF(B, &Scenario) == STATUS_ACCESS_DENIED);
    ExSetWin32ObjectLife(D, ExWin32LifeReady);
    CHECK(ExQueryWin32ObjectLife(D) == ExWin32LifeReady && FakeProcessRefs == Base);
    O = Create(NULL, 94, ExWin32WindowStation);
    CHECK(FakeProcessRefs == Base + 1 && ExQueryWin32StationGate(O) == ExWin32GateClassifying);
    CHECK(GATE_OF(O, &Scenario) == STATUS_SUCCESS && GATE_OF(O, &CsrProcessTag) == STATUS_ACCESS_DENIED);
    ExSetWin32StationGate(O, ExWin32GateStarting);
    CHECK(GATE_OF(O, &OtherProcessTag) == STATUS_ACCESS_DENIED);
    ExSetWin32StationGate(O, ExWin32GateDying);
    CHECK(GATE_OF(O, &Scenario) == STATUS_ACCESS_DENIED && FakeProcessRefs == Base);
    ExUnbindWin32Record(B);
    ExUnbindWin32Record(D);
    ExUnbindWin32Record(O);
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(FakeProcessRefs == Base && PoolLive == 0);
}
static void InheritedCommit(void)
{
    PEX_WIN32_REGISTRY R = Published(), Other = Published();
    PVOID Local, Foreign, LocalDesk;
    RegisterRetire();
    Local = CreateCounted(R, 95, ExWin32WindowStation, 1, 0);
    LocalDesk = CreateCounted(R, 96, ExWin32Desktop, 1, 0);
    Foreign = CreateCounted(Other, 97, ExWin32WindowStation, 1, 0);
    FakeHandleBodies[0] = Foreign;
    FakeHandleBodies[1] = Local;
    FakeHandleBodies[2] = LocalDesk;
    FakeHandleCount = 3;
    ObCounts[95]++; ObCounts[96]++; ObCounts[97]++;
    FakeConstructRegistry = R;
    FakeClosedHandles = 0;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(FakeClosedHandles == 1 && FakeHandleCount == 2 && ObCounts[97] == 1);
    CHECK(FakeHandleBodies[0] == Local && FakeHandleBodies[1] == LocalDesk && ObCounts[95] == 2 && ObCounts[96] == 2);
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(FakeClosedHandles == 1 && FakeHandleCount == 2);
    FakeConstructRegistry = Other;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(FakeClosedHandles == 3 && FakeHandleCount == 0 && ObCounts[95] == 1 && ObCounts[96] == 1);
    FakeHandleBodies[0] = Foreign;
    FakeHandleCount = 1;
    ObCounts[97]++;
    FakeConstructRegistry = NULL;
    FakeConstructStatus = STATUS_PROCESS_IS_TERMINATING;
    CHECK(ExStageWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(FakeClosedHandles == 3 && FakeHandleCount == 1 && ObCounts[97] == 2);
    CHECK(ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag));
    ExUnstageWin32InheritedHandles((PEPROCESS)&OtherProcessTag);
    CHECK(!ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag));
    FakeConstructStatus = STATUS_SUCCESS;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(FakeClosedHandles == 4 && FakeHandleCount == 0 && ObCounts[97] == 1);
    FakeConstructRegistry = R;
    FakeHandleBodies[0] = Foreign;
    FakeHandleBodies[1] = Local;
    FakeHandleCount = 2;
    ObCounts[95]++; ObCounts[97]++;
    FakeCloseStatus = STATUS_OBJECT_TYPE_MISMATCH;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_OBJECT_TYPE_MISMATCH);
    CHECK(FakeClosedHandles == 4 && FakeHandleCount == 2 && ObCounts[97] == 2 && ObCounts[95] == 2);
    FakeCloseStatus = STATUS_SUCCESS;
    FakeHandleCount = 0;
    ObCounts[95]--; ObCounts[97]--;
    ExUnbindWin32Record(Local);
    ExUnbindWin32Record(LocalDesk);
    ExUnbindWin32Record(Foreign);
    Retire(R);
    ExDereferenceWin32Registry(R);
    Retire(Other);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);
}
static void InheritedCommitInactive(void)
{
    PEX_WIN32_REGISTRY R, Other;
    PVOID Foreign;
    FixtureKeepInactive = 1;
    ExpWin32RetireActive = 0;
    R = Published();
    Other = Published();
    Foreign = Create(Other, 98, ExWin32WindowStation);
    ExSetWin32ObjectLife(Foreign, ExWin32LifeReady);
    ObCounts[98] = 2;
    FakeHandleBodies[0] = Foreign;
    FakeHandleCount = 1;
    FakeConstructRegistry = R;
    FakeClosedHandles = 0;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(FakeClosedHandles == 0 && FakeHandleCount == 1);
    ExpWin32RetireActive = 1;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(FakeClosedHandles == 0 && FakeHandleCount == 1);
    FakeHandleCount = 0;
    ExUnbindWin32Record(Foreign);
    Retire(R);
    ExDereferenceWin32Registry(R);
    Retire(Other);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);
}
static volatile LONG RundownWaitDone;
static PEX_WIN32_REGISTRY RundownWaitRegistry;
static void *RundownWaitThread(void *U)
{
    (void)U;
    ExWaitWin32RegistryRundown(RundownWaitRegistry);
    __atomic_store_n(&RundownWaitDone, 1, __ATOMIC_SEQ_CST);
    return NULL;
}
static void ParseRundownBlocksCutoff(void)
{
    PEX_WIN32_REGISTRY R = Published(), Held;
    pthread_t Waiter;
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 89, ExWin32WindowStation, 1, 0);
    FakeCurrentRegistry = R;
    CHECK(ExAcquireWin32ObjectRundown(B, &Held) == STATUS_SUCCESS && Held == R);
    ExCloseWin32Registry(R);
    RundownWaitRegistry = R;
    __atomic_store_n(&RundownWaitDone, 0, __ATOMIC_SEQ_CST);
    CHECK(pthread_create(&Waiter, NULL, RundownWaitThread, NULL) == 0);
    usleep(50000);
    CHECK(!__atomic_load_n(&RundownWaitDone, __ATOMIC_SEQ_CST));
    CHECK(ExAcquireWin32ObjectRundown(B, &Held) == STATUS_PROCESS_IS_TERMINATING && Held == NULL);
    ExReleaseWin32ObjectRundown(R);
    pthread_join(Waiter, NULL);
    CHECK(__atomic_load_n(&RundownWaitDone, __ATOMIC_SEQ_CST));
    FakeCurrentRegistry = NULL;
    ExUnbindWin32Record(B);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);
}
static void CsrSlotLifecycle(void)
{
    PEX_WIN32_REGISTRY R = Published();
    LONG Base;
    PVOID B;
    RegisterRetire();
    FakeCurrentRegistry = R;
    B = Create(R, 88, ExWin32WindowStation);
    Base = FakeProcessRefs;
    ExSetWin32RegistryCsr((PEPROCESS)&CsrProcessTag, TRUE);
    CHECK(FakeProcessRefs == Base + 1 && GATE_OF(B, &CsrProcessTag) == STATUS_SUCCESS);
    ExCloseWin32Registry(R);
    ExSetWin32RegistryCsr((PEPROCESS)&OtherProcessTag, TRUE);
    CHECK(FakeProcessRefs == Base + 1 && GATE_OF(B, &CsrProcessTag) == STATUS_SUCCESS);
    CHECK(GATE_OF(B, &OtherProcessTag) == STATUS_ACCESS_DENIED);
    ExWaitWin32RegistryRundown(R);
    ExBeginWin32Retirement(R);
    CHECK(FakeProcessRefs == Base && GATE_OF(B, &CsrProcessTag) == STATUS_ACCESS_DENIED);
    ExUnbindWin32Record(B);
    Base--;
    CHECK(ExEndWin32Retirement(R));
    ExDetachWin32Registry(R);
    CHECK(FakeProcessRefs == Base);
    FakeCurrentRegistry = NULL;
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);
}
static volatile LONG StagedSeenByOther;
static void *StagedProbeThread(void *U)
{
    __atomic_store_n(&StagedSeenByOther, ExIsWin32ProcessStaged((PEPROCESS)U) ? 1 : 2, __ATOMIC_SEQ_CST);
    return NULL;
}
static int StagedOther(PEPROCESS Process)
{
    pthread_t T;
    __atomic_store_n(&StagedSeenByOther, 0, __ATOMIC_SEQ_CST);
    CHECK(pthread_create(&T, NULL, StagedProbeThread, Process) == 0);
    pthread_join(T, NULL);
    return __atomic_load_n(&StagedSeenByOther, __ATOMIC_SEQ_CST) == 1;
}
static void InheritedStagingBoundary(void)
{
    PEX_WIN32_REGISTRY R = Published(), Other = Published();
    PVOID Foreign;
    LONG Pool;
    RegisterRetire();
    Foreign = CreateCounted(Other, 87, ExWin32WindowStation, 1, 0);
    Pool = PoolLive;
    CHECK(!ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag) && !StagedOther((PEPROCESS)&OtherProcessTag));
    CHECK(ExStageWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS && PoolLive == Pool + 1);
    CHECK(ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag));
    CHECK(ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag) && StagedOther((PEPROCESS)&OtherProcessTag));
    CHECK(!StagedOther((PEPROCESS)&ForeignProcessTag));
    FakeHandleBodies[0] = Foreign;
    FakeHandleCount = 1;
    ObCounts[87]++;
    FakeConstructRegistry = R;
    FakeCloseStatus = STATUS_OBJECT_TYPE_MISMATCH;
    FakeConstructingSearches = 0;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_OBJECT_TYPE_MISMATCH);
    CHECK(FakeConstructingSearches == 1);
    CHECK(ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag) && StagedOther((PEPROCESS)&OtherProcessTag));
    FakeCloseStatus = STATUS_SUCCESS;
    CHECK(ExCommitWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    CHECK(!ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag) && !StagedOther((PEPROCESS)&OtherProcessTag));
    CHECK(FakeHandleCount == 0 && ObCounts[87] == 1 && PoolLive == Pool);
    CHECK(ExStageWin32InheritedHandles((PEPROCESS)&OtherProcessTag) == STATUS_SUCCESS);
    ExUnstageWin32InheritedHandles((PEPROCESS)&OtherProcessTag);
    ExUnstageWin32InheritedHandles((PEPROCESS)&OtherProcessTag);
    CHECK(!ExIsWin32ProcessStaged((PEPROCESS)&OtherProcessTag) && PoolLive == Pool);
    FakeConstructRegistry = NULL;
    ExUnbindWin32Record(Foreign);
    Retire(R);
    ExDereferenceWin32Registry(R);
    Retire(Other);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);
}
static PEX_WIN32_REGISTRY GrowRegistry;
static PVOID Grown[2];
static void GrowStations(void)
{
    Grown[0] = CreateCounted(GrowRegistry, 84, ExWin32WindowStation, 1, 0);
    Grown[1] = CreateCounted(GrowRegistry, 85, ExWin32WindowStation, 1, 0);
}
static void StationSnapshotForIterator(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID Ready, Pending, Failed, Desktop, *Bodies;
    ULONG Count, I;
    LONG Refs;
    RegisterRetire();
    Ready = CreateCounted(R, 80, ExWin32WindowStation, 1, 0);
    Pending = Create(R, 81, ExWin32WindowStation);
    ObCounts[81] = 1;
    Failed = Create(R, 82, ExWin32WindowStation);
    ObCounts[82] = 1;
    ExSetWin32ObjectLife(Failed, ExWin32LifeFailed);
    Desktop = CreateCounted(R, 83, ExWin32Desktop, 1, 0);
    Refs = R->References;
    CHECK(ExAcquireWin32RegistryRundown(R) == STATUS_SUCCESS && R->Rundown.Count == 1 && R->References == Refs + 1);
    CHECK(ExReferenceWin32StationBodies(R, 0, &Bodies, &Count) == STATUS_SUCCESS && Count == 2);
    CHECK(PoolTypeOf(Bodies) == NonPagedPool);
    for (I = 0; I < Count; I++)
        CHECK(Bodies[I] == Ready || Bodies[I] == Pending);
    CHECK(ObCounts[80] == 2 && ObCounts[81] == 2 && ObCounts[82] == 1 && ObCounts[83] == 1);
    for (I = 0; I < Count; I++)
        ObDereferenceObject(Bodies[I]);
    ExFreePoolWithTag(Bodies, 0);
    GrowRegistry = R;
    PoolAllocHook = GrowStations;
    CHECK(ExReferenceWin32StationBodies(R, 0, &Bodies, &Count) == STATUS_SUCCESS && Count == 4);
    CHECK(PoolAllocHook == NULL && PoolTypeOf(Bodies) == NonPagedPool);
    for (I = 0; I < Count; I++)
        CHECK(Bodies[I] == Ready || Bodies[I] == Pending || Bodies[I] == Grown[0] || Bodies[I] == Grown[1]);
    CHECK(ObCounts[80] == 2 && ObCounts[81] == 2 && ObCounts[82] == 1 && ObCounts[83] == 1 && ObCounts[84] == 2 && ObCounts[85] == 2);
    for (I = 0; I < Count; I++)
        ObDereferenceObject(Bodies[I]);
    ExFreePoolWithTag(Bodies, 0);
    ExReleaseWin32ObjectRundown(R);
    CHECK(R->Rundown.Count == 0 && R->References == Refs + 2);
    ExCloseWin32Registry(R);
    CHECK(ExAcquireWin32RegistryRundown(R) == STATUS_PROCESS_IS_TERMINATING && R->References == Refs + 2);
    ExWaitWin32RegistryRundown(R);
    ExUnbindWin32Record(Ready);
    ExUnbindWin32Record(Pending);
    ExUnbindWin32Record(Failed);
    ExUnbindWin32Record(Desktop);
    ExUnbindWin32Record(Grown[0]);
    ExUnbindWin32Record(Grown[1]);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);
}
static void ParseRundownOutlivesNestedPin(void)
{
    PEX_WIN32_REGISTRY R = Published(), Other = Published(), Held;
    EX_WIN32_PIN Pin;
    LONG Refs;
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 99, ExWin32WindowStation, 1, 0);
    FakeCurrentRegistry = Other;
    CHECK(ExAcquireWin32ObjectRundown(B, &Held) == STATUS_ACCESS_DENIED && Held == NULL);
    FakeCurrentRegistry = R;
    Refs = R->References;
    CHECK(ExAcquireWin32ObjectRundown(B, &Held) == STATUS_SUCCESS && Held == R && R->References == Refs + 1);
    CHECK(R->Rundown.Count == 1 && IsListEmpty(&R->Admitted));
    CHECK(ExAdmitWin32ObjectUse(B, &Pin) == STATUS_SUCCESS && Pin.Owner == NULL && Pin.Depth == 1);
    ExReleaseWin32ObjectRundown(Held);
    CHECK(R->Rundown.Count == 1 && R->References == Refs + 1);
    ExReleaseWin32Pin(&Pin);
    CHECK(R->Rundown.Count == 0 && R->References == Refs && IsListEmpty(&R->Admitted));
    ExCloseWin32Registry(R);
    CHECK(ExAcquireWin32ObjectRundown(B, &Held) == STATUS_PROCESS_IS_TERMINATING && Held == NULL);
    CHECK(R->Rundown.Count == 0 && R->References == Refs);
    ExWaitWin32RegistryRundown(R);
    FakeCurrentRegistry = NULL;
    ExUnbindWin32Record(B);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    Retire(Other);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);
}
static void LeakyDrainDelete(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 78, ExWin32Desktop, 1, 0x8);
    LeakyDeleteBody = 78;
    BeginRetire(R);
    ExFenceRetireQueue(QueueOf(R));
    ObDereferenceObject(B);
    CHECK(ExQueryWin32RetireState(B) == ExWin32RetireQueued);
    CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_UNSUCCESSFUL);
    CHECK(RetireDeletes == 1 && RetireFrees == 0 && ExQueryWin32RetireState(B) == ExWin32RetireHeld);
    CHECK(ExQueryWin32Resources(B) == 0x8 && ExLookupWin32Record(B) != NULL && !QueueOf(R)->Sealed);
    CHECK(!ExEndWin32Retirement(R));
}
static void MissingReleaserFails(void)
{
    static const EX_WIN32_RETIRE_CUTOFF NoDesktop = { { NULL, FakeReleaseResources, NULL } };
    PEX_WIN32_REGISTRY R = Published();
    PVOID B;
    RegisterRetire();
    B = CreateCounted(R, 74, ExWin32Desktop, 1, 0x1);
    BeginRetire(R);
    CHECK(ExCompleteWin32Retirement(&NoDesktop) == STATUS_UNSUCCESSFUL);
    CHECK(!QueueOf(R)->Sealed && ExQueryWin32Resources(B) == 0x1 && ExQueryWin32RetireState(B) == ExWin32RetireLive);
}
static void ResourcesAtBodyOnly(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID B = CreateCounted(R, 71, ExWin32Desktop, 1, 0);
    RegisterRetire();
    BeginRetire(R);
    CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
    ExMarkWin32Resource(B, 2);
    ObDereferenceObject(B);
}
static PEX_RETIRE_QUEUE QueueOf(PEX_WIN32_REGISTRY R) { return &EXP_WIN32_REGISTRY_PRIVATE(R)->Queue; }
static void RunWorker(PEX_WIN32_REGISTRY R) { QueueOf(R)->WorkItem.WorkerRoutine(QueueOf(R)->WorkItem.Parameter); }
static PEX_WIN32_REGISTRY GapRegistry;
static volatile int FenceDone;
static LONG GapBase;
static void *FenceThread(void *U) { (void)U; ExFenceRetireQueue(QueueOf(GapRegistry)); __atomic_store_n(&FenceDone, 1, __ATOMIC_SEQ_CST); return NULL; }
static pthread_t GapFence;
static void ScheduleGapHook(PVOID Registry, int Point)
{
    CHECK(Point == 1 && Registry == GapRegistry);
    CHECK(GapRegistry->References == GapBase + 2);
    CHECK(QueueOf(GapRegistry)->References == 3 && QueueOf(GapRegistry)->Scheduled && QueueOf(GapRegistry)->Outstanding == 1);
    CHECK(RetireWorkQueued == 0);
    FenceDone = 0;
    pthread_create(&GapFence, NULL, FenceThread, NULL);
    usleep(20000);
    CHECK(!__atomic_load_n(&FenceDone, __ATOMIC_SEQ_CST));
}
static PVOID NestedParent;
static PVOID NestedChild;
static PVOID DeleteOrder[4];
static void NTAPI NestedRetireDelete(PVOID Body, BOOLEAN Draining)
{
    FakeRetireDelete(Body, Draining);
    DeleteOrder[RetireDeletes - 1] = Body;
    if (Body == NestedChild)
        CHECK(ExQueueWin32Retirement(NestedParent));
}
static volatile int RaceGo;
static volatile LONG RaceQueued, RaceSealed;
static PEX_WIN32_REGISTRY RaceRegistry;
static PVOID RaceBody;
static void *RaceQueueThread(void *U) { (void)U; while (!__atomic_load_n(&RaceGo, __ATOMIC_SEQ_CST)) { } RaceQueued = ExQueueWin32Retirement(RaceBody); return NULL; }
static void *RaceSealThread(void *U) { (void)U; while (!__atomic_load_n(&RaceGo, __ATOMIC_SEQ_CST)) { } RaceSealed = ExSealWin32Retirement(RaceRegistry); return NULL; }
static void DoubleQueue(void) { PEX_WIN32_REGISTRY R = Published(); PVOID B = Create(R, 30, ExWin32Desktop); RegisterRetire(); ExQueueWin32Retirement(B); ExQueueWin32Retirement(B); }
static void UnbindQueued(void) { PEX_WIN32_REGISTRY R = Published(); PVOID B = Create(R, 31, ExWin32Desktop); RegisterRetire(); ExQueueWin32Retirement(B); ExUnbindWin32Record(B); }
static void DetachLiveAfterSeal(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID B = Create(R, 32, ExWin32Desktop);
    ExCloseWin32Registry(R);
    ExWaitWin32RegistryRundown(R);
    ExFenceRetireQueue(QueueOf(R));
    CHECK(ExSealWin32Retirement(R));
    EXP_WIN32_RECORD_PRIVATE(ExLookupWin32Record(B))->Retire = ExWin32RetireLive;
    ExDetachWin32Registry(R);
}
static void DetachQueuedUnsealed(void)
{
    PEX_WIN32_REGISTRY R = Published();
    PVOID B = Create(R, 33, ExWin32Desktop);
    RegisterRetire();
    ExCloseWin32Registry(R);
    ExWaitWin32RegistryRundown(R);
    ExFenceRetireQueue(QueueOf(R));
    CHECK(ExQueueWin32Retirement(B));
    ExDetachWin32Registry(R);
}
static void DoubleBind(void) { PEX_WIN32_REGISTRY R = Published(); Create(R, 1, ExWin32Desktop); Create(R, 1, ExWin32Desktop); }
static void MissingLookup(void) { ExQueryWin32Resources(&Bodies[7]); }
static void DoubleMark(void) { PEX_WIN32_REGISTRY R = Published(); PVOID B = Create(R, 2, ExWin32Desktop); ExMarkWin32Resource(B, 4); ExMarkWin32Resource(B, 4); }
static void ClearUnset(void) { PEX_WIN32_REGISTRY R = Published(); PVOID B = Create(R, 3, ExWin32Desktop); ExClearWin32Resource(B, 8); }
static void FreeWithRecord(void) { PEX_WIN32_REGISTRY R = Published(); Create(R, 4, ExWin32Desktop); Retire(R); ExDereferenceWin32Registry(R); ExDereferenceWin32Registry(R); }
static void WaitWhileAdmitted(void) { EX_WIN32_PIN P; PEX_WIN32_REGISTRY R = Published(); CHECK(ExAdmitWin32Registry(R, &P) == STATUS_SUCCESS); ExCloseWin32Registry(R); ExWaitWin32RegistryRundown(R); }
static void AttachedPrepare(void) { PEX_WIN32_RECORD Rec; EX_WIN32_PIN P; FakeAttached = 1; ExPrepareWin32SessionRecord(ExWin32Desktop, &Rec, &P); }
static void SecondClose(void) { PEX_WIN32_REGISTRY R = Published(); ExCloseWin32Registry(R); ExCloseWin32Registry(R); }
static void PublishUnconsumed(void) { PEX_WIN32_REGISTRY R; ExCreateWin32Registry(1, &R); FakeClaimWin32Registry(R, &SessionToken, 7); ExPublishWin32Registry(R); }

static void DetachUnconsumed(void) { PEX_WIN32_REGISTRY R; ExCreateWin32Registry(1, &R); FakeClaimWin32Registry(R, &SessionToken, 7); ExCloseWin32Registry(R); ExDetachWin32Registry(R); }
static void DetachPublished(void) { PEX_WIN32_REGISTRY R = Published(); ExDetachWin32Registry(R); }
static void LifeTwice(void) { PEX_WIN32_REGISTRY R = Published(); PVOID B = Create(R, 5, ExWin32Desktop); ExSetWin32ObjectLife(B, ExWin32LifeReady); ExSetWin32ObjectLife(B, ExWin32LifeFailed); }
static PEX_WIN32_REGISTRY Shared;
static volatile LONG Go, ConsumeWins;
static void *ConsumeThread(void *U) { (void)U; while (!__atomic_load_n(&Go, __ATOMIC_SEQ_CST)) usleep(10); if (ExConsumeWin32Claim(Shared)) InterlockedIncrement(&ConsumeWins); return NULL; }

static void *ChurnThread(void *U)
{
    int Base = (int)(intptr_t)U, i, Round;
    Irql = PASSIVE_LEVEL;
    for (Round = 0; Round < 200; Round++)
    {
        for (i = 0; i < 64; i++) Create(Shared, Base + i, (i & 1) ? ExWin32Desktop : ExWin32WindowStation);
        for (i = 0; i < 64; i++)
        {
            PEX_WIN32_RECORD Rec = ExLookupWin32Record(&Bodies[Base + i]);
            CHECK(Rec != NULL && Rec->Body == &Bodies[Base + i] && Rec->Registry == Shared);
            ExMarkWin32Resource(&Bodies[Base + i], 1);
            ExDereferenceWin32Record(Rec);
        }
        for (i = 0; i < 64; i++) { ExClearWin32Resource(&Bodies[Base + i], 1); ExUnbindWin32Record(&Bodies[Base + i]); }
    }
    return NULL;
}

static PVOID ReaperBody;
static int ReaperResources;
static void *ReaperThread(void *U) { (void)U; Irql = PASSIVE_LEVEL; ReaperResources = (int)ExQueryWin32Resources(ReaperBody); ExUnbindWin32Record(ReaperBody); return NULL; }

static volatile LONG AdmitHeld, AdmitRelease, WaitDone;
static void *AdmittedThread(void *U)
{
    EX_WIN32_PIN P, Nested;
    (void)U;
    Irql = PASSIVE_LEVEL;
    CHECK(ExAdmitWin32Registry(Shared, &P) == STATUS_SUCCESS);
    __atomic_store_n(&AdmitHeld, 1, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&AdmitRelease, __ATOMIC_SEQ_CST)) usleep(1000);
    CHECK(ExQueryWin32RegistryState(Shared) == ExWin32RegistryClosing);
    CHECK(ExAdmitWin32Registry(Shared, &Nested) == STATUS_SUCCESS);
    CHECK(Nested.Owner == &P && P.Depth == 2);
    ExReleaseWin32Pin(&Nested);
    CHECK(P.Depth == 1);
    ExReleaseWin32Pin(&P);
    return NULL;
}
static void *RundownThread(void *U) { (void)U; Irql = PASSIVE_LEVEL; ExWaitWin32RegistryRundown(Shared); __atomic_store_n(&WaitDone, 1, __ATOMIC_SEQ_CST); return NULL; }

int main(void)
{
    PEX_WIN32_REGISTRY R, Other;
    PEX_WIN32_RECORD Record, Held;
    EX_WIN32_PIN Pin;
    pthread_t Threads[8], A, W;
    PVOID B;
    int i;

    ExpInitializeWin32Index();

    Reset("retire-disabled-cutoff-is-not-supported");
    {
        static const EX_WIN32_RETIRE_CUTOFF Cutoff = { { NULL, NULL, NULL } };
        EX_WIN32_PIN UsePin;
        CHECK(!ExIsWin32RetirementEnabled());
        CHECK(ExCompleteWin32Retirement(&Cutoff) == STATUS_NOT_SUPPORTED);
        FixtureKeepInactive = 1;
        R = Published();
        FixtureKeepInactive = 0;
        B = Create(R, 60, ExWin32Desktop);
        FakeCurrentRegistry = NULL;
        CHECK(ExAdmitWin32ObjectUse(B, &UsePin) == STATUS_SUCCESS && UsePin.Registry == NULL);
        CHECK(!ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        EnsureRetireActive();
        CHECK(ExIsWin32RetirementEnabled());
        Other = Published();
        CHECK(EXP_WIN32_REGISTRY_PRIVATE(Other)->Participating && !EXP_WIN32_REGISTRY_PRIVATE(R)->Participating);
        FakeCurrentRegistry = Other;
        CHECK(ExAdmitWin32ObjectUse(B, &UsePin) == STATUS_SUCCESS && UsePin.Registry == NULL);
        CHECK(!ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        CHECK(!ExQueueWin32Retirement(B) && ExQueryWin32RetireState(B) == ExWin32RetireLive);
        FakeCurrentRegistry = NULL;
        Retire(Other);
        ExDereferenceWin32Registry(Other);
        ExCloseWin32Registry(R);
        ExWaitWin32RegistryRundown(R);
        ExBeginWin32Retirement(R);
        CHECK(ExCompleteWin32Retirement(&Cutoff) == STATUS_NOT_SUPPORTED);
        CHECK(ExEndWin32Retirement(R));
        CHECK(!QueueOf(R)->Sealed && !QueueOf(R)->TransferRequested && ExQueryWin32RetireState(B) == ExWin32RetireLive);
        CHECK(QueueOf(R)->References == 1);
        ExDetachWin32Registry(R);
        ExUnbindWin32Record(B);
        ExDereferenceWin32Registry(R);
        CHECK(PoolLive == 0);
    }

    Reset("lifetime-record-outlives-session");
    R = Published();
    B = Create(R, 10, ExWin32Desktop);
    Held = ExLookupWin32Record(B);
    CHECK(Held != NULL && R->Bound[ExWin32Desktop] == 1);
    Retire(R);
    CHECK(ExQueryWin32RegistryState(R) == ExWin32RegistryDetached && R->MmSession == NULL);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 2);
    ExUnbindWin32Record(B);
    CHECK(PoolLive == 2);
    ExDereferenceWin32Record(Held);
    CHECK(PoolLive == 0);

    Reset("lifetime-registry-before-records");
    R = Published();
    B = Create(R, 11, ExWin32WindowStation);
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 2 && ExQueryWin32Resources(B) == 0);
    ExUnbindWin32Record(B);
    CHECK(PoolLive == 0);

    Reset("prepare-allocation-failure");
    R = Published();
    PoolFailAfter = 0;
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_INSUFFICIENT_RESOURCES && Record == NULL);
    PoolFailAfter = -1;
    CHECK(R->References == 2 && R->Prepared == 0);
    Retire(R); ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("create-object-failure-releases-prepared");
    R = Published();
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_SUCCESS);
    CHECK(R->Prepared == 1 && R->References == 3);
    ExReleasePreparedWin32Record(Record);
    CHECK(R->Prepared == 0 && R->References == 2);
    Retire(R); ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("deferred-delete-empty-body");
    R = Published();
    ReaperBody = Create(R, 12, ExWin32Desktop);
    pthread_create(&A, NULL, ReaperThread, NULL);
    pthread_join(A, NULL);
    CHECK(ReaperResources == 0 && R->Bound[ExWin32Desktop] == 0);
    Retire(R); ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("resources-rollback-once");
    R = Published();
    B = Create(R, 13, ExWin32Desktop);
    ExMarkWin32Resource(B, 1); ExMarkWin32Resource(B, 2); ExMarkWin32Resource(B, 4);
    ExClearWin32Resource(B, 2);
    CHECK(ExQueryWin32Resources(B) == 5);
    ExUnbindWin32Record(B);
    Retire(R); ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("unmanaged-record");
    CHECK(ExPrepareWin32Record(NULL, ExWin32WindowStation, &Record) == STATUS_SUCCESS);
    CHECK(ExBindWin32Record(Record, &Bodies[14]) == STATUS_SUCCESS);
    CHECK(ExLookupWin32Record(&Bodies[14]) == Record && Record->References == 2 && Record->Registry == NULL);
    ExDereferenceWin32Record(Record);
    ExUnbindWin32Record(&Bodies[14]);
    CHECK(PoolLive == 0);

    Reset("index-churn");
    Shared = Published();
    for (i = 0; i < 8; i++) pthread_create(&Threads[i], NULL, ChurnThread, (void *)(intptr_t)(100 + i * 64));
    for (i = 0; i < 8; i++) pthread_join(Threads[i], NULL);
    CHECK(Shared->Bound[ExWin32Desktop] == 0 && Shared->Bound[ExWin32WindowStation] == 0 && IsListEmpty(&Shared->Records));
    Retire(Shared); ExDereferenceWin32Registry(Shared);
    CHECK(PoolLive == 0);

    Reset("claim-outcomes");
    CHECK(ExCreateWin32Registry(5, &R) == STATUS_SUCCESS);
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(FakeClaimWin32Registry(R, &SessionToken, 7) == STATUS_SUCCESS);
    CHECK(FakeClaimWin32Registry(R, &SessionToken, 7) == STATUS_IMAGE_ALREADY_LOADED);
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_RETRY);
    CHECK(ExAdmitWin32Registry(R, &Pin) == STATUS_RETRY);
    CHECK(ExConsumeWin32Claim(R) && !ExConsumeWin32Claim(R));
    ExCloseWin32Registry(R);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("claim-consumed-once-under-race");
    for (i = 0; i < 50; i++)
    {
        pthread_t C[4];
        int j;
        CHECK(ExCreateWin32Registry(6, &Shared) == STATUS_SUCCESS);
        CHECK(FakeClaimWin32Registry(Shared, &SessionToken, 7) == STATUS_SUCCESS);
        __atomic_store_n(&Go, 0, __ATOMIC_SEQ_CST); __atomic_store_n(&ConsumeWins, 0, __ATOMIC_SEQ_CST);
        for (j = 0; j < 4; j++) pthread_create(&C[j], NULL, ConsumeThread, NULL);
        __atomic_store_n(&Go, 1, __ATOMIC_SEQ_CST);
        for (j = 0; j < 4; j++) pthread_join(C[j], NULL);
        CHECK(__atomic_load_n(&ConsumeWins, __ATOMIC_SEQ_CST) == 1);
        ExCloseWin32Registry(Shared);
        ExDetachWin32Registry(Shared);
        ExDereferenceWin32Registry(Shared);
    }
    CHECK(PoolLive == 0);

    Reset("new-registry-never-claimed");
    CHECK(ExCreateWin32Registry(7, &Other) == STATUS_SUCCESS);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);

    Reset("gate-closing-borrow-and-rundown");
    Shared = Published();
    __atomic_store_n(&AdmitHeld, 0, __ATOMIC_SEQ_CST); __atomic_store_n(&AdmitRelease, 0, __ATOMIC_SEQ_CST); __atomic_store_n(&WaitDone, 0, __ATOMIC_SEQ_CST);
    pthread_create(&A, NULL, AdmittedThread, NULL);
    while (!__atomic_load_n(&AdmitHeld, __ATOMIC_SEQ_CST)) usleep(1000);
    ExCloseWin32Registry(Shared);
    CHECK(ExAdmitWin32Registry(Shared, &Pin) == STATUS_PROCESS_IS_TERMINATING);
    pthread_create(&W, NULL, RundownThread, NULL);
    usleep(50000);
    CHECK(!__atomic_load_n(&WaitDone, __ATOMIC_SEQ_CST));
    __atomic_store_n(&AdmitRelease, 1, __ATOMIC_SEQ_CST);
    pthread_join(A, NULL);
    pthread_join(W, NULL);
    CHECK(__atomic_load_n(&WaitDone, __ATOMIC_SEQ_CST) && IsListEmpty(&Shared->Admitted));
    ExDetachWin32Registry(Shared);
    ExDereferenceWin32Registry(Shared);
    CHECK(PoolLive == 0);

    Reset("gate-admitted-thread-exit");
    Shared = Published();
    __atomic_store_n(&AdmitHeld, 0, __ATOMIC_SEQ_CST); __atomic_store_n(&AdmitRelease, 0, __ATOMIC_SEQ_CST);
    pthread_create(&A, NULL, AdmittedThread, NULL);
    while (!__atomic_load_n(&AdmitHeld, __ATOMIC_SEQ_CST)) usleep(1000);
    ExCloseWin32Registry(Shared);
    __atomic_store_n(&AdmitRelease, 1, __ATOMIC_SEQ_CST);
    pthread_join(A, NULL);
    ExWaitWin32RegistryRundown(Shared);
    CHECK(Shared->Rundown.Count == 0 && IsListEmpty(&Shared->Admitted));
    ExDetachWin32Registry(Shared);
    ExDereferenceWin32Registry(Shared);
    CHECK(PoolLive == 0);

    Reset("bind-after-closing");
    R = Published();
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_SUCCESS);
    ExCloseWin32Registry(R);
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Held) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(ExBindWin32Record(Record, &Bodies[15]) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(ExQueryWin32Resources(&Bodies[15]) == 0);
    ExUnbindWin32Record(&Bodies[15]);
    ExWaitWin32RegistryRundown(R);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("ending-wins-before-publish");
    CHECK(ExCreateWin32Registry(8, &R) == STATUS_SUCCESS);
    CHECK(FakeClaimWin32Registry(R, &SessionToken, 7) == STATUS_SUCCESS);
    ExCloseWin32Registry(R);
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(ExAdmitWin32Registry(R, &Pin) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(R->MmSession != NULL && R->References == 2);
    CHECK(ExConsumeWin32Claim(R));
    ExDetachWin32Registry(R);
    CHECK(R->MmSession == NULL && R->References == 1);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("published-teardown-by-winner");
    R = Published();
    B = Create(R, 16, ExWin32Desktop);
    CHECK(!ExConsumeWin32Claim(R));
    Retire(R);
    ExDereferenceWin32Registry(R);
    ExUnbindWin32Record(B);
    CHECK(PoolLive == 0);

    Reset("creation-pin-across-closing");
    Shared = R = Published();
    CHECK(ExAdmitWin32Registry(R, &Pin) == STATUS_SUCCESS);
    CHECK(ExPrepareWin32Record(R, ExWin32Desktop, &Record) == STATUS_SUCCESS);
    CHECK(ExBindWin32Record(Record, &Bodies[17]) == STATUS_SUCCESS);
    ExCloseWin32Registry(R);
    __atomic_store_n(&WaitDone, 0, __ATOMIC_SEQ_CST);
    pthread_create(&W, NULL, RundownThread, NULL);
    usleep(50000);
    CHECK(!__atomic_load_n(&WaitDone, __ATOMIC_SEQ_CST));
    ExMarkWin32Resource(&Bodies[17], 1);
    ExMarkWin32Resource(&Bodies[17], 2);
    ExReleaseWin32Pin(&Pin);
    pthread_join(W, NULL);
    CHECK(__atomic_load_n(&WaitDone, __ATOMIC_SEQ_CST) && ExQueryWin32Resources(&Bodies[17]) == 3);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    ExUnbindWin32Record(&Bodies[17]);
    CHECK(PoolLive == 0);

    Reset("lifecycle-separate-from-resources");
    R = Published();
    B = Create(R, 18, ExWin32Desktop);
    CHECK(ExQueryWin32ObjectLife(B) == ExWin32LifeConstructing && ExQueryWin32Resources(B) == 0);
    ExMarkWin32Resource(B, 1);
    ExMarkWin32Resource(B, 2);
    ExSetWin32ObjectLife(B, ExWin32LifeFailed);
    CHECK(ExQueryWin32ObjectLife(B) == ExWin32LifeFailed && ExQueryWin32Resources(B) == 3);
    ExClearWin32Resource(B, 2);
    CHECK(ExQueryWin32ObjectLife(B) == ExWin32LifeFailed && ExQueryWin32Resources(B) == 1);
    ExUnbindWin32Record(B);
    B = Create(R, 19, ExWin32Desktop);
    ExMarkWin32Resource(B, 1);
    ExSetWin32ObjectLife(B, ExWin32LifeReady);
    CHECK(ExQueryWin32ObjectLife(B) == ExWin32LifeReady && ExQueryWin32Resources(B) == 1);
    ExUnbindWin32Record(B);
    Retire(R); ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("session-record-managed-and-unmanaged");
    FakeCurrentRegistry = NULL; FakeLookupStatus = STATUS_SUCCESS;
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_SUCCESS);
    CHECK(Record->Registry == NULL && Pin.Registry == NULL);
    ExReleaseWin32Pin(&Pin);
    ExReleasePreparedWin32Record(Record);
    R = Published();
    FakeCurrentRegistry = R;
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_SUCCESS);
    CHECK(Record->Registry == R && Pin.Registry == R && Pin.Depth == 1 && !IsListEmpty(&R->Admitted));
    CHECK(ExBindWin32Record(Record, &Bodies[20]) == STATUS_SUCCESS);
    ExReleaseWin32Pin(&Pin);
    CHECK(IsListEmpty(&R->Admitted) && R->Rundown.Count == 0);
    ExUnbindWin32Record(&Bodies[20]);
    FakeLookupStatus = STATUS_RETRY;
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_RETRY && Record == NULL && Pin.Registry == NULL);
    FakeLookupStatus = STATUS_PROCESS_IS_TERMINATING;
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_PROCESS_IS_TERMINATING && Record == NULL);
    FakeLookupStatus = STATUS_SUCCESS;
    ExCloseWin32Registry(R);
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_PROCESS_IS_TERMINATING && Record == NULL && Pin.Registry == NULL);
    FakeCurrentRegistry = NULL;
    ExWaitWin32RegistryRundown(R);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("embedded-retire-queue");
    R = Published();
    {
        PEX_WIN32_REGISTRY_PRIVATE Private = EXP_WIN32_REGISTRY_PRIVATE(R);
        PEX_WIN32_RECORD_PRIVATE RecordPrivate;
        BOOLEAN Schedule = TRUE;
        LONG Before = R->References;
        KIRQL Old;

        CHECK(Private->Queue.Lock == &R->Lock && Private->Queue.Owner == ExpWin32RetireQueueOwner);
        ExReferenceRetireQueue(&Private->Queue);
        CHECK(R->References == Before + 1 && Private->Queue.References == 2);
        ExDereferenceRetireQueue(&Private->Queue);
        CHECK(R->References == Before && Private->Queue.References == 1);
        FakeCurrentRegistry = R;
        CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_SUCCESS);
        RecordPrivate = EXP_WIN32_RECORD_PRIVATE(Record);
        CHECK(RecordPrivate->Entry.State == ExRetireEntryIdle && RecordPrivate->Retire == ExWin32RetireLive);
        CHECK(ExBindWin32Record(Record, &Bodies[22]) == STATUS_SUCCESS);
        ExFenceRetireQueue(&Private->Queue);
        CHECK(ExSealRetireQueue(&Private->Queue));
        KeAcquireSpinLock(&R->Lock, &Old);
        CHECK(!ExInsertRetireQueueLocked(&Private->Queue, &RecordPrivate->Entry, &Schedule) && !Schedule);
        KeReleaseSpinLock(&R->Lock, Old);
        CHECK(RecordPrivate->Entry.State == ExRetireEntryIdle && R->References == Before + 2);
        ExSetWin32ObjectLife(&Bodies[22], ExWin32LifeReady);
        ExUnbindWin32Record(&Bodies[22]);
        ExReleaseWin32Pin(&Pin);
        FakeCurrentRegistry = NULL;
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-worker-claims-and-completes");
    R = Published();
    {
        PVOID B = Create(R, 40, ExWin32Desktop);
        LONG Live = PoolLive;
        RegisterRetire();
        ExSetWin32ObjectLife(B, ExWin32LifeReady);
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireLive);
        CHECK(ExQueueWin32Retirement(B));
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireQueued && RetireWorkQueued == 1);
        CHECK(R->Bound[ExWin32Desktop] == 1 && RetireDeletes == 0);
        RunWorker(R);
        CHECK(RetireDeletes == 1 && RetireFrees == 1 && !RetireDraining && RetireLastBody == B);
        CHECK(ExLookupWin32Record(B) == NULL && R->Bound[ExWin32Desktop] == 0 && PoolLive == Live - 1);
        CHECK(QueueOf(R)->References == 1 && QueueOf(R)->Outstanding == 0);
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-drain-claims-and-completes");
    R = Published();
    {
        PVOID B = Create(R, 41, ExWin32Desktop);
        RegisterRetire();
        ExCloseWin32Registry(R);
        ExWaitWin32RegistryRundown(R);
        ExFenceRetireQueue(QueueOf(R));
        CHECK(ExQueueWin32Retirement(B));
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireQueued && RetireWorkQueued == 0);
        CHECK(!ExSealWin32Retirement(R));
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireQueued);
        CHECK(ExDrainRetireQueue(QueueOf(R)) == 1);
        CHECK(RetireDeletes == 1 && RetireFrees == 1 && RetireDraining && ExLookupWin32Record(B) == NULL);
        CHECK(ExSealWin32Retirement(R));
        ExDetachWin32Registry(R);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-seal-publishes-body-only");
    R = Published();
    {
        PVOID B1 = Create(R, 42, ExWin32Desktop);
        PVOID B2 = Create(R, 43, ExWin32WindowStation);
        RegisterRetire();
        ExCloseWin32Registry(R);
        ExWaitWin32RegistryRundown(R);
        ExFenceRetireQueue(QueueOf(R));
        CHECK(ExDrainRetireQueue(QueueOf(R)) == 0);
        CHECK(ExSealWin32Retirement(R));
        CHECK(ExQueryWin32RetireState(B1) == ExWin32RetireBodyOnly);
        CHECK(ExQueryWin32RetireState(B2) == ExWin32RetireBodyOnly);
        CHECK(!ExQueueWin32Retirement(B1) && RetireWorkQueued == 0 && QueueOf(R)->References == 1);
        CHECK(ExQueryWin32RetireState(B1) == ExWin32RetireBodyOnly && RetireDeletes == 0);
        ExDetachWin32Registry(R);
        CHECK(!ExQueueWin32Retirement(B2) && ExQueryWin32RetireState(B2) == ExWin32RetireBodyOnly);
        ExUnbindWin32Record(B1);
        ExUnbindWin32Record(B2);
        CHECK(RetireDeletes == 0 && RetireFrees == 0);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-unmanaged-body-is-not-queued");
    {
        PEX_WIN32_RECORD Unmanaged;
        RegisterRetire();
        CHECK(!ExQueueWin32Retirement(&Bodies[44]));
        CHECK(ExPrepareWin32Record(NULL, ExWin32Desktop, &Unmanaged) == STATUS_SUCCESS);
        CHECK(ExBindWin32Record(Unmanaged, &Bodies[45]) == STATUS_SUCCESS);
        CHECK(!ExQueueWin32Retirement(&Bodies[45]) && ExQueryWin32RetireState(&Bodies[45]) == ExWin32RetireLive);
        ExUnbindWin32Record(&Bodies[45]);
    }
    CHECK(PoolLive == 0);

    Reset("retire-insert-schedule-gap-holds-registry-and-fence");
    R = Published();
    {
        PVOID B = Create(R, 50, ExWin32Desktop);
        RegisterRetire();
        GapRegistry = R;
        GapBase = R->References;
        Win32RetireHook = ScheduleGapHook;
        CHECK(ExQueueWin32Retirement(B));
        Win32RetireHook = NULL;
        CHECK(RetireWorkQueued == 1 && !__atomic_load_n(&FenceDone, __ATOMIC_SEQ_CST));
        RunWorker(R);
        pthread_join(GapFence, NULL);
        CHECK(FenceDone && RetireDeletes == 0 && R->References == GapBase + 1);
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireQueued);
        ExCloseWin32Registry(R);
        ExWaitWin32RegistryRundown(R);
        CHECK(ExDrainRetireQueue(QueueOf(R)) == 1);
        CHECK(RetireDeletes == 1 && RetireFrees == 1 && RetireDraining);
        CHECK(R->References == GapBase - 1 && QueueOf(R)->References == 1 && QueueOf(R)->WakeQueued == ExRetireWakeIdle);
        CHECK(ExSealWin32Retirement(R));
        ExDetachWin32Registry(R);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-wake-item-held-across-fence");
    R = Published();
    {
        PVOID B = Create(R, 51, ExWin32Desktop);
        LONG Base = R->References;
        RegisterRetire();
        GapRegistry = R;
        PEX_WIN32_RECORD Held = ExLookupWin32Record(B);
        ExSignalRetireWake(QueueOf(R), &EXP_WIN32_RECORD_PRIVATE(Held)->Entry);
        CHECK(QueueOf(R)->WakeQueued == ExRetireWakeQueued && R->References == Base + 1 && RetireWorkQueued == 1);
        FenceDone = 0;
        pthread_create(&GapFence, NULL, FenceThread, NULL);
        usleep(20000);
        CHECK(!__atomic_load_n(&FenceDone, __ATOMIC_SEQ_CST));
        QueueOf(R)->WakeItem.WorkerRoutine(QueueOf(R)->WakeItem.Parameter);
        pthread_join(GapFence, NULL);
        CHECK(FenceDone && QueueOf(R)->WakeQueued == ExRetireWakeIdle && R->References == Base);
        CHECK(QueueOf(R)->References == 1 && RetireDeletes == 0);
        EXP_WIN32_RECORD_PRIVATE(Held)->Entry.WakeFired = 0;
        ExDereferenceWin32Record(Held);
        ExCloseWin32Registry(R);
        ExWaitWin32RegistryRundown(R);
        CHECK(ExDrainRetireQueue(QueueOf(R)) == 0 && ExSealWin32Retirement(R));
        ExDetachWin32Registry(R);
        ExUnbindWin32Record(B);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-claim-while-record-referenced");
    R = Published();
    {
        PVOID B = Create(R, 52, ExWin32Desktop);
        PEX_WIN32_RECORD Held = ExLookupWin32Record(B);
        LONG Live;
        RegisterRetire();
        CHECK(ExQueueWin32Retirement(B));
        RunWorker(R);
        Live = PoolLive;
        CHECK(RetireDeletes == 1 && RetireFrees == 1 && ExLookupWin32Record(B) == NULL);
        CHECK(Held->State == ExWin32RecordUnbound && EXP_WIN32_RECORD_PRIVATE(Held)->Retire == ExWin32RetireClaimed);
        CHECK(EXP_WIN32_RECORD_PRIVATE(Held)->Entry.State == ExRetireEntryIdle && Held->References == 1);
        ExDereferenceWin32Record(Held);
        CHECK(PoolLive == Live - 1);
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-parent-reaches-zero-during-child-cleanup");
    {
        int Pass;
        for (Pass = 0; Pass < 2; Pass++)
        {
            R = Published();
            NestedParent = Create(R, 53, ExWin32WindowStation);
            NestedChild = Create(R, 54, ExWin32Desktop);
            RegisterRetire();
            NestedMode = 1;
            if (Pass == 0)
            {
                CHECK(ExQueueWin32Retirement(NestedChild));
                RunWorker(R);
                CHECK(RetireWorkQueued == 1);
                ExCloseWin32Registry(R);
                ExWaitWin32RegistryRundown(R);
                ExFenceRetireQueue(QueueOf(R));
            }
            else
            {
                ExCloseWin32Registry(R);
                ExWaitWin32RegistryRundown(R);
                ExFenceRetireQueue(QueueOf(R));
                CHECK(ExQueueWin32Retirement(NestedChild));
                CHECK(ExDrainRetireQueue(QueueOf(R)) == 2);
            }
            NestedMode = 0;
            CHECK(RetireDeletes == 2 && RetireFrees == 2);
            CHECK(DeleteOrder[0] == NestedChild && DeleteOrder[1] == NestedParent);
            CHECK(RetireDraining == (Pass == 1));
            CHECK(R->Bound[ExWin32Desktop] == 0 && R->Bound[ExWin32WindowStation] == 0);
            CHECK(ExSealWin32Retirement(R));
            ExDetachWin32Registry(R);
            ExDereferenceWin32Registry(R);
            CHECK(PoolLive == 0);
        }
    }

    Reset("retire-zero-races-seal");
    {
        int Round, QueuedWins = 0, SealWins = 0;
        for (Round = 0; Round < 400; Round++)
        {
            pthread_t Q, S;
            RaceRegistry = R = Published();
            RaceBody = Create(R, 55, ExWin32Desktop);
            RegisterRetire();
            ExCloseWin32Registry(R);
            ExWaitWin32RegistryRundown(R);
            ExFenceRetireQueue(QueueOf(R));
            RaceGo = 0;
            pthread_create(&Q, NULL, RaceQueueThread, NULL);
            pthread_create(&S, NULL, RaceSealThread, NULL);
            __atomic_store_n(&RaceGo, 1, __ATOMIC_SEQ_CST);
            pthread_join(Q, NULL);
            pthread_join(S, NULL);
            CHECK(RaceQueued != RaceSealed);
            if (RaceQueued)
            {
                QueuedWins++;
                CHECK(ExDrainRetireQueue(QueueOf(R)) == 1 && RetireDeletes == 1 && RetireFrees == 1);
                CHECK(ExSealWin32Retirement(R));
            }
            else
            {
                SealWins++;
                CHECK(ExQueryWin32RetireState(RaceBody) == ExWin32RetireBodyOnly && RetireDeletes == 0);
            }
            ExDetachWin32Registry(R);
            if (!RaceQueued)
                ExUnbindWin32Record(RaceBody);
            ExDereferenceWin32Registry(R);
            CHECK(PoolLive == 0);
        }
        printf("retire-zero-races-seal: queued first %d, sealed first %d\n", QueuedWins, SealWins);
    }

    Reset("use-admission-by-registry-identity");
    R = Published();
    Other = Published();
    {
        PVOID B = CreateCounted(R, 80, ExWin32Desktop, 1, 0x4);
        PEX_WIN32_RECORD Unmanaged;
        EX_WIN32_PIN Use, Nested;
        LONG Base = R->References, OtherBase = Other->References;
        RegisterRetire();
        FakeCurrentRegistry = R;
        CHECK(ExAdmitWin32ObjectUse(B, &Use) == STATUS_SUCCESS && Use.Registry == R && !IsListEmpty(&R->Admitted));
        CHECK(R->References == Base + 1);
        ExReleaseWin32Pin(&Use);
        CHECK(IsListEmpty(&R->Admitted) && R->References == Base);
        FakeCurrentRegistry = Other;
        CHECK(ExAdmitWin32ObjectUse(B, &Use) == STATUS_ACCESS_DENIED && Use.Registry == NULL);
        CHECK(IsListEmpty(&R->Admitted) && R->References == Base && Other->References == OtherBase);
        FakeCurrentRegistry = R;
        FakeLookupStatus = STATUS_PROCESS_IS_TERMINATING;
        CHECK(ExAdmitWin32ObjectUse(B, &Use) == STATUS_PROCESS_IS_TERMINATING && Use.Registry == NULL);
        FakeLookupStatus = STATUS_SUCCESS;
        CHECK(ExAdmitWin32ObjectUse(&Bodies[81], &Use) == STATUS_INVALID_HANDLE && Use.Registry == NULL);
        CHECK(ExIsWin32ObjectForeign(&Bodies[81], (PEPROCESS)&ForeignProcessTag));
        CHECK(ExPrepareWin32Record(NULL, ExWin32Desktop, &Unmanaged) == STATUS_SUCCESS);
        CHECK(ExBindWin32Record(Unmanaged, &Bodies[82]) == STATUS_SUCCESS);
        CHECK(ExAdmitWin32ObjectUse(&Bodies[82], &Use) == STATUS_SUCCESS && Use.Registry == NULL);
        CHECK(!ExIsWin32ObjectForeign(&Bodies[82], (PEPROCESS)&ForeignProcessTag));
        ExUnbindWin32Record(&Bodies[82]);
        FakeForeignRegistry = R;
        CHECK(!ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        FakeForeignStatus = STATUS_PROCESS_IS_TERMINATING;
        CHECK(ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        FakeForeignStatus = STATUS_SUCCESS;
        FakeForeignRegistry = Other;
        CHECK(ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        FakeForeignRegistry = NULL;
        CHECK(ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        CHECK(ExAdmitWin32ObjectUse(B, &Use) == STATUS_SUCCESS && Use.Registry == R);
        ExCloseWin32Registry(R);
        CHECK(ExAdmitWin32ObjectUse(B, &Nested) == STATUS_SUCCESS && Nested.Owner != NULL);
        ExReleaseWin32Pin(&Nested);
        ExReleaseWin32Pin(&Use);
        CHECK(ExAdmitWin32ObjectUse(B, &Use) == STATUS_PROCESS_IS_TERMINATING && Use.Registry == NULL);
        ExWaitWin32RegistryRundown(R);
        ExBeginWin32Retirement(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireBodyOnly);
        CHECK(ExAdmitWin32ObjectUse(B, &Use) == STATUS_PROCESS_IS_TERMINATING && Use.Registry == NULL);
        CHECK(ExIsWin32ObjectForeign(B, (PEPROCESS)&ForeignProcessTag));
        EndRetire(R);
        FakeCurrentRegistry = NULL;
        ObDereferenceObject(B);
        CHECK(ExLookupWin32Record(B) == NULL);
    }
    ExDereferenceWin32Registry(R);
    Retire(Other);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);

    Reset("holder-check-and-first-local-handle");
    R = Published();
    Other = Published();
    {
        PVOID Local = CreateCounted(R, 84, ExWin32WindowStation, 1, 0);
        PVOID Foreign = CreateCounted(Other, 85, ExWin32WindowStation, 1, 0);
        HANDLE Handle;
        PVOID Object;
        RegisterRetire();
        FakeForeignRegistry = R;
        CHECK(ExCheckWin32ObjectHolder(Local, (PEPROCESS)&ForeignProcessTag) == STATUS_SUCCESS);
        CHECK(ExCheckWin32ObjectHolder(Foreign, (PEPROCESS)&ForeignProcessTag) == STATUS_ACCESS_DENIED);
        CHECK(ExCheckWin32ObjectHolder(&Bodies[86], (PEPROCESS)&ForeignProcessTag) == STATUS_INVALID_HANDLE);
        FakeForeignStatus = STATUS_PROCESS_IS_TERMINATING;
        CHECK(ExCheckWin32ObjectHolder(Local, (PEPROCESS)&ForeignProcessTag) == STATUS_PROCESS_IS_TERMINATING);
        CHECK(!ExFindWin32HolderHandle((PEPROCESS)&ForeignProcessTag, NULL, &Handle, &Object) && Object == NULL);
        FakeForeignStatus = STATUS_SUCCESS;
        FakeHandleBodies[0] = Foreign;
        FakeHandleBodies[1] = Local;
        FakeHandleCount = 2;
        CHECK(ExFindWin32HolderHandle((PEPROCESS)&ForeignProcessTag, NULL, &Handle, &Object));
        CHECK(Object == Local && Handle == (HANDLE)8 && ObCounts[84] == 2);
        ObDereferenceObject(Object);
        FakeHandleCount = 1;
        CHECK(!ExFindWin32HolderHandle((PEPROCESS)&ForeignProcessTag, NULL, &Handle, &Object) && Object == NULL);
        FakeHandleCount = 0;
        FakeForeignRegistry = NULL;
        ExUnbindWin32Record(Local);
        ExUnbindWin32Record(Foreign);
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    Retire(Other);
    ExDereferenceWin32Registry(Other);
    CHECK(PoolLive == 0);

    Reset("retire-worker-attaches-around-delete");
    R = Published();
    {
        PVOID B = CreateCounted(R, 61, ExWin32Desktop, 1, 0);
        RegisterRetire();
        FakeAttaches = FakeDetaches = 0;
        ObDereferenceObject(B);
        CHECK(ExQueryWin32RetireState(B) == ExWin32RetireQueued && RetireWorkQueued == 1);
        RunWorker(R);
        CHECK(RetireDeletes == 1 && FakeAttaches == 1 && FakeDetaches == 1 && !FakeAttachedNow && !RetireDraining);
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-worker-parks-then-wakes");
    R = Published();
    {
        PVOID B = CreateCounted(R, 62, ExWin32Desktop, 1, 0);
        RegisterRetire();
        FakeParks = 0;
        FakeAttachStatus = STATUS_PROCESS_IS_TERMINATING;
        ObDereferenceObject(B);
        RunWorker(R);
        {
            PEX_WIN32_RECORD Parked = ExLookupWin32Record(B);
            CHECK(FakeParks == 1 && RetireDeletes == 0 && EXP_WIN32_RECORD_PRIVATE(Parked)->Entry.State == ExRetireEntryParked);
            ExDereferenceWin32Record(Parked);
        }
        CHECK(QueueOf(R)->Outstanding == 0 && ExQueryWin32RetireState(B) == ExWin32RetireQueued);
        FakeAttachStatus = STATUS_SUCCESS;
        FakeFireParkedWait();
        CHECK(QueueOf(R)->WakeQueued == ExRetireWakeQueued);
        QueueOf(R)->WakeItem.WorkerRoutine(QueueOf(R)->WakeItem.Parameter);
        CHECK(QueueOf(R)->WakeQueued == ExRetireWakeIdle && QueueOf(R)->Scheduled);
        RunWorker(R);
        CHECK(RetireDeletes == 1 && RetireFrees == 1 && !RetireDraining && ExLookupWin32Record(B) == NULL);
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-fence-cancels-park-into-drain");
    R = Published();
    {
        PVOID B = CreateCounted(R, 63, ExWin32Desktop, 1, 0);
        RegisterRetire();
        FakeCancels = FakeJoins = 0;
        FakeAttachStatus = STATUS_PROCESS_IS_TERMINATING;
        ObDereferenceObject(B);
        RunWorker(R);
        FakeAttachStatus = STATUS_SUCCESS;
        BeginRetire(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(FakeCancels == 1 && FakeJoins == 1 && FakeParkedWait == NULL);
        CHECK(RetireDeletes == 1 && RetireDraining && ExLookupWin32Record(B) == NULL);
        EndRetire(R);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-park-refused-goes-to-drain");
    R = Published();
    {
        PVOID B = CreateCounted(R, 64, ExWin32Desktop, 1, 0);
        RegisterRetire();
        FakeAttachStatus = STATUS_PROCESS_IS_TERMINATING;
        FakeParkStatus = STATUS_PROCESS_IS_TERMINATING;
        ObDereferenceObject(B);
        RunWorker(R);
        CHECK(RetireDeletes == 0 && !IsListEmpty(&QueueOf(R)->DrainOwned) && QueueOf(R)->Outstanding == 0);
        FakeAttachStatus = STATUS_SUCCESS;
        FakeParkStatus = STATUS_PENDING;
        BeginRetire(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(RetireDeletes == 1 && RetireDraining);
        EndRetire(R);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-bounded-retry-parks-and-self-wakes");
    R = Published();
    {
        PVOID B = CreateCounted(R, 65, ExWin32Desktop, 1, 0);
        RegisterRetire();
        FakeParks = 0;
        FakeAttachStatus = STATUS_PROCESS_IS_TERMINATING;
        FakeParkStatus = STATUS_RETRY;
        ObDereferenceObject(B);
        RunWorker(R);
        CHECK(FakeParks == 0 && RetireDeletes == 0 && QueueOf(R)->WakeQueued == ExRetireWakeQueued);
        CHECK(QueueOf(R)->Outstanding == 0);
        FakeAttachStatus = STATUS_SUCCESS;
        FakeParkStatus = STATUS_PENDING;
        QueueOf(R)->WakeItem.WorkerRoutine(QueueOf(R)->WakeItem.Parameter);
        RunWorker(R);
        CHECK(RetireDeletes == 1 && ExLookupWin32Record(B) == NULL);
    }
    Retire(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-cutoff-cascade-and-survivor");
    R = Published();
    {
        PVOID S = CreateCounted(R, 66, ExWin32WindowStation, 1, 1);
        PVOID D = CreateCounted(R, 67, ExWin32Desktop, 1, 0x1 | 0x2 | 0x4);
        RegisterRetire();
        CutoffParent[67] = S;
        CutoffReleases = SyncBodyOnlyFrees = SyncWin32Deletes = 0;
        BeginRetire(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(CutoffReleases == 1 && RetireDeletes == 1 && RetireDraining && ExLookupWin32Record(S) == NULL);
        CHECK(ExQueryWin32RetireState(D) == ExWin32RetireBodyOnly && ExQueryWin32Resources(D) == 0);
        CHECK(ObCounts[67] == 1);
        EndRetire(R);
        ObDereferenceObject(D);
        CHECK(SyncBodyOnlyFrees == 1 && SyncWin32Deletes == 0 && RetireDeletes == 1 && ExLookupWin32Record(D) == NULL);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-cutoff-sweeps-referenced-station");
    R = Published();
    {
        PVOID S = CreateCounted(R, 72, ExWin32WindowStation, 1, 1);
        RegisterRetire();
        CutoffReleases = SyncBodyOnlyFrees = SyncWin32Deletes = 0;
        BeginRetire(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(CutoffReleases == 1 && RetireDeletes == 0 && ObCounts[72] == 1);
        CHECK(ExQueryWin32RetireState(S) == ExWin32RetireBodyOnly && ExQueryWin32Resources(S) == 0);
        EndRetire(R);
        ObDereferenceObject(S);
        CHECK(SyncBodyOnlyFrees == 1 && SyncWin32Deletes == 0 && ExLookupWin32Record(S) == NULL);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-cutoff-sweeps-count-zero-hook-pending");
    R = Published();
    {
        PVOID B = CreateCounted(R, 68, ExWin32Desktop, 0, 0x4);
        RegisterRetire();
        CutoffReleases = SyncBodyOnlyFrees = 0;
        BeginRetire(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(CutoffReleases == 1 && ObCounts[68] == 0 && ExQueryWin32RetireState(B) == ExWin32RetireBodyOnly);
        EndRetire(R);
        FakeObZero(B);
        CHECK(SyncBodyOnlyFrees == 1 && RetireDeletes == 0 && ExLookupWin32Record(B) == NULL);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-end-without-cutoff-seals-only-an-empty-registry");
    R = Published();
    {
        RegisterRetire();
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_NOT_FOUND);
        BeginRetire(R);
        EndRetire(R);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("retire-sweep-holder-drops-last-reference-during-release");
    R = Published();
    {
        PVOID B = CreateCounted(R, 75, ExWin32Desktop, 1, 0x4);
        RegisterRetire();
        CutoffReleases = SyncBodyOnlyFrees = SyncWin32Deletes = 0;
        DropDuringRelease = B;
        BeginRetire(R);
        CHECK(ExCompleteWin32Retirement(&FakeCutoff) == STATUS_SUCCESS);
        CHECK(DropDuringRelease == NULL && CutoffReleases == 1);
        CHECK(RetireDeletes == 0 && RetireFrees == 1 && RetireLastFree == B && ObCounts[75] == 0);
        CHECK(SyncBodyOnlyFrees == 0 && SyncWin32Deletes == 0 && ExLookupWin32Record(B) == NULL);
        EndRetire(R);
    }
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    ExpectOk(EndWithoutCutoffRefuses, "retire-end-without-cutoff-refuses-a-bound-registry");
    ExpectOk(EndWithoutCutoffRefusesResourceFree, "retire-end-without-cutoff-refuses-a-resource-free-bound-record");
    ExpectOk(IncompleteCutoffRefusesSeal, "retire-incomplete-cutoff-refuses-seal");
    ExpectOk(MissingReleaserFails, "retire-missing-releaser-fails");
    ExpectOk(LeakyReleaseWithLastReference, "retire-leaky-release-with-last-reference-stays-held");
    ExpectOk(LeakyDrainDelete, "retire-leaky-drain-delete-stays-held");
    ExpectOk(PendingZeroQueuedBeforeUnproved, "retire-pending-zero-queued-before-unproved-stays-held");
    ExpectOk(StationGatePhases, "station-gate-phases-principals-and-late-csr");
    ExpectOk(StationGateFailureAndOrphan, "station-gate-failure-desktop-and-no-registry");
    ExpectOk(InheritedCommit, "inherited-commit-closes-foreign-entries");
    ExpectOk(InheritedCommitInactive, "inherited-commit-keeps-legacy-entries");
    ExpectOk(ParseRundownOutlivesNestedPin, "parse-rundown-outlives-nested-creation-pin");
    ExpectOk(ParseRundownBlocksCutoff, "parse-rundown-blocks-cutoff-until-released");
    ExpectOk(CsrSlotLifecycle, "csr-slot-refused-after-close-and-cleared-at-retirement");
    ExpectOk(InheritedStagingBoundary, "inherited-staging-hides-table-until-commit");
    ExpectOk(StationSnapshotForIterator, "station-snapshot-lists-live-stations-under-owner-rundown");

    Expect(ResourcesAtBodyOnly, "retire-body-only-with-resources-asserts");
    Expect(DoubleQueue, "retire-double-queue-asserts");
    Expect(UnbindQueued, "retire-unbind-of-queued-record-asserts");
    Expect(DetachLiveAfterSeal, "retire-detach-with-live-record-after-seal-asserts");
    Expect(DetachQueuedUnsealed, "retire-detach-with-queued-record-asserts");

    Reset("bind-after-close-under-creation-pin");
    R = Published();
    FakeCurrentRegistry = R;
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_SUCCESS && Pin.Registry == R);
    ExCloseWin32Registry(R);
    CHECK(ExBindWin32Record(Record, &Bodies[21]) == STATUS_PROCESS_IS_TERMINATING);
    CHECK(ExQueryWin32Resources(&Bodies[21]) == 0 && ExQueryWin32ObjectLife(&Bodies[21]) == ExWin32LifeConstructing);
    ExSetWin32ObjectLife(&Bodies[21], ExWin32LifeFailed);
    ExUnbindWin32Record(&Bodies[21]);
    ExReleaseWin32Pin(&Pin);
    FakeCurrentRegistry = NULL;
    ExWaitWin32RegistryRundown(R);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("session-record-claimed-is-retry");
    CHECK(ExCreateWin32Registry(9, &R) == STATUS_SUCCESS);
    CHECK(FakeClaimWin32Registry(R, &SessionToken, 7) == STATUS_SUCCESS);
    FakeCurrentRegistry = R;
    CHECK(ExPrepareWin32SessionRecord(ExWin32Desktop, &Record, &Pin) == STATUS_RETRY && Record == NULL && Pin.Registry == NULL);
    FakeCurrentRegistry = NULL;
    CHECK(ExConsumeWin32Claim(R));
    ExCloseWin32Registry(R);
    ExDetachWin32Registry(R);
    ExDereferenceWin32Registry(R);
    CHECK(PoolLive == 0);

    Reset("invariant-assertions");
    Expect(LifeTwice, "life-set-twice");
    Expect(DetachUnconsumed, "detach-with-unconsumed-claim");
    Expect(DetachPublished, "detach-before-closing");
    Expect(DoubleBind, "double-bind");
    Expect(MissingLookup, "missing-record");
    Expect(DoubleMark, "double-mark");
    Expect(ClearUnset, "clear-unset");
    Expect(FreeWithRecord, "free-registry-with-record");
    Expect(WaitWhileAdmitted, "rundown-wait-while-admitted");
    Expect(SecondClose, "second-close");
    Expect(AttachedPrepare, "prepare-while-attached");
    Expect(PublishUnconsumed, "publish-without-consumed-claim");

    Scenario = "session-references-balanced";
    CHECK(FakeSessionRefs == 0 && PoolLive == 0);
    printf("ex.win32_registry: all scenarios passed\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'test.c').write_text(fixture.replace('@QUEUE_DECLARATIONS@', queue_declarations).replace('@QUEUE_SOURCE@', queue_source)
                                 .replace('@HEADER@', header).replace('@SOURCE@', source))
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-pthread',
                    '-include', 'fcntl.h', str(path / 'test.c'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
