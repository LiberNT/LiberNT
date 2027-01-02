/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/ntsessionshim.h
 * PURPOSE:     NT session memory host-test compatibility definitions
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once
#include <mm/include/miproc.h>

#define NTAPI
#define NonPagedPool 0
#define PSF_PROCESS_IN_SESSION_BIT 0x00010000
#define STATUS_INVALID_SYSTEM_SERVICE ((NTSTATUS)0xC000001C)
#define STATUS_ALREADY_COMMITTED ((NTSTATUS)0xC0000021)
#define STATUS_PROCESS_IS_TERMINATING ((NTSTATUS)0xC000010A)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() (MiHostIrql)
#define MiSystem (*MiSessionTestSystem)
#define ASSERT MI_ASSERT
#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch((p), 1)
#define InterlockedCompareExchange(p, n, o) MI_ATOMIC_CAS32(p, n, o)
#define InterlockedExchange(p, n) __atomic_exchange_n(p, n, __ATOMIC_SEQ_CST)
#define ReadULongAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define WriteULongRelease(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define InterlockedAnd(p, n) (MiSessionTestLeaving(), __atomic_fetch_and(p, n, __ATOMIC_SEQ_CST))
#define PspSetProcessFlag(p, f) __atomic_fetch_or(&(p)->Flags, f, __ATOMIC_SEQ_CST)
#define MI_PROCESS_OF(p) ((PMI_PROCESS)(p)->Vm.VmWorkingSetList)

typedef ULONG LCID;
typedef LONG *PLONG;
typedef MI_MUTEX KGUARDED_MUTEX;
typedef struct _SESSION_TEST_RUNDOWN { volatile LONG State; } SESSION_TEST_RUNDOWN;
typedef struct _SESSION_TEST_KPROCESS { PEPROCESS Owner; } SESSION_TEST_KPROCESS;
typedef struct _SESSION_TEST_APC_STATE { PEPROCESS Process; } KAPC_STATE, *PKAPC_STATE;
struct _EPROCESS_HOST
{
    SESSION_TEST_KPROCESS Pcb;
    volatile LONG References;
    ULONG Flags;
    ULONG AddressSpaceInitialized;
    PVOID Session;
    struct
    {
        struct { BOOLEAN SessionLeader; } Flags;
        PVOID VmWorkingSetList;
    } Vm;
    SESSION_TEST_RUNDOWN RundownProtect;
};

typedef struct _SESSION_TEST_UNLOAD
{
    volatile LONG Count;
    PVOID LastDriver;
    PEPROCESS LastProcess;
    VOID (*Hook)(VOID);
} SESSION_TEST_UNLOAD;

extern PMI_SYSTEM MiSessionTestSystem;
extern SESSION_TEST_UNLOAD MiSessionTestUnload;
extern _Thread_local PEPROCESS MiSessionTestCurrent;
extern volatile LONG MiSessionTestLockCount;
extern VOID (*MiSessionTestLeaveHook)(VOID);
extern volatile LONG MiSessionTestAllocations;
extern volatile LONG MiSessionTestFailAllocate;
extern LCID PsDefaultThreadLocaleId, PsDefaultSystemLocaleId;

/* Runs where a process has left its session and may not have joined the next one yet */
static inline VOID MiSessionTestLeaving(VOID) { if (MiSessionTestLeaveHook != NULL) MiSessionTestLeaveHook(); }
static inline PEPROCESS PsGetCurrentProcess(VOID) { return MiSessionTestCurrent; }
static inline VOID KeInitializeGuardedMutex(KGUARDED_MUTEX *Lock) { MI_MUTEX_INIT(Lock); }
static inline VOID KeAcquireGuardedMutex(KGUARDED_MUTEX *Lock) { MI_MUTEX_ACQUIRE(Lock); InterlockedIncrement(&MiSessionTestLockCount); }
static inline VOID KeReleaseGuardedMutex(KGUARDED_MUTEX *Lock) { MI_MUTEX_RELEASE(Lock); }
static inline PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head)
{
    PLIST_ENTRY Entry = Head->Flink;

    RemoveEntryList(Entry);
    return Entry;
}
static inline PVOID ExAllocatePoolWithTag(ULONG Pool, SIZE_T Size, ULONG Tag)
{
    PVOID Allocation;
    (void)Pool; (void)Tag;
    if (MI_ATOMIC_READ32(&MiSessionTestFailAllocate)) return NULL;
    Allocation = malloc(Size);
    if (Allocation != NULL) InterlockedIncrement(&MiSessionTestAllocations);
    return Allocation;
}
static inline VOID ExFreePoolWithTag(PVOID Allocation, ULONG Tag)
{
    (void)Tag;
    InterlockedDecrement(&MiSessionTestAllocations);
    free(Allocation);
}
static inline BOOLEAN ExAcquireRundownProtection(SESSION_TEST_RUNDOWN *Rundown)
{
    LONG State;
    do
    {
        State = MI_ATOMIC_READ32(&Rundown->State);
        if (State & 1) return FALSE;
    } while (MI_ATOMIC_CAS32(&Rundown->State, State + 2, State) != State);
    return TRUE;
}
static inline VOID ExReleaseRundownProtection(SESSION_TEST_RUNDOWN *Rundown)
{
    MI_ASSERT(MI_ATOMIC_ADD32(&Rundown->State, -2) >= 2);
}
static inline VOID ObReferenceObject(PEPROCESS Process) { InterlockedIncrement(&Process->References); }
static inline VOID ObDereferenceObject(PEPROCESS Process) { MI_ASSERT(InterlockedDecrement(&Process->References) >= 1); }
static inline VOID KeStackAttachProcess(SESSION_TEST_KPROCESS *Process, PKAPC_STATE State)
{
    State->Process = MiSessionTestCurrent;
    MiSessionTestCurrent = Process->Owner;
}
static inline VOID KeUnstackDetachProcess(PKAPC_STATE State) { MiSessionTestCurrent = State->Process; }
static inline VOID NTAPI IoUnloadSessionDriver(PVOID Driver)
{
    InterlockedIncrement(&MiSessionTestUnload.Count);
    MiSessionTestUnload.LastDriver = Driver;
    MiSessionTestUnload.LastProcess = MiSessionTestCurrent;
    if (MiSessionTestUnload.Hook != NULL)
        MiSessionTestUnload.Hook();
}

NTSTATUS NTAPI MmSessionCreate(PULONG SessionId);
NTSTATUS NTAPI MmSessionDelete(ULONG SessionId);
ULONG NTAPI MmGetSessionId(PEPROCESS Process);
ULONG NTAPI MmGetNewProcessSessionId(VOID);
ULONG NTAPI MmGetSessionIdEx(PEPROCESS Process);
ULONG NTAPI MmGetSessionLocaleId(VOID);
VOID NTAPI MmSetSessionLocaleId(LCID LocaleId);
PVOID NTAPI MmGetSessionById(ULONG SessionId);
NTSTATUS NTAPI MmSetProcessSession(PEPROCESS Process, ULONG SessionId);
NTSTATUS NTAPI MmMoveProcessToSession(PEPROCESS Process, ULONG SessionId);
NTSTATUS NTAPI MmAttachSession(PVOID SessionEntry, PKAPC_STATE State);
VOID NTAPI MmDetachSession(PVOID SessionEntry, PKAPC_STATE State);
PVOID NTAPI MmGetNextSession(PVOID SessionEntry);
VOID NTAPI MmQuitNextSession(PVOID SessionEntry);
BOOLEAN MiSessionAddProcess(PEPROCESS Process);
VOID MiSessionRemoveProcess(PEPROCESS Process);
VOID MiSessionProcessCleaned(PEPROCESS Process);
PMI_ADDRESS_SPACE MiSessionSpaceOfProcess(PEPROCESS Process);
NTSTATUS NTAPI MmSessionAddDriver(PVOID DriverObject);
