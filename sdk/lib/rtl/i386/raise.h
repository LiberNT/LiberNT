/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exception dispatch with registration frames on i386
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define RTLP_EXECUTE_HANDLER_DECLARED

typedef struct _DISPATCHER_CONTEXT
{
    PEXCEPTION_REGISTRATION_RECORD RegistrationPointer;
} DISPATCHER_CONTEXT, *PDISPATCHER_CONTEXT;

/* except_asm.s */
PEXCEPTION_REGISTRATION_RECORD
NTAPI
RtlpGetExceptionList(VOID);

VOID
NTAPI
RtlpSetExceptionList(
    _In_ PEXCEPTION_REGISTRATION_RECORD RegistrationFrame);

VOID
NTAPI
RtlpCaptureContext(
    _Out_ PCONTEXT Context);

EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForException(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID RegistrationFrame,
    _Inout_ PCONTEXT Context,
    _Inout_ PVOID DispatcherContext,
    _In_ PEXCEPTION_ROUTINE ExceptionHandler);

EXCEPTION_DISPOSITION
NTAPI
RtlpExecuteHandlerForUnwind(
    _Inout_ PEXCEPTION_RECORD ExceptionRecord,
    _In_ PVOID RegistrationFrame,
    _Inout_ PCONTEXT Context,
    _Inout_ PVOID DispatcherContext,
    _In_ PEXCEPTION_ROUTINE ExceptionHandler);
