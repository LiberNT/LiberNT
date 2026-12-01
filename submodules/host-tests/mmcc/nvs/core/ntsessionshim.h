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
#define STATUS_RETRY ((NTSTATUS)0xC000022D)
#define STATUS_PENDING ((NTSTATUS)0x00000103)
#define KeGetCurrentIrql() (MiHostIrql)
#define MiSystem (*MiSessionTestSystem)
#define ASSERT MI_ASSERT
#define DPRINT1(...) ((void)0)
#define InterlockedIncrement(p) __sync_add_and_fetch((p), 1)
#define InterlockedDecrement(p) __sync_sub_and_fetch((p), 1)
#define InterlockedCompareExchange(p, n, o) MI_ATOMIC_CAS32(p, n, o)
#define InterlockedExchange(p, n) __atomic_exchange_n(p, n, __ATOMIC_SEQ_CST)
#define InterlockedAnd(p, n) __atomic_fetch_and(p, n, __ATOMIC_SEQ_CST)
#define PspSetProcessFlag(p, f) __atomic_fetch_or(&(p)->Flags, f, __ATOMIC_SEQ_CST)
#define MI_PROCESS_OF(p) ((PMI_PROCESS)(p)->Vm.VmWorkingSetList)

typedef ULONG LCID;
typedef LONG *PLONG;
typedef MI_MUTEX KGUARDED_MUTEX;
typedef struct _SESSION_TEST_RUNDOWN { volatile LONG State; } SESSION_TEST_RUNDOWN;
typedef LONG KSPIN_LOCK;
typedef SESSION_TEST_RUNDOWN EX_RUNDOWN_REF;
typedef PVOID PKTHREAD;
typedef struct _OBJECT_TYPE *POBJECT_TYPE;
typedef PVOID *PHANDLE;
#ifndef _Outptr_
#define _Outptr_
#endif
#ifndef _Outptr_result_maybenull_
#define _Outptr_result_maybenull_
#endif
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#include <include/internal/exwin32reg.h>
#define STATUS_IMAGE_ALREADY_LOADED ((NTSTATUS)0xC000010E)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011)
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
    volatile LONG Gate;
    volatile LONG Waiting;
    volatile LONG Deletes;
    volatile LONG TraceCount;
    char TraceKind[16];
    PVOID TraceDriver[16];
    PEPROCESS TraceProcess[16];
} SESSION_TEST_UNLOAD;

extern PMI_SYSTEM MiSessionTestSystem;
extern SESSION_TEST_UNLOAD MiSessionTestUnload;
extern _Thread_local PEPROCESS MiSessionTestCurrent;
extern volatile LONG MiSessionTestAllocations;
extern volatile LONG MiSessionTestFailAllocate;
extern LCID PsDefaultThreadLocaleId, PsDefaultSystemLocaleId;

static inline PEPROCESS PsGetCurrentProcess(VOID) { return MiSessionTestCurrent; }
static inline VOID KeInitializeGuardedMutex(KGUARDED_MUTEX *Lock) { MI_MUTEX_INIT(Lock); }
static inline VOID KeAcquireGuardedMutex(KGUARDED_MUTEX *Lock) { MI_MUTEX_ACQUIRE(Lock); }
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
static inline VOID SessionTestTrace(char Kind, PVOID Driver)
{
    LONG Index = InterlockedIncrement(&MiSessionTestUnload.TraceCount) - 1;

    if (Index >= 16)
        return;
    MiSessionTestUnload.TraceKind[Index] = Kind;
    MiSessionTestUnload.TraceDriver[Index] = Driver;
    MiSessionTestUnload.TraceProcess[Index] = MiSessionTestCurrent;
}
static inline VOID NTAPI IoCallSessionDriverUnload(PVOID Driver)
{
    if (MI_ATOMIC_READ32(&MiSessionTestUnload.Gate))
    {
        __atomic_store_n(&MiSessionTestUnload.Waiting, 1, __ATOMIC_SEQ_CST);
        while (MI_ATOMIC_READ32(&MiSessionTestUnload.Gate))
            sched_yield();
    }
    InterlockedIncrement(&MiSessionTestUnload.Count);
    MiSessionTestUnload.LastDriver = Driver;
    MiSessionTestUnload.LastProcess = MiSessionTestCurrent;
    if (MiSessionTestUnload.Hook != NULL)
        MiSessionTestUnload.Hook();
    SessionTestTrace('U', Driver);
}
static inline VOID NTAPI IoDeleteSessionDriver(PVOID Driver)
{
    InterlockedIncrement(&MiSessionTestUnload.Deletes);
    SessionTestTrace('D', Driver);
}

NTSTATUS NTAPI MmSessionCreate(PULONG SessionId);
typedef struct _MM_WIN32_LOAD { PVOID Session; PEX_WIN32_REGISTRY Registry; PEPROCESS Loader; } MM_WIN32_LOAD, *PMM_WIN32_LOAD;
NTSTATUS NTAPI MmClaimSessionWin32(PEX_WIN32_REGISTRY Registry, PMM_WIN32_LOAD Load);
VOID NTAPI MmRollbackSessionWin32(PMM_WIN32_LOAD Load);
VOID NTAPI MmReleaseSessionWin32Load(PMM_WIN32_LOAD Load);
NTSTATUS NTAPI MmSessionAddWin32Driver(PVOID DriverObject, PMM_WIN32_LOAD Load);
NTSTATUS NTAPI MmReferenceProcessWin32Registry(PEPROCESS Process, PEX_WIN32_REGISTRY *Registry, PBOOLEAN Managed);
NTSTATUS NTAPI MmSessionDelete(ULONG SessionId);
ULONG NTAPI MmGetSessionId(PEPROCESS Process);
ULONG NTAPI MmGetSessionIdEx(PEPROCESS Process);
ULONG NTAPI MmGetSessionLocaleId(VOID);
VOID NTAPI MmSetSessionLocaleId(LCID LocaleId);
PVOID NTAPI MmGetSessionById(ULONG SessionId);
NTSTATUS NTAPI MmSetProcessSession(PEPROCESS Process, ULONG SessionId);
NTSTATUS NTAPI MmMoveProcessToSession(PEPROCESS Process, ULONG SessionId);
NTSTATUS NTAPI MmAttachSession(PVOID SessionEntry, PKAPC_STATE State);
typedef VOID (NTAPI *PMM_SESSION_TARGET_ROUTINE)(PVOID Context);
typedef struct _MM_SESSION_TARGET_WAIT
{
    LIST_ENTRY Link;
    PMM_SESSION_TARGET_ROUTINE Routine;
    PVOID Context;
    BOOLEAN Parked;
} MM_SESSION_TARGET_WAIT, *PMM_SESSION_TARGET_WAIT;
NTSTATUS NTAPI MmAttachSessionTarget(PVOID SessionEntry, PKAPC_STATE State, PULONG Generation);
NTSTATUS NTAPI MmParkSessionTarget(PVOID SessionEntry, ULONG Generation, PMM_SESSION_TARGET_WAIT Wait);
BOOLEAN NTAPI MmCancelSessionTarget(PVOID SessionEntry, PMM_SESSION_TARGET_WAIT Wait);
VOID NTAPI MmJoinSessionTargets(PVOID SessionEntry);
VOID NTAPI MmDereferenceSessionOfRegistry(PVOID SessionEntry);
VOID MiSessionPublishProcess(PEPROCESS Process);
VOID NTAPI MmPublishSessionProcess(PEPROCESS Process);
VOID NTAPI MmDetachSession(PVOID SessionEntry, PKAPC_STATE State);
PVOID NTAPI MmGetNextSession(PVOID SessionEntry);
VOID NTAPI MmQuitNextSession(PVOID SessionEntry);
BOOLEAN MiSessionAddProcess(PEPROCESS Process);
VOID MiSessionRemoveProcess(PEPROCESS Process);
VOID MiSessionProcessCleaned(PEPROCESS Process);
PMI_ADDRESS_SPACE MiSessionSpaceOfProcess(PEPROCESS Process);
NTSTATUS NTAPI MmSessionAddDriver(PVOID DriverObject);
