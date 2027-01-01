/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dispatching exceptions and unwinding through x64 frames
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define CONTEXT_XSTATE_FLAG (CONTEXT_XSTATE & ~CONTEXT_AMD64)
#define UNWIND_PHASE_FLAGS (EXCEPTION_TARGET_UNWIND | EXCEPTION_COLLIDED_UNWIND)

typedef struct _X64_JUMP_BUFFER
{
    ULONG64 Frame;
    ULONG64 Rbx;
    ULONG64 Rsp;
    ULONG64 Rbp;
    ULONG64 Rsi;
    ULONG64 Rdi;
    ULONG64 R12;
    ULONG64 R13;
    ULONG64 R14;
    ULONG64 R15;
    ULONG64 Rip;
    ULONG MxCsr;
    USHORT FpCsr;
    USHORT Spare;
    M128A Xmm6To15[10];
} X64_JUMP_BUFFER, *PX64_JUMP_BUFFER;

C_ASSERT(FIELD_OFFSET(X64_JUMP_BUFFER, MxCsr) == 0x58);
C_ASSERT(FIELD_OFFSET(X64_JUMP_BUFFER, Xmm6To15) == 0x60);
C_ASSERT(sizeof(X64_JUMP_BUFFER) == 0x100);
C_ASSERT(FIELD_OFFSET(CONTEXT, Rip) == FIELD_OFFSET(CONTEXT, Rax) + 16 * sizeof(ULONG64));

typedef PVOID (*PCONSOLIDATE_CALLBACK)(PEXCEPTION_RECORD);

/* The frame of RtlpExecuteHandlerForException and RtlpExecuteHandlerForUnwind in context_asm.S */
typedef struct _HANDLER_CALL_FRAME
{
    ULONG64 HomeSpace[4];
    PDISPATCHER_CONTEXT DispatcherContext;
} HANDLER_CALL_FRAME, *PHANDLER_CALL_FRAME;

C_ASSERT(FIELD_OFFSET(HANDLER_CALL_FRAME, DispatcherContext) == 0x20);

typedef struct _STACK_BOUNDS
{
    ULONG_PTR Low;
    ULONG_PTR High;
} STACK_BOUNDS, *PSTACK_BOUNDS;

VOID
NTAPI
RtlpRestoreContextInternal(
    _In_ PCONTEXT ContextRecord);

PVOID
RtlpCallConsolidateCallback(
    _Inout_ PCONTEXT ContextRecord,
    _In_ PCONSOLIDATE_CALLBACK Callback,
    _In_ PEXCEPTION_RECORD ExceptionRecord);

/* HANDLERS OF THE HANDLER CALLS **********************************************/

EXCEPTION_DISPOSITION
NTAPI
RtlpExceptionHandler(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _Inout_ PVOID DispatcherContext)
{
    PHANDLER_CALL_FRAME Frame = EstablisherFrame;

    UNREFERENCED_PARAMETER(ContextRecord);

    if (ExceptionRecord->ExceptionFlags & EXCEPTION_UNWIND)
        return ExceptionContinueSearch;

    /* An exception inside a handler: name the frame whose handler was running */
    ((PDISPATCHER_CONTEXT)DispatcherContext)->EstablisherFrame = Frame->DispatcherContext->EstablisherFrame;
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
    PHANDLER_CALL_FRAME Frame = EstablisherFrame;
    PDISPATCHER_CONTEXT Collided = DispatcherContext;
    ULONG64 TargetIp = Collided->TargetIp;

    UNREFERENCED_PARAMETER(ExceptionRecord);
    UNREFERENCED_PARAMETER(ContextRecord);

    /* Continue where the older unwind stopped instead of running its handlers again */
    *Collided = *Frame->DispatcherContext;
    Collided->TargetIp = TargetIp;
    return ExceptionCollidedUnwind;
}

/* WALKING FRAMES *************************************************************/

static
BOOLEAN
RtlpIsFrameOnStack(
    _Inout_ PSTACK_BOUNDS Stack,
    _In_ ULONG64 Frame)
{
    if (Frame & (sizeof(ULONG64) - 1))
        return FALSE;
    if (Frame >= Stack->Low && Frame <= Stack->High - sizeof(ULONG64))
        return TRUE;

    return RtlpHandleDpcStackException((PEXCEPTION_REGISTRATION_RECORD)Frame,
                                       Frame + sizeof(ULONG64),
                                       &Stack->Low,
                                       &Stack->High);
}

/* An unwound frame differs only in the integer and the nonvolatile vector registers */
FORCEINLINE
VOID
RtlpCopyFrameRegisters(
    _Out_ PCONTEXT Destination,
    _In_ PCONTEXT Source)
{
    RtlCopyMemory(&Destination->Rax, &Source->Rax, FIELD_OFFSET(CONTEXT, FltSave) - FIELD_OFFSET(CONTEXT, Rax));
    RtlCopyMemory(&Destination->Xmm6, &Source->Xmm6, 10 * sizeof(M128A));
}

/*
 * Unwinds Context by one frame and describes that frame in Dispatcher. Returns
 * FALSE when the frame is not on the stack.
 */
static
BOOLEAN
RtlpUnwindFrame(
    _In_ ULONG HandlerType,
    _Inout_ PDISPATCHER_CONTEXT Dispatcher,
    _Inout_ PCONTEXT Context,
    _Inout_ PSTACK_BOUNDS Stack)
{
    Dispatcher->ControlPc = Context->Rip;
    Dispatcher->LanguageHandler = NULL;
    Dispatcher->HandlerData = NULL;
    Dispatcher->ScopeIndex = 0;
    Dispatcher->FunctionEntry = RtlLookupFunctionEntry(Context->Rip,
                                                       &Dispatcher->ImageBase,
                                                       Dispatcher->HistoryTable);
    if (Dispatcher->FunctionEntry != NULL)
    {
        Dispatcher->LanguageHandler = RtlVirtualUnwind(HandlerType,
                                                       Dispatcher->ImageBase,
                                                       Context->Rip,
                                                       Dispatcher->FunctionEntry,
                                                       Context,
                                                       &Dispatcher->HandlerData,
                                                       &Dispatcher->EstablisherFrame,
                                                       NULL);
        return RtlpIsFrameOnStack(Stack, Dispatcher->EstablisherFrame);
    }

    /* A leaf function has only its return address on the stack */
    Dispatcher->EstablisherFrame = Context->Rsp;
    if (!RtlpIsFrameOnStack(Stack, Context->Rsp))
        return FALSE;
    Context->Rip = *(PULONG64)Context->Rsp;
    Context->Rsp += sizeof(ULONG64);
    return TRUE;
}

VOID
NTAPI
RtlpStepContextToCaller(
    _Inout_ PCONTEXT Context)
{
    PRUNTIME_FUNCTION Entry;
    ULONG64 ImageBase, EstablisherFrame;
    PVOID HandlerData;

    Entry = RtlLookupFunctionEntry(Context->Rip, &ImageBase, NULL);
    ASSERT(Entry != NULL);
    if (Entry == NULL)
        return;

    RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                     ImageBase,
                     Context->Rip,
                     Entry,
                     Context,
                     &HandlerData,
                     &EstablisherFrame,
                     NULL);
}

/* Takes over the frame of a collided unwind: Context gets its registers, Unwound those of its caller */
static
VOID
RtlpResumeCollidedFrame(
    _Inout_ PDISPATCHER_CONTEXT Dispatcher,
    _Out_ PCONTEXT Unwound)
{
    ULONG64 EstablisherFrame;
    PVOID HandlerData;

    ASSERT(Dispatcher->FunctionEntry != NULL);
    if (Unwound != Dispatcher->ContextRecord)
        *Unwound = *Dispatcher->ContextRecord;
    Unwound->ContextFlags &= ~CONTEXT_XSTATE_FLAG;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER,
                     Dispatcher->ImageBase,
                     Dispatcher->ControlPc,
                     Dispatcher->FunctionEntry,
                     Unwound,
                     &HandlerData,
                     &EstablisherFrame,
                     NULL);
}

/* DISPATCHING ****************************************************************/

BOOLEAN
NTAPI
RtlDispatchException(
    _In_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PCONTEXT ContextRecord)
{
    CONTEXT Unwound;
    DISPATCHER_CONTEXT Dispatcher;
    UNWIND_HISTORY_TABLE History;
    STACK_BOUNDS Stack;
    EXCEPTION_DISPOSITION Disposition;
    ULONG64 NestedFrame = 0;
    BOOLEAN Handled = FALSE;

    if (RtlCallVectoredExceptionHandlers(ExceptionRecord, ContextRecord))
    {
        RtlCallVectoredContinueHandlers(ExceptionRecord, ContextRecord);
        return TRUE;
    }

    Unwound = *ContextRecord;
    Unwound.ContextFlags &= ~CONTEXT_XSTATE_FLAG;
    RtlpGetStackLimits(&Stack.Low, &Stack.High);
    History.Count = 0;
    History.LowAddress = 0;
    History.HighAddress = 0;
    RtlZeroMemory(&Dispatcher, sizeof(Dispatcher));

    do
    {
        Dispatcher.TargetIp = 0;
        Dispatcher.ContextRecord = &Unwound;
        Dispatcher.HistoryTable = &History;
        if (!RtlpUnwindFrame(UNW_FLAG_EHANDLER, &Dispatcher, &Unwound, &Stack))
        {
            ExceptionRecord->ExceptionFlags |= EXCEPTION_STACK_INVALID;
            break;
        }

        while (Dispatcher.LanguageHandler != NULL)
        {
            const ULONG64 Frame = Dispatcher.EstablisherFrame;

            Disposition = RtlpExecuteHandlerForException(ExceptionRecord,
                                                         (PVOID)Frame,
                                                         ContextRecord,
                                                         &Dispatcher,
                                                         Dispatcher.LanguageHandler);

            /* Reaching the frame whose handler raised the nested exception ends the nesting */
            if (Frame == NestedFrame)
            {
                ExceptionRecord->ExceptionFlags &= ~EXCEPTION_NESTED_CALL;
                NestedFrame = 0;
            }

            if (Disposition == ExceptionContinueSearch)
                break;

            if (Disposition == ExceptionNestedException)
            {
                ExceptionRecord->ExceptionFlags |= EXCEPTION_NESTED_CALL;
                NestedFrame = max(NestedFrame, Dispatcher.EstablisherFrame);
                break;
            }

            if (Disposition == ExceptionContinueExecution)
            {
                if (ExceptionRecord->ExceptionFlags & EXCEPTION_NONCONTINUABLE)
                    RtlRaiseStatus(STATUS_NONCONTINUABLE_EXCEPTION);
                Handled = TRUE;
                break;
            }

            if (Disposition != ExceptionCollidedUnwind)
                RtlRaiseStatus(STATUS_INVALID_DISPOSITION);

            RtlpResumeCollidedFrame(&Dispatcher, &Unwound);
            Dispatcher.ContextRecord = &Unwound;
            Dispatcher.HistoryTable = &History;
        }
    } while (!Handled && Unwound.Rip != 0);

    RtlCallVectoredContinueHandlers(ExceptionRecord, ContextRecord);
    return Handled;
}

/* UNWINDING ******************************************************************/

VOID
NTAPI
RtlUnwindEx(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue,
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PUNWIND_HISTORY_TABLE HistoryTable)
{
    const ULONG64 Target = (ULONG64)TargetFrame;
    EXCEPTION_RECORD UnwindRecord;
    DISPATCHER_CONTEXT Dispatcher;
    STACK_BOUNDS Stack;
    EXCEPTION_DISPOSITION Disposition;
    CONTEXT Unwound;

    /* ContextRecord always describes the frame that is being unwound, Unwound its caller */
    RtlCaptureContext(ContextRecord);
    RtlpStepContextToCaller(ContextRecord);
    Unwound = *ContextRecord;
    RtlpGetStackLimits(&Stack.Low, &Stack.High);

    if (ExceptionRecord == NULL)
    {
        RtlZeroMemory(&UnwindRecord, sizeof(UnwindRecord));
        UnwindRecord.ExceptionCode = STATUS_UNWIND;
        UnwindRecord.ExceptionAddress = (PVOID)ContextRecord->Rip;
        ExceptionRecord = &UnwindRecord;
    }

    ExceptionRecord->ExceptionFlags |= EXCEPTION_UNWINDING;
    if (TargetFrame == NULL)
        ExceptionRecord->ExceptionFlags |= EXCEPTION_EXIT_UNWIND;

    RtlZeroMemory(&Dispatcher, sizeof(Dispatcher));
    for (;;)
    {
        Dispatcher.TargetIp = (ULONG64)TargetIp;
        Dispatcher.ContextRecord = ContextRecord;
        Dispatcher.HistoryTable = HistoryTable;
        if (!RtlpUnwindFrame(UNW_FLAG_UHANDLER, &Dispatcher, &Unwound, &Stack))
            RtlRaiseStatus(STATUS_BAD_STACK);

        while (Dispatcher.LanguageHandler != NULL)
        {
            if (Target != 0 && Dispatcher.EstablisherFrame > Target)
                RtlRaiseStatus(STATUS_INVALID_UNWIND_TARGET);
            if (Dispatcher.EstablisherFrame == Target)
                ExceptionRecord->ExceptionFlags |= EXCEPTION_TARGET_UNWIND;

            ContextRecord->Rax = (ULONG64)ReturnValue;
            Disposition = RtlpExecuteHandlerForUnwind(ExceptionRecord,
                                                      (PVOID)Dispatcher.EstablisherFrame,
                                                      ContextRecord,
                                                      &Dispatcher,
                                                      Dispatcher.LanguageHandler);
            ExceptionRecord->ExceptionFlags &= ~UNWIND_PHASE_FLAGS;
            if (Disposition == ExceptionContinueSearch)
                break;
            if (Disposition != ExceptionCollidedUnwind)
                RtlRaiseStatus(STATUS_INVALID_DISPOSITION);

            ASSERT(Dispatcher.ContextRecord != ContextRecord);
            RtlpResumeCollidedFrame(&Dispatcher, &Unwound);
            *ContextRecord = *Dispatcher.ContextRecord;
            ContextRecord->ContextFlags &= ~CONTEXT_XSTATE_FLAG;
            Dispatcher.ContextRecord = ContextRecord;
            Dispatcher.HistoryTable = HistoryTable;
            ExceptionRecord->ExceptionFlags |= EXCEPTION_COLLIDED_UNWIND;
        }

        if (Target != 0 && Dispatcher.EstablisherFrame == Target)
            break;

        if (Unwound.Rip == 0)
        {
            if (Target != 0 || TargetIp == NULL)
                RtlRaiseStatus(ZwRaiseException(ExceptionRecord, ContextRecord, FALSE));
            break;
        }
        RtlpCopyFrameRegisters(ContextRecord, &Unwound);
    }

    ContextRecord->Rax = (ULONG64)ReturnValue;
    if (ExceptionRecord->ExceptionCode != STATUS_UNWIND_CONSOLIDATE)
        ContextRecord->Rip = (ULONG64)TargetIp;
    RtlRestoreContext(ContextRecord, ExceptionRecord);
}

VOID
NTAPI
RtlUnwind(
    _In_opt_ PVOID TargetFrame,
    _In_opt_ PVOID TargetIp,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID ReturnValue)
{
    CONTEXT Context;

    RtlUnwindEx(TargetFrame, TargetIp, ExceptionRecord, ReturnValue, &Context, NULL);
}

static
VOID
RtlpLoadJumpBuffer(
    _Inout_ PCONTEXT Context,
    _In_ PX64_JUMP_BUFFER Buffer)
{
    Context->Rbx = Buffer->Rbx;
    Context->Rsp = Buffer->Rsp;
    Context->Rbp = Buffer->Rbp;
    Context->Rsi = Buffer->Rsi;
    Context->Rdi = Buffer->Rdi;
    Context->R12 = Buffer->R12;
    Context->R13 = Buffer->R13;
    Context->R14 = Buffer->R14;
    Context->R15 = Buffer->R15;
    Context->Rip = Buffer->Rip;
    Context->MxCsr = Buffer->MxCsr;
    Context->FltSave.MxCsr = Buffer->MxCsr;
    Context->FltSave.ControlWord = Buffer->FpCsr;
    RtlCopyMemory(&Context->Xmm6, Buffer->Xmm6To15, sizeof(Buffer->Xmm6To15));
}

VOID
RtlRestoreContext(
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord)
{
    if (ExceptionRecord != NULL && ExceptionRecord->NumberParameters >= 1)
    {
        PVOID Argument = (PVOID)ExceptionRecord->ExceptionInformation[0];

        if (ExceptionRecord->ExceptionCode == STATUS_LONGJUMP)
        {
            RtlpLoadJumpBuffer(ContextRecord, Argument);
        }
        else if (ExceptionRecord->ExceptionCode == STATUS_UNWIND_CONSOLIDATE)
        {
            ContextRecord->Rip = (ULONG64)RtlpCallConsolidateCallback(ContextRecord,
                                                                      (PCONSOLIDATE_CALLBACK)Argument,
                                                                      ExceptionRecord);
        }
    }

    RtlpRestoreContextInternal(ContextRecord);
}
