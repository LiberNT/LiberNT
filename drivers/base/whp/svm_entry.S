/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Switch the AMD SVM guest general-purpose register bank
 */

#include <asm.inc>

.code64

/*
 * RCX = WHP_VP_STATE, RDX = guest VMCB PA, R8 = host VMLOAD area PA.
 * The caller must pin execution to this CPU, configure VM_HSAVE_PA and
 * EFER.SVME, enter with IF set, and switch extended CPU state separately.
 * On entry the host GIF must be set. VMRUN switches RAX and RSP itself.
 */
PUBLIC WhpSvmEnter
.PROC WhpSvmEnter
    push rbx
    .pushreg rbx
    push rbp
    .pushreg rbp
    push rsi
    .pushreg rsi
    push rdi
    .pushreg rdi
    push r12
    .pushreg r12
    push r13
    .pushreg r13
    push r14
    .pushreg r14
    push r15
    .pushreg r15
    .endprolog

    /* Save inputs in the caller's home area above the eight saved registers. */
    mov [rsp + 72], rcx
    mov [rsp + 80], r8
    .byte HEX(0f), HEX(01), HEX(dd) /* CLGI */
    mov rax, r8
    .byte HEX(0f), HEX(01), HEX(db) /* VMSAVE RAX: save FS, GS, TR, LDTR and syscall state */
    mov rax, rdx
    .byte HEX(0f), HEX(01), HEX(da) /* VMLOAD RAX: load corresponding guest state */
    mov rdx, [rcx + 32]
    mov rbx, [rcx + 48]
    mov rbp, [rcx + 80]
    mov rsi, [rcx + 96]
    mov rdi, [rcx + 112]
    mov r8, [rcx + 128]
    mov r9, [rcx + 144]
    mov r10, [rcx + 160]
    mov r11, [rcx + 176]
    mov r12, [rcx + 192]
    mov r13, [rcx + 208]
    mov r14, [rcx + 224]
    mov r15, [rcx + 240]
    mov rcx, [rcx + 16]

    .byte HEX(0f), HEX(01), HEX(d8) /* VMRUN RAX: host RAX and RSP restored on VMEXIT */
    .byte HEX(0f), HEX(01), HEX(db) /* VMSAVE RAX: save remaining guest state */
    mov rax, [rsp + 80]
    .byte HEX(0f), HEX(01), HEX(da) /* VMLOAD RAX: restore remaining host state */

    mov rax, [rsp + 72]
    mov [rax + 16], rcx
    mov [rax + 32], rdx
    mov [rax + 48], rbx
    mov [rax + 80], rbp
    mov [rax + 96], rsi
    mov [rax + 112], rdi
    mov [rax + 128], r8
    mov [rax + 144], r9
    mov [rax + 160], r10
    mov [rax + 176], r11
    mov [rax + 192], r12
    mov [rax + 208], r13
    mov [rax + 224], r14
    mov [rax + 240], r15

    cli /* The caller restores host flags after restoring CPU state. */
    .byte HEX(0f), HEX(01), HEX(dc) /* STGI */
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
.ENDP

PUBLIC WhpWriteCr2
WhpWriteCr2:
    mov cr2, rcx
    ret

END
