/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Preserve the LoongArch64 caller context across a software exception
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <asm/ksloongarch64.h>

    .text
    .balign 4
    .globl RtlRaiseException
    .type RtlRaiseException, @function
RtlRaiseException:
    move    $t0, $sp
    addi.d  $sp, $sp, -(ContextLength + 32)
    bstrins.d $sp, $zero, 4, 0
    st.d    $t0, $sp, ContextLength
    st.d    $ra, $sp, ContextLength + 8
    st.d    $a0, $sp, ContextLength + 16
    move    $a0, $sp
    bl      RtlCaptureContext
    ld.d    $t0, $sp, ContextLength
    ld.d    $t1, $sp, ContextLength + 8
    ld.d    $a0, $sp, ContextLength + 16
    st.d    $t0, $sp, CxSp
    st.d    $t1, $sp, CxRa
    st.d    $t1, $sp, CxPc
    st.d    $a0, $sp, CxA0
    move    $a1, $sp
    bl      RtlpRaiseFromContext
    break   0
    .size RtlRaiseException, . - RtlRaiseException
