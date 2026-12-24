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
    KiLockCount
} KI_LOCK_CLASS;

typedef enum _KI_JITTER_SITE
{
    KiJitterInsertApc,
    KiJitterRemoveApc,
    KiJitterInsertDpc,
    KiJitterRemoveDpc,
    KiJitterCount
} KI_JITTER_SITE;

VOID KiConfigureSmpJitter(PCSTR Value);
VOID KiSmpJitter(KI_JITTER_SITE Site);
VOID KiTrackAcquire(KI_LOCK_CLASS Class, BOOLEAN TryOnly);
VOID KiTrackRelease(KI_LOCK_CLASS Class);
VOID KiCheckDpcQueue(PKDPC_DATA Queue);

extern BOOLEAN KiSmpChecksEnabled;

#define KI_SMP_CHECK(Call) do { if (KiSmpChecksEnabled) { Call; } } while (0)
#define KI_SMP_TRACE(Call) do { if (SmpDbgEnabled) { Call; } } while (0)
#else
#define KI_SMP_CHECK(Call) ((void)0)
#define KI_SMP_TRACE(Call) ((void)0)
#endif
