/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exceptions that leave a user-mode callback of the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define CALLBACK_EXCEPTION_EXIT_CODE 0xFF

extern PRTLP_UNHANDLED_EXCEPTION_FILTER RtlpUnhandledExceptionFilter;

EXCEPTION_DISPOSITION
NTAPI
KiUserCallbackDispatcherHandler(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID EstablisherFrame,
    _Inout_ PCONTEXT ContextRecord,
    _In_ PVOID DispatcherContext)
{
    EXCEPTION_POINTERS ExceptionPointers;
    PRTLP_UNHANDLED_EXCEPTION_FILTER Filter;
    LONG Disposition = EXCEPTION_EXECUTE_HANDLER;

    UNREFERENCED_PARAMETER(DispatcherContext);
    ASSERT(ExceptionRecord != NULL);
    ASSERT(ContextRecord != NULL);
    ASSERT(EstablisherFrame != NULL);

    if (IS_UNWINDING(ExceptionRecord->ExceptionFlags))
        return ExceptionContinueSearch;

    ExceptionPointers.ExceptionRecord = ExceptionRecord;
    ExceptionPointers.ContextRecord = ContextRecord;
    Filter = RtlDecodePointer(RtlpUnhandledExceptionFilter);
    if (Filter != NULL)
        Disposition = Filter(&ExceptionPointers);
    if (Disposition == EXCEPTION_CONTINUE_EXECUTION)
        return ExceptionContinueExecution;

    DPRINT1("Exception %lx at %p left a user-mode callback, terminating the process\n",
            ExceptionRecord->ExceptionCode, ExceptionRecord->ExceptionAddress);
    NtTerminateProcess(NtCurrentProcess(), CALLBACK_EXCEPTION_EXIT_CODE);
    ASSERT(FALSE);
    return ExceptionContinueSearch;
}
