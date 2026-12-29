/*
 * PROJECT:     LiberNT MSVCRT
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 exception runtime boundaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "include/fpieee.h"
#include "ntstatus.h"
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "msvcrt.h"
#include "excpt.h"

static DECLSPEC_NORETURN void
LaCxxExceptionsUnavailable(void)
{
    /* TODO: run C++ catch blocks and unwind funclets once the dispatcher reports unwound frames */
    __fastfail(FAST_FAIL_FATAL_APP_EXIT);
}

void *
call_catch_handler(EXCEPTION_RECORD *ExceptionRecord)
{
    UNREFERENCED_PARAMETER(ExceptionRecord);
    LaCxxExceptionsUnavailable();
}

void *
call_unwind_handler(void *Handler, ULONG_PTR Frame, DISPATCHER_CONTEXT *DispatcherContext)
{
    UNREFERENCED_PARAMETER(Handler);
    UNREFERENCED_PARAMETER(Frame);
    UNREFERENCED_PARAMETER(DispatcherContext);
    LaCxxExceptionsUnavailable();
}

ULONG_PTR
get_exception_pc(DISPATCHER_CONTEXT *DispatcherContext)
{
    return DispatcherContext->ControlPc;
}

int
handle_fpieee_flt(
    __msvcrt_ulong ExceptionCode,
    EXCEPTION_POINTERS *ExceptionPointers,
    int (__cdecl *Handler)(_FPIEEE_RECORD *))
{
    UNREFERENCED_PARAMETER(ExceptionCode);
    UNREFERENCED_PARAMETER(ExceptionPointers);
    UNREFERENCED_PARAMETER(Handler);
    return EXCEPTION_CONTINUE_SEARCH;
}

void
__cdecl
_local_unwind(void *TargetFrame, void *TargetIp)
{
    RtlUnwind(TargetFrame, TargetIp, NULL, NULL);
}
