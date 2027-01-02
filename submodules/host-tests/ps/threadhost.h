/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The process manager sources that make processes and threads, on an object, memory and thread manager that
 *              record what they are asked for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "ntos/ex/exprobe.c"
#include "ntos/ps/psjob.c"
#include "ntos/ps/psprocess.c"
#include "ntos/ps/psuserprocess.c"
#include "ntos/ps/psthread.c"
#include <hostrt.h>

#define USER_HANDLE    ((HANDLE)(ULONG_PTR)0x40)
#define EVENT_HANDLE   ((HANDLE)(ULONG_PTR)0x44)
#define THREAD_HANDLE  ((HANDLE)(ULONG_PTR)0x80)
#define SYSTEM_HANDLE  ((HANDLE)(LONG_PTR)(LONG)0x80000004)
#define KERNEL_HANDLES ((ULONG)0x80000100)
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

/* A call makes one handle of each kind at a time in the table of its caller, and one in the kernel's */
typedef enum _TEST_KIND
{
    ThreadKind,
    ProcessKind,
    FileKind,
    SectionKind,
    ImageKind,
    Kinds
} TEST_KIND;

typedef struct _TEST_REGION
{
    PEPROCESS Process;
    ULONG_PTR Base;
    BOOLEAN Live;
} TEST_REGION;

static OBJECT_TYPE ProcessType, ThreadType, EventType, FileType, SectionType;
POBJECT_TYPE PsProcessType = &ProcessType, PsThreadType = &ThreadType, IoFileObjectType = &FileType;
POBJECT_TYPE MmSectionObjectType = &SectionType;
PVOID PspRtlUserThreadStart = (PVOID)(ULONG_PTR)0x7FF800001000;
ULONG MmReadClusterSize = 7;
ULONG PspProcessNotifyRoutineCount, PspThreadNotifyRoutineCount;
EX_CALLBACK PspProcessNotifyRoutine[PSP_MAX_CREATE_PROCESS_NOTIFY], PspThreadNotifyRoutine[PSP_MAX_CREATE_THREAD_NOTIFY];

static ETHREAD Creator;
static EPROCESS First, Second, System;
static EWOW64PROCESS Wow64;
static KEVENT Event;
static TEB Teb;
static TEB32 Teb32;
static struct
{
    DECLSPEC_ALIGN(16) UCHAR Header[FIELD_OFFSET(OBJECT_HEADER, Body)];
    union { ETHREAD Thread; UCHAR Bytes[sizeof(ETHREAD) + KI_THREAD_AFFINITY_EXTENSION]; };
} New;
static struct
{
    DECLSPEC_ALIGN(16) UCHAR Header[FIELD_OFFSET(OBJECT_HEADER, Body)];
    union { EPROCESS Process; UCHAR Bytes[sizeof(EPROCESS) + KI_PROCESS_AFFINITY_EXTENSION]; };
} Child;
static OBJECT_CREATE_INFORMATION CreateInformation[Kinds];
static FILE_OBJECT ImageFile;
static ULONG64 ImageSection;
static UCHAR KernelStack[16];
static PKSYSTEM_ROUTINE Startup;

static TEST_HANDLE Handles[4], MadeHandles[2][Kinds];
static ULONG HandlesMade[2][Kinds];
static TEST_HANDLE *Swapped;
static ULONG Lookups, SwapAfter;
static TEST_REGION Regions[8];
static ULONG RegionCount;
static LONG ProcessReferences, ThreadReferences, ChildReferences, FileReferences, SectionReferences, AccessStates;
static ULONG Made, Tebs, KernelStacks, Cids, ProcessNotices, ThreadNotices;
static ULONG Started, Readied, Held, UserModeEntries, Terminations;
static KAFFINITY Affinity, ProcessAffinity;
static ULONG Ideal;
static PEPROCESS CpuAreaProcess;
static NTSTATUS InsertStatus, OpenStatus, WriteStatus, NoticeStatus;

/* What happens while the thread is made, after its attributes were looked at */
static void (*Meanwhile)(void);
/* What its creator has when the thread is readied */
static void (*AtReady)(void);
/* What happens just before a thread is placed */
static void (*AtPlace)(void);
/* What happens when a process or thread is given its label */
static void (*AtLabel)(void);

static TEST_HANDLE *
FindHandle(HANDLE Value, KPROCESSOR_MODE Mode)
{
    ULONG i;

    if (Lookups++ == SwapAfter && Swapped->Value != NULL)
    {
        Swapped->Object = &Second;
        Swapped->Access = PROCESS_QUERY_LIMITED_INFORMATION;
    }
    for (i = 0; i < RTL_NUMBER_OF(Handles) && Value != NULL; i++)
    {
        if (Handles[i].Value == Value && (Mode == KernelMode || !Handles[i].Kernel))
            return &Handles[i];
    }
    for (i = 0; i < 2 * Kinds && Value != NULL; i++)
    {
        if (MadeHandles[i / Kinds][i % Kinds].Value == Value && (Mode == KernelMode || i < Kinds))
            return &MadeHandles[i / Kinds][i % Kinds];
    }
    return NULL;
}

static ULONG
OpenHandles(BOOLEAN Kernel)
{
    ULONG i, Count = 0;

    for (i = 0; i < Kinds; i++)
        Count += MadeHandles[Kernel][i].Value != NULL;
    return Count;
}

static BOOLEAN ThreadHandle(void) { return MadeHandles[0][ThreadKind].Value != NULL || MadeHandles[1][ThreadKind].Value != NULL; }

static TEST_KIND
KindOf(POBJECT_TYPE Type)
{
    return Type == PsThreadType ? ThreadKind : Type == PsProcessType ? ProcessKind : Type == IoFileObjectType ? FileKind :
           SectionKind;
}

static HANDLE
AddHandle(PVOID Object, POBJECT_TYPE Type, ACCESS_MASK Access, BOOLEAN Kernel)
{
    TEST_KIND Kind = KindOf(Type);
    HANDLE Value = (HANDLE)(LONG_PTR)(LONG)((Kernel ? KERNEL_HANDLES : (ULONG)(ULONG_PTR)THREAD_HANDLE) + 4 * Kind);

    HOST_CHECK(MadeHandles[Kernel][Kind].Value == NULL);
    MadeHandles[Kernel][Kind] = (TEST_HANDLE){ Value, Object, Type, Access, Kernel };
    HandlesMade[Kernel][Kind]++;
    return Value;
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
    ChildReferences += Object == &Child.Process;
    FileReferences += Object == &ImageFile;
    SectionReferences += Object == &ImageSection;
    return 1;
}

/* The last reference of a thread takes what the thread has: its identifier, its stack and its reference on the process */
LONG_PTR FASTCALL
ObfDereferenceObject(PVOID Object)
{
    ProcessReferences -= IsProcess(Object);
    ChildReferences -= Object == &Child.Process;
    FileReferences -= Object == &ImageFile;
    SectionReferences -= Object == &ImageSection;
    if (Object == &New.Thread && --ThreadReferences == 0)
    {
        Cids -= New.Thread.Cid.UniqueThread != NULL;
        KernelStacks -= New.Thread.Tcb.InitialStack != NULL;
        if (New.Thread.Tcb.Process != NULL)
            ObfDereferenceObject(CONTAINING_RECORD(New.Thread.Tcb.Process, EPROCESS, Pcb));
    }
    return 1;
}

NTSTATUS NTAPI
ObReferenceObjectByHandle(HANDLE Value, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Object,
                          POBJECT_HANDLE_INFORMATION Information)
{
    TEST_HANDLE Self = { NtCurrentProcess(), PsGetCurrentProcess(), PsProcessType, PROCESS_ALL_ACCESS, FALSE };
    TEST_HANDLE *Handle = Value == NtCurrentProcess() ? &Self : FindHandle(Value, Mode);

    *Object = NULL;
    if (Handle == NULL)
        return STATUS_INVALID_HANDLE;
    if (Handle->Type != Type)
        return STATUS_OBJECT_TYPE_MISMATCH;
    if (Mode != KernelMode && (Access & ~Handle->Access) != 0)
        return STATUS_ACCESS_DENIED;
    *Object = Handle->Object;
    if (Information != NULL)
        Information->GrantedAccess = Handle->Access;
    ObfReferenceObject(*Object);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
ObOpenObjectByPointer(PVOID Object, ULONG Attributes, PACCESS_STATE State, ACCESS_MASK Access, POBJECT_TYPE Type,
                      KPROCESSOR_MODE Mode, PHANDLE Handle)
{
    if (State != NULL)
    {
        HOST_CHECK(State->RemainingDesiredAccess == 0 && Access == 0 && Mode == ExGetPreviousMode());
        HOST_CHECK(Attributes == CreateInformation[KindOf(Type)].Attributes);
        if (!NT_SUCCESS(OpenStatus))
            return OpenStatus;
        Access = State->PreviouslyGrantedAccess;
        if (Mode != KernelMode && Access == 0)
            return STATUS_ACCESS_DENIED;
    }
    HOST_CHECK(State != NULL || Mode == KernelMode);
    ObfReferenceObject(Object);
    *Handle = AddHandle(Object, Type, Access, (Attributes & OBJ_KERNEL_HANDLE) != 0);
    return STATUS_SUCCESS;
}

static NTSTATUS
CloseHandle(HANDLE Handle)
{
    ULONG i;

    for (i = 0; i < 2 * Kinds; i++)
    {
        TEST_HANDLE *Made = &MadeHandles[i / Kinds][i % Kinds];

        if (Made->Value == Handle && Handle != NULL)
        {
            HOST_CHECK_MSG(Made->Object != &Second, "the handle of another object is closed");
            Made->Value = NULL;
            ObfDereferenceObject(Made->Object);
            return STATUS_SUCCESS;
        }
    }
    HOST_CHECK_MSG(FALSE, "handle %p is closed but not open", Handle);
    return STATUS_INVALID_HANDLE;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return CloseHandle(Handle); }
NTSTATUS NTAPI ObCloseHandle(HANDLE Handle, KPROCESSOR_MODE Mode) { return CloseHandle(Handle); }

NTSTATUS NTAPI
ObCreateObject(KPROCESSOR_MODE ProbeMode, POBJECT_TYPE Type, POBJECT_ATTRIBUTES Attributes, KPROCESSOR_MODE Mode,
               PVOID Context, ULONG Size, ULONG Paged, ULONG NonPaged, PVOID *Object)
{
    POBJECT_CREATE_INFORMATION Information = &CreateInformation[KindOf(Type)];

    Information->Attributes = Attributes != NULL ? Attributes->Attributes : 0;
    if (Type == PsProcessType)
    {
        HOST_CHECK(Size <= sizeof(Child.Bytes) && ChildReferences == 0);
        *Object = &Child.Process;
    }
    else
    {
        HOST_CHECK(Type == PsThreadType && Size <= sizeof(New.Bytes) && ThreadReferences == 0);
        Made++;
        *Object = &New.Thread;
    }
    ObfReferenceObject(*Object);
    OBJECT_TO_OBJECT_HEADER(*Object)->ObjectCreateInfo = Information;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
SeCreateAccessState(PACCESS_STATE State, PAUX_ACCESS_DATA Data, ACCESS_MASK Access, PGENERIC_MAPPING Mapping)
{
    memset(State, 0, sizeof(*State));
    State->RemainingDesiredAccess = Access;
    AccessStates++;
    return STATUS_SUCCESS;
}

VOID NTAPI SeDeleteAccessState(PACCESS_STATE State) { AccessStates--; }

NTSTATUS NTAPI
ObInsertObject(PVOID Object, PACCESS_STATE State, ACCESS_MASK Access, ULONG Bias, PVOID *NewObject, PHANDLE Handle)
{
    BOOLEAN Thread = Object == &New.Thread;

    HOST_CHECK_MSG(!Thread || Started == 1, "the thread can be opened before it is started, which resets what is set on it");
    HOST_CHECK(OBJECT_TO_OBJECT_HEADER(Object)->ObjectCreateInfo != NULL);
    if (!NT_SUCCESS(InsertStatus) || (Handle != NULL && !NT_SUCCESS(OpenStatus)))
    {
        ObfDereferenceObject(Object);
        return !NT_SUCCESS(InsertStatus) ? InsertStatus : OpenStatus;
    }
    OBJECT_TO_OBJECT_HEADER(Object)->ObjectCreateInfo = NULL;
    if (State != NULL)
    {
        State->PreviouslyGrantedAccess |= State->RemainingDesiredAccess;
        State->RemainingDesiredAccess = 0;
    }
    if (Handle != NULL)
    {
        *Handle = AddHandle(Object, Thread ? PsThreadType : PsProcessType, Access,
                            (CreateInformation[Thread ? ThreadKind : ProcessKind].Attributes & OBJ_KERNEL_HANDLE) != 0);
    }
    return STATUS_SUCCESS;
}

PEX_CALLBACK_ROUTINE_BLOCK NTAPI
ExReferenceCallBackBlock(PEX_CALLBACK Callback)
{
    return Callback == PspProcessNotifyRoutine || Callback == PspThreadNotifyRoutine ? (PVOID)Callback : NULL;
}

VOID NTAPI ExDereferenceCallBackBlock(PEX_CALLBACK Callback, PEX_CALLBACK_ROUTINE_BLOCK Block) { }

PVOID NTAPI
ExGetCallBackBlockContext(PEX_CALLBACK_ROUTINE_BLOCK Block)
{
    return (PVOID)Block == PspProcessNotifyRoutine ? (PVOID)(ULONG_PTR)PSP_PROCESS_NOTIFY_EXTENDED : NULL;
}

/* A driver that watches hears of a process or thread before anybody has a handle to it */
static VOID NTAPI
ProcessNotice(PEPROCESS Process, HANDLE Id, PPS_CREATE_NOTIFY_INFO Info)
{
    HOST_CHECK(Process == &Child.Process && Info != NULL);
    HOST_CHECK_MSG(MadeHandles[0][ProcessKind].Value == NULL && !ThreadHandle(), "a new process has a handle before it is reported");
    Info->CreationStatus = NoticeStatus;
    ProcessNotices++;
}

static VOID NTAPI
ThreadNotice(HANDLE Process, HANDLE Thread, BOOLEAN Create)
{
    HOST_CHECK(Create && Thread == THREAD_ID);
    HOST_CHECK_MSG(!ThreadHandle(), "a new thread has a handle before it is reported");
    ThreadNotices++;
}

PEX_CALLBACK_FUNCTION NTAPI
ExGetCallBackBlockRoutine(PEX_CALLBACK_ROUTINE_BLOCK Block)
{
    return (PVOID)Block == PspProcessNotifyRoutine ? (PVOID)ProcessNotice : (PVOID)ThreadNotice;
}

NTSTATUS NTAPI
PsReferenceProcessFilePointer(PEPROCESS Process, PFILE_OBJECT *FileObject)
{
    *FileObject = &ImageFile;
    ObfReferenceObject(&ImageFile);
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
    if (Object == &Child.Process)
    {
        *Cid = PROCESS_ID;
        return STATUS_SUCCESS;
    }
    Cids++;
    *Cid = THREAD_ID;
    return STATUS_SUCCESS;
}

VOID NTAPI
PspRemoveCid(HANDLE Cid)
{
    if (Cid == PROCESS_ID)
        return;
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
    if (AtPlace != NULL)
        AtPlace();
    Affinity = Mask;
}

/* Takes every thread of the process along */
KAFFINITY NTAPI
KeSetAffinityProcess(PKPROCESS Target, KAFFINITY Mask)
{
    KAFFINITY Old = ProcessAffinity;

    HOST_CHECK(Target == &First.Pcb);
    ProcessAffinity = Mask;
    if (Started != 0)
        Affinity = Mask;
    return Old;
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


VOID NTAPI
PspLabelWithPrimaryToken(PVOID Object, PEPROCESS Target)
{
    if (AtLabel != NULL)
        AtLabel();
}

VOID NTAPI DbgkCreateThread(PETHREAD Thread, PVOID StartAddress) { }

static ULONG ChildEnded;
static NTSTATUS ChildStatus;

NTSTATUS NTAPI
PspTerminateProcess(PEPROCESS Target, NTSTATUS Status)
{
    HOST_CHECK(Target == &Child.Process && ChildReferences > 0);
    ChildEnded++;
    ChildStatus = Status;
    return STATUS_SUCCESS;
}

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
    memset(MadeHandles, 0, sizeof(MadeHandles));
    memset(HandlesMade, 0, sizeof(HandlesMade));
    Swapped = &Handles[0];
    SwapAfter = NEVER;
    ProcessAffinity = 0x7;
    ProcessReferences = ThreadReferences = ChildReferences = FileReferences = SectionReferences = AccessStates = 0;
    Lookups = RegionCount = Made = Tebs = KernelStacks = Cids = ProcessNotices = ThreadNotices = ChildEnded = 0;
    Started = Readied = Held = UserModeEntries = Terminations = 0;
    CpuAreaProcess = NULL;
    InsertStatus = OpenStatus = WriteStatus = NoticeStatus = STATUS_SUCCESS;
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
