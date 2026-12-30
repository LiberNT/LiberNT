/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Switch the Intel VMX guest general-purpose register bank
 */

#include <asm.inc>

.code64

/*
 * RCX = WHP_VP_STATE. The caller must pin execution to this CPU, enter VMX
 * operation, prepare a clear current VMCS, mask host IRQs, and handle extended
 * CPU state separately. RSP is switched by hardware through the VMCS.
 * Return zero after VM exit, one if a VMX instruction failed before entry.
 */
PUBLIC WhpVmxLaunch
.PROC WhpVmxLaunch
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

    /* Save the state pointer in the first slot of the caller's home area. */
    mov [rsp + 72], rcx
    mov eax, HEX(6C14) /* HOST_RSP */
    vmwrite rax, rsp
    jbe WhpVmxLaunchFailed
    mov eax, HEX(6C16) /* HOST_RIP */
#ifdef _USE_ML
    lea rdx, [WhpVmxExit]
#else
    lea rdx, [rip + WhpVmxExit]
#endif
    vmwrite rax, rdx
    jbe WhpVmxLaunchFailed

    mov rax, [rcx + 0]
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
    vmlaunch

WhpVmxLaunchFailed:
    mov eax, 1
    jmp WhpVmxRestore

WhpVmxExit:
    /* Use the second home slot to spill guest RAX before borrowing it. */
    mov [rsp + 80], rax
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
    mov rcx, [rsp + 80]
    mov [rax], rcx
    xor eax, eax

WhpVmxRestore:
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

/* Return nonzero for either VMfail status. */
PUBLIC WhpVmxWrite
WhpVmxWrite:
    vmwrite rcx, rdx
    setbe al
    ret

PUBLIC WhpVmxRead
WhpVmxRead:
    vmread rax, rcx
    jbe WhpVmxReadFailed
    mov [rdx], rax
    xor eax, eax
    ret

WhpVmxReadFailed:
    mov eax, 1
    ret

PUBLIC WhpVmxOn
WhpVmxOn:
    vmxon qword ptr [rcx]
    setbe al
    ret

PUBLIC WhpVmxOff
WhpVmxOff:
    vmxoff
    ret

PUBLIC WhpVmxClear
WhpVmxClear:
    vmclear qword ptr [rcx]
    setbe al
    ret

PUBLIC WhpVmxLoad
WhpVmxLoad:
    vmptrld qword ptr [rcx]
    setbe al
    ret

PUBLIC WhpVmxInvalidate
WhpVmxInvalidate:
    /* INVEPT RCX, [RDX]. The descriptor is 16 bytes. */
    .byte HEX(66), HEX(0f), HEX(38), HEX(80), HEX(0a)
    setbe al
    ret

PUBLIC WhpVmxReadHostSegments
WhpVmxReadHostSegments:
    sgdt fword ptr [rcx]
    sidt fword ptr [rcx + 10]
    mov word ptr [rdx], es
    mov word ptr [rdx + 2], cs
    mov word ptr [rdx + 4], ss
    mov word ptr [rdx + 6], ds
    mov word ptr [rdx + 8], fs
    mov word ptr [rdx + 10], gs
    str word ptr [rdx + 12]
    ret

END
