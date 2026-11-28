/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ARM64 kernel stack probe entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

    .text
    .align 2

/* x15 holds the frame size / 16 and is preserved; x16 and x17 are the only scratch registers */
    .global __chkstk
    .global __alloca_probe
__chkstk:
__alloca_probe:
    lsl x16, x15, #4
    mov x17, sp
    sub x16, x17, x16
1:  sub x17, x17, #0x1000
    cmp x17, x16
    b.lo 2f
    ldr xzr, [x17]
    b 1b
2:  ldr xzr, [x16]
    ret
