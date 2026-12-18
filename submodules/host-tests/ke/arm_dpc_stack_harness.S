/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bare-metal ARMv7 start and semihosting around the real KiArmCallOnStack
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
#include "arm_dpc_call_on_stack.S"

    .bss
    .balign 16
    .space 0x2000
BootStackTop:
