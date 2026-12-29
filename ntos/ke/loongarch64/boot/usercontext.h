/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Validate scalar LoongArch64 continuations to user mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

C_ASSERT(sizeof(CONTEXT) == 0x520);
C_ASSERT(FIELD_OFFSET(CONTEXT, R0) == 8);
C_ASSERT(FIELD_OFFSET(CONTEXT, Tp) == 24);
C_ASSERT(FIELD_OFFSET(CONTEXT, Sp) == 32);
C_ASSERT(FIELD_OFFSET(CONTEXT, A0) == 40);
C_ASSERT(FIELD_OFFSET(CONTEXT, T0) == 104);
C_ASSERT(FIELD_OFFSET(CONTEXT, X0) == 176);
C_ASSERT(FIELD_OFFSET(CONTEXT, S8) == 256);
C_ASSERT(FIELD_OFFSET(CONTEXT, Pc) == 0x108);
C_ASSERT(FIELD_OFFSET(CONTEXT, F) == 0x110);
C_ASSERT(FIELD_OFFSET(CONTEXT, Fcc) == 0x510);
C_ASSERT(FIELD_OFFSET(CONTEXT, Fcsr) == 0x518);
C_ASSERT(CONTEXT_FULL == 0x800007);

static inline VOID
KiLaCopyScalarContext(PCONTEXT Context, const CONTEXT *Frame)
{
    ASSERT(Context != NULL);
    ASSERT(Frame != NULL);
    ASSERT(Context != Frame);
    ASSERT(Frame->ContextFlags == CONTEXT_FULL);
    /* The vector saves scalar registers only. Leave padding and all unused
     * vector slots zero regardless of the previous kernel stack contents. */
    RtlZeroMemory(Context, sizeof(*Context));
    Context->ContextFlags = Frame->ContextFlags;
    RtlCopyMemory(&Context->R0, &Frame->R0, FIELD_OFFSET(CONTEXT, F[32]) - FIELD_OFFSET(CONTEXT, R0));
    Context->Fcc = Frame->Fcc;
    Context->Fcsr = Frame->Fcsr;
}

static inline NTSTATUS
KiLaValidateUserContext(const CONTEXT *Context, ULONG_PTR Lowest, ULONG_PTR Highest)
{
    ASSERT(Context != NULL);
    ASSERT(Lowest < Highest);
    ASSERT(Highest < MAXULONG_PTR);
    if ((Context->ContextFlags & ~CONTEXT_UNWOUND_TO_CALL) != CONTEXT_FULL)
        return STATUS_NOT_SUPPORTED;
    if ((Context->Pc & 3) || (Context->Sp & 15))
        return STATUS_DATATYPE_MISALIGNMENT;
    if (Context->Pc < Lowest || Context->Pc > Highest || Context->Sp < Lowest || Context->Sp > Highest + 1)
        return STATUS_ACCESS_VIOLATION;
    return STATUS_SUCCESS;
}
