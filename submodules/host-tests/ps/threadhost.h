/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The process manager sources that make a thread, on an object, memory and thread manager that record what
 *              they are asked for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ntos/ps/psjob.c"
#include "ntos/ps/psprocess.c"
#include "ntos/ps/psuserprocess.c"
#include "ntos/ps/psthread.c"
#include <hostrt.h>

#define USER_HANDLE    ((HANDLE)(ULONG_PTR)0x40)
#define EVENT_HANDLE   ((HANDLE)(ULONG_PTR)0x44)
#define THREAD_HANDLE  ((HANDLE)(ULONG_PTR)0x80)
#define SYSTEM_HANDLE  ((HANDLE)(LONG_PTR)(LONG)0x80000004)
#define TARGET_HANDLE  ((HANDLE)(LONG_PTR)(LONG)0x80000100)
#define THREAD_ID      ((HANDLE)(ULONG_PTR)0x1234)
#define PROCESS_ID     ((HANDLE)(ULONG_PTR)0x5678)
#define PROCESSORS     4
#define ALL_PROCESSORS (((KAFFINITY)1 << PROCESSORS) - 1)
#define NO_PROCESSOR   MAXULONG
#define LARGE_RESERVE  ((SIZE_T)1 << 46)
#define NEVER          MAXULONG

typedef struct _TEST_HANDLE
{
    HANDLE Value;
    PVOID Object;
    POBJECT_TYPE Type;
    ACCESS_MASK Access;
    BOOLEAN Kernel;
} TEST_HANDLE;

typedef struct _TEST_REGION
{
    PEPROCESS Process;
    ULONG_PTR Base;
    BOOLEAN Live;
} TEST_REGION;

static OBJECT_TYPE ProcessType, ThreadType, EventType;
POBJECT_TYPE PsProcessType = &ProcessType, PsThreadType = &ThreadType;
PVOID PspRtlUserThreadStart = (PVOID)(ULONG_PTR)0x7FF800001000;
ULONG MmReadClusterSize = 7;
ULONG PspProcessNotifyRoutineCount, PspThreadNotifyRoutineCount;

static ETHREAD Creator;
static EPROCESS First, Second, System;
static EWOW64PROCESS Wow64;
static KEVENT Event;
static TEB Teb;
static TEB32 Teb32;
static union { ETHREAD Thread; UCHAR Bytes[sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION]; } New;
static UCHAR KernelStack[16];
static PKSYSTEM_ROUTINE Startup;

static TEST_HANDLE Handles[5];
static ULONG Lookups, SwapAfter;
static TEST_REGION Regions[8];
static ULONG RegionCount;
static LONG ProcessReferences, ThreadReferences;
static ULONG ThreadHandles, Made, Tebs, KernelStacks, Cids;
static ULONG Started, Readied, Held, UserModeEntries, Terminations;
static KAFFINITY Affinity, ProcessAffinity;
static ULONG Ideal;
static PEPROCESS CpuAreaProcess;
static NTSTATUS InsertStatus, WriteStatus;

/* What happens while the thread is made, after its attributes were looked at */
static void (*Meanwhile)(void);
/* What its creator has when the thread is readied */
static void (*AtReady)(void);

static TEST_HANDLE *
FindHandle(HANDLE Value, KPROCESSOR_MODE Mode)
{
    ULONG i;

    if (Lookups++ == SwapAfter)
    {
        Handles[0].Object = &Second;
        Handles[0].Access = PROCESS_QUERY_LIMITED_INFORMATION;
    }
    for (i = 0; i < RTL_NUMBER_OF(Handles); i++)
    {
        if (Handles[i].Value == Value && Value != NULL && (Mode == KernelMode || !Handles[i].Kernel))
            return &Handles[i];
    }
    return NULL;
}

static PEPROCESS
KernelLookup(HANDLE Value)
{
    TEST_HANDLE *Handle = FindHandle(Value, KernelMode);

    return Handle != NULL && Handle->Type == PsProcessType ? Handle->Object : NULL;
}

static BOOLEAN IsProcess(PVOID Object) { return Object == &First || Object == &Second || Object == &System; }

LONG_PTR FASTCALL
ObfReferenceObject(PVOID Object)
{
    ProcessReferences += IsProcess(Object);
    ThreadReferences += Object == &New.Thread;
    return 1;
}

/* The last reference of a thread takes what the thread has: its identifier, its stack and its reference on the process */
LONG_PTR FASTCALL
ObfDereferenceObject(PVOID Object)
{
    ProcessReferences -= IsProcess(Object);
    if (Object == &New.Thread && --ThreadReferences == 0)
    {
        Cids -= New.Thread.Cid.UniqueThread != NULL;
        KernelStacks -= New.Thread.Tcb.InitialStack != NULL;
        ProcessReferences -= New.Thread.Tcb.Process != NULL;
    }
    return 1;
}

NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Value, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    TEST_HANDLE *Handle = FindHandle(Value, Mode);

    *Object = NULL;
    if (Handle == NULL)
        return STATUS_INVALID_HANDLE;
    if (Handle->Type != Type)
        return STATUS_OBJECT_TYPE_MISMATCH;
    if (Mode != KernelMode && (Access & ~Handle->Access) != 0)
        return STATUS_ACCESS_DENIED;
    *Object = Handle->Object;
    ObfReferenceObject(*Object);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type,
                      KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    HOST_CHECK((Attributes & OBJ_KERNEL_HANDLE) != 0 && Mode == KernelMode && Handles[4].Value == NULL);
    Handles[4] = (TEST_HANDLE){ TARGET_HANDLE, Object, Type, Access, TRUE };
    *Handle = TARGET_HANDLE;
    return STATUS_SUCCESS;
}

static NTSTATUS
CloseHandle(HANDLE Handle)
{
    if (Handle == THREAD_HANDLE)
    {
        HOST_CHECK(ThreadHandles == 1);
        ThreadHandles--;
        ObfDereferenceObject(&New.Thread);
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Handle == TARGET_HANDLE && Handles[4].Value == TARGET_HANDLE);
    Handles[4].Value = NULL;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return CloseHandle(Handle); }
NTSTATUS NTAPI ObCloseHandle(HANDLE Handle, KPROCESSOR_MODE Mode) { return CloseHandle(Handle); }

NTSTATUS NTAPI
ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE Mode,
               PVOID Context, ULONG Size, ULONG Paged, ULONG NonPaged, PVOID *Object)
{
    HOST_CHECK(Type == PsThreadType && Size <= sizeof(New) && ThreadReferences == 0);
    Made++;
    ThreadReferences = 1;
    *Object = &New.Thread;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObInsertObject(PVOID Object, PACCESS_STATE State, ACCESS_MASK Access, ULONG Bias, PVOID *NewObject, PHANDLE Handle)
{
    HOST_CHECK_MSG(Started == 1, "the thread can be opened before it is started, which resets what is set on it");
    if (!NT_SUCCESS(InsertStatus))
    {
        ObfDereferenceObject(Object);
        return InsertStatus;
    }
    ThreadHandles++;
    *Handle = THREAD_HANDLE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwAllocateVirtualMemory(HANDLE Handle, PVOID *Base, ULONG_PTR ZeroBits, PSIZE_T Size, ULONG Type, ULONG Protect)
{
    PEPROCESS Process = KernelLookup(Handle);

    if (Process == NULL)
        return STATUS_INVALID_HANDLE;
    if ((Type & MEM_RESERVE) == 0)
        return STATUS_SUCCESS;
    if (*Size >= LARGE_RESERVE)
        return STATUS_NO_MEMORY;
    if (RegionCount == RTL_NUMBER_OF(Regions))
        HostFail("too many reservations");
    Regions[RegionCount].Process = Process;
    Regions[RegionCount].Base = (ULONG_PTR)(RegionCount + 1) << 24;
    Regions[RegionCount].Live = TRUE;
    *Base = (PVOID)Regions[RegionCount++].Base;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ZwAllocateVirtualMemoryEx(HANDLE Handle, PVOID *Base, PSIZE_T Size, ULONG Type, ULONG Protect,
                          PMEM_EXTENDED_PARAMETER Parameters, ULONG Count)
{
    return ZwAllocateVirtualMemory(Handle, Base, 0, Size, Type, Protect);
}

NTSTATUS NTAPI
ZwFreeVirtualMemory(HANDLE Handle, PVOID *Base, PSIZE_T Size, ULONG Type)
{
    PEPROCESS Process = KernelLookup(Handle);
    ULONG i;

    for (i = 0; i < RegionCount; i++)
    {
        if (Regions[i].Live && Regions[i].Base == (ULONG_PTR)*Base)
        {
            HOST_CHECK_MSG(Regions[i].Process == Process, "a stack is freed in another process than it was made in");
            if (Regions[i].Process == Process)
                Regions[i].Live = FALSE;
            return STATUS_SUCCESS;
        }
    }
    HOST_CHECK_MSG(FALSE, "%p is freed but was not reserved", *Base);
    return STATUS_MEMORY_NOT_ALLOCATED;
}

NTSTATUS NTAPI
ZwWriteVirtualMemory(HANDLE Handle, PVOID Base, PVOID Buffer, SIZE_T Size, PSIZE_T Written)
{
    CpuAreaProcess = KernelLookup(Handle);
    return WriteStatus;
}

BOOLEAN NTAPI
MmGetUserStackRange(PEPROCESS Process, PULONG64 Lowest, PULONG64 Highest)
{
    *Lowest = 0x10000;
    *Highest = 0x7FFFFFFF;
    return TRUE;
}

NTSTATUS NTAPI
PsGetWow64SystemDll(PEPROCESS Process, PVOID *Base, PULONG ThreadStart)
{
    *ThreadStart = 0x77001000;
    return STATUS_SUCCESS;
}

VOID NTAPI
PsArchInitializeUserThreadContext(PCONTEXT Context, PVOID ThreadStart, PVOID StartRoutine, PVOID Argument, PVOID StackBase)
{
}

NTSTATUS NTAPI
PspInsertCid(PVOID Object, PHANDLE Cid)
{
    Cids++;
    *Cid = THREAD_ID;
    return STATUS_SUCCESS;
}

VOID NTAPI
PspRemoveCid(HANDLE Cid)
{
    HOST_CHECK(Cid == THREAD_ID && Cids == 1);
    Cids--;
}

PVOID NTAPI
MmCreateKernelStack(BOOLEAN Gui, UCHAR Node)
{
    KernelStacks++;
    return KernelStack;
}

NTSTATUS NTAPI
MmCreateTeb(PEPROCESS Target, PCLIENT_ID ClientId, PINITIAL_TEB InitialTeb, PINITIAL_TEB Wow64InitialTeb, PTEB *Base)
{
    HOST_CHECK(ClientId->UniqueThread == THREAD_ID);
    Tebs++;
    memset(&Teb, 0, sizeof(Teb));
    memset(&Teb32, 0, sizeof(Teb32));
    if (Wow64InitialTeb != NULL)
        Teb.WowTebOffset = (LONG)((PUCHAR)&Teb32 - (PUCHAR)&Teb);
    *Base = &Teb;
    return STATUS_SUCCESS;
}

VOID NTAPI KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE ApcState) { HOST_CHECK(Process == New.Thread.Tcb.Process); }
VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE ApcState) { }

VOID NTAPI
MmDeleteTeb(PEPROCESS Target, PTEB Base)
{
    HOST_CHECK(Base == &Teb && Tebs == 1);
    Tebs--;
}

NTSTATUS NTAPI
KeInitThread(PKTHREAD Thread, PVOID Stack, PKSYSTEM_ROUTINE SystemRoutine, PKSTART_ROUTINE StartRoutine,
             PVOID StartContext, PCONTEXT Context, PVOID TebBase, PKPROCESS Owner)
{
    Thread->Teb = TebBase;
    Thread->InitialStack = Stack;
    Thread->Process = Owner;
    Thread->ApcState.Process = Owner;
    Thread->State = Initialized;
    Startup = SystemRoutine;
    if (Meanwhile != NULL)
        Meanwhile();
    return STATUS_SUCCESS;
}

USHORT NTAPI KeQueryActiveGroupCount(VOID) { return 1; }
USHORT NTAPI KeQueryHighestNodeNumber(VOID) { return 0; }
KAFFINITY NTAPI KeQueryGroupAffinity(USHORT Group) { return Group == 0 ? ALL_PROCESSORS : 0; }
KAFFINITY NTAPI KeQueryGroupAffinityProcess(PKPROCESS Target, USHORT Group) { return Group == 0 ? ProcessAffinity : 0; }

ULONG NTAPI
KeGetProcessorIndexFromNumber(PPROCESSOR_NUMBER Number)
{
    return Number->Group == 0 && Number->Number < PROCESSORS ? Number->Number : INVALID_PROCESSOR_INDEX;
}

VOID NTAPI
KeStartThread(PKTHREAD Thread)
{
    HOST_CHECK(Thread == &New.Thread.Tcb && Thread->State == Initialized && Started == 0);
    Started++;
    Affinity = ProcessAffinity;
    Ideal = NO_PROCESSOR;
}

VOID NTAPI
KeSetGroupAffinityThread(PKTHREAD Thread, USHORT Group, KAFFINITY Mask)
{
    HOST_CHECK(Thread == &New.Thread.Tcb && Started == 1 && Group == 0);
    Affinity = Mask;
}

NTSTATUS NTAPI
KeSetIdealProcessorThreadEx(PKTHREAD Thread, PPROCESSOR_NUMBER Number, PPROCESSOR_NUMBER Previous)
{
    ULONG Index = KeGetProcessorIndexFromNumber(Number);

    HOST_CHECK(Thread == &New.Thread.Tcb && Started == 1);
    if (Index == INVALID_PROCESSOR_INDEX)
        return STATUS_INVALID_PARAMETER;
    Ideal = Index;
    return STATUS_SUCCESS;
}

ULONG NTAPI KeSuspendThread(PKTHREAD Thread) { return Thread->SuspendCount++; }

ULONG NTAPI
KeForceResumeThread(PKTHREAD Thread)
{
    ULONG Count = Thread->SuspendCount;

    Thread->SuspendCount = 0;
    return Count;
}

/* A suspended thread stops before its first look at anything, so only one that is not held gets to its start-up */
VOID NTAPI
KeReadyThread(PKTHREAD Thread)
{
    HOST_CHECK(Thread == &New.Thread.Tcb && Started == 1 && Readied == 0);
    Readied++;
    if (AtReady != NULL)
        AtReady();
    if (Thread->SuspendCount != 0)
    {
        Held++;
        return;
    }
    __writegsqword(FIELD_OFFSET(KIPCR, Prcb.CurrentThread), (ULONG64)Thread);
    Startup(NULL, NULL);
    __writegsqword(FIELD_OFFSET(KIPCR, Prcb.CurrentThread), (ULONG64)&Creator);
}

VOID NTAPI PspLabelWithPrimaryToken(PVOID Object, PEPROCESS Target) { }
VOID NTAPI DbgkCreateThread(PETHREAD Thread, PVOID StartAddress) { }
NTSTATUS NTAPI PspTerminateProcess(PEPROCESS Target, NTSTATUS Status) { return STATUS_SUCCESS; }

VOID NTAPI
PspArchInitializeUserThreadStartup(PKEXCEPTION_FRAME ExceptionFrame, PKTRAP_FRAME TrapFrame)
{
    UserModeEntries++;
}

NTSTATUS NTAPI
PspTerminateThreadByPointer(PETHREAD Thread, NTSTATUS ExitStatus, BOOLEAN Self)
{
    HOST_CHECK(Self && Thread == PsGetCurrentThread() && Thread == &New.Thread);
    Terminations++;
    return STATUS_SUCCESS;
}

static void
ResetProcess(PEPROCESS Process)
{
    memset(Process, 0, sizeof(*Process));
    Process->UniqueProcessId = PROCESS_ID;
    Process->CreateReported = TRUE;
    Process->ActiveThreads = Process->ActiveThreadsHighWatermark = 1;
    InitializeListHead(&Process->ThreadListHead);
}

/* A process that has one thread and a user handle with this access */
static void
ResetHost(ACCESS_MASK Access)
{
    ResetProcess(&First);
    ResetProcess(&Second);
    Handles[0] = (TEST_HANDLE){ USER_HANDLE, &First, PsProcessType, Access, FALSE };
    Handles[1] = (TEST_HANDLE){ EVENT_HANDLE, &Event, &EventType, EVENT_ALL_ACCESS, FALSE };
    Handles[2] = (TEST_HANDLE){ SYSTEM_HANDLE, &System, PsProcessType, PROCESS_ALL_ACCESS, TRUE };
    Handles[3] = (TEST_HANDLE){ THREAD_HANDLE, &New.Thread, PsThreadType, THREAD_ALL_ACCESS, FALSE };
    Handles[4].Value = NULL;
    SwapAfter = NEVER;
    ProcessAffinity = 0x7;
    ProcessReferences = ThreadReferences = 0;
    Lookups = RegionCount = ThreadHandles = Made = Tebs = KernelStacks = Cids = 0;
    Started = Readied = Held = UserModeEntries = Terminations = 0;
    CpuAreaProcess = NULL;
    InsertStatus = WriteStatus = STATUS_SUCCESS;
    Creator.Tcb.ApcState.Process = &System.Pcb;
    __writegsqword(FIELD_OFFSET(KIPCR, Prcb.CurrentThread), (ULONG64)&Creator);
}

static ULONG
LiveRegions(PEPROCESS Process)
{
    ULONG i, Count = 0;

    for (i = 0; i < RegionCount; i++)
        Count += Regions[i].Live && Regions[i].Process == Process;
    return Count;
}
