/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim layer of the ETW periodic-capture lifetime exact-source regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdint.h>
#include <sched.h>
#include <stdio.h>
#include <pthread.h>

typedef void VOID;
typedef void *PVOID;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint8_t BOOLEAN;
typedef int NTSTATUS;
typedef uint16_t USHORT;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define PAGED_CODE() do {} while (0)
extern void CaptureAssertFailed(const char *Expression, const char *File, int Line);
#define ASSERT(e) do { if (!(e)) CaptureAssertFailed(#e, __FILE__, __LINE__); } while (0)
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define IO_NO_INCREMENT 0
#define Executive 0
#define KernelMode 0
#define DelayedWorkQueue 1
#define EVENT_CONTROL_CODE_CAPTURE_STATE 3
#define ETW_PERIODIC_CAPTURE_MAXIMUM_PROVIDERS 8
#define ETWP_ENABLE_TAG 'EwtE'

typedef struct _GUID_DUMMY { unsigned char b[16]; } GUID;
typedef struct _KTIMER { long opaque; } KTIMER;
typedef struct _KDPC { long opaque; } KDPC, *PKDPC;
typedef struct _WORK_QUEUE_ITEM { long opaque; } WORK_QUEUE_ITEM;
typedef struct _KEVENT { volatile LONG Signaled; } KEVENT;
typedef struct _EX_RUNDOWN_REF
{
    pthread_mutex_t Mutex;
    pthread_cond_t Condition;
    int Count;
    int Rundown;
} EX_RUNDOWN_REF, *PEX_RUNDOWN_REF;
typedef struct _ETW_SESSION_ENABLE { ULONG LoggerId; } ETW_SESSION_ENABLE, *PETW_SESSION_ENABLE;

typedef struct _ETWP_PERIODIC_CAPTURE
{
    KTIMER Timer;
    KDPC Dpc;
    WORK_QUEUE_ITEM WorkItem;
    EX_RUNDOWN_REF Rundown;
    volatile LONG WorkQueued;
    ULONG LoggerId;
    ULONG ProviderCount;
    GUID Providers[ETW_PERIODIC_CAPTURE_MAXIMUM_PROVIDERS];
    KEVENT Idle;
} ETWP_PERIODIC_CAPTURE, *PETWP_PERIODIC_CAPTURE;

/* ---- verification shim state ---- */
extern PETWP_PERIODIC_CAPTURE ShimCapture;
extern volatile LONG ShimFreed;
static volatile LONG WaitingForWorker;
static WORK_QUEUE_ITEM *QueuedItem;
extern volatile LONG AccessAfterFree;
extern volatile LONG ArmHook;
extern volatile LONG HookEntered;
extern volatile LONG ReleaseWorker;

static inline int ShimInCapture(volatile void *Ptr)
{
    return ShimCapture != NULL &&
           (char *)Ptr >= (char *)ShimCapture &&
           (char *)Ptr < (char *)ShimCapture + sizeof(*ShimCapture);
}

static inline void ShimAccess(volatile void *Ptr)
{
    if (ShimInCapture(Ptr) && __atomic_load_n(&ShimFreed, __ATOMIC_SEQ_CST) != 0)
        __sync_fetch_and_add(&AccessAfterFree, 1);
}

/* pause-after-first-use hook: fires once when armed */
static inline void ShimHook(void)
{
    if (__atomic_load_n(&ArmHook, __ATOMIC_SEQ_CST) == 0)
        return;
    __atomic_store_n(&ArmHook, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&HookEntered, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&ReleaseWorker, __ATOMIC_SEQ_CST) == 0)
        sched_yield();
}

static inline LONG ReadAcquire(volatile LONG *p)
{
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}

static inline LONG InterlockedExchange(volatile LONG *t, LONG v)
{
    LONG r;
    ShimAccess(t);
    r = __sync_lock_test_and_set(t, v);
    ShimHook();
    return r;
}

static inline LONG InterlockedCompareExchange(volatile LONG *t, LONG v, LONG c)
{
    ShimAccess(t);
    return __sync_val_compare_and_swap(t, c, v);
}

static inline NTSTATUS KeSetEvent(KEVENT *Event, long inc, int wait)
{
    (void)inc; (void)wait;
    ShimAccess(&Event->Signaled);
    __atomic_store_n(&Event->Signaled, 1, __ATOMIC_RELEASE);
    ShimHook();
    return 0;
}

static inline VOID KeClearEvent(KEVENT *Event)
{
    ShimAccess(&Event->Signaled);
    __atomic_store_n(&Event->Signaled, 0, __ATOMIC_RELEASE);
}

static inline NTSTATUS KeWaitForSingleObject(KEVENT *Event, int reason, int mode, int alert, void *timeout)
{
    (void)reason; (void)mode; (void)alert; (void)timeout;
    while (__atomic_load_n(&Event->Signaled, __ATOMIC_ACQUIRE) == 0)
        sched_yield();
    return 0;
}

static inline int KeCancelTimer(KTIMER *t) { (void)t; return 1; }
static inline VOID KeFlushQueuedDpcs(void) {}
static inline VOID ExQueueWorkItem(WORK_QUEUE_ITEM *i, int q) { QueuedItem = i; (void)q; }
static inline VOID KeMemoryBarrier(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }

static inline VOID ExInitializeRundownProtection(PEX_RUNDOWN_REF Rundown)
{
    pthread_mutex_init(&Rundown->Mutex, NULL);
    pthread_cond_init(&Rundown->Condition, NULL);
    Rundown->Count = 0;
    Rundown->Rundown = 0;
}

static inline int ExAcquireRundownProtection(PEX_RUNDOWN_REF Rundown)
{
    int acquired = 0;
    pthread_mutex_lock(&Rundown->Mutex);
    if (!Rundown->Rundown)
    {
        Rundown->Count++;
        acquired = 1;
    }
    pthread_mutex_unlock(&Rundown->Mutex);
    return acquired;
}

static inline VOID ExReleaseRundownProtection(PEX_RUNDOWN_REF Rundown)
{
    ShimAccess((volatile void *)Rundown);
    pthread_mutex_lock(&Rundown->Mutex);
    Rundown->Count--;
    if (Rundown->Count == 0)
        pthread_cond_broadcast(&Rundown->Condition);
    pthread_mutex_unlock(&Rundown->Mutex);
}

static inline VOID ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF Rundown)
{
    pthread_mutex_lock(&Rundown->Mutex);
    Rundown->Rundown = 1;
    if (Rundown->Count != 0)
        __atomic_store_n(&WaitingForWorker, 1, __ATOMIC_SEQ_CST);
    while (Rundown->Count != 0)
        pthread_cond_wait(&Rundown->Condition, &Rundown->Mutex);
    pthread_mutex_unlock(&Rundown->Mutex);
}

static inline VOID ExFreePoolWithTag(void *p, ULONG tag)
{
    (void)tag;
    if (p == (void *)ShimCapture)
        __atomic_store_n(&ShimFreed, 1, __ATOMIC_SEQ_CST);
    /* real free intentionally omitted: the object must stay mapped so that
       any use-after-free write is observable deterministically */
}

static inline int EtwpIsEnabledInLogger(GUID *g, ULONG id, PETW_SESSION_ENABLE s)
{
    (void)g; (void)id; (void)s;
    return 0;
}

static inline VOID EtwpDeliverControl(GUID *g, ULONG code, ETW_SESSION_ENABLE *s)
{
    (void)g; (void)code; (void)s;
}
