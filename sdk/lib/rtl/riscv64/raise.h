/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright 2026 Ahmed ARIF
 */

/* Architecture policy for the shared C exception-raising helpers. */
#pragma once

#define RTLP_RAISE_EXCEPTION_NEEDS_CALLER_CONTEXT
/* RtlpExecuteHandlerFor* take the DISPATCHER_CONTEXT and the routine. */
#define RTLP_EXECUTE_HANDLER_TAKES_ROUTINE
#define RTLP_RAISE_USES_RESTORE_CONTEXT
#define RTLP_RAISE_CONTEXT_FLAGS (CONTEXT_FULL | CONTEXT_UNWOUND_TO_CALL)
#define RTLP_RAISE_STATUS_NEEDS_CALLER_CONTEXT

/* The environment provides these. The reader runs inside the dispatcher and must not rely on SEH. */
NTSTATUS
NTAPI
RtlpRiscv64ReadMemory(
    _Out_writes_bytes_all_(Length) PVOID Destination,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ SIZE_T Length);

DECLSPEC_NORETURN
VOID
NTAPI
RtlpRiscv64RaiseFatal(
    _In_ NTSTATUS Status);

NTSTATUS
NTAPI
RtlpRiscv64UnwindUserException(
    _In_ ULONG_PTR ControlPc,
    _In_ ULONG_PTR StackLow,
    _In_ ULONG_PTR StackHigh,
    _Inout_ PCONTEXT Context);

VOID
NTAPI
RtlpRiscv64PrepareContextRestore(
    _In_ PCONTEXT Context);
