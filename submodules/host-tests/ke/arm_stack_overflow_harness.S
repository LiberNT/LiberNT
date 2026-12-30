/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bare-metal ARMv7 start, semihosting and fault triggers for the stack overflow harness
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .syntax unified
    .arch armv7-a
    .arm
    .section .text.start, "ax"
    .global _start
_start:
    cpsid if
    ldr sp, =BootStackTop
    blx HarnessMain
1:  b 1b

    .global Semihost
    .type Semihost, %function
Semihost:
    svc 0x123456
    bx lr

    .thumb
    .global RunOnStack
    .type RunOnStack, %function
    .thumb_func
RunOnStack:
    mov sp, r0
    push {r0-r7}
    push {r0-r7}
    push {r0-r7}
    push {r0-r7}
1:  b 1b

    .global FaultingLoad
    .global FaultingLoadPc
    .type FaultingLoad, %function
    .thumb_func
FaultingLoad:
FaultingLoadPc:
    ldr.w r1, [r0]
1:  b 1b

    .bss
    .balign 16
    .space 0x2000
BootStackTop:
