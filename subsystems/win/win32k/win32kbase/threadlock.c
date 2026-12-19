/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Thread locks: user object references a thread releases when it dies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"

VOID
NTAPI
W32kThreadLock(
    _In_ PVOID Object,
    _Out_ PW32K_THREAD_LOCK Lock)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Object != NULL);
    ASSERT(Lock != NULL);

    W32kReferenceUserObject(Object);
    Lock->Object = Object;
    Lock->Next = NULL;
    if (W32Thread == NULL)
        return;
    ASSERT(W32Thread->ThreadLocks != Lock);
    Lock->Next = W32Thread->ThreadLocks;
    W32Thread->ThreadLocks = Lock;
}

VOID
NTAPI
W32kThreadUnlock(
    _Inout_ PW32K_THREAD_LOCK Lock)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PVOID Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Lock != NULL);
    ASSERT(Lock->Object != NULL);

    if (W32Thread != NULL)
    {
        ASSERT(W32Thread->ThreadLocks == Lock);
        W32Thread->ThreadLocks = Lock->Next;
    }
    Object = Lock->Object;
    Lock->Object = NULL;
    Lock->Next = NULL;
    W32kDereferenceUserObject(Object);
}

VOID
NTAPI
W32kCleanupThreadLocks(
    _Inout_ PW32K_THREAD W32Thread)
{
    PW32K_THREAD_LOCK Lock;
    PVOID Object;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32Thread != NULL);

    while ((Lock = W32Thread->ThreadLocks) != NULL)
    {
        ASSERT(Lock->Object != NULL);
        W32Thread->ThreadLocks = Lock->Next;
        Object = Lock->Object;
        Lock->Object = NULL;
        W32kDereferenceUserObject(Object);
    }
}
