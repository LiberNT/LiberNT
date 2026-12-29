/*
 * PROJECT:     LiberNT vcruntime library
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Implementation of longjmp for LoongArch64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <setjmp.h>
#include <windef.h>

C_ASSERT(sizeof(_JUMP_BUFFER) == _JBLEN * sizeof(_JBTYPE));

__declspec(noreturn)
void __longjmp_noframe(const _JUMP_BUFFER *Buffer, int Value);

__declspec(noreturn)
void __cdecl
longjmp(_In_reads_(_JBLEN) jmp_buf Buffer, _In_ int Value)
{
    /* TODO: unwind the intervening frames with RtlUnwind once LoongArch64 has cross-frame unwinding */
    __longjmp_noframe((const _JUMP_BUFFER *)Buffer, Value ? Value : 1);
}
