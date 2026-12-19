/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps a copy of one flags word that only atomic updates change, to tell them from plain writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static volatile LONG *HostAtomicWord;
static LONG HostAtomicCopy;

static __inline LONG HostAtomicOr(volatile LONG *Target, LONG Value)
{
    if (Target == HostAtomicWord)
        HostAtomicCopy |= Value;
    return __atomic_fetch_or(Target, Value, __ATOMIC_SEQ_CST);
}

static __inline LONG HostAtomicAnd(volatile LONG *Target, LONG Value)
{
    if (Target == HostAtomicWord)
        HostAtomicCopy &= Value;
    return __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
}

static __inline VOID HostAtomicWatch(PVOID Target)
{
    HostAtomicWord = Target;
    HostAtomicCopy = *HostAtomicWord;
}

static __inline BOOLEAN HostAtomicOnly(VOID)
{
    return *HostAtomicWord == HostAtomicCopy;
}

#undef InterlockedOr
#undef InterlockedAnd
#define InterlockedOr(Target, Value) HostAtomicOr((volatile LONG *)(Target), (LONG)(Value))
#define InterlockedAnd(Target, Value) HostAtomicAnd((volatile LONG *)(Target), (LONG)(Value))
