/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim layer of the PoFx relation lifetime exact-source regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>

typedef void VOID;
typedef void *PVOID;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint8_t BOOLEAN;
typedef int NTSTATUS;
typedef uint8_t UCHAR;
typedef unsigned long long ULONGLONG;
typedef unsigned char KIRQL;
typedef void *POHANDLE;
typedef struct _DEVICE_OBJECT { long opaque; } DEVICE_OBJECT, *PDEVICE_OBJECT;

#define TRUE 1
#define FALSE 0
#define NTAPI
#define NonPagedPool 0
#define _In_
#define _In_opt_
#define STATUS_SUCCESS 0
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035L)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225L)
#define ROS_PO_FX_SIGNATURE 'xFoP'
#define ROS_PO_FX_RELATION_TAG 'lReP'

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define CONTAINING_RECORD(addr, type, field) ((type *)((char *)(addr) - offsetof(type, field)))
static inline VOID InitializeListHead(PLIST_ENTRY e) { e->Flink = e->Blink = e; }
static inline int IsListEmpty(PLIST_ENTRY e) { return e->Flink == e; }
static inline VOID InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e)
{
    e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e;
}
static inline VOID RemoveEntryList(PLIST_ENTRY e)
{
    e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink;
}
static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h)
{
    PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e;
}

typedef struct _KSPIN_LOCK { volatile LONG Held; } KSPIN_LOCK;

/* ---- rundown shim: count plus draining flag ---- */
typedef struct _EX_RUNDOWN_REF { volatile LONG Count; volatile LONG Draining; } EX_RUNDOWN_REF;

static inline BOOLEAN ExAcquireRundownProtection(EX_RUNDOWN_REF *r)
{
    for (;;)
    {
        LONG c = __atomic_load_n(&r->Count, __ATOMIC_ACQUIRE);
        if (__atomic_load_n(&r->Draining, __ATOMIC_ACQUIRE) != 0)
            return FALSE;
        if (__sync_val_compare_and_swap(&r->Count, c, c + 1) == c)
            return TRUE;
    }
}

static inline VOID ExReleaseRundownProtection(EX_RUNDOWN_REF *r)
{
    __sync_fetch_and_sub(&r->Count, 1);
}

/* the destroyer's initiation: mirrors what PoFxUnregisterDevice reaches before waiting */
static inline VOID ShimBeginRundown(EX_RUNDOWN_REF *r)
{
    __atomic_store_n(&r->Draining, 1, __ATOMIC_SEQ_CST);
}

static inline VOID ExWaitForRundownProtectionRelease(EX_RUNDOWN_REF *r)
{
    __atomic_store_n(&r->Draining, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&r->Count, __ATOMIC_ACQUIRE) != 0)
        sched_yield();
}

/* ---- verification state ---- */
extern PVOID ShimObject;
extern ULONG ShimObjectSize;
extern volatile LONG ShimFreed;
extern volatile LONG AccessAfterFree;
extern volatile LONG ArmHook;
extern volatile LONG HookEntered;
extern volatile LONG ReleaseWorker;

static inline int ShimInObject(volatile void *Ptr)
{
    return ShimObject != NULL && (char *)Ptr >= (char *)ShimObject &&
           (char *)Ptr < (char *)ShimObject + ShimObjectSize;
}

static inline void ShimAccess(volatile void *Ptr)
{
    if (ShimInObject(Ptr) && __atomic_load_n(&ShimFreed, __ATOMIC_SEQ_CST) != 0)
        __sync_fetch_and_add(&AccessAfterFree, 1);
}

static inline void ShimHook(void)
{
    if (__atomic_load_n(&ArmHook, __ATOMIC_SEQ_CST) == 0)
        return;
    __atomic_store_n(&ArmHook, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&HookEntered, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&ReleaseWorker, __ATOMIC_SEQ_CST) == 0)
        sched_yield();
}

static inline VOID KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *old)
{
    (void)old;
    ShimAccess(l);
    while (__sync_lock_test_and_set(&l->Held, 1) != 0)
        sched_yield();
    ShimHook();
}

static inline VOID KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL old)
{
    (void)old;
    ShimAccess(l);
    __atomic_store_n(&l->Held, 0, __ATOMIC_RELEASE);
}

static inline PVOID ExAllocatePoolZero(int pool, size_t size, ULONG tag)
{
    (void)pool; (void)tag;
    return calloc(1, size);
}

static inline VOID ExFreePoolWithTag(void *p, ULONG tag)
{
    (void)tag;
    if (p == ShimObject)
        __atomic_store_n(&ShimFreed, 1, __ATOMIC_SEQ_CST);
    else
        free(p);
    /* the object itself stays mapped so use-after-free is observable */
}

static inline VOID ObReferenceObject(void *p) { (void)p; }
static inline VOID ObDereferenceObject(void *p) { (void)p; }

/* ---- the structures, copied to match ntos/po/pofx.c ---- */
typedef struct _ROS_PO_FX_RELATION
{
    LIST_ENTRY ListEntry;
    ULONG Component;
    PDEVICE_OBJECT RelatedDevice;
    PVOID RelationContext;
} ROS_PO_FX_RELATION, *PROS_PO_FX_RELATION;

/* truncated at the fields the relation operations use; layout fidelity for
   RelationLock/RelationList is what matters, the harness owns the object size */
typedef struct _ROS_PO_FX_HANDLE
{
    ULONG Signature;
    LIST_ENTRY ListEntry;
    PDEVICE_OBJECT Pdo;
    PVOID Device;
    KSPIN_LOCK RelationLock;
    LIST_ENTRY RelationList;
    ULONGLONG IdleTimeout;
    ULONG ComponentCount;
    KSPIN_LOCK StateLock;
    EX_RUNDOWN_REF Rundown;
} ROS_PO_FX_HANDLE, *PROS_PO_FX_HANDLE;

#define ROS_PO_FX_HANDLE(h) ((PROS_PO_FX_HANDLE)(h))

