/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS NT Library
 * FILE:            dll/ntdll/dispatch/dispatch.c
 * PURPOSE:         User-Mode NT Dispatchers
 * PROGRAMERS:      Alex Ionescu (alex@relsoft.net)
 *                  David Welch <welch@cwcom.net>
 */

/* INCLUDES *****************************************************************/

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

typedef NTSTATUS (NTAPI *USER_CALL)(PVOID Argument, ULONG ArgumentLength);
typedef VOID (NTAPI *WOW64_PREPARE_FOR_EXCEPTION)(PEXCEPTION_RECORD, PCONTEXT);

extern PRTLP_UNHANDLED_EXCEPTION_FILTER RtlpUnhandledExceptionFilter;

/* AMD64 dispatches exceptions in assembly and defines this there. */
#if defined(_M_ARM64) || defined(_M_RISCV64) || defined(_M_ALPHA64)
PVOID LdrpWow64PrepareForException = NULL;
#endif

/* FUNCTIONS ****************************************************************/

/*
 * @implemented
 */
VOID
NTAPI
KiUserExceptionDispatcherWorker(PEXCEPTION_RECORD ExceptionRecord,
                                PCONTEXT Context)
{
    EXCEPTION_RECORD NestedExceptionRecord;
    NTSTATUS Status;

    /* Dispatch the exception and check the result */
#if defined(_M_ARM64) || defined(_M_RISCV64) || defined(_M_ALPHA64)
    if (LdrpWow64PrepareForException != NULL)
    {
        ((WOW64_PREPARE_FOR_EXCEPTION)LdrpWow64PrepareForException)(ExceptionRecord, Context);
    }
#endif

#if defined(_M_ARM64)
    if (ChpeIsChpeProcess() && ChpeDispatchException(ExceptionRecord, Context))
    {
        Status = NtContinue(Context, FALSE);
    }
    else
#endif
    if (RtlDispatchException(ExceptionRecord, Context))
    {
        /* Continue executing */
        Status = NtContinue(Context, FALSE);
    }
    else
    {
        /* Raise an exception */
        Status = NtRaiseException(ExceptionRecord, Context, FALSE);
    }

    /* Setup the Exception record */
    NestedExceptionRecord.ExceptionCode = Status;
    NestedExceptionRecord.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    NestedExceptionRecord.ExceptionRecord = ExceptionRecord;
    NestedExceptionRecord.NumberParameters = Status;

    /* Raise the exception */
    RtlRaiseException(&NestedExceptionRecord);
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
KiRaiseUserExceptionDispatcher(VOID)
{
    EXCEPTION_RECORD ExceptionRecord;
    NTSTATUS ExceptionCode = ((PTEB)NtCurrentTeb())->ExceptionCode;

    /* Setup the exception record */
    ExceptionRecord.ExceptionCode = ExceptionCode;
    ExceptionRecord.ExceptionFlags = 0;
    ExceptionRecord.ExceptionRecord = NULL;
    ExceptionRecord.NumberParameters = 0;

    /* Raise the exception */
    RtlRaiseException(&ExceptionRecord);
    return ExceptionCode;
}

static
LONG
KiUserCallbackExceptionFilter(
    _In_ PEXCEPTION_POINTERS ExceptionPointers)
{
    PRTLP_UNHANDLED_EXCEPTION_FILTER Filter = RtlDecodePointer(RtlpUnhandledExceptionFilter);

    ASSERT(ExceptionPointers != NULL);
    ASSERT(ExceptionPointers->ExceptionRecord != NULL);

    if (Filter != NULL && Filter(ExceptionPointers) == EXCEPTION_CONTINUE_EXECUTION)
        return EXCEPTION_CONTINUE_EXECUTION;

    DPRINT1("Exception %lx at %p left a user-mode callback, terminating the process\n",
            ExceptionPointers->ExceptionRecord->ExceptionCode, ExceptionPointers->ExceptionRecord->ExceptionAddress);
    NtTerminateProcess(NtCurrentProcess(), STATUS_FATAL_USER_CALLBACK_EXCEPTION);
    ASSERT(FALSE);
    return EXCEPTION_EXECUTE_HANDLER;
}

/*
 * @implemented
 */
VOID
NTAPI
KiUserCallbackDispatcher(ULONG Index,
                         PVOID Argument,
                         ULONG ArgumentLength)
{
    USER_CALL *KernelCallbackTable = NtCurrentPeb()->KernelCallbackTable;
    NTSTATUS Status = STATUS_FATAL_USER_CALLBACK_EXCEPTION;

    _SEH2_TRY
    {
        Status = KernelCallbackTable[Index](Argument, ArgumentLength);
    }
    _SEH2_EXCEPT(KiUserCallbackExceptionFilter(_SEH2_GetExceptionInformation()))
    {
        ASSERT(FALSE);
    }
    _SEH2_END;

    ZwCallbackReturn(NULL, 0, Status);
}
