/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Set YMM upper halves immediately before a fault or system call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

.code64

PUBLIC EnterWithYmm
PUBLIC YmmFault
PUBLIC YmmResume
FUNC EnterWithYmm
    .ENDPROLOG
    vzeroupper
    test r8, r8
    jz YmmReady
    vinsertf128 ymm0, ymm0, [r8 + 0], 1
    vinsertf128 ymm1, ymm1, [r8 + 16], 1
    vinsertf128 ymm2, ymm2, [r8 + 32], 1
    vinsertf128 ymm3, ymm3, [r8 + 48], 1
    vinsertf128 ymm4, ymm4, [r8 + 64], 1
    vinsertf128 ymm5, ymm5, [r8 + 80], 1
    vinsertf128 ymm6, ymm6, [r8 + 96], 1
    vinsertf128 ymm7, ymm7, [r8 + 112], 1
    vinsertf128 ymm8, ymm8, [r8 + 128], 1
    vinsertf128 ymm9, ymm9, [r8 + 144], 1
    vinsertf128 ymm10, ymm10, [r8 + 160], 1
    vinsertf128 ymm11, ymm11, [r8 + 176], 1
    vinsertf128 ymm12, ymm12, [r8 + 192], 1
    vinsertf128 ymm13, ymm13, [r8 + 208], 1
    vinsertf128 ymm14, ymm14, [r8 + 224], 1
    vinsertf128 ymm15, ymm15, [r8 + 240], 1
YmmReady:
    test r9, r9
    jz YmmFault
    jmp r9
YmmFault:
    ud2
YmmResume:
    vzeroupper
    ret
ENDFUNC

/*
 * BOOLEAN IsYmmUseTracked(VOID)
 *
 * QEMU reports the upper halves as used even right after they were cleared
 */
PUBLIC IsYmmUseTracked
FUNC IsYmmUseTracked
    push rbx
    .PUSHREG rbx
    .ENDPROLOG
    mov eax, 13
    mov ecx, 1
    cpuid
    test eax, 4
    mov eax, 1
    jz UseKnown
    vzeroupper
    mov ecx, 1
    xgetbv
    shr eax, 2
    not eax
    and eax, 1
UseKnown:
    pop rbx
    ret
ENDFUNC

PUBLIC YmmApc
EXTERN CheckApcContext:PROC
FUNC YmmApc
    .ENDPROLOG
    mov rcx, r9
    jmp CheckApcContext
ENDFUNC

END
