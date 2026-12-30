/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Core lock whose owner neither busy threads nor a suspension can hold off
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include "precomp.h"
#include <lwip/tcpip.h>

#define LIFTED_INCREMENT ((HIGH_PRIORITY + 1) / 2)

typedef struct _CORE_CLAIM
{
    LIST_ENTRY Entry;
    KEVENT Granted;
    PKTHREAD Thread;
    LONG Increment;
    BOOLEAN Lifted;
} CORE_CLAIM, *PCORE_CLAIM;

static KSPIN_LOCK CoreLock;
static LIST_ENTRY CoreClaims;
static PVOID volatile CoreOwner;
static LONG CoreIncrement;
static BOOLEAN CoreLifted;

static BOOLEAN
LiftThread(PKTHREAD Thread, PLONG Increment)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (KeQueryPriorityThread(Thread) >= LOW_REALTIME_PRIORITY - 1)
        return FALSE;
    *Increment = KeSetBasePriorityThread(Thread, LIFTED_INCREMENT);
    return TRUE;
}

static VOID
RestoreThread(LONG Increment)
{
    PKTHREAD Thread = KeGetCurrentThread();
    LONG Found = KeSetBasePriorityThread(Thread, Increment);

    if (Found != LIFTED_INCREMENT)
        KeSetBasePriorityThread(Thread, Found);
}

VOID
LibTCPInitCore(VOID)
{
    KeInitializeSpinLock(&CoreLock);
    InitializeListHead(&CoreClaims);
}

void
LibTCPLockCore(void)
{
    CORE_CLAIM Claim;
    NTSTATUS Status;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(!LibTCPCoreHeld());
    KeEnterCriticalRegion();
    KeAcquireSpinLock(&CoreLock, &Irql);
    if (!CoreOwner)
    {
        ASSERT(IsListEmpty(&CoreClaims));
        ASSERT(!CoreLifted);
        WritePointerRelease(&CoreOwner, KeGetCurrentThread());
        KeReleaseSpinLock(&CoreLock, Irql);
        return;
    }
    if (!CoreLifted)
        CoreLifted = LiftThread(CoreOwner, &CoreIncrement);
    Claim.Thread = KeGetCurrentThread();
    Claim.Lifted = LiftThread(Claim.Thread, &Claim.Increment);
    KeInitializeEvent(&Claim.Granted, SynchronizationEvent, FALSE);
    InsertTailList(&CoreClaims, &Claim.Entry);
    KeReleaseSpinLock(&CoreLock, Irql);
    Status = KeWaitForSingleObject(&Claim.Granted, Executive, KernelMode, FALSE, NULL);
    ASSERT(Status == STATUS_SUCCESS);
    ASSERT(LibTCPCoreHeld());
    UNREFERENCED_PARAMETER(Status);
}

void
LibTCPUnlockCore(void)
{
    LONG Increment;
    BOOLEAN Lifted;
    KIRQL Irql;

    ASSERT(LibTCPCoreHeld());
    KeAcquireSpinLock(&CoreLock, &Irql);
    Lifted = CoreLifted;
    Increment = CoreIncrement;
    if (IsListEmpty(&CoreClaims))
    {
        CoreLifted = FALSE;
        WritePointerRelease(&CoreOwner, NULL);
    }
    else
    {
        PCORE_CLAIM Next = CONTAINING_RECORD(RemoveHeadList(&CoreClaims), CORE_CLAIM, Entry);

        ASSERT(Next->Thread != KeGetCurrentThread());
        CoreLifted = Next->Lifted;
        CoreIncrement = Next->Increment;
        WritePointerRelease(&CoreOwner, Next->Thread);
        KeSetEvent(&Next->Granted, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&CoreLock, Irql);
    if (Lifted)
        RestoreThread(Increment);
    KeLeaveCriticalRegion();
}

BOOLEAN
LibTCPCoreHeld(void)
{
    return ReadPointerAcquire(&CoreOwner) == KeGetCurrentThread();
}
