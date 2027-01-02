/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the windowing kernel registers with the process manager,
 *              and turning a thread into one that may call it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <internal/psw32.h>
#include "pspriv.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

static EX_CALLBACK PspWin32Callout;
PGDI_BATCHFLUSH_ROUTINE KeGdiFlushUserBatch;

/* PRIVATE FUNCTIONS **********************************************************/

static
NTSTATUS
NTAPI
PspFlushGdiBatch(VOID)
{
    W32_CALLOUT_HEADER Parameters;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    return PsInvokeWin32Callout(W32CalloutBatchFlush, &Parameters);
}

/*
 * Calls the window manager with one operation. A block whose header names a
 * session is about an object of that session, which may not be the caller's.
 */
NTSTATUS
NTAPI
PsInvokeWin32Callout(
    _In_ W32_CALLOUT_OPERATION Operation,
    _Inout_ PVOID Parameters)
{
    PW32_CALLOUT_HEADER Header = Parameters;
    PEX_CALLBACK_ROUTINE_BLOCK Block;
    PEX_CALLBACK_FUNCTION Routine;
    KAPC_STATE ApcState;
    PVOID Session = NULL;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(Header != NULL);
    ASSERT((Header->Flags & ~W32_CALLOUT_FOR_SESSION) == 0);
    ASSERT(((Header->Flags & W32_CALLOUT_FOR_SESSION) != 0) == (Header->SessionId != NULL));

    Block = ExReferenceCallBackBlock(&PspWin32Callout);
    if (Block == NULL) return STATUS_SUCCESS;

    Routine = ExGetCallBackBlockRoutine(Block);
    ASSERT(Routine != NULL);

    /* FIXME: Windows calls in the caller's context and its window manager attaches; ours lives in session space */
    if ((Header->Flags & W32_CALLOUT_FOR_SESSION) != 0)
    {
        if (*Header->SessionId != MmGetSessionIdEx(PsGetCurrentProcess()))
        {
            Session = MmGetSessionById(*Header->SessionId);
            if (Session == NULL)
            {
                ExDereferenceCallBackBlock(&PspWin32Callout, Block);
                return STATUS_SUCCESS;
            }

            Status = MmAttachSession(Session, &ApcState);
            if (!NT_SUCCESS(Status))
            {
                MmQuitNextSession(Session);
                ExDereferenceCallBackBlock(&PspWin32Callout, Block);
                return STATUS_SUCCESS;
            }
        }

        /* A session that has not loaded the window manager yet has nothing mapped to call */
        if (MmIsSessionAddress((PVOID)Routine) && !MmIsSessionImageAddress((PVOID)Routine))
        {
            if (Session != NULL)
            {
                MmDetachSession(Session, &ApcState);
                MmQuitNextSession(Session);
            }
            ExDereferenceCallBackBlock(&PspWin32Callout, Block);
            return STATUS_SUCCESS;
        }
    }

    Status = Routine(ExGetCallBackBlockContext(Block), (PVOID)(ULONG_PTR)Operation, Parameters);

    if (Session != NULL)
    {
        MmDetachSession(Session, &ApcState);
        MmQuitNextSession(Session);
    }

    ExDereferenceCallBackBlock(&PspWin32Callout, Block);
    return Status;
}

BOOLEAN
NTAPI
PsWin32CalloutsEstablished(VOID)
{
    EX_FAST_REF Reference;

    Reference.Object = ReadPointerAcquire(&PspWin32Callout.RoutineBlock.Object);
    return ExGetObjectFastReference(Reference) != NULL;
}

/* PUBLIC FUNCTIONS ***********************************************************/

/*
 * The window manager registers one routine that every callout goes through.
 * The first registration stays: a later one is accepted and left unused.
 */
BOOLEAN
NTAPI
PsEstablishWin32Callouts(
    _In_ PEX_CALLBACK_FUNCTION CalloutRoutine,
    _In_opt_ PVOID CalloutContext)
{
    PEX_CALLBACK_ROUTINE_BLOCK Block;
    PVOID Previous;

    PAGED_CODE();
    ASSERT(CalloutRoutine != NULL);

    Block = ExAllocateCallBack(CalloutRoutine, CalloutContext);
    if (Block == NULL) return FALSE;

    if (!ExCompareExchangeCallBack(&PspWin32Callout, Block, NULL))
    {
        ExFreeCallBack(Block);
        return TRUE;
    }

    Previous = InterlockedExchangePointer((PVOID *)&KeGdiFlushUserBatch, (PVOID)PspFlushGdiBatch);
    ASSERT(Previous == NULL);
    return TRUE;
}

/* The callouts cannot be taken back once the window manager runs */
DECLSPEC_NORETURN
VOID
NTAPI
PsUnEstablishWin32Callouts(VOID)
{
    KeBugCheckEx(WIN32K_CALLOUT_UNREGISTER_FAILED, 0, 0, 0, 0);
}

/*
 * Turns the calling thread into one that may call the windowing kernel. The
 * thread is given a larger kernel stack first, because the windowing calls
 * go deeper than an ordinary one, and only then is the windowing kernel told
 * about the thread.
 */
NTSTATUS
NTAPI
PsConvertToGuiThread(VOID)
{
    PETHREAD Thread = PsGetCurrentThread();
    PEPROCESS Process = PsGetCurrentProcess();
    W32_PROCESS_CALLOUT ProcessParameters;
    W32_THREAD_CALLOUT ThreadParameters;
    PVOID OldStack;
    PVOID NewStack;
    NTSTATUS Status;

    PAGED_CODE();

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_UNSUCCESSFUL;

    /* A thread with no user-mode side has nothing to show */
    if (Thread->Tcb.Teb == NULL) return STATUS_UNSUCCESSFUL;

    if (!PsWin32CalloutsEstablished()) return STATUS_ACCESS_DENIED;

    if (Thread->Tcb.GuiThread) return STATUS_ALREADY_WIN32;

    /* The architecture's entry path may already have moved the thread to a large stack */
    if (!Thread->Tcb.LargeStack)
    {
        NewStack = MmCreateKernelStack(TRUE, 0);
        if (NewStack == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        /*
         * The switch does not return on the old stack, so nothing that lives
         * on it may be used after this point.
         */
        OldStack = KeSwitchKernelStack(NewStack,
                                       (PCHAR)NewStack - KERNEL_LARGE_STACK_COMMIT);
        MmDeleteKernelStack(OldStack, FALSE);
    }

    /*
     * The thread's process is told first: the windowing kernel keeps state
     * per process that the per-thread state hangs off.
     */
    if (Process->Win32Process == NULL)
    {
        RtlZeroMemory(&ProcessParameters, sizeof(ProcessParameters));
        ProcessParameters.Process = Process;
        ProcessParameters.Flags = W32_PROCESS_STARTING;
        if (Process->BreakOnTermination) ProcessParameters.Flags |= W32_PROCESS_CRITICAL;
        Status = PsInvokeWin32Callout(W32CalloutProcess, &ProcessParameters);
        if (!NT_SUCCESS(Status)) return Status;
    }

    RtlZeroMemory(&ThreadParameters, sizeof(ThreadParameters));
    ThreadParameters.Thread = Thread;
    ThreadParameters.Event = W32_THREAD_STARTING;
    Status = PsInvokeWin32Callout(W32CalloutThread, &ThreadParameters);
    if (!NT_SUCCESS(Status)) return Status;

    KiArchSetGuiServiceTable(Thread);
    InterlockedBitTestAndSet((PLONG)&Thread->Tcb.ThreadFlags, KTHREAD_GUI_THREAD_BIT);
    return STATUS_SUCCESS;
}
