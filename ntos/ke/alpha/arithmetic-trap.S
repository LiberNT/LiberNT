/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Deliver native integer runtime failures through OSF GENTRAP
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "seh-format.h"
        .text
        .set noreorder
        .set noat
        .globl KiAlphaArithmeticFault,KiAlphaArithmeticTrap
KiAlphaArithmeticFault:
KiAlphaArithmeticTrap:
        call_pal 0xaa
        br $31,KiAlphaArithmeticTrap
.Lalpha_arithmetic_fault_end:
        .section .pdata,"dr"
        .align 3
        .quad KiAlphaArithmeticFault,.Lalpha_arithmetic_fault_end,0,0,KiAlphaArithmeticFault
        .section .aunwind,"dr"
        .align 3
        .quad ALPHA_UNWIND_MAGIC,KiAlphaArithmeticFault,0,0,0,30
