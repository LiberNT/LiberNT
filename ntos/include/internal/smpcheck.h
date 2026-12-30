/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scheduler diagnostics for the SMP reporter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#if DBG && defined(_WIN64)
#include <libernt/smpdbg.h>

typedef enum _KI_LOCK_CLASS
{
    KiLockApc,
    KiLockProcess,
    KiLockThread,
    KiLockPrcb,
    KiLockTimer,
    KiLockObject,
    KiLockCount
} KI_LOCK_CLASS;

typedef enum _KI_JITTER_SITE
{
    KiJitterInsertApc,
    KiJitterRemoveApc,
    KiJitterInsertDpc,
    KiJitterRemoveDpc,
    KiJitterEnterDispatcher,
    KiJitterFirstRaised,
    KiJitterWaitTimer = KiJitterFirstRaised,
    KiJitterWaitCommit,
    KiJitterWaitEnd,
    KiJitterTimerExpired,
    KiJitterCount
} KI_JITTER_SITE;

VOID KiConfigureSmpJitter(PCSTR Value);
VOID KiSmpJitter(KI_JITTER_SITE Site);
VOID KiTrackAcquire(KI_LOCK_CLASS Class, BOOLEAN TryOnly);
VOID KiTrackRelease(KI_LOCK_CLASS Class);
VOID KiTrackAcquireObject(PVOID Object, BOOLEAN TryOnly);
VOID KiTrackReleaseObject(PVOID Object);
VOID KiCheckDpcQueue(PKDPC_DATA Queue);

#define KI_SMP_CHECK(Call) do { if (SmpDbgEnabled) { Call; } } while (0)
#else
#define KI_SMP_CHECK(Call) ((void)0)
#endif
