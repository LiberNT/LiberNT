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
#define RTLP_RAISE_STATUS_ADDRESS(Context) ((PVOID)(ULONG_PTR)(Context)->Pc)
#define RTLP_FRAME_WALK_COUNTS_SKIPPED_FRAMES

VOID
NTAPI
RtlpArm64RestoreCollidedFrame(
    _Inout_ PDISPATCHER_CONTEXT DispatcherContext,
    _Out_ PCONTEXT UnwindContext,
    _Out_writes_bytes_(NonVolatileRegistersLength) PVOID NonVolatileRegisters,
    _In_ ULONG NonVolatileRegistersLength,
    _Out_ PULONG64 EstablisherFrame);
