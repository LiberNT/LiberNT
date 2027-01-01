/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Telling the modules that a thread starts or ends and that the process ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrstart.h>

#define NDEBUG
#include <debug.h>

/* Milliseconds before a new thread asks for memory again */
#define LDRP_MEMORY_RETRY_DELAY 300

/* FALSE: the end of the process overtook the start or the end of this thread */
static
BOOLEAN
LdrpIsReasonCurrent(
    _In_ ULONG Reason)
{
    return Reason == DLL_PROCESS_DETACH || !LdrpShutdownInProgress;
}

/* The image has callbacks and no DLL entry point. An exception ends the calls into this module only. */
VOID
LdrpNotifyModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ ULONG Reason)
{
    RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_EXTENDED Frame;

    RtlZeroMemory(&Frame, sizeof(Frame));
    Frame.Size = sizeof(Frame);
    Frame.Format = RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_FORMAT_WHISTLER;
    RtlActivateActivationContextUnsafeFast(&Frame, LdrEntry->EntryPointActivationContext);

    _SEH2_TRY
    {
        if (LdrEntry->TlsIndex != 0 && NtCurrentTeb()->ThreadLocalStoragePointer != NULL && LdrpIsReasonCurrent(Reason))
            LdrpCallTlsInitializers(LdrEntry, Reason);
        if (LdrEntry != LdrpImageEntry && LdrpIsReasonCurrent(Reason))
        {
            LdrpCallInitRoutine((PDLL_INIT_ROUTINE)LdrEntry->EntryPoint, LdrEntry->DllBase, Reason,
                                Reason == DLL_PROCESS_DETACH ? (PVOID)1 : NULL);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        DPRINT1("LDR: Exception 0x%08lx in %wZ for reason %lu\n", _SEH2_GetExceptionCode(), &LdrEntry->BaseDllName, Reason);
    }
    _SEH2_END;

    RtlDeactivateActivationContextUnsafeFast(&Frame);
}

static
BOOLEAN
LdrpWantsThreadCalls(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    return LdrEntry != LdrpImageEntry && LdrEntry->EntryPoint != NULL && LdrpIsModuleInitialized(LdrEntry) &&
           (LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_PROCESS_ATTACH_CALLED | LDRP_DONT_CALL_FOR_THREADS)) ==
           (LDRP_IMAGE_DLL | LDRP_PROCESS_ATTACH_CALLED);
}

/* Returns with the loader lock held, or FALSE without it when the process is ending */
static
BOOLEAN
LdrpAllocateThreadData(VOID)
{
    PTEB Teb = NtCurrentTeb();
    LARGE_INTEGER Delay;
    NTSTATUS Status;

    Delay.QuadPart = Int32x32To64(LDRP_MEMORY_RETRY_DELAY, -10000);
    for (;;)
    {
        Status = Teb->ActivationContextStackPointer != NULL ? STATUS_SUCCESS :
                 RtlAllocateActivationContextStack(&Teb->ActivationContextStackPointer);
        if (NT_SUCCESS(Status))
        {
            if (Teb->SkipThreadAttach && !Teb->RanProcessInit)
                return FALSE;

            RtlEnterCriticalSection(&LdrpLoaderLock);
            if (!LdrpShutdownInProgress)
                Status = LdrpAllocateTls();
            if (NT_SUCCESS(Status) && !LdrpShutdownInProgress)
                return TRUE;
            RtlLeaveCriticalSection(&LdrpLoaderLock);
            if (NT_SUCCESS(Status))
                return FALSE;
        }

        if (Status != STATUS_NO_MEMORY)
        {
            NtTerminateProcess(NtCurrentProcess(), Status);
            RtlRaiseStatus(Status);
        }
        NtDelayExecution(FALSE, &Delay);
    }
}

VOID
NTAPI
LdrpInitializeThread(
    _In_ PCONTEXT Context)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InMemoryOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
#if defined(_M_ARM64)
    NTSTATUS Status;
#endif

    UNREFERENCED_PARAMETER(Context);

    NtCurrentTeb()->FlsData = RtlpAllocateFlsData();
    if (!LdrpAllocateThreadData())
        return;

#if defined(_M_ARM64)
    if (ChpeIsChpeProcess())
    {
        Status = ChpeInitializeThread();
        if (!NT_SUCCESS(Status))
            DPRINT1("LDR: The emulator refused the thread, status 0x%08lx\n", Status);
    }
#endif

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InMemoryOrderLinks);
        if (LdrpWantsThreadCalls(LdrEntry))
            LdrpNotifyModule(LdrEntry, DLL_THREAD_ATTACH);
    }
    if (LdrpImageEntry->TlsIndex != 0)
        LdrpNotifyModule(LdrpImageEntry, DLL_THREAD_ATTACH);

    RtlLeaveCriticalSection(&LdrpLoaderLock);
}

static
VOID
LdrpDetachModulesFromThread(VOID)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList, Link, Next;
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    RtlEnterCriticalSection(&LdrpLoaderLock);
    for (Link = Head->Blink; Link != Head; Link = Next)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        Next = Link->Blink;
        if (LdrpWantsThreadCalls(LdrEntry))
            LdrpNotifyModule(LdrEntry, DLL_THREAD_DETACH);
    }
    if (LdrpImageEntry->TlsIndex != 0)
        LdrpNotifyModule(LdrpImageEntry, DLL_THREAD_DETACH);
    LdrpFreeTls();
    RtlLeaveCriticalSection(&LdrpLoaderLock);
}

/* Callbacks for fiber local data may use thread local storage, so they run before the modules are told */
NTSTATUS
NTAPI
LdrShutdownThread(VOID)
{
    PTEB Teb = NtCurrentTeb();
    PVOID FlsData, Slots, Fiber;

    RtlProcessFlsData(Teb->FlsData, 1);
    if (!Teb->SkipThreadAttach || Teb->RanProcessInit)
        LdrpDetachModulesFromThread();

    FlsData = Teb->FlsData;
    Teb->FlsData = NULL;
    RtlProcessFlsData(FlsData, 2);

    /* Whoever frees an index clears it in this array under the PEB lock */
    RtlAcquirePebLock();
    Slots = Teb->TlsExpansionSlots;
    Teb->TlsExpansionSlots = NULL;
    RtlReleasePebLock();
    if (Slots != NULL)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Slots);

    RtlpFreeThreadPreferredUILanguages();

    if (Teb->HasFiberData)
    {
        Fiber = Teb->NtTib.FiberData;
        Teb->NtTib.FiberData = NULL;
        Teb->HasFiberData = FALSE;
        if (Fiber != NULL)
            RtlFreeHeap(RtlGetProcessHeap(), 0, Fiber);
    }

    RtlFreeThreadActivationContextStack();
    LdrpArchDetachThread();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrShutdownProcess(VOID)
{
    PPEB_LDR_DATA Ldr = NtCurrentPeb()->Ldr;
    PLIST_ENTRY Head = &Ldr->InInitializationOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    PVOID Routine;

    if (LdrpShutdownInProgress)
        return STATUS_SUCCESS;

    LdrpShutdownThreadId = NtCurrentTeb()->RealClientId.UniqueThread;
    LdrpShutdownInProgress = TRUE;
    Ldr->ShutdownThreadId = LdrpShutdownThreadId;
    Ldr->ShutdownInProgress = TRUE;

    if (g_ShimsEnabled)
    {
        Routine = RtlDecodeSystemPointer(g_pfnSE_ProcessDying);
        ((VOID (NTAPI *)(VOID))Routine)();
    }
    RtlProcessFlsData(NtCurrentTeb()->FlsData, 1);

    RtlEnterCriticalSection(&LdrpLoaderLock);
    for (Link = Head->Blink; Link != Head;)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        Link = Link->Blink;
        if (LdrEntry != LdrpImageEntry && LdrEntry->EntryPoint != NULL && (LdrEntry->Flags & LDRP_PROCESS_ATTACH_CALLED))
            LdrpNotifyModule(LdrEntry, DLL_PROCESS_DETACH);
    }
    if (LdrpImageEntry->TlsIndex != 0)
        LdrpNotifyModule(LdrpImageEntry, DLL_PROCESS_DETACH);
    RtlLeaveCriticalSection(&LdrpLoaderLock);
    return STATUS_SUCCESS;
}
