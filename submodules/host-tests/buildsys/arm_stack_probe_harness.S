/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bare-metal ARMv7 start, data abort vector and __chkstk call for the stack probe harness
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
    ldr r0, =Vectors
    mcr p15, 0, r0, c12, c0, 0
    blx HarnessMain
1:  b 1b

    .balign 32
Vectors:
    b .
    b .
    b .
    b .
    b DataAbort
    b .
    b .
    b .

DataAbort:
    ldr sp, =BootStackTop
    mrc p15, 0, r0, c6, c0, 0
    blx OnDataAbort
1:  b 1b

    .global Semihost
    .type Semihost, %function
Semihost:
    svc 0x123456
    bx lr

    .thumb
    .global ProbeOn
    .type ProbeOn, %function
    .thumb_func
ProbeOn:
    push {r4-r7, lr}
    mov r7, sp
    mov sp, r0
    lsr r4, r1, #2
    bl __chkstk
    mov r0, r4
    mov r1, sp
    mov sp, r7
    str r1, [r2]
    pop {r4-r7, pc}

    .bss
    .balign 16
    .space 0x2000
BootStackTop:
