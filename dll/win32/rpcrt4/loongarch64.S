/*
 * PROJECT:     LiberNT RPC runtime
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 stubless proxy thunks and server routine calls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .text

    .p2align 2
    .globl call_stubless_func
    .seh_proc call_stubless_func
call_stubless_func:
    addi.d $sp, $sp, -144
    .seh_stackalloc 144
    st.d $ra, $sp, 8
    .seh_save_reg $r1, 8
    .seh_endprologue
    fst.d $fa0, $sp, 16
    fst.d $fa1, $sp, 24
    fst.d $fa2, $sp, 32
    fst.d $fa3, $sp, 40
    fst.d $fa4, $sp, 48
    fst.d $fa5, $sp, 56
    fst.d $fa6, $sp, 64
    fst.d $fa7, $sp, 72
    st.d $a0, $sp, 80
    st.d $a1, $sp, 88
    st.d $a2, $sp, 96
    st.d $a3, $sp, 104
    st.d $a4, $sp, 112
    st.d $a5, $sp, 120
    st.d $a6, $sp, 128
    st.d $a7, $sp, 136
    move $a0, $t0
    addi.d $a1, $sp, 80
    addi.d $a2, $sp, 16
    bl ndr_stubless_client_call
    .seh_startepilogue
    ld.d $ra, $sp, 8
    .seh_save_reg $r1, 8
    addi.d $sp, $sp, 144
    .seh_stackalloc 144
    .seh_endepilogue
    jr $ra
    .seh_endproc

    .macro stubless_client num
    .p2align 2
    .globl ObjectStublessClient\num
ObjectStublessClient\num:
    ori $t0, $zero, \num
    b call_stubless_func
    .endm

    .macro proxy_forward num
    .p2align 2
    .globl NdrProxyForwardingFunction\num
NdrProxyForwardingFunction\num:
    ld.d $a0, $a0, 32
    ld.d $t0, $a0, 0
    ldptr.d $t0, $t0, 8 * \num
    jr $t0
    .endm

    .altmacro
    .set thunk, 3
    .rept 1021
    stubless_client %thunk
    proxy_forward %thunk
    .set thunk, thunk + 1
    .endr
    .noaltmacro

    .p2align 2
    .globl call_server_func
    .seh_proc call_server_func
call_server_func:
    addi.d $sp, $sp, -32
    .seh_stackalloc 32
    st.d $ra, $sp, 24
    .seh_save_reg $r1, 24
    st.d $fp, $sp, 16
    .seh_save_reg $r22, 16
    st.d $s0, $sp, 8
    .seh_save_reg $r23, 8
    addi.d $fp, $sp, 32
    .seh_add_fp 32
    .seh_endprologue
    move $s0, $a0
    move $a4, $a2
    bstrpick.d $t3, $a2, 31, 0
    addi.d $t0, $t3, 128 + 15
    srli.d $t0, $t0, 4
    slli.d $t0, $t0, 4
    sub.d $t1, $sp, $t0
    lu12i.w $t2, 1
1:
    sub.d $sp, $sp, $t2
    st.d $zero, $sp, 0
    bltu $t1, $sp, 1b
    move $sp, $t1
    move $a0, $a1
    move $a1, $sp
    addi.d $a2, $sp, 128
    bl la64_args_stack_to_regs
    ld.d $a0, $sp, 0
    ld.d $a1, $sp, 8
    ld.d $a2, $sp, 16
    ld.d $a3, $sp, 24
    ld.d $a4, $sp, 32
    ld.d $a5, $sp, 40
    ld.d $a6, $sp, 48
    ld.d $a7, $sp, 56
    fld.d $fa0, $sp, 64
    fld.d $fa1, $sp, 72
    fld.d $fa2, $sp, 80
    fld.d $fa3, $sp, 88
    fld.d $fa4, $sp, 96
    fld.d $fa5, $sp, 104
    fld.d $fa6, $sp, 112
    fld.d $fa7, $sp, 120
    addi.d $sp, $sp, 128
    jirl $ra, $s0, 0
    .seh_startepilogue
    addi.d $sp, $fp, -32
    .seh_add_fp 32
    ld.d $s0, $sp, 8
    .seh_save_reg $r23, 8
    ld.d $fp, $sp, 16
    .seh_save_reg $r22, 16
    ld.d $ra, $sp, 24
    .seh_save_reg $r1, 24
    addi.d $sp, $sp, 32
    .seh_stackalloc 32
    .seh_endepilogue
    jr $ra
    .seh_endproc
