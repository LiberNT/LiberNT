/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 breakpoints
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .section .text$DbgBreakPoint, "xr"
    .p2align 2
    .globl DbgBreakPoint
    .globl DbgUserBreakPoint
    .globl DbgBreakPointWithStatus
DbgBreakPoint:
DbgUserBreakPoint:
DbgBreakPointWithStatus:
    break 0
    jr $ra
