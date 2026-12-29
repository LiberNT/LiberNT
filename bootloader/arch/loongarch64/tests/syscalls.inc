/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Generate service traps exclusively for the LoongArch64 boot probe
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define SYSCALLS_GNU_AS_STUBS
    .set SyscallId, 0

    .macro STUB_U Name, ArgCount
    .text
    .p2align 2
    .globl Nt\Name
    .globl Zw\Name
Nt\Name:
Zw\Name:
    syscall SyscallId
    jr $ra
    .set SyscallId, SyscallId + 1
    .endm

    .macro STUB_WRAP Name, ArgCount
    STUB_U \Name, \ArgCount
    .endm

    .text
    .p2align 2
    .globl DbgBreakPoint
    .globl DbgBreakPointWithStatus
DbgBreakPoint:
DbgBreakPointWithStatus:
    break 0
    jr $ra
