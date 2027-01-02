/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The process and thread callouts the kernel makes into the session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "w32kbasep.h"
#include "dxgk/wddm_bridge.h"
#include <ndk/kefuncs.h>
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
W32kCreateProcessState(
    _In_ PEPROCESS Process)
{
    PW32K_PROCESS W32Process;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Process == PsGetCurrentProcess());

    Status = W32kMapGdiSharedMemory(Process);
    if (!NT_SUCCESS(Status))
        return Status;

    W32Process = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*W32Process), W32K_TAG_PROCESS);
    if (W32Process == NULL)
        return STATUS_NO_MEMORY;

    W32Process->Process = Process;
    InitializeListHead(&W32Process->Threads);
    InitializeListHead(&W32Process->DesktopViews);
    InitializeListHead(&W32Process->DesktopHandles);

    Status = W32kMapUserSharedMemory(Process, &W32Process->UserHandles);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(W32Process, W32K_TAG_PROCESS);
        return Status;
    }

    Status = PsSetProcessWin32Process(Process, W32Process, NULL);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(W32Process, W32K_TAG_PROCESS);
        return Status;
    }

    W32kEnterUserExclusive();
    W32kLinkSessionProcess(W32Process);
    W32kLeaveUser();

    WddmHandOverProcessCallout(&W32Process->DxgProcess, TRUE);
    return STATUS_SUCCESS;
}

static
VOID
W32kDestroyProcessState(
    _In_ PEPROCESS Process)
{
    PW32K_PROCESS W32Process;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Process == PsGetCurrentProcess());

    W32Process = PsGetProcessWin32Process(Process);
    if (W32Process == NULL)
        return;

    ASSERT(W32Process->Process == Process);
    ASSERT(IsListEmpty(&W32Process->Threads));

    W32kEnterUserExclusive();
    RemoveEntryList(&W32Process->SessionLink);
    W32kDCompositionProcessExit(W32Process);
    if (W32kFullCallbacks.ProcessExit != NULL)
        W32kFullCallbacks.ProcessExit(W32Process);
    W32kDestroyProcessUserObjects(W32Process);
    W32kReleaseProcessPhysicalMonitors(PsGetProcessId(Process));
    if (W32kSession.CsrProcess == Process)
        W32kSession.CsrProcess = NULL;
    W32kLeaveUser();

    W32kDestroyProcessGdiObjects(PsGetProcessId(Process));
    if (W32kFullCallbacks.GdiProcessExit != NULL)
        W32kFullCallbacks.GdiProcessExit(W32Process);
    WddmHandOverProcessCallout(&W32Process->DxgProcess, FALSE);

    W32kUnmapDesktopViews(W32Process);
    W32kFreeDesktopHandles(W32Process);
    if (W32Process->StartupDesktop != NULL)
    {
        ObDereferenceObject(W32Process->StartupDesktop);
        W32Process->StartupDesktop = NULL;
    }
    if (W32Process->WindowStation != NULL)
    {
        ObDereferenceObject(W32Process->WindowStation);
        W32Process->WindowStation = NULL;
        W32Process->WindowStationAccess = 0;
    }

    Status = PsSetProcessWin32Process(Process, NULL, W32Process);
    ASSERT(NT_SUCCESS(Status));
    ExFreePoolWithTag(W32Process, W32K_TAG_PROCESS);
}

NTSTATUS
NTAPI
W32kProcessCallout(
    _In_ PEPROCESS Process,
    _In_ BOOLEAN Create)
{
    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Process != NULL);

    if (Create)
        return W32kCreateProcessState(Process);

    W32kDestroyProcessState(Process);
    return STATUS_SUCCESS;
}

static
VOID
W32kPublishThreadInfo(
    _In_ PETHREAD Thread,
    _In_opt_ PW32K_THREAD W32Thread)
{
    PTEB Teb;

    PAGED_CODE();
    ASSERT(Thread == PsGetCurrentThread());

    Teb = PsGetThreadTeb(Thread);
    if (Teb == NULL)
        return;

    _SEH2_TRY
    {
        Teb->Win32ThreadInfo = W32Thread;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
    /* TODO: publish it in the 32-bit TEB of a WoW64 thread too */
}

static
VOID
W32kDestroyThreadState(
    _In_ PETHREAD Thread)
{
    PW32K_THREAD W32Thread;
    PVOID Previous;

    PAGED_CODE();
    ASSERT(Thread == PsGetCurrentThread());

    W32Thread = PsGetThreadWin32Thread(Thread);
    if (W32Thread == NULL)
        return;

    ASSERT(W32Thread->Thread == Thread);

    W32kPublishThreadInfo(Thread, NULL);
    W32kEnterUserExclusive();
    W32kCleanupThreadLocks(W32Thread);
    if (W32kFullCallbacks.ThreadExit != NULL)
        W32kFullCallbacks.ThreadExit(W32Thread);
    ASSERT(W32Thread->ThreadLocks == NULL);
    ASSERT(W32Thread->PoolLocks == NULL);
    W32kReleaseThreadLayout(W32Thread);
    ASSERT(W32Thread->KeyboardLayout == NULL);
    W32kDestroyProcessUserObjects(W32Thread);
    RemoveEntryList(&W32Thread->ProcessLink);
    W32kLeaveUser();

    if (W32Thread->Desktop != NULL)
    {
        W32kRetireDesktop(W32Thread->Desktop);
        ObDereferenceObject(W32Thread->Desktop);
        W32Thread->Desktop = NULL;
    }

    Previous = PsSetThreadWin32Thread(Thread, NULL, W32Thread);
    ASSERT(Previous == W32Thread);
    ExFreePoolWithTag(W32Thread, W32K_TAG_THREAD);
}

/* A thread whose process cannot answer the window manager does not become a GUI thread */
static
NTSTATUS
W32kSetupClientThread(
    _In_ PW32K_THREAD W32Thread)
{
    PVOID Output;
    ULONG OutputLength;

    PAGED_CODE();
    ASSERT(W32Thread->Thread == PsGetCurrentThread());
    ASSERT(!W32kIsUserLocked());

    /* The server process makes the first call of the session before it is known as the server */
    if (W32kSession.CsrProcess == NULL || (W32Thread->Process->Flags & W32K_PROCESS_CSRSS))
        return STATUS_SUCCESS;
    return KeUserModeCallback(W32kCallbackClientThreadSetup, NULL, 0, &Output, &OutputLength);
}

static
NTSTATUS
W32kCreateThreadState(
    _In_ PETHREAD Thread)
{
    PW32K_PROCESS W32Process;
    PW32K_THREAD W32Thread;
    NTSTATUS Status;

    PAGED_CODE();

    W32Process = PsGetProcessWin32Process(PsGetThreadProcess(Thread));
    if (W32Process == NULL)
        return STATUS_INVALID_PARAMETER;

    if (PsGetThreadWin32Thread(Thread) != NULL)
        return STATUS_UNSUCCESSFUL;

    W32Thread = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*W32Thread), W32K_TAG_THREAD);
    if (W32Thread == NULL)
        return STATUS_NO_MEMORY;

    W32Thread->Thread = Thread;
    W32Thread->Process = W32Process;

    PsSetThreadWin32Thread(Thread, W32Thread, NULL);

    W32kEnterUserExclusive();
    InsertTailList(&W32Process->Threads, &W32Thread->ProcessLink);
    W32kStartThreadLayout(W32Thread);
    if (Thread == PsGetCurrentThread())
        W32kPublishClientInfo(W32Thread);
    W32kLeaveUser();

    if (Thread == PsGetCurrentThread())
    {
        W32kPublishThreadInfo(Thread, W32Thread);
        Status = W32kConnectThreadDesktop(W32Thread);
        if (NT_SUCCESS(Status))
            Status = W32kSetupClientThread(W32Thread);
        if (!NT_SUCCESS(Status))
        {
            W32kDestroyThreadState(Thread);
            return Status;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
W32kThreadCallout(
    _In_ PETHREAD Thread,
    _In_ ULONG Event)
{
    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Thread != NULL);

    switch (Event)
    {
        case W32_THREAD_STARTING:
            return W32kCreateThreadState(Thread);

        case W32_THREAD_ENDING:
            W32kDestroyThreadState(Thread);
            return STATUS_SUCCESS;

        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

PW32K_PROCESS
NTAPI
W32kGetCurrentProcess(VOID)
{
    return PsGetCurrentProcessWin32Process();
}

/* Whether the process has notified a lock of the shared primary of a source; with Record it has from now on */
BOOLEAN
NTAPI
W32kNoteSharedPrimaryLock(
    _In_ LUID AdapterLuid,
    _In_ UINT VidPnSourceId,
    _In_ BOOLEAN Record)
{
    PW32K_PROCESS Process = W32kGetCurrentProcess();
    BOOLEAN Found = FALSE;
    ULONG Index;

    PAGED_CODE();

    if (Process == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    ASSERT(Process->SharedPrimaryLockCount <= RTL_NUMBER_OF(Process->SharedPrimaryLocks));
    for (Index = 0; Index < Process->SharedPrimaryLockCount && !Found; Index++)
    {
        Found = RtlEqualLuid(&Process->SharedPrimaryLocks[Index].AdapterLuid, &AdapterLuid) &&
                Process->SharedPrimaryLocks[Index].VidPnSourceId == VidPnSourceId;
    }
    /* FIXME: past 8 sources no lock is noted, so the unlocks of those sources are refused */
    if (!Found && Record && Index < RTL_NUMBER_OF(Process->SharedPrimaryLocks))
    {
        Process->SharedPrimaryLocks[Index].AdapterLuid = AdapterLuid;
        Process->SharedPrimaryLocks[Index].VidPnSourceId = VidPnSourceId;
        Process->SharedPrimaryLockCount++;
        Found = TRUE;
    }
    W32kLeaveUser();
    return Found;
}

PW32K_THREAD
NTAPI
W32kGetCurrentThread(VOID)
{
    return PsGetCurrentThreadWin32Thread();
}

NTSTATUS
NTAPI
W32kLookupSessionThread(
    _In_ DWORD ThreadId,
    _Outptr_ PETHREAD *Thread)
{
    PETHREAD Found;
    NTSTATUS Status;

    PAGED_CODE();

    *Thread = NULL;
    Status = PsLookupThreadByThreadId(ULongToHandle(ThreadId), &Found);
    if (!NT_SUCCESS(Status))
        return Status;
    if (PsGetProcessSessionId(PsGetThreadProcess(Found)) != PsGetCurrentProcessSessionId())
    {
        ObDereferenceObject(Found);
        return STATUS_INVALID_CID;
    }
    *Thread = Found;
    return STATUS_SUCCESS;
}
