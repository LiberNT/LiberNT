/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first code of every thread in user mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

/* Milliseconds between two looks at the state of the process */
#define LDRP_START_POLL_DELAY 30

typedef enum _LDRP_START_STATE
{
    LdrpStartPending,
    LdrpStartRunning,
    LdrpStartDone
} LDRP_START_STATE;

extern BOOLEAN RtlpUse16ByteSLists;
extern PRTLP_UNHANDLED_EXCEPTION_FILTER RtlpUnhandledExceptionFilter;

BOOLEAN LdrpInLdrInit;
BOOLEAN LdrpShutdownInProgress;
HANDLE LdrpShutdownThreadId;
ULONG LdrpFatalHardErrorCount;
PVOID Kernel32ThreadInitThunkFunction;

RTL_CRITICAL_SECTION_DEBUG LdrpLoaderLockDebug;
RTL_CRITICAL_SECTION LdrpLoaderLock = { &LdrpLoaderLockDebug, -1, 0, 0, 0, 0 };
RTL_SRWLOCK LdrpModuleDatatableLock = RTL_SRWLOCK_INIT;

static LONG LdrpStartState = LdrpStartPending;

VOID
NTAPI
LdrpEnsureLoaderLockIsHeld(VOID)
{
    ASSERT(LdrpInLdrInit || LdrpShutdownInProgress || LdrpOwnsLoaderLock());
}

VOID
NTAPI
LdrpInitFailure(
    NTSTATUS Status)
{
    PRTL_USER_PROCESS_PARAMETERS Parameters = NtCurrentPeb()->ProcessParameters;
    ULONG_PTR Argument = (ULONG_PTR)Status;
    ULONG Response;

    if (Parameters != NULL && (Parameters->Flags & RTL_USER_PROCESS_PARAMETERS_NORMALIZED))
        DPRINT1("LDR: %wZ failed to start, status 0x%08lx\n", &Parameters->ImagePathName, Status);
    else
        DPRINT1("LDR: The process failed to start, status 0x%08lx\n", Status);

    /* Whoever counted an error has shown a more exact one */
    if (LdrpFatalHardErrorCount == 0)
        NtRaiseHardError(STATUS_APP_INIT_FAILURE, 1, 0, &Argument, OptionOk, &Response);
}

static
LONG
LdrpStartExceptionFilter(
    _In_ PEXCEPTION_POINTERS ExceptionInfo)
{
    static const UNICODE_STRING NoModule = RTL_CONSTANT_STRING(L"no module");
    PEXCEPTION_RECORD Record = ExceptionInfo->ExceptionRecord;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PCUNICODE_STRING Name = &NoModule;
    PVOID ImageBase = NULL;

    if (RtlPcToFileHeader(Record->ExceptionAddress, &ImageBase) && LdrpCheckForLoadedDllHandle(ImageBase, &LdrEntry))
        Name = &LdrEntry->BaseDllName;
    DPRINT1("LDR: Exception 0x%08lx at %p (%wZ, base %p) while the process starts, %lu parameters: %p %p\n",
            Record->ExceptionCode, Record->ExceptionAddress, Name, ImageBase, Record->NumberParameters,
            (PVOID)Record->ExceptionInformation[0], (PVOID)Record->ExceptionInformation[1]);
    return EXCEPTION_EXECUTE_HANDLER;
}

static
NTSTATUS
LdrpFindStackAllocation(
    _Inout_ PTEB Teb)
{
    MEMORY_BASIC_INFORMATION Information;
    NTSTATUS Status;

    if (Teb->DeallocationStack != NULL)
        return STATUS_SUCCESS;
    Status = NtQueryVirtualMemory(NtCurrentProcess(), Teb->NtTib.StackLimit, MemoryBasicInformation, &Information,
                                  sizeof(Information), NULL);
    if (NT_SUCCESS(Status))
        Teb->DeallocationStack = Information.AllocationBase;
    return Status;
}

/* TRUE for the thread that has to start the process. The others wait until it has done so. */
static
BOOLEAN
LdrpBeginProcessStart(VOID)
{
    LARGE_INTEGER Delay;
    LONG State;

    Delay.QuadPart = Int32x32To64(LDRP_START_POLL_DELAY, -10000);
    while ((State = InterlockedCompareExchange(&LdrpStartState, LdrpStartRunning, LdrpStartPending)) == LdrpStartRunning)
        NtDelayExecution(FALSE, &Delay);
    return State == LdrpStartPending;
}

#if defined(_M_AMD64) || defined(_M_ARM64)
/* The creator of the process computed the address from the headers, so it can be that of an image not yet moved */
static
BOOLEAN
LdrpIsImageStart(
    _In_ ULONG64 Address)
{
    ULONG64 Entry = (ULONG_PTR)LdrpImageEntry->EntryPoint;

    return Address == Entry || Address == (ULONG_PTR)LdrpCorImageEntryPoint ||
           Address == Entry - (ULONG_PTR)LdrpImageEntry->DllBase + LdrpImageEntry->OriginalBase;
}
#endif

/* The first thread runs the image the way every other thread runs its start routine */
static
VOID
LdrpSetImageStart(
    _Inout_ PCONTEXT Context,
    _In_ BOOLEAN IsHybrid)
{
#if defined(_M_ARM64)
    /* The creator of a hybrid process takes the address from its own kernel32, which is another image than this one's */
    if (IsHybrid || LdrpIsImageStart(Context->Pc))
    {
        Context->X0 = (ULONG_PTR)LdrpImageEntry->EntryPoint;
        Context->X1 = (ULONG_PTR)NtCurrentPeb();
        Context->Pc = (ULONG_PTR)RtlUserThreadStart;
        Context->Lr = (ULONG_PTR)RtlExitUserThread;
    }
#elif defined(_M_AMD64)
    UNREFERENCED_PARAMETER(IsHybrid);
    if (LdrpIsImageStart(Context->Rip) &&
        (Kernel32ThreadInitThunkFunction != NULL || Context->Rip != (ULONG_PTR)LdrpImageEntry->EntryPoint))
    {
        Context->Rcx = (ULONG_PTR)LdrpImageEntry->EntryPoint;
        Context->Rdx = (ULONG_PTR)NtCurrentPeb();
        Context->Rip = (ULONG_PTR)RtlpUserThreadStart;
    }
#else
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(IsHybrid);
#endif
}

static
NTSTATUS
LdrpStartProcess(
    _Inout_ PCONTEXT Context,
    _In_ PVOID NtdllBase)
{
    BOOLEAN IsHybrid = FALSE;
    NTSTATUS Status;

#if defined(_M_ARM64)
    IsHybrid = ChpeIsChpeProcess();
#endif
    NtCurrentPeb()->LoaderLock = &LdrpLoaderLock;
    LdrpInLdrInit = TRUE;
    NtCurrentTeb()->InitialThread = TRUE;
    NtCurrentTeb()->RanProcessInit = TRUE;
    _SEH2_TRY
    {
        Status = LdrpInitializeProcess(Context, NtdllBase);
    }
    _SEH2_EXCEPT(LdrpStartExceptionFilter(_SEH2_GetExceptionInformation()))
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    LdrpInLdrInit = FALSE;
    if (!NT_SUCCESS(Status))
        return Status;

    /* TODO: commit as much of the stack as MinimumStackCommit asks for */
    InterlockedExchange(&LdrpStartState, LdrpStartDone);
#ifdef _WIN64
    LdrpEnterWow64(Context);
#endif
    LdrpSetImageStart(Context, IsHybrid);
    return STATUS_SUCCESS;
}

static
NTSTATUS
LdrpStartThread(
    _In_ PCONTEXT Context)
{
    /* TODO: a process that is a copy of another one, see RtlCloneUserProcess */
    if (NtCurrentPeb()->InheritedAddressSpace)
        return STATUS_NOT_IMPLEMENTED;

    LdrpInitializeThread(Context);
#ifdef _WIN64
    LdrpEnterWow64(Context);
#endif
    return STATUS_SUCCESS;
}

/* The kernel starts every thread here. The thread goes on with Context afterwards. */
VOID
NTAPI
LdrpInit(
    PCONTEXT Context,
    PVOID SystemArgument1,
    PVOID SystemArgument2)
{
    BOOLEAN Redirected;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(SystemArgument2);

    Status = LdrpPrepareEmulatedProcess(Context, SystemArgument1, &Redirected);
    if (!NT_SUCCESS(Status))
    {
        LdrpInitFailure(Status);
        NtTerminateProcess(NtCurrentProcess(), Status);
        return;
    }
    if (Redirected)
        return;

#ifdef _WIN64
    RtlpUse16ByteSLists = SharedUserData->ProcessorFeatures[PF_COMPARE_EXCHANGE128];
#endif
    Status = LdrpFindStackAllocation(NtCurrentTeb());
    if (NT_SUCCESS(Status))
        Status = LdrpBeginProcessStart() ? LdrpStartProcess(Context, SystemArgument1) : LdrpStartThread(Context);
    NtTestAlert();
    if (!NT_SUCCESS(Status))
    {
        LdrpInitFailure(Status);
        RtlRaiseStatus(Status);
    }
}

static
LONG
RtlpUserThreadFilter(
    _In_ PEXCEPTION_POINTERS ExceptionInfo)
{
    PRTLP_UNHANDLED_EXCEPTION_FILTER Filter = RtlDecodePointer(RtlpUnhandledExceptionFilter);

    return Filter != NULL ? Filter(ExceptionInfo) : EXCEPTION_CONTINUE_SEARCH;
}

VOID
NTAPI
RtlpUserThreadStart(
    _In_ PVOID StartAddress,
    _In_ PVOID Parameter)
{
    NTSTATUS Status = STATUS_SUCCESS;

    StartAddress = LdrpGetThreadStartAddress(StartAddress);
    _SEH2_TRY
    {
        if (Kernel32ThreadInitThunkFunction != NULL)
            ((VOID (FASTCALL *)(ULONG, PVOID, PVOID))Kernel32ThreadInitThunkFunction)(0, StartAddress, Parameter);
        else
            Status = ((NTSTATUS (NTAPI *)(PVOID))StartAddress)(Parameter);
    }
    _SEH2_EXCEPT(RtlpUserThreadFilter(_SEH2_GetExceptionInformation()))
    {
        NtTerminateProcess(NtCurrentProcess(), _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    RtlExitUserThread(Status);
}
