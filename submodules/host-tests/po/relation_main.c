/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scenario driver of the PoFx relation lifetime exact-source regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <pthread.h>
#include <unistd.h>

NTSTATUS NTAPI PoFxAddComponentRelation(POHANDLE Handle, ULONG Component,
    PDEVICE_OBJECT RelatedDevice, PVOID RelationContext);
NTSTATUS NTAPI PoFxRemoveComponentRelation(POHANDLE Handle, ULONG Component,
    PDEVICE_OBJECT RelatedDevice, PVOID RelationContext);

PVOID ShimObject;
ULONG ShimObjectSize;
volatile LONG ShimFreed;
volatile LONG AccessAfterFree;
volatile LONG ArmHook;
volatile LONG HookEntered;
volatile LONG ReleaseWorker;

static volatile LONG FreeBeforeDone;
static volatile LONG ACompleted;
static volatile LONG Ordering; /* 0 unset, 1 free-before-A, 2 A-before-free */

static DEVICE_OBJECT RelDev;

static PROS_PO_FX_HANDLE NewHandle(void)
{
    PROS_PO_FX_HANDLE h = calloc(1, sizeof(*h));
    h->Signature = ROS_PO_FX_SIGNATURE;
    InitializeListHead(&h->RelationList);
    h->ComponentCount = 2;
    return h;
}

static int Phase1(void)
{
    PROS_PO_FX_HANDLE h = NewHandle();
    int fails = 0;

    NTSTATUS st1 = PoFxAddComponentRelation((POHANDLE)h, 0, &RelDev, (PVOID)0x1234);
    NTSTATUS st2 = PoFxAddComponentRelation((POHANDLE)h, 0, &RelDev, (PVOID)0x1234); /* duplicate */
    NTSTATUS st3 = PoFxRemoveComponentRelation((POHANDLE)h, 0, &RelDev, (PVOID)0x1234);
    NTSTATUS st4 = PoFxRemoveComponentRelation((POHANDLE)h, 0, &RelDev, (PVOID)0x1234); /* gone */
    NTSTATUS st5 = PoFxAddComponentRelation((POHANDLE)h, 7, &RelDev, NULL); /* bad component */

    printf("phase1: add=0x%x dup=0x%x rem=0x%x rem2=0x%x badc=0x%x rundown=%ld\n",
           (unsigned)st1, (unsigned)st2, (unsigned)st3, (unsigned)st4, (unsigned)st5,
           (long)h->Rundown.Count);

    if (st1 != STATUS_SUCCESS) fails++;
    if (st2 != STATUS_OBJECT_NAME_COLLISION) fails++;
    if (st3 != STATUS_SUCCESS) fails++;
    if (st4 != STATUS_NOT_FOUND) fails++;
    if (st5 != STATUS_INVALID_PARAMETER) fails++;
    if (h->Rundown.Count != 0) fails++; /* every acquisition released */
    free(h);
    return fails;
}

static PROS_PO_FX_HANDLE RaceHandle;

static void *thread_add(void *unused)
{
    (void)unused;
    NTSTATUS st = PoFxAddComponentRelation((POHANDLE)RaceHandle, 0, &RelDev, (PVOID)0x1234);
    printf("A: add returned 0x%x\n", (unsigned)st);
    if (__atomic_load_n(&ShimFreed, __ATOMIC_SEQ_CST) != 0)
        __atomic_store_n(&FreeBeforeDone, 1, __ATOMIC_SEQ_CST);
    else
        __atomic_store_n(&Ordering, 2, __ATOMIC_SEQ_CST);
    __atomic_store_n(&ACompleted, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void *thread_teardown(void *unused)
{
    (void)unused;
    while (__atomic_load_n(&HookEntered, __ATOMIC_SEQ_CST) == 0)
        sched_yield();

    /* teardown steps of PoFxUnregisterDevice that invalidate and free the handle */
    ShimBeginRundown(&RaceHandle->Rundown);
    ExReleaseRundownProtection(&RaceHandle->Rundown); /* unregister's own acquisition */
    ExWaitForRundownProtectionRelease(&RaceHandle->Rundown);
    if (!__atomic_load_n(&ACompleted, __ATOMIC_SEQ_CST) &&
        __atomic_load_n(&Ordering, __ATOMIC_SEQ_CST) == 0)
        __atomic_store_n(&Ordering, 1, __ATOMIC_SEQ_CST);
    RaceHandle->Signature = 0;
    ExFreePoolWithTag(RaceHandle, ROS_PO_FX_SIGNATURE);
    return NULL;
}

int main(void)
{
    pthread_t ta, tb;

    int f1 = Phase1();
    printf("phase1 fails=%d\n", f1);

    RaceHandle = NewHandle();
    ShimObject = RaceHandle;
    ShimObjectSize = sizeof(*RaceHandle);

    /* PoFxUnregisterDevice starts by acquiring the rundown itself; model that reference */
    if (!ExAcquireRundownProtection(&RaceHandle->Rundown))
    {
        printf("setup acquire failed\n");
        return 2;
    }

    __atomic_store_n(&ArmHook, 1, __ATOMIC_SEQ_CST);
    pthread_create(&ta, NULL, thread_add, NULL);
    pthread_create(&tb, NULL, thread_teardown, NULL);

    for (int i = 0; i < 400 && __atomic_load_n(&HookEntered, __ATOMIC_SEQ_CST) == 0; i++)
        usleep(1000);
    usleep(3000); /* teardown advances as far as the protection allows */
    __atomic_store_n(&ReleaseWorker, 1, __ATOMIC_SEQ_CST);

    pthread_join(ta, NULL);
    pthread_join(tb, NULL);

    printf("phase2: AccessAfterFree=%d FreeBeforeDone=%d ordering=%d\n",
           (int)AccessAfterFree, (int)FreeBeforeDone, (int)Ordering);

    /* The sound witness is the access-after-free detector: the free may
       legitimately complete between the operation's final rundown release
       and this thread's epilogue, so the ordering printout is informational
       only.  What the protocol must guarantee is that no primitive touches
       the object once it is freed, and that the teardown completes. */
    if (AccessAfterFree != 0)
    {
        printf("RACE-DEFECT-OBSERVED\n");
        return 1;
    }
    printf("ORDERING-SAFE\n");
    return f1 != 0 ? 3 : 0;
}
