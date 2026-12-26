/*
 * PROJECT:     LiberNT NT Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     LoongArch64 loader, APC and exception transitions
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

    .text
    .balign 4
    .globl KiUserExceptionDispatcher
    .type KiUserExceptionDispatcher, @function
KiUserExceptionDispatcher:
    bl      KiUserExceptionDispatcherWorker
    break   0
    .size KiUserExceptionDispatcher, .-KiUserExceptionDispatcher

    .globl LdrInitializeThunk
    .type LdrInitializeThunk, @function
LdrInitializeThunk:
    move    $a0, $a3
    b       LdrpInit
    .size LdrInitializeThunk, .-LdrInitializeThunk

    .globl KiUserApcDispatcher
    .type KiUserApcDispatcher, @function
KiUserApcDispatcher:
    move    $t0, $a3
    move    $a3, $sp
    jirl    $ra, $t0, 0
    move    $a0, $sp
    addi.w  $a1, $zero, 1
    bl      NtContinue
    bl      RtlRaiseStatus
    break   0
    .size KiUserApcDispatcher, .-KiUserApcDispatcher
