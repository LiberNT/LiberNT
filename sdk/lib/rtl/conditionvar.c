/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Condition variables over address waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

C_ASSERT(sizeof(RTL_CONDITION_VARIABLE) >= sizeof(LONG));

VOID
NTAPI
RtlInitializeConditionVariable(PRTL_CONDITION_VARIABLE Variable)
{
    Variable->Ptr = NULL;
}

VOID
NTAPI
RtlWakeConditionVariable(PRTL_CONDITION_VARIABLE Variable)
{
    InterlockedIncrement((volatile LONG *)&Variable->Ptr);
    RtlWakeAddressSingle(&Variable->Ptr);
}

VOID
NTAPI
RtlWakeAllConditionVariable(PRTL_CONDITION_VARIABLE Variable)
{
    InterlockedIncrement((volatile LONG *)&Variable->Ptr);
    RtlWakeAddressAll(&Variable->Ptr);
}

/* A wake counts up the variable, so one that lands after the lock is released makes the wait return at once. */
NTSTATUS
NTAPI
RtlSleepConditionVariableCS(PRTL_CONDITION_VARIABLE Variable, PRTL_CRITICAL_SECTION Section, PLARGE_INTEGER Timeout)
{
    LONG Generation = ReadAcquire((volatile LONG *)&Variable->Ptr);
    NTSTATUS Status;

    RtlLeaveCriticalSection(Section);
    Status = RtlWaitOnAddress(&Variable->Ptr, &Generation, sizeof(Generation), Timeout);
    RtlEnterCriticalSection(Section);

    return Status;
}

NTSTATUS
NTAPI
RtlSleepConditionVariableSRW(PRTL_CONDITION_VARIABLE Variable, PRTL_SRWLOCK Lock, PLARGE_INTEGER Timeout, ULONG Flags)
{
    BOOLEAN Shared = (Flags & RTL_CONDITION_VARIABLE_LOCKMODE_SHARED) != 0;
    LONG Generation;
    NTSTATUS Status;

    if (Flags & ~RTL_CONDITION_VARIABLE_LOCKMODE_SHARED)
        return STATUS_INVALID_PARAMETER_2;

    Generation = ReadAcquire((volatile LONG *)&Variable->Ptr);
    if (Shared)
        RtlReleaseSRWLockShared(Lock);
    else
        RtlReleaseSRWLockExclusive(Lock);

    Status = RtlWaitOnAddress(&Variable->Ptr, &Generation, sizeof(Generation), Timeout);

    if (Shared)
        RtlAcquireSRWLockShared(Lock);
    else
        RtlAcquireSRWLockExclusive(Lock);

    return Status;
}
