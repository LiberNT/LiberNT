/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Critical sections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

/* LockCount: bit 0 is set while the section is free, bit 1 while no waiter is being woken,
   and the bits above hold the complement of the number of waiters */
#define CS_FREE 1
#define CS_NO_WAKE 2
#define CS_WAITER 4
#define CS_WAITERS(LockCount) (~(ULONG)(LockCount) >> 2)

#define CS_SPIN_MASK 0x00FFFFFF
#define CS_DEFAULT_SPIN_COUNT 2000
#define CS_DEBUG_POOL_SIZE 64
#define CS_DEBUG_IDENTIFIER 0x4353
#define CS_VALID_FLAGS (0x00FFFFFF | \
                        RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO | \
                        RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN | \
                        RTL_CRITICAL_SECTION_FLAG_STATIC_INIT | \
                        RTL_CRITICAL_SECTION_FLAG_RESOURCE_TYPE | \
                        RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO)
#define CS_KEPT_FLAGS (RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO | \
                       RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN | \
                       RTL_CRITICAL_SECTION_FLAG_RESOURCE_TYPE)

extern BOOLEAN LdrpShutdownInProgress;
extern HANDLE LdrpShutdownThreadId;

LARGE_INTEGER RtlpTimeout;
BOOLEAN RtlpTimeoutDisable;

/* The heap needs critical sections itself, so the first ones take their debug information from here */
static RTL_CRITICAL_SECTION_DEBUG RtlpDebugInfoPool[CS_DEBUG_POOL_SIZE];
static BOOLEAN RtlpDebugInfoPoolUsed[CS_DEBUG_POOL_SIZE];
static RTL_SRWLOCK RtlpDebugInfoLock = RTL_SRWLOCK_INIT;
static LIST_ENTRY RtlpCriticalSectionList = { &RtlpCriticalSectionList, &RtlpCriticalSectionList };

static
HANDLE
RtlpCriticalSectionOwner(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    return ReadPointerNoFence((PVOID const volatile *)&CriticalSection->OwningThread);
}

static
LOGICAL
RtlpIsPooledDebugInfo(
    _In_ PRTL_CRITICAL_SECTION_DEBUG DebugInfo)
{
    return DebugInfo >= RtlpDebugInfoPool && DebugInfo < RtlpDebugInfoPool + CS_DEBUG_POOL_SIZE;
}

static
VOID
RtlpFreeDebugInfo(
    _In_ PRTL_CRITICAL_SECTION_DEBUG DebugInfo)
{
    LOGICAL Pooled = RtlpIsPooledDebugInfo(DebugInfo);

    RtlAcquireSRWLockExclusive(&RtlpDebugInfoLock);
    RemoveEntryList(&DebugInfo->ProcessLocksList);
    if (Pooled)
    {
        ASSERT(RtlpDebugInfoPoolUsed[DebugInfo - RtlpDebugInfoPool]);
        RtlZeroMemory(DebugInfo, sizeof(*DebugInfo));
        RtlpDebugInfoPoolUsed[DebugInfo - RtlpDebugInfoPool] = FALSE;
    }
    RtlReleaseSRWLockExclusive(&RtlpDebugInfoLock);

    if (!Pooled)
        RtlFreeHeap(RtlGetProcessHeap(), 0, DebugInfo);
}

static
PRTL_CRITICAL_SECTION_DEBUG
RtlpAllocateDebugInfo(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    PRTL_CRITICAL_SECTION_DEBUG DebugInfo = NULL;
    ULONG Index;

    RtlAcquireSRWLockExclusive(&RtlpDebugInfoLock);
    for (Index = 0; Index < CS_DEBUG_POOL_SIZE; Index++)
    {
        if (!RtlpDebugInfoPoolUsed[Index])
        {
            RtlpDebugInfoPoolUsed[Index] = TRUE;
            DebugInfo = &RtlpDebugInfoPool[Index];
            break;
        }
    }
    RtlReleaseSRWLockExclusive(&RtlpDebugInfoLock);

    if (DebugInfo == NULL)
    {
        DebugInfo = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*DebugInfo));
        if (DebugInfo == NULL)
            return NULL;
    }

    RtlZeroMemory(DebugInfo, sizeof(*DebugInfo));
    if (ReadULongPtrNoFence(&CriticalSection->SpinCount) & RTL_CRITICAL_SECTION_FLAG_RESOURCE_TYPE)
        DebugInfo->Type = RTL_RESOURCE_TYPE;
    else
        DebugInfo->Type = RTL_CRITSECT_TYPE;
    DebugInfo->CriticalSection = CriticalSection;
    DebugInfo->SpareWORD = CS_DEBUG_IDENTIFIER;

    RtlAcquireSRWLockExclusive(&RtlpDebugInfoLock);
    InsertTailList(&RtlpCriticalSectionList, &DebugInfo->ProcessLocksList);
    RtlReleaseSRWLockExclusive(&RtlpDebugInfoLock);
    return DebugInfo;
}

static
VOID
RtlpRecordContention(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    PVOID volatile *Field = (PVOID volatile *)&CriticalSection->DebugInfo;
    PRTL_CRITICAL_SECTION_DEBUG DebugInfo, Installed;

    DebugInfo = InterlockedCompareExchangePointer(Field, NULL, NULL);
    if (DebugInfo == LongToPtr(-1))
    {
        if (ReadULongPtrNoFence(&CriticalSection->SpinCount) & RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO)
            return;

        DebugInfo = RtlpAllocateDebugInfo(CriticalSection);
        if (DebugInfo == NULL)
            return;

        Installed = InterlockedCompareExchangePointer(Field, DebugInfo, LongToPtr(-1));
        if (Installed != LongToPtr(-1))
        {
            RtlpFreeDebugInfo(DebugInfo);
            DebugInfo = Installed;
        }
    }

    if (DebugInfo != NULL)
        InterlockedIncrement((LONG volatile *)&DebugInfo->ContentionCount);
}

static
VOID
RtlpOwnCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    ASSERT(RtlpCriticalSectionOwner(CriticalSection) == NULL);
    WritePointerNoFence((PVOID volatile *)&CriticalSection->OwningThread, NtCurrentTeb()->ClientId.UniqueThread);
    CriticalSection->RecursionCount = 1;
}

static
LOGICAL
RtlpTryLockCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    LONG Old, Seen;

    for (Old = ReadNoFence(&CriticalSection->LockCount); Old & CS_FREE; Old = Seen)
    {
        Seen = InterlockedCompareExchange(&CriticalSection->LockCount, Old & ~CS_FREE, Old);
        if (Seen == Old)
            return TRUE;
    }
    return FALSE;
}

static
LOGICAL
RtlpSpinOnCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection,
    _In_ ULONG SpinCount)
{
    while (SpinCount-- != 0)
    {
        if (RtlpTryLockCriticalSection(CriticalSection))
            return TRUE;
        YieldProcessor();
    }
    return FALSE;
}

/* A woken thread stops being the one that is woken, whether it gets the lock or waits again */
static
LOGICAL
RtlpLockOrJoinWaiters(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection,
    _In_ LOGICAL Woken)
{
    LONG Old, New, Seen;

    for (Old = ReadNoFence(&CriticalSection->LockCount); ; Old = Seen)
    {
        ASSERT(!Woken || !(Old & CS_NO_WAKE));

        New = (Old & CS_FREE) ? (Old & ~CS_FREE) : (LONG)((ULONG)Old - CS_WAITER);
        if (Woken)
            New |= CS_NO_WAKE;

        Seen = InterlockedCompareExchange(&CriticalSection->LockCount, New, Old);
        if (Seen == Old)
            return (Old & CS_FREE) != 0;
    }
}

/* Fails when a thread that leaves the section has already chosen this waiter */
static
LOGICAL
RtlpLeaveWaiters(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    LONG Old, Seen;

    for (Old = ReadNoFence(&CriticalSection->LockCount); CS_WAITERS(Old) != 0; Old = Seen)
    {
        Seen = InterlockedCompareExchange(&CriticalSection->LockCount, (LONG)((ULONG)Old + CS_WAITER), Old);
        if (Seen == Old)
            return TRUE;
    }
    return FALSE;
}

/* An owner may have put a real event in the section instead of leaving it to the keyed event */
static
HANDLE
RtlpCriticalSectionEvent(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    HANDLE Event = ReadPointerNoFence((PVOID const volatile *)&CriticalSection->LockSemaphore);

    return Event == INVALID_HANDLE_VALUE ? NULL : Event;
}

static
NTSTATUS
RtlpWaitForLeave(
    _In_ PRTL_CRITICAL_SECTION CriticalSection,
    _In_opt_ PLARGE_INTEGER Timeout)
{
    HANDLE Event = RtlpCriticalSectionEvent(CriticalSection);

    if (Event != NULL)
        return NtWaitForSingleObject(Event, FALSE, Timeout);
    return NtWaitForKeyedEvent(NULL, CriticalSection, FALSE, Timeout);
}

static
VOID
RtlpWakeWaiter(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    HANDLE Event = RtlpCriticalSectionEvent(CriticalSection);

    if (Event != NULL)
        NtSetEvent(Event, NULL);
    else
        NtReleaseKeyedEvent(NULL, CriticalSection, FALSE, NULL);
}

static
VOID
RtlpWaitOnCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    LOGICAL Woken = FALSE;
    EXCEPTION_RECORD Record;
    PLARGE_INTEGER Timeout;
    NTSTATUS Status;

    InterlockedCompareExchangePointer((PVOID volatile *)&CriticalSection->LockSemaphore, INVALID_HANDLE_VALUE, NULL);
    RtlpRecordContention(CriticalSection);

    while (!RtlpLockOrJoinWaiters(CriticalSection, Woken))
    {
        Timeout = RtlpTimeoutDisable ? NULL : &RtlpTimeout;
        Status = RtlpWaitForLeave(CriticalSection, Timeout);
        if (Status == STATUS_TIMEOUT)
        {
            if (RtlpLeaveWaiters(CriticalSection))
            {
                DPRINT1("Timeout on critical section %p, owned by thread %p\n",
                        CriticalSection, RtlpCriticalSectionOwner(CriticalSection));
                RtlZeroMemory(&Record, sizeof(Record));
                Record.ExceptionCode = STATUS_POSSIBLE_DEADLOCK;
                Record.NumberParameters = 1;
                Record.ExceptionInformation[0] = (ULONG_PTR)CriticalSection;
                RtlRaiseException(&Record);
                Woken = FALSE;
                continue;
            }
            Status = RtlpWaitForLeave(CriticalSection, NULL);
        }
        if (!NT_SUCCESS(Status))
            RtlRaiseStatus(Status);
        Woken = TRUE;
    }
}

static
VOID
RtlpEnterContendedCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    ULONG_PTR SpinCount = ReadULongPtrNoFence(&CriticalSection->SpinCount);

    if (ReadPointerNoFence((PVOID const volatile *)&CriticalSection->DebugInfo) == NULL &&
        ReadNoFence(&CriticalSection->LockCount) == 0)
    {
        RtlRaiseStatus(STATUS_ACCESS_VIOLATION);
    }

    if (RtlpSpinOnCriticalSection(CriticalSection, SpinCount & CS_SPIN_MASK))
        return;

    if (LdrpShutdownInProgress && LdrpShutdownThreadId == NtCurrentTeb()->RealClientId.UniqueThread)
        NtTerminateProcess(NtCurrentProcess(), STATUS_THREAD_IS_TERMINATING);

    RtlpWaitOnCriticalSection(CriticalSection);

    if ((SpinCount & RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN) && (SpinCount & CS_SPIN_MASK) != 0)
        WriteULongPtrNoFence(&CriticalSection->SpinCount, SpinCount - 1);
}

NTSTATUS
NTAPI
RtlEnterCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    if (!RtlpTryLockCriticalSection(CriticalSection))
    {
        if (RtlpCriticalSectionOwner(CriticalSection) == NtCurrentTeb()->ClientId.UniqueThread)
        {
            CriticalSection->RecursionCount++;
            return STATUS_SUCCESS;
        }
        RtlpEnterContendedCriticalSection(CriticalSection);
    }

    RtlpOwnCriticalSection(CriticalSection);
    return STATUS_SUCCESS;
}

LOGICAL
NTAPI
RtlTryEnterCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    if (RtlpTryLockCriticalSection(CriticalSection))
    {
        RtlpOwnCriticalSection(CriticalSection);
        return TRUE;
    }

    if (RtlpCriticalSectionOwner(CriticalSection) == NtCurrentTeb()->ClientId.UniqueThread)
    {
        CriticalSection->RecursionCount++;
        return TRUE;
    }
    return FALSE;
}

static
LOGICAL
RtlpChooseWaiter(
    _In_ LONG LockCount)
{
    return (LockCount & CS_NO_WAKE) && CS_WAITERS(LockCount) != 0;
}

NTSTATUS
NTAPI
RtlLeaveCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    LONG Old, New, Seen;

    if (--CriticalSection->RecursionCount != 0)
        return STATUS_SUCCESS;

    WritePointerNoFence((PVOID volatile *)&CriticalSection->OwningThread, NULL);

    for (Old = ReadNoFence(&CriticalSection->LockCount); ; Old = Seen)
    {
        New = Old | CS_FREE;
        if (RtlpChooseWaiter(Old))
            New = (LONG)((ULONG)New + CS_WAITER) & ~CS_NO_WAKE;

        Seen = InterlockedCompareExchange(&CriticalSection->LockCount, New, Old);
        if (Seen == Old)
            break;
    }

    if (RtlpChooseWaiter(Old))
        RtlpWakeWaiter(CriticalSection);
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlpUnWaitCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    LONG Old, New, Seen;

    for (Old = ReadNoFence(&CriticalSection->LockCount); RtlpChooseWaiter(Old); Old = Seen)
    {
        New = (LONG)((ULONG)Old + CS_WAITER) & ~CS_NO_WAKE;
        Seen = InterlockedCompareExchange(&CriticalSection->LockCount, New, Old);
        if (Seen == Old)
        {
            RtlpWakeWaiter(CriticalSection);
            return;
        }
    }
}

NTSTATUS
NTAPI
RtlpWaitForCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    UNREFERENCED_PARAMETER(CriticalSection);
    return STATUS_SUCCESS;
}

VOID
NTAPI
RtlpNotOwnerCriticalSection(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    DPRINT1("Critical section %p is owned by thread %p\n",
            CriticalSection, RtlpCriticalSectionOwner(CriticalSection));
    RtlRaiseStatus(STATUS_RESOURCE_NOT_OWNED);
}

VOID
NTAPI
RtlCheckForOrphanedCriticalSections(
    _In_ HANDLE Thread)
{
    UNREFERENCED_PARAMETER(Thread);
}

NTSTATUS
NTAPI
RtlInitializeCriticalSectionEx(
    _Out_ PRTL_CRITICAL_SECTION CriticalSection,
    _In_ ULONG SpinCount,
    _In_ ULONG Flags)
{
    const ULONG DebugFlags = RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO | RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO;

    if ((Flags & ~CS_VALID_FLAGS) || (Flags & DebugFlags) == DebugFlags)
        return STATUS_INVALID_PARAMETER_3;
    if (SpinCount & ~CS_SPIN_MASK)
        return STATUS_INVALID_PARAMETER_2;
    if (Flags & RTL_CRITICAL_SECTION_FLAG_STATIC_INIT)
        return STATUS_SUCCESS;

    if (SpinCount == 0)
        Flags |= RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN;
    if (NtCurrentPeb()->NumberOfProcessors <= 1)
    {
        if (SpinCount == 0)
            Flags &= ~RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN;
        SpinCount = 0;
    }
    else if (Flags & RTL_CRITICAL_SECTION_FLAG_DYNAMIC_SPIN)
    {
        SpinCount = CS_DEFAULT_SPIN_COUNT;
    }

    CriticalSection->LockCount = -1;
    CriticalSection->RecursionCount = 0;
    CriticalSection->OwningThread = NULL;
    CriticalSection->LockSemaphore = NULL;
    CriticalSection->SpinCount = SpinCount | (Flags & CS_KEPT_FLAGS);
    CriticalSection->DebugInfo = LongToPtr(-1);

    if (Flags & RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO)
    {
        CriticalSection->DebugInfo = RtlpAllocateDebugInfo(CriticalSection);
        if (CriticalSection->DebugInfo == NULL)
            return STATUS_NO_MEMORY;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlInitializeCriticalSectionAndSpinCount(
    _Out_ PRTL_CRITICAL_SECTION CriticalSection,
    _In_ ULONG SpinCount)
{
    return RtlInitializeCriticalSectionEx(CriticalSection, SpinCount & CS_SPIN_MASK, 0);
}

NTSTATUS
NTAPI
RtlInitializeCriticalSection(
    _Out_ PRTL_CRITICAL_SECTION CriticalSection)
{
    return RtlInitializeCriticalSectionEx(CriticalSection, 0, 0);
}

NTSTATUS
NTAPI
RtlDeleteCriticalSection(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection)
{
    PRTL_CRITICAL_SECTION_DEBUG DebugInfo = CriticalSection->DebugInfo;

    /* A copy of a section shares the debug information with the original, and a static one brings its own */
    if (DebugInfo != NULL &&
        DebugInfo != LongToPtr(-1) &&
        DebugInfo->CriticalSection == CriticalSection &&
        DebugInfo->SpareWORD == CS_DEBUG_IDENTIFIER)
    {
        RtlpFreeDebugInfo(DebugInfo);
    }

    RtlZeroMemory(CriticalSection, sizeof(*CriticalSection));
    return STATUS_SUCCESS;
}

ULONG
NTAPI
RtlSetCriticalSectionSpinCount(
    _Inout_ PRTL_CRITICAL_SECTION CriticalSection,
    _In_ ULONG SpinCount)
{
    ULONG_PTR Old = ReadULongPtrNoFence(&CriticalSection->SpinCount);

    if (NtCurrentPeb()->NumberOfProcessors <= 1)
        SpinCount = 0;
    WriteULongPtrNoFence(&CriticalSection->SpinCount, (Old & ~(ULONG_PTR)CS_SPIN_MASK) | (SpinCount & CS_SPIN_MASK));
    return (ULONG)(Old & CS_SPIN_MASK);
}

LOGICAL
NTAPI
RtlIsCriticalSectionLocked(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    return !(ReadNoFence(&CriticalSection->LockCount) & CS_FREE);
}

LOGICAL
NTAPI
RtlIsCriticalSectionLockedByThread(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    return RtlIsCriticalSectionLocked(CriticalSection) &&
           RtlpCriticalSectionOwner(CriticalSection) == NtCurrentTeb()->ClientId.UniqueThread;
}

LONG
NTAPI
RtlGetCriticalSectionRecursionCount(
    _In_ PRTL_CRITICAL_SECTION CriticalSection)
{
    if (RtlpCriticalSectionOwner(CriticalSection) != NtCurrentTeb()->ClientId.UniqueThread)
        return 0;
    return CriticalSection->RecursionCount;
}
