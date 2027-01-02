/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dispatching exceptions and unwinding along the x86 handler list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define HANDLER_LIST_END ((PEXCEPTION_REGISTRATION_RECORD)-1)
#define UNWIND_PHASE_FLAGS (EXCEPTION_TARGET_UNWIND | EXCEPTION_COLLIDED_UNWIND)

/* What RtlpExecuteHandlerForException and RtlpExecuteHandlerForUnwind in context_asm.S register */
typedef struct _HANDLER_CALL_REGISTRATION
{
    EXCEPTION_REGISTRATION_RECORD Registration;
    PEXCEPTION_REGISTRATION_RECORD CalledFrame;
} HANDLER_CALL_REGISTRATION, *PHANDLER_CALL_REGISTRATION;

C_ASSERT(FIELD_OFFSET(HANDLER_CALL_REGISTRATION, CalledFrame) == 8);

typedef struct _STACK_BOUNDS
{
    ULONG_PTR Low;
    ULONG_PTR High;
} STACK_BOUNDS, *PSTACK_BOUNDS;

FORCEINLINE
PEXCEPTION_REGISTRATION_RECORD
RtlpReadHandlerList(VOID)
{
    return (PEXCEPTION_REGISTRATION_RECORD)__readfsdword(FIELD_OFFSET(NT_TIB, ExceptionList));
}

FORCEINLINE
VOID
RtlpWriteHandlerList(
    _In_ PEXCEPTION_REGISTRATION_RECORD Head)
{
    __writefsdword(FIELD_OFFSET(NT_TIB, ExceptionList), (ULONG)Head);
}

/* HANDLERS OF THE HANDLER CALLS **********************************************/

EXCEPTION_DISPOSITION
NTAPI
RtlpExceptionHandler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PVOID DispatcherContext)
{
    UNREFERENCED_PARAMETER(ContextRecord);

    if (ExceptionRecord->ExceptionFlags & EXCEPTION_UNWIND)
        return ExceptionContinueSearch;

    /* An exception inside a handler: name the frame whose handler was running */
    ((PDISPATCHER_CONTEXT)DispatcherContext)->RegistrationPointer =
        ((PHANDLER_CALL_REGISTRATION)EstablisherFrame)->CalledFrame;
    return ExceptionNestedException;
}

EXCEPTION_DISPOSITION
NTAPI
RtlpUnwindHandler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PVOID DispatcherContext)
{
    UNREFERENCED_PARAMETER(ContextRecord);

    if (!(ExceptionRecord->ExceptionFlags & EXCEPTION_UNWIND))
        return ExceptionContinueSearch;

    /* Continue where the older unwind stopped */
    ((PDISPATCHER_CONTEXT)DispatcherContext)->RegistrationPointer =
        ((PHANDLER_CALL_REGISTRATION)EstablisherFrame)->CalledFrame;
    return ExceptionCollidedUnwind;
}

static
BOOLEAN
RtlpIsHandlerFrameValid(
    _Inout_ PSTACK_BOUNDS Stack,
    _In_ PEXCEPTION_REGISTRATION_RECORD Frame)
{
    const ULONG_PTR Start = (ULONG_PTR)Frame, End = Start + sizeof(*Frame);

    if (Start & (sizeof(ULONG) - 1))
        return FALSE;
    if (Start < Stack->Low || End < Start || End > Stack->High)
    {
        if (!RtlpHandleDpcStackException(Frame, End, &Stack->Low, &Stack->High))
            return FALSE;
    }

    /* A handler on the stack is an attack or damage */
    return (ULONG_PTR)Frame->Handler < Stack->Low || (ULONG_PTR)Frame->Handler >= Stack->High;
}

/* DISPATCHING ****************************************************************/

BOOLEAN
NTAPI
RtlDispatchException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord)
{
    PEXCEPTION_REGISTRATION_RECORD Frame, NestedFrame = NULL;
    DISPATCHER_CONTEXT Dispatcher;
    EXCEPTION_DISPOSITION Disposition;
    STACK_BOUNDS Stack;
    BOOLEAN Handled = FALSE;

    if (RtlCallVectoredExceptionHandlers(ExceptionRecord, ContextRecord))
    {
        RtlCallVectoredContinueHandlers(ExceptionRecord, ContextRecord);
        return TRUE;
    }

    RtlpGetStackLimits(&Stack.Low, &Stack.High);
    for (Frame = RtlpReadHandlerList(); Frame != HANDLER_LIST_END; Frame = Frame->Next)
    {
        if (!RtlpIsHandlerFrameValid(&Stack, Frame))
        {
            ExceptionRecord->ExceptionFlags |= EXCEPTION_STACK_INVALID;
            break;
        }

        Dispatcher.RegistrationPointer = NULL;
        Disposition = RtlpExecuteHandlerForException(ExceptionRecord,
                                                     Frame,
                                                     ContextRecord,
                                                     &Dispatcher,
                                                     Frame->Handler);

        /* Reaching the frame whose handler raised the nested exception ends the nesting */
        if (Frame == NestedFrame)
        {
            ExceptionRecord->ExceptionFlags &= ~EXCEPTION_NESTED_CALL;
            NestedFrame = NULL;
        }

        if (Disposition == ExceptionContinueExecution)
        {
            if (ExceptionRecord->ExceptionFlags & EXCEPTION_NONCONTINUABLE)
                RtlRaiseStatus(STATUS_NONCONTINUABLE_EXCEPTION);
            Handled = TRUE;
            break;
        }

        if (Disposition == ExceptionNestedException)
        {
            ExceptionRecord->ExceptionFlags |= EXCEPTION_NESTED_CALL;
            NestedFrame = max(NestedFrame, Dispatcher.RegistrationPointer);
        }
        else if (Disposition != ExceptionContinueSearch)
        {
            RtlRaiseStatus(STATUS_INVALID_DISPOSITION);
        }
    }

    RtlCallVectoredContinueHandlers(ExceptionRecord, ContextRecord);
    return Handled;
}

/* RtlRaiseException in context_asm.S captures the registers of its caller for this */
DECLSPEC_NORETURN
VOID
NTAPI
RtlpRaiseCapturedException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _Inout_ PCONTEXT ContextRecord)
{
    NTSTATUS Status;

    ExceptionRecord->ExceptionAddress = (PVOID)ContextRecord->Eip;
    if (RtlpCheckForActiveDebugger())
    {
        Status = ZwRaiseException(ExceptionRecord, ContextRecord, TRUE);
    }
    else
    {
        /* Handlers see a breakpoint at the instruction, not behind it */
        if (ExceptionRecord->ExceptionCode == STATUS_BREAKPOINT)
            ContextRecord->Eip--;

        if (RtlDispatchException(ExceptionRecord, ContextRecord))
            Status = ZwContinue(ContextRecord, FALSE);
        else
            Status = ZwRaiseException(ExceptionRecord, ContextRecord, FALSE);
    }

    RtlRaiseStatus(Status);
    for (;;)
        YieldProcessor();
}

/* UNWINDING ******************************************************************/

/* RtlUnwind in context_asm.S captures the registers of its caller for this */
VOID
NTAPI
RtlpUnwindToCaller(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue,
    _Inout_ PCONTEXT ContextRecord)
{
    PEXCEPTION_REGISTRATION_RECORD Frame, Next;
    EXCEPTION_RECORD UnwindRecord;
    DISPATCHER_CONTEXT Dispatcher;
    EXCEPTION_DISPOSITION Disposition;
    STACK_BOUNDS Stack;

    if (ExceptionRecord == NULL)
    {
        RtlZeroMemory(&UnwindRecord, sizeof(UnwindRecord));
        UnwindRecord.ExceptionCode = STATUS_UNWIND;
        UnwindRecord.ExceptionAddress = (PVOID)ContextRecord->Eip;
        ExceptionRecord = &UnwindRecord;
    }

    ExceptionRecord->ExceptionFlags |= EXCEPTION_UNWINDING;
    if (TargetFrame == NULL)
        ExceptionRecord->ExceptionFlags |= EXCEPTION_EXIT_UNWIND;

    /* The caller gets none of the values that its registers had */
    ContextRecord->Eax = (ULONG)ReturnValue;
    ContextRecord->Ebx = 0;
    ContextRecord->Ecx = 0;
    ContextRecord->Edx = 0;
    ContextRecord->Esi = 0;
    ContextRecord->Edi = 0;

    RtlpGetStackLimits(&Stack.Low, &Stack.High);
    for (Frame = RtlpReadHandlerList(); Frame != TargetFrame && Frame != HANDLER_LIST_END; Frame = Next)
    {
        if (TargetFrame != NULL && (ULONG_PTR)TargetFrame < (ULONG_PTR)Frame)
            RtlRaiseStatus(STATUS_INVALID_UNWIND_TARGET);
        if (!RtlpIsHandlerFrameValid(&Stack, Frame))
            RtlRaiseStatus(STATUS_BAD_STACK);

        Dispatcher.RegistrationPointer = NULL;
        Disposition = RtlpExecuteHandlerForUnwind(ExceptionRecord,
                                                  Frame,
                                                  ContextRecord,
                                                  &Dispatcher,
                                                  Frame->Handler);
        ExceptionRecord->ExceptionFlags &= ~UNWIND_PHASE_FLAGS;
        if (Disposition == ExceptionCollidedUnwind)
            Frame = Dispatcher.RegistrationPointer;
        else if (Disposition != ExceptionContinueSearch)
            RtlRaiseStatus(STATUS_INVALID_DISPOSITION);

        Next = Frame->Next;
        RtlpWriteHandlerList(Next);
    }

    /* A target that is not in the list leaves the second chance to the debugger */
    if (TargetFrame != NULL && Frame != TargetFrame && TargetFrame != HANDLER_LIST_END)
        RtlRaiseStatus(ZwRaiseException(ExceptionRecord, ContextRecord, FALSE));

    RtlRaiseStatus(ZwContinue(ContextRecord, FALSE));
}
