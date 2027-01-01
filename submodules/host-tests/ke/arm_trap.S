/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The whole ARMv7 trap.S in a bare-metal image, which has no unwind data for the .seh directives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .macro .seh_proc Operands:vararg
    .endm
    .macro .seh_endproc Operands:vararg
    .endm
    .macro .seh_custom Operands:vararg
    .endm
    .macro .seh_endprologue_fragment Operands:vararg
    .endm
    .macro .seh_save_regs_w Operands:vararg
    .endm
    .macro .seh_save_sp Operands:vararg
    .endm
    .macro .seh_stackalloc Operands:vararg
    .endm

#include "ntos/ke/arm/trap.S"
