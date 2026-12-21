/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Restore LoongArch64 user contexts through the native continuation service
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <ntdll.h>
#include <setjmp.h>

VOID
NTAPI
RtlRestoreContext(
    _In_ PCONTEXT ContextRecord,
    _In_opt_ PEXCEPTION_RECORD ExceptionRecord)
{
    CONTEXT Context = *ContextRecord;

    if (ExceptionRecord && ExceptionRecord->ExceptionCode == STATUS_LONGJUMP)
    {
        const _JUMP_BUFFER *Jump;
        if (!ExceptionRecord->NumberParameters || !ExceptionRecord->ExceptionInformation[0])
            RtlRaiseStatus(STATUS_INVALID_PARAMETER);
        Jump = (const _JUMP_BUFFER *)ExceptionRecord->ExceptionInformation[0];
        Context.Pc = Context.Ra = Jump->Ra;
        Context.Sp = Jump->Sp;
        Context.Fp = Jump->Fp;
        RtlCopyMemory(&Context.S0, Jump->S, sizeof(Jump->S));
        Context.Fcsr = (ULONG)Jump->Fcsr;
        RtlCopyMemory(&Context.F[24], Jump->Fs, sizeof(Jump->Fs));
        Context.ContextFlags |= CONTEXT_FULL;
    }
    else if (ExceptionRecord && ExceptionRecord->ExceptionCode == STATUS_UNWIND_CONSOLIDATE)
    {
        RtlRaiseStatus(STATUS_NOT_SUPPORTED);
    }
    RtlRaiseStatus(NtContinue(&Context, FALSE));
}
