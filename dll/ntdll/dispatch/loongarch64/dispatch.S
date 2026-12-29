/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 loader, exception and APC entry points from the kernel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .text
    .p2align 2
    .globl KiUserExceptionDispatcher
KiUserExceptionDispatcher:
    bl KiUserExceptionDispatcherWorker
    .globl KiLaUserExceptionDispatcherEnd
KiLaUserExceptionDispatcherEnd:
    break 3
    b KiLaUserExceptionDispatcherEnd

    .p2align 2
    .globl LdrInitializeThunk
LdrInitializeThunk:
    move $a0, $a3
    b LdrpInit

    .p2align 2
    .globl KiUserApcDispatcher
KiUserApcDispatcher:
    move $s0, $sp
    move $a4, $a3
    move $a3, $s0
    bl KiUserApcDispatcherWorker
    move $a0, $s0
    li.w $a1, 1
    bl NtContinue
1:
    break 3
    b 1b

    .p2align 2
    .globl DebugService
DebugService:
    break 1
    jr $ra

    .p2align 2
    .globl DebugService2
DebugService2:
    move $t0, $a2
    move $a2, $a1
    move $a1, $a0
    move $a0, $t0
    break 1
    jr $ra
