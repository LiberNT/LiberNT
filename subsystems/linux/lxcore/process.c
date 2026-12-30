/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Linux process, thread, descriptor and futex state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "lxcore.h"

#define NDEBUG
#include <debug.h>

LIST_ENTRY LxProcessList;
FAST_MUTEX LxProcessListLock;

static VOID LxStringInitialize(VOID);

VOID
LxProcessInitialize(VOID)
{
    InitializeListHead(&LxProcessList);
    ExInitializeFastMutex(&LxProcessListLock);
    LxNsInitialize();
    LxBpfInitialize();
    LxFutexInitialize();
    LxSchedInitialize();
    LxIpcInitialize();
    LxMqInitialize();
    LxWinInitialize();
    LxDrmInitialize();
    LxStringInitialize();
}

PVOID
LxAlloc(
    _In_ SIZE_T Size)
{
    return ExAllocatePoolZero(NonPagedPoolNx, Size, LX_TAG);
}

/* Every path call builds and drops a dozen short strings and a few path-sized buffers. They are recycled from two
   lists of fixed blocks cut out of one region, so that LxFree tells them from pool blocks by their address. */
#define LX_STRING_SMALL         256
#define LX_STRING_SMALL_COUNT   2048
#define LX_STRING_LARGE         LX_PATH_MAX
#define LX_STRING_LARGE_COUNT   96

static PUCHAR LxStringRegion, LxStringLargeStart, LxStringRegionEnd;
static SLIST_HEADER LxStringSmallFree, LxStringLargeFree;

static
VOID
LxStringInitialize(VOID)
{
    SIZE_T SmallBytes = (SIZE_T)LX_STRING_SMALL * LX_STRING_SMALL_COUNT;
    SIZE_T LargeBytes = (SIZE_T)LX_STRING_LARGE * LX_STRING_LARGE_COUNT;
    PUCHAR Block;

    C_ASSERT((LX_STRING_SMALL % MEMORY_ALLOCATION_ALIGNMENT) == 0);
    C_ASSERT((LX_STRING_LARGE % MEMORY_ALLOCATION_ALIGNMENT) == 0);

    ExInitializeSListHead(&LxStringSmallFree);
    ExInitializeSListHead(&LxStringLargeFree);
    LxStringRegion = ExAllocatePoolZero(NonPagedPoolNx, SmallBytes + LargeBytes, LX_TAG);
    if (LxStringRegion == NULL)
        return;
    ASSERT(((ULONG_PTR)LxStringRegion % MEMORY_ALLOCATION_ALIGNMENT) == 0);
    LxStringLargeStart = LxStringRegion + SmallBytes;
    LxStringRegionEnd = LxStringLargeStart + LargeBytes;
    for (Block = LxStringRegion; Block < LxStringLargeStart; Block += LX_STRING_SMALL)
        InterlockedPushEntrySList(&LxStringSmallFree, (PSLIST_ENTRY)Block);
    for (Block = LxStringLargeStart; Block < LxStringRegionEnd; Block += LX_STRING_LARGE)
        InterlockedPushEntrySList(&LxStringLargeFree, (PSLIST_ENTRY)Block);
}

/* For strings and string buffers only: freed with LxFree, never handed to anything that frees pool */
PVOID
LxAllocString(
    _In_ SIZE_T Size)
{
    PSLIST_ENTRY Block = NULL;

    if (Size <= LX_STRING_SMALL)
        Block = InterlockedPopEntrySList(&LxStringSmallFree);
    else if (Size <= LX_STRING_LARGE)
        Block = InterlockedPopEntrySList(&LxStringLargeFree);
    if (Block == NULL)
        return LxAlloc(Size);
    ASSERT(((PUCHAR)Block >= LxStringRegion) && ((PUCHAR)Block < LxStringRegionEnd));
    RtlZeroMemory(Block, Size);
    return Block;
}

VOID
LxFree(
    _In_opt_ PVOID Buffer)
{
    PUCHAR Block = Buffer;

    if (Buffer == NULL)
        return;
    if ((Block >= LxStringRegion) && (Block < LxStringRegionEnd))
    {
        if (Block < LxStringLargeStart)
        {
            ASSERT(((SIZE_T)(Block - LxStringRegion) % LX_STRING_SMALL) == 0);
            InterlockedPushEntrySList(&LxStringSmallFree, (PSLIST_ENTRY)Block);
        }
        else
        {
            ASSERT(((SIZE_T)(Block - LxStringLargeStart) % LX_STRING_LARGE) == 0);
            InterlockedPushEntrySList(&LxStringLargeFree, (PSLIST_ENTRY)Block);
        }
        return;
    }
    ExFreePoolWithTag(Buffer, LX_TAG);
}

PSTR
LxStrDup(
    _In_ PCSTR String)
{
    SIZE_T Length = strlen(String) + 1;
    PSTR Copy = LxAllocString(Length);

    if (Copy != NULL)
        RtlCopyMemory(Copy, String, Length);
    return Copy;
}

LONG
LxStatusToErrno(
    _In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_SUCCESS:
            return 0;
        case STATUS_OBJECT_NAME_NOT_FOUND:
        case STATUS_OBJECT_PATH_NOT_FOUND:
        case STATUS_NO_SUCH_FILE:
        case STATUS_OBJECT_NAME_INVALID:
        case STATUS_DELETE_PENDING:
            return LX_ENOENT;
        case STATUS_OBJECT_PATH_SYNTAX_BAD:
        case STATUS_NOT_A_DIRECTORY:
            return LX_ENOTDIR;
        case STATUS_FILE_IS_A_DIRECTORY:
            return LX_EISDIR;
        case STATUS_OBJECT_NAME_COLLISION:
            return LX_EEXIST;
        case STATUS_ACCESS_DENIED:
        case STATUS_PRIVILEGE_NOT_HELD:
        case STATUS_CANNOT_DELETE:
            return LX_EACCES;
        case STATUS_SHARING_VIOLATION:
            return LX_EBUSY;
        case STATUS_DIRECTORY_NOT_EMPTY:
            return LX_ENOTEMPTY;
        case STATUS_NO_MEMORY:
        case STATUS_INSUFFICIENT_RESOURCES:
        case STATUS_COMMITMENT_LIMIT:
        case STATUS_CONFLICTING_ADDRESSES:
            return LX_ENOMEM;
        case STATUS_DISK_FULL:
            return LX_ENOSPC;
        case STATUS_MEDIA_WRITE_PROTECTED:
            return LX_EROFS;
        case STATUS_PIPE_BROKEN:
        case STATUS_PIPE_CLOSING:
        case STATUS_PIPE_DISCONNECTED:
            return LX_EPIPE;
        case STATUS_ACCESS_VIOLATION:
        case STATUS_DATATYPE_MISALIGNMENT:
            return LX_EFAULT;
        case STATUS_INVALID_PARAMETER:
        case STATUS_INVALID_PARAMETER_1:
        case STATUS_INVALID_PARAMETER_2:
        case STATUS_INVALID_PARAMETER_3:
        case STATUS_INVALID_PAGE_PROTECTION:
            return LX_EINVAL;
        case STATUS_NOT_SAME_DEVICE:
            return LX_EXDEV;
        case STATUS_INVALID_IMAGE_FORMAT:
        case STATUS_INVALID_IMAGE_NOT_MZ:
            return LX_ENOEXEC;
        case STATUS_NAME_TOO_LONG:
            return LX_ENAMETOOLONG;
        case STATUS_TOO_MANY_OPENED_FILES:
            return LX_EMFILE;
        case STATUS_NOT_IMPLEMENTED:
        case STATUS_NOT_SUPPORTED:
        case STATUS_INVALID_DEVICE_REQUEST:
            return LX_ENOSYS;
        case STATUS_TIMEOUT:
            return LX_ETIMEDOUT;
        case STATUS_ALERTED:
        case STATUS_USER_APC:
            return LX_EINTR;
        default:
            return LX_EIO;
    }
}

LONG64
LxCopyFromUser(
    _Out_writes_bytes_(Length) PVOID Destination,
    _In_ ULONG64 Source,
    _In_ SIZE_T Length)
{
    LONG64 Result = 0;

    if (Length == 0)
        return 0;

    for (;;)
    {
        _SEH2_TRY
        {
            ProbeForRead((PVOID)(ULONG_PTR)Source, Length, 1);
            RtlCopyMemory(Destination, (PVOID)(ULONG_PTR)Source, Length);
            Result = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result == 0) || !LxMmFaultIn(Source, Length, FALSE))
            return Result;
    }
}

LONG64
LxCopyToUser(
    _In_ ULONG64 Destination,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ SIZE_T Length)
{
    LONG64 Result = 0;

    if (Length == 0)
        return 0;

    for (;;)
    {
        _SEH2_TRY
        {
            ProbeForWrite((PVOID)(ULONG_PTR)Destination, Length, 1);
            RtlCopyMemory((PVOID)(ULONG_PTR)Destination, Source, Length);
            Result = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result == 0) || !LxMmFaultIn(Destination, Length, TRUE))
            return Result;
    }
}

LONG64
LxZeroUser(
    _In_ ULONG64 Destination,
    _In_ SIZE_T Length)
{
    LONG64 Result = 0;

    if (Length == 0)
        return 0;

    for (;;)
    {
        _SEH2_TRY
        {
            ProbeForWrite((PVOID)(ULONG_PTR)Destination, Length, 1);
            RtlZeroMemory((PVOID)(ULONG_PTR)Destination, Length);
            Result = 0;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result == 0) || !LxMmFaultIn(Destination, Length, TRUE))
            return Result;
    }
}

LONG64
LxCopyStringFromUser(
    _In_ ULONG64 Source,
    _Out_ PSTR *String,
    _In_ SIZE_T MaxLength)
{
    PSTR Buffer;
    SIZE_T Index = 0;
    LONG64 Result = -LX_ENAMETOOLONG;

    *String = NULL;
    for (;;)
    {
        _SEH2_TRY
        {
            for (; Index < MaxLength; Index++)
            {
                ProbeForRead((PVOID)(ULONG_PTR)(Source + Index), 1, 1);
                if (*(volatile CHAR *)(ULONG_PTR)(Source + Index) == '\0')
                {
                    Result = 0;
                    break;
                }
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Result = -LX_EFAULT;
        }
        _SEH2_END;

        if ((Result != -LX_EFAULT) || !LxMmFaultIn(Source + Index, 1, FALSE))
            break;
        Result = -LX_ENAMETOOLONG;
    }

    if (Result != 0)
        return Result;

    Buffer = LxAllocString(Index + 1);
    if (Buffer == NULL)
        return -LX_ENOMEM;
    Result = LxCopyFromUser(Buffer, Source, Index);
    if (Result != 0)
    {
        LxFree(Buffer);
        return Result;
    }

    *String = Buffer;
    return 0;
}

static
VOID
LxFdCloseAll(
    _In_ PLX_PROCESS Process)
{
    LONG Fd;

    for (Fd = 0; Fd < LX_MAX_FDS; Fd++)
    {
        if (Process->Fds[Fd] != NULL)
            LxFdClose(Process, Fd);
    }
}

VOID
LxProcessCloseFiles(
    _In_ PLX_PROCESS Process)
{
    LxFdCloseAll(Process);
}

static
VOID
LxProcessDefaultLimits(
    _Out_writes_(16) PLX_RLIMIT Limits)
{
    ULONG Index;

    for (Index = 0; Index < 16; Index++)
        Limits[Index].Cur = Limits[Index].Max = LX_RLIM_INFINITY;
    Limits[LX_RLIMIT_STACK].Cur = LX_STACK_SIZE;
    Limits[LX_RLIMIT_CORE].Cur = 0;
    Limits[6].Cur = Limits[6].Max = 63429;
    Limits[LX_RLIMIT_NOFILE].Cur = Limits[LX_RLIMIT_NOFILE].Max = LX_MAX_FDS;
    Limits[8].Cur = Limits[8].Max = 8ULL * 1024 * 1024;
    Limits[11].Cur = Limits[11].Max = 63429;
    Limits[12].Cur = Limits[12].Max = 819200;
    Limits[13].Cur = Limits[13].Max = 0;
    Limits[14].Cur = Limits[14].Max = 0;
}

PLX_PROCESS
LxProcessCreate(
    _In_ PLX_INSTANCE Instance,
    _In_opt_ PLX_CLIENT Client)
{
    PLX_PROCESS Process;

    if (Client == NULL)
        return NULL;
    Process = LxAlloc(sizeof(*Process));

    if (Process == NULL)
        return NULL;

    LxClientReference(Client);
    Process->Client = Client;
    Process->RefCount = 1;
    Process->Mm = Process;
    LxInstanceReference(Instance);
    Process->Instance = Instance;
    InitializeListHead(&Process->GlobalLink);
    InitializeListHead(&Process->Children);
    InitializeListHead(&Process->Tracees);
    InitializeListHead(&Process->Threads);
    InitializeListHead(&Process->SignalQueue);
    InitializeListHead(&Process->Timers);
    InitializeListHead(&Process->Vmas);
    InitializeListHead(&Process->Guards);
    ExInitializeFastMutex(&Process->Lock);
    KeInitializeEvent(&Process->VforkDone, NotificationEvent, FALSE);
    KeInitializeEvent(&Process->MmLock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&Process->ContinueEvent, NotificationEvent, FALSE);
    LxPollHeadInit(&Process->ExitPoll);
    LxPollHeadInit(&Process->SignalPoll);
    LxPollHeadInit(&Process->ChildPoll);
    Process->Umask = 022;
    Process->Dumpable = 1;
    Process->CoreFilter = 0x33;
    Process->ExitSignal = LX_SIGCHLD;
    Process->LoginUid = MAXULONG;
    Process->SessionId = MAXULONG;
    Process->Cred.CapBounding = LX_CAP_FULL_SET & ~(1ULL << LX_CAP_SYS_TIME);
    Process->Cred.CapPermitted = Process->Cred.CapEffective = Process->Cred.CapBounding;
    Process->StartTime = (LONG64)KeQueryInterruptTime();
    LxProcessDefaultLimits(Process->Limits);
    LxNsAttachRoot(Process, Instance);
    return Process;
}

PLX_PROCESS
LxProcessFork(
    _In_ PLX_PROCESS Parent)
{
    PLX_PROCESS Process = LxProcessCreate(Parent->Instance, Parent->Client);
    LONG Fd;

    if (Process == NULL)
        return NULL;

    ExAcquireFastMutex(&Parent->Lock);
    Process->Cwd = LxStrDup(Parent->Cwd);
    Process->Root = (Parent->Root != NULL) ? LxStrDup(Parent->Root) : NULL;
    Process->ExePath = (Parent->ExePath != NULL) ? LxStrDup(Parent->ExePath) : NULL;
    if (Parent->CmdlineLength != 0)
    {
        Process->Cmdline = LxAlloc(Parent->CmdlineLength);
        if (Process->Cmdline != NULL)
        {
            RtlCopyMemory(Process->Cmdline, Parent->Cmdline, Parent->CmdlineLength);
            Process->CmdlineLength = Parent->CmdlineLength;
        }
    }
    if (Parent->EnvironLength != 0)
    {
        Process->Environ = LxAlloc(Parent->EnvironLength);
        if (Process->Environ != NULL)
        {
            RtlCopyMemory(Process->Environ, Parent->Environ, Parent->EnvironLength);
            Process->EnvironLength = Parent->EnvironLength;
        }
    }
    RtlCopyMemory(Process->Comm, Parent->Comm, sizeof(Process->Comm));
    RtlCopyMemory(Process->SigAction, Parent->SigAction, sizeof(Process->SigAction));
    RtlCopyMemory(Process->Limits, Parent->Limits, sizeof(Process->Limits));
    Process->Cred = *LxProcessCred(Parent);
    Process->Dumpable = Parent->Dumpable;
    Process->CoreFilter = Parent->CoreFilter;
    Process->OomScoreAdj = Parent->OomScoreAdj;
    Process->Personality = Parent->Personality;
    Process->LoginUid = Parent->LoginUid;
    Process->SessionId = Parent->SessionId;
    Process->ThpDisable = Parent->ThpDisable;
    Process->MmapTop = Parent->Mm->MmapTop;
    Process->StackTop = Parent->Mm->StackTop;
    Process->Trace = Parent->Trace;
    for (Fd = 0; Fd < LX_MAX_FDS; Fd++)
    {
        if (Parent->Fds[Fd] != NULL)
        {
            LxFileReference(Parent->Fds[Fd]);
            Process->Fds[Fd] = Parent->Fds[Fd];
            Process->FdFlags[Fd] = Parent->FdFlags[Fd];
        }
    }
    ExReleaseFastMutex(&Parent->Lock);

    if ((Process->Cwd == NULL) || ((Parent->ExePath != NULL) && (Process->ExePath == NULL)) ||
        ((Parent->Root != NULL) && (Process->Root == NULL)))
    {
        LxProcessDereference(Process);
        return NULL;
    }

    Process->ParentPid = Parent->Pid;
    Process->Pgid = Parent->Pgid;
    Process->Sid = Parent->Sid;
    Process->Tty = LxProcessGetTty(Parent);
    Process->Umask = Parent->Umask;
    if (Parent->ExeDeny != NULL)
    {
        ObReferenceObject(Parent->ExeDeny);
        Process->ExeDeny = Parent->ExeDeny;
    }
    Process->BrkBase = Parent->BrkBase;
    Process->BrkCurrent = Parent->BrkCurrent;
    Process->BrkCommitted = Parent->BrkCommitted;
    Process->BrkLimit = Parent->BrkLimit;
    Process->BrkReserved = Parent->BrkReserved;
    Process->StartCode = Parent->StartCode;
    Process->EndCode = Parent->EndCode;
    Process->StartData = Parent->StartData;
    Process->EndData = Parent->EndData;
    Process->StartStack = Parent->StartStack;
    Process->ArgStart = Parent->ArgStart;
    Process->ArgEnd = Parent->ArgEnd;
    Process->EnvStart = Parent->EnvStart;
    Process->EnvEnd = Parent->EnvEnd;
    RtlCopyMemory(Process->Auxv, Parent->Auxv, sizeof(Process->Auxv));
    Process->SigTrampoline = Parent->SigTrampoline;
    LxCgroupAttach(Process, Parent->Cgroup);
    return Process;
}

VOID
LxProcessReference(
    _In_ PLX_PROCESS Process)
{
    InterlockedIncrement(&Process->RefCount);
}

VOID
LxProcessDereference(
    _In_ PLX_PROCESS Process)
{
    PLIST_ENTRY Entry;

    if (InterlockedDecrement(&Process->RefCount) != 0)
        return;

    LxFdCloseAll(Process);
    while (!IsListEmpty(&Process->Children))
    {
        PLX_CHILD Child;

        Entry = RemoveHeadList(&Process->Children);
        Child = CONTAINING_RECORD(Entry, LX_CHILD, Link);
        LxProcessDereference(Child->Lx);
        LxFree(Child);
    }
    if (Process->Cgroup != NULL)
        LxCgroupAttach(Process, NULL);
    LxItimerRelease(Process);
    LxPosixTimersRelease(Process, TRUE);
    LxMmRelease(Process);
    if (Process->ExeDeny != NULL)
        ObDereferenceObject(Process->ExeDeny);
    if (Process->Tty != NULL)
        LxTtyDereference(Process->Tty);
    LxNsReleaseProcess(Process);
    LxFree(Process->Cwd);
    LxFree(Process->Root);
    LxFree(Process->ExePath);
    LxFree(Process->Cmdline);
    LxFree(Process->Environ);
    LxSignalFlushQueued(Process, NULL, 0);
    ASSERT(IsListEmpty(&Process->SignalQueue));
    LxRecordLocksPurge(Process);
    LxInstanceDereference(Process->Instance);
    LxClientRelease(Process->Client);
    LxFree(Process);
}

VOID
LxProcessRegister(
    _In_ PLX_PROCESS Process)
{
    LxProcessReference(Process);
    ExAcquireFastMutex(&LxProcessListLock);
    InsertTailList(&LxProcessList, &Process->GlobalLink);
    ExReleaseFastMutex(&LxProcessListLock);
}

VOID
LxProcessUnregister(
    _In_ PLX_PROCESS Process)
{
    BOOLEAN Listed;

    ExAcquireFastMutex(&LxProcessListLock);
    Listed = !IsListEmpty(&Process->GlobalLink);
    if (Listed)
    {
        RemoveEntryList(&Process->GlobalLink);
        InitializeListHead(&Process->GlobalLink);
    }
    ExReleaseFastMutex(&LxProcessListLock);
    if (Listed)
        LxProcessDereference(Process);
}

static
LONG
LxThreadCreateCommon(
    _In_ PLX_PROCESS Process,
    _In_ BOOLEAN Limited,
    _Out_ PLX_THREAD *Result)
{
    PLX_THREAD Thread = LxAlloc(sizeof(*Thread));
    LONG Error;

    *Result = NULL;
    if (Thread == NULL)
        return -LX_ENOMEM;
    Error = LxCgroupTaskAdd(Process, Limited);
    if (Error != 0)
    {
        LxFree(Thread);
        return Error;
    }

    LxProcessReference(Process);
    Thread->Process = Process;
    Thread->Cred = &Process->Cred;
    InitializeListHead(&Thread->Link);
    Thread->AltStack.Flags = LX_SS_DISABLE;
    Thread->Sched.UtilMax = 1024;
    Thread->CurrentSyscall = MAXULONG;
    Thread->Affinity = Thread->UserAffinity = LxSchedActiveMask();
    RtlCopyMemory(Thread->Comm, Process->Comm, sizeof(Thread->Comm));
    *Result = Thread;
    return 0;
}

PLX_THREAD
LxThreadCreate(
    _In_ PLX_PROCESS Process)
{
    PLX_THREAD Thread;

    LxThreadCreateCommon(Process, FALSE, &Thread);
    return Thread;
}

LONG
LxThreadCreateLimited(
    _In_ PLX_PROCESS Process,
    _Out_ PLX_THREAD *Result)
{
    return LxThreadCreateCommon(Process, TRUE, Result);
}

VOID
LxThreadFree(
    _In_ PLX_THREAD Thread)
{
    PLX_PROCESS Process = Thread->Process;

    LxSignalFlushQueued(Process, Thread, 0);
    if (!IsListEmpty(&Thread->Link))
    {
        ASSERT(Thread->EThread == NULL);
        ExAcquireFastMutex(&Process->Lock);
        RemoveEntryList(&Thread->Link);
        InitializeListHead(&Thread->Link);
        ExReleaseFastMutex(&Process->Lock);
    }

    LxPtraceRelease(Thread);
    if (Thread->SignalRetry != NULL)
        ExDeleteTimer(Thread->SignalRetry, TRUE, TRUE, NULL);
    LxNsThreadRelease(Thread);
    LxSeccompRelease(Thread);
    LxKeyThreadRelease(Thread);
    LxCgroupTaskRemove(Process);
    LxProcessDereference(Process);
    if (Thread->StartContext != NULL)
        LxFree(Thread->StartContext);
    LxFree(Thread);
}

PLX_PROCESS
LxProcessLookup(
    _In_ PLX_INSTANCE Instance,
    _In_ ULONG Pid)
{
    PLIST_ENTRY Entry;
    PLX_PROCESS Found = NULL;

    ExAcquireFastMutex(&LxProcessListLock);
    for (Entry = LxProcessList.Flink; Entry != &LxProcessList; Entry = Entry->Flink)
    {
        PLX_PROCESS Process = CONTAINING_RECORD(Entry, LX_PROCESS, GlobalLink);

        if ((Process->Instance == Instance) && (Process->Pid == Pid))
        {
            LxProcessReference(Process);
            Found = Process;
            break;
        }
    }
    ExReleaseFastMutex(&LxProcessListLock);
    return Found;
}

PLX_THREAD
LxThreadLookupReferenced(
    _In_ PLX_INSTANCE Instance,
    _In_ ULONG Tid,
    _Out_ PLX_PROCESS *Owner)
{
    PLIST_ENTRY Entry, ThreadEntry;
    PLX_THREAD Found = NULL;

    *Owner = NULL;
    ExAcquireFastMutex(&LxProcessListLock);
    for (Entry = LxProcessList.Flink; (Entry != &LxProcessList) && (Found == NULL); Entry = Entry->Flink)
    {
        PLX_PROCESS Process = CONTAINING_RECORD(Entry, LX_PROCESS, GlobalLink);

        if ((Process->Instance != Instance) || Process->Exited)
            continue;
        ExAcquireFastMutex(&Process->Lock);
        for (ThreadEntry = Process->Threads.Flink; ThreadEntry != &Process->Threads; ThreadEntry = ThreadEntry->Flink)
        {
            PLX_THREAD Thread = CONTAINING_RECORD(ThreadEntry, LX_THREAD, Link);

            if (Thread->Tid == Tid)
            {
                Found = Thread;
                LxProcessReference(Process);
                *Owner = Process;
                break;
            }
        }
        ExReleaseFastMutex(&Process->Lock);
    }
    ExReleaseFastMutex(&LxProcessListLock);
    return Found;
}

VOID
LxProcessUsage(
    _In_ PLX_PROCESS Process,
    _In_opt_ PEPROCESS EProcess,
    _Out_ PLX_USAGE Usage)
{
    PEPROCESS Referenced = NULL;
    KERNEL_USER_TIMES Times;
    VM_COUNTERS_EX Counters;
    HANDLE Handle;

    if (Process->ExitUsageValid)
    {
        *Usage = Process->ExitUsage;
        return;
    }
    RtlZeroMemory(Usage, sizeof(*Usage));
    Usage->MinFlt = Process->MinFlt;
    if (EProcess == NULL)
    {
        if (Process->Exited || !NT_SUCCESS(PsLookupProcessByProcessId(ULongToHandle(Process->NtPid), &Referenced)))
            return;
        EProcess = Referenced;
    }
    if (NT_SUCCESS(ObOpenObjectByPointer(EProcess, OBJ_KERNEL_HANDLE, NULL, PROCESS_QUERY_LIMITED_INFORMATION,
                                         *PsProcessType, KernelMode, &Handle)))
    {
        if (NT_SUCCESS(ZwQueryInformationProcess(Handle, ProcessTimes, &Times, sizeof(Times), NULL)))
        {
            Usage->UserTime = Times.UserTime.QuadPart;
            Usage->KernelTime = Times.KernelTime.QuadPart;
        }
        if (NT_SUCCESS(ZwQueryInformationProcess(Handle, ProcessVmCounters, &Counters, sizeof(Counters), NULL)))
        {
            Usage->MaxRss = Counters.PeakWorkingSetSize;
            Usage->VirtualSize = Counters.VirtualSize;
            Usage->PeakVirtualSize = Counters.PeakVirtualSize;
            Usage->WorkingSet = Counters.WorkingSetSize;
            Usage->PrivateBytes = Counters.PrivateUsage;
        }
        ZwClose(Handle);
    }
    if (Referenced != NULL)
        ObDereferenceObject(Referenced);
}

BOOLEAN
LxProcessExitStatus(
    _In_ PLX_PROCESS Process,
    _In_ LONG WaitStatus)
{
    BOOLEAN First;

    ExAcquireFastMutex(&Process->Lock);
    First = !Process->WaitStatusValid;
    if (First)
    {
        Process->WaitStatus = WaitStatus;
        Process->WaitStatusValid = TRUE;
    }
    ExReleaseFastMutex(&Process->Lock);
    return First;
}

VOID
LxProcessZapThreads(
    _In_ PLX_PROCESS Process,
    _In_opt_ PLX_THREAD Except)
{
    PLIST_ENTRY Entry;

    ExAcquireFastMutex(&Process->Lock);
    for (Entry = Process->Threads.Flink; Entry != &Process->Threads; Entry = Entry->Flink)
    {
        PLX_THREAD Thread = CONTAINING_RECORD(Entry, LX_THREAD, Link);

        if (Thread != Except)
            InterlockedOr64(&Thread->Pending, (LONG64)(1ULL << (LX_SIGKILL - 1)));
    }
    ExReleaseFastMutex(&Process->Lock);
    LxSignalWakeThread(Process, 0);
}

VOID
LxProcessExitGroup(
    _In_ PLX_PROCESS Process,
    _In_ LONG WaitStatus)
{
    NTSTATUS ExitCode;
    PLX_THREAD Thread;
    BOOLEAN First;

    First = LxProcessExitStatus(Process, WaitStatus);
    if ((WaitStatus & 0x7F) == 0)
        ExitCode = (WaitStatus >> 8) & 0xFF;
    else
        ExitCode = 128 + (WaitStatus & 0x7F);
    Thread = LxCurrentThread();
    if ((Process->Mm != Process) && !Process->SharedVm)
    {
        if ((Thread != NULL) && (Thread->Process == Process))
            Thread->VforkExited = TRUE;
        return;
    }
    if (Process->SharedVm || (Process->VmUsers != 0))
    {
        LxSharedVmTerminate(Process, ExitCode, FALSE);
        if ((Thread != NULL) && (Thread->Process == Process))
            PsPicoTerminateCurrentThread(ExitCode);
        return;
    }
    if ((ReadNoFence(&Process->Traced) != 0) && (Thread != NULL) && (Thread->Process == Process))
    {
        if (First)
            LxProcessZapThreads(Process, Thread);
        PsPicoTerminateCurrentThread(ExitCode);
    }

    ZwTerminateProcess(NtCurrentProcess(), ExitCode);
    PsPicoTerminateCurrentThread(ExitCode);
}

VOID
LxSharedVmTerminate(
    _In_ PLX_PROCESS Process,
    _In_ NTSTATUS ExitCode,
    _In_ BOOLEAN CurrentNtProcessOnly)
{
    PETHREAD Current = PsGetCurrentThread(), *Threads;
    ULONG Capacity = (ULONG)max(Process->ThreadCount, 0) + 8, Count = 0, Index;
    PLIST_ENTRY Entry;

    Threads = LxAlloc(Capacity * sizeof(*Threads));
    if (Threads == NULL)
        return;
    ExAcquireFastMutex(&Process->Lock);
    for (Entry = Process->Threads.Flink; (Entry != &Process->Threads) && (Count < Capacity); Entry = Entry->Flink)
    {
        PLX_THREAD Thread = CONTAINING_RECORD(Entry, LX_THREAD, Link);

        if ((Thread->EThread == NULL) || (Thread->EThread == Current))
            continue;
        if (CurrentNtProcessOnly && (IoThreadToProcess(Thread->EThread) != PsGetCurrentProcess()))
            continue;
        ObReferenceObject(Thread->EThread);
        Threads[Count++] = Thread->EThread;
    }
    ExReleaseFastMutex(&Process->Lock);
    for (Index = 0; Index < Count; Index++)
    {
        PsPicoTerminateThread(Threads[Index], ExitCode);
        ObDereferenceObject(Threads[Index]);
    }
    LxFree(Threads);
}

VOID
LxSharedVmExited(
    _In_ PLX_PROCESS Process)
{
    PLX_PROCESS Owner = Process->Mm;

    LxProcessUsage(Process, NULL, &Process->ExitUsage);
    Process->ExitUsageValid = TRUE;
    if (Process->SharedVm)
    {
        Process->SharedVm = FALSE;
        Process->Mm = Process;
        Process->NtPid = 0;
        LxProcessExited(Process, 0);
        InterlockedDecrement((PLONG)&Process->Instance->ProcessCount);
        InterlockedDecrement(&Owner->VmUsers);
        LxProcessDereference(Process);
        return;
    }
    Process->OwnerGone = TRUE;
    LxProcessExited(Process, 0);
    InterlockedDecrement((PLONG)&Process->Instance->ProcessCount);
}

VOID
LxProcessSetCommand(
    _In_ PLX_PROCESS Process,
    _In_ PCSTR Args,
    _In_ ULONG ArgLength,
    _In_ PCSTR Env,
    _In_ ULONG EnvLength,
    _In_ PCSTR ExePath,
    _In_ PCSTR CommPath)
{
    PSTR NewArgs = (ArgLength != 0) ? LxAlloc(ArgLength) : NULL;
    PSTR NewEnv = (EnvLength != 0) ? LxAlloc(EnvLength) : NULL;
    PSTR NewExe = LxStrDup(ExePath);
    PCSTR Base = strrchr(CommPath, '/');
    PSTR OldArgs, OldEnv, OldExe;

    if (NewArgs != NULL)
        RtlCopyMemory(NewArgs, Args, ArgLength);
    if (NewEnv != NULL)
        RtlCopyMemory(NewEnv, Env, EnvLength);
    Base = (Base != NULL) ? Base + 1 : CommPath;

    ExAcquireFastMutex(&Process->Lock);
    OldArgs = Process->Cmdline;
    OldEnv = Process->Environ;
    OldExe = Process->ExePath;
    Process->Cmdline = NewArgs;
    Process->CmdlineLength = (NewArgs != NULL) ? ArgLength : 0;
    Process->Environ = NewEnv;
    Process->EnvironLength = (NewEnv != NULL) ? EnvLength : 0;
    Process->ExePath = (NewExe != NULL) ? NewExe : OldExe;
    RtlZeroMemory(Process->Comm, sizeof(Process->Comm));
    RtlCopyMemory(Process->Comm, Base, min(strlen(Base), sizeof(Process->Comm) - 1));
    ExReleaseFastMutex(&Process->Lock);

    LxFree(OldArgs);
    LxFree(OldEnv);
    if (NewExe != NULL)
        LxFree(OldExe);
    LxProcessPublishName(Process, NULL);
}

VOID
LxProcessPublishName(
    _In_ PLX_PROCESS Process,
    _In_opt_ PEPROCESS EProcess)
{
    PEPROCESS Referenced = NULL;
    CHAR Comm[sizeof(Process->Comm)];

    if (EProcess == NULL)
    {
        if ((Process->NtPid == 0) ||
            !NT_SUCCESS(PsLookupProcessByProcessId(ULongToHandle(Process->NtPid), &Referenced)))
        {
            return;
        }
        EProcess = Referenced;
    }
    ExAcquireFastMutex(&Process->Lock);
    RtlCopyMemory(Comm, Process->Comm, sizeof(Comm));
    ExReleaseFastMutex(&Process->Lock);
    Comm[sizeof(Comm) - 1] = '\0';
    PsPicoSetProcessName(EProcess, Comm);
    if (Referenced != NULL)
        ObDereferenceObject(Referenced);
}

static
ULONG
LxProcessLiveTid(
    _In_ PLX_PROCESS Process)
{
    if (IsListEmpty(&Process->Threads))
        return Process->Pid;
    return CONTAINING_RECORD(Process->Threads.Flink, LX_THREAD, Link)->Tid;
}

static
VOID
LxProcessSendParentDeath(
    _In_ PLX_PROCESS Child)
{
    ULONG64 Signals = 0;
    PLIST_ENTRY Entry;
    ULONG Signal;

    ExAcquireFastMutex(&Child->Lock);
    for (Entry = Child->Threads.Flink; Entry != &Child->Threads; Entry = Entry->Flink)
    {
        PLX_THREAD Thread = CONTAINING_RECORD(Entry, LX_THREAD, Link);

        if ((Thread->PdeathSignal != 0) && (Thread->PdeathSignal <= LX_NSIG))
            Signals |= 1ULL << (Thread->PdeathSignal - 1);
    }
    if (Child->Exited)
        Signals = 0;
    ExReleaseFastMutex(&Child->Lock);
    for (Signal = 1; Signal <= LX_NSIG; Signal++)
    {
        if (Signals & (1ULL << (Signal - 1)))
            LxSignalSend(Child, NULL, (LONG)Signal, NULL);
    }
}

VOID
LxProcessThreadExited(
    _In_ PLX_PROCESS Process,
    _In_ ULONG Tid)
{
    for (;;)
    {
        PLX_PROCESS Orphan = NULL;
        PLIST_ENTRY Entry;

        ExAcquireFastMutex(&Process->Lock);
        for (Entry = Process->Children.Flink; Entry != &Process->Children; Entry = Entry->Flink)
        {
            PLX_CHILD Child = CONTAINING_RECORD(Entry, LX_CHILD, Link);

            if (Child->Lx->ParentTid == Tid)
            {
                Child->Lx->ParentTid = LxProcessLiveTid(Process);
                Orphan = Child->Lx;
                LxProcessReference(Orphan);
                break;
            }
        }
        ExReleaseFastMutex(&Process->Lock);
        if (Orphan == NULL)
            break;
        LxProcessSendParentDeath(Orphan);
        LxProcessDereference(Orphan);
    }
}

static
PLX_PROCESS
LxProcessFindReaper(
    _In_ PLX_PROCESS Process)
{
    PLX_INSTANCE Instance = Process->Instance;
    PLX_NS PidNs = Process->PidNs;
    ULONG Reaper = ((PidNs != NULL) && (PidNs->Level > 0)) ? PidNs->Pid.ReaperPid : 1;
    ULONG Pid = Process->ParentPid;
    ULONG Depth;

    for (Depth = 0; (Pid > 1) && (Pid != Reaper) && (Depth < 256); Depth++)
    {
        PLX_PROCESS Ancestor = LxProcessLookup(Instance, Pid);

        if (Ancestor == NULL)
            break;
        if ((PidNs != NULL) && ((Ancestor->PidNs == NULL) || !LxPidNsContains(PidNs, Ancestor->PidNs)))
        {
            LxProcessDereference(Ancestor);
            break;
        }
        if (Ancestor->ChildSubreaper && !Ancestor->Exited)
            return Ancestor;
        Pid = Ancestor->ParentPid;
        LxProcessDereference(Ancestor);
    }
    return LxProcessLookup(Instance, Reaper);
}

static
VOID
LxProcessNotifyParent(
    _In_ PLX_PROCESS Parent,
    _In_ PLX_PROCESS Child)
{
    LX_SIGINFO Info;
    LONG Status = Child->WaitStatus;
    ULONG64 Handler, Flags;

    ExAcquireFastMutex(&Parent->Lock);
    Handler = Parent->SigAction[LX_SIGCHLD - 1].Handler;
    Flags = Parent->SigAction[LX_SIGCHLD - 1].Flags;
    ExReleaseFastMutex(&Parent->Lock);

    if ((Handler == LX_SIG_IGN) || (Flags & 2))
    {
        PLIST_ENTRY Entry;
        PLX_CHILD Found = NULL;

        ExAcquireFastMutex(&Parent->Lock);
        for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
        {
            PLX_CHILD Candidate = CONTAINING_RECORD(Entry, LX_CHILD, Link);

            if (Candidate->Lx == Child)
            {
                Found = Candidate;
                RemoveEntryList(&Candidate->Link);
                break;
            }
        }
        ExReleaseFastMutex(&Parent->Lock);
        if (Found != NULL)
        {
            LxProcessUnregister(Child);
            LxProcessDereference(Found->Lx);
            LxFree(Found);
        }
    }

    if (Child->ExitSignal != 0)
    {
        RtlZeroMemory(&Info, sizeof(Info));
        if (Status & 0x7F)
        {
            Info.Code = (Status & 0x80) ? LX_CLD_DUMPED : LX_CLD_KILLED;
            Info.Child.Status = Status & 0x7F;
        }
        else
        {
            Info.Code = LX_CLD_EXITED;
            Info.Child.Status = (Status >> 8) & 0xFF;
        }
        Info.Child.Pid = (LONG)LxPidNr(Parent, Child);
        Info.Child.Uid = Child->Cred.Uid[0];
        LxSignalSend(Parent, NULL, (LONG)Child->ExitSignal, &Info);
    }
    LxPollWake(&Parent->ChildPoll, LX_POLLIN);
}

VOID
LxProcessExited(
    _In_ PLX_PROCESS Process,
    _In_ NTSTATUS ExitStatus)
{
    PLX_INSTANCE Instance = Process->Instance;
    PLX_PROCESS Parent, Reaper;
    LIST_ENTRY Orphans;

    LxProcessExitStatus(Process, (ExitStatus & 0xFF) << 8);
    Process->ExitTime = (LONG64)KeQueryInterruptTime();
    LxPtraceTracerExit(Process);
    if (Process->RealTimer != NULL)
        ExCancelTimer(Process->RealTimer->Timer, NULL);
    LxPosixTimersRelease(Process, FALSE);
    LxFdCloseAll(Process);
    LxIpcProcessExit(Process);
    KeSetEvent(&Process->VforkDone, IO_NO_INCREMENT, FALSE);

    ExAcquireFastMutex(&Process->Lock);
    Process->Exited = TRUE;
    InitializeListHead(&Orphans);
    while (!IsListEmpty(&Process->Children))
        InsertTailList(&Orphans, RemoveHeadList(&Process->Children));
    ExReleaseFastMutex(&Process->Lock);

    if (Process->Pid == 1)
    {
        DPRINT1("Linux instance init '%s' exited with wait status 0x%lx\n", Process->Comm, Process->WaitStatus);
        Instance->InitStatus = Process->WaitStatus;
        Instance->ShuttingDown = TRUE;
        LxSignalGroup(Instance, NULL, 0, LX_SIGKILL);
        while (!IsListEmpty(&Orphans))
        {
            PLX_CHILD Child = CONTAINING_RECORD(RemoveHeadList(&Orphans), LX_CHILD, Link);

            LxProcessUnregister(Child->Lx);
            LxProcessDereference(Child->Lx);
            LxFree(Child);
        }
    }
    else if (LxPidNsIsInit(Process))
    {
        Process->PidNs->Pid.Dead = TRUE;
        LxSignalGroup(Instance, Process->PidNs, 0, LX_SIGKILL);
        while (!IsListEmpty(&Orphans))
        {
            PLX_CHILD Child = CONTAINING_RECORD(RemoveHeadList(&Orphans), LX_CHILD, Link);

            LxProcessUnregister(Child->Lx);
            LxProcessDereference(Child->Lx);
            LxFree(Child);
        }
    }
    else if (!IsListEmpty(&Orphans))
    {
        Reaper = LxProcessFindReaper(Process);
        while (!IsListEmpty(&Orphans))
        {
            PLX_CHILD Child = CONTAINING_RECORD(RemoveHeadList(&Orphans), LX_CHILD, Link);

            LxProcessSendParentDeath(Child->Lx);
            if ((Reaper == NULL) || Reaper->Exited)
            {
                LxProcessUnregister(Child->Lx);
                LxProcessDereference(Child->Lx);
                LxFree(Child);
                continue;
            }
            Child->Lx->ParentPid = Reaper->Pid;
            ExAcquireFastMutex(&Reaper->Lock);
            Child->Lx->ParentTid = LxProcessLiveTid(Reaper);
            InsertTailList(&Reaper->Children, &Child->Link);
            ExReleaseFastMutex(&Reaper->Lock);
            if (Child->Lx->Exited)
                LxProcessNotifyParent(Reaper, Child->Lx);
            else
                LxJobctlOrphanCheck(Child->Lx, Process);
        }
        if (Reaper != NULL)
            LxProcessDereference(Reaper);
    }

    LxCgroupAttach(Process, NULL);
    LxTtyDisassociate(Process, TRUE);

    if ((Process->Pid != 1) && !LxPidNsIsInit(Process))
        LxJobctlOrphanCheck(Process, NULL);
    Parent = (Process->ParentPid != 0) ? LxProcessLookup(Instance, Process->ParentPid) : NULL;
    if ((Parent != NULL) && !Parent->Exited)
        LxProcessNotifyParent(Parent, Process);
    else
        LxProcessUnregister(Process);
    if (Parent != NULL)
        LxProcessDereference(Parent);

    LxPollWake(&Process->ExitPoll, LX_POLLIN | LX_POLLRDNORM | LX_POLLHUP);
    if (Process->Pid == 1)
        KeSetEvent(&Instance->InitExited, IO_NO_INCREMENT, FALSE);
}

LONG
LxSignalFromException(
    _In_ NTSTATUS ExceptionCode,
    _Out_ PLONG Code)
{
    switch (ExceptionCode)
    {
        case STATUS_ILLEGAL_INSTRUCTION:
        case STATUS_PRIVILEGED_INSTRUCTION:
        case STATUS_INVALID_LOCK_SEQUENCE:
            *Code = LX_ILL_ILLOPC;
            return LX_SIGILL;
        case STATUS_BREAKPOINT:
            *Code = LX_TRAP_BRKPT;
            return LX_SIGTRAP;
        case STATUS_SINGLE_STEP:
            *Code = LX_TRAP_TRACE;
            return LX_SIGTRAP;
        case STATUS_DATATYPE_MISALIGNMENT:
        case STATUS_IN_PAGE_ERROR:
            *Code = LX_BUS_ADRALN;
            return LX_SIGBUS;
        case STATUS_FLOAT_DIVIDE_BY_ZERO:
        case STATUS_FLOAT_INVALID_OPERATION:
        case STATUS_FLOAT_OVERFLOW:
        case STATUS_FLOAT_UNDERFLOW:
        case STATUS_FLOAT_INEXACT_RESULT:
        case STATUS_FLOAT_DENORMAL_OPERAND:
        case STATUS_FLOAT_STACK_CHECK:
        case STATUS_INTEGER_DIVIDE_BY_ZERO:
        case STATUS_INTEGER_OVERFLOW:
            *Code = LX_FPE_INTDIV;
            return LX_SIGFPE;
        case STATUS_ACCESS_VIOLATION:
            *Code = LX_SEGV_ACCERR;
            return LX_SIGSEGV;
        default:
            *Code = LX_SEGV_MAPERR;
            return LX_SIGSEGV;
    }
}
