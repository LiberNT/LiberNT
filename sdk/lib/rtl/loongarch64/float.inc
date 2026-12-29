/*
 * PROJECT:     LiberNT RTL
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Transfer scalar LoongArch64 floating-point and control state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

    .macro LaSaveFloat Base, Registers, Control
    .irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    fst.d $f\i, \Base, \Registers+8*\i
    .endr
    .irp i,0,1,2,3,4,5,6,7
    movcf2gr $t0, $fcc\i
    st.b $t0, \Base, \Control+\i
    .endr
    movfcsr2gr $t0, $fcsr0
    st.w $t0, \Base, \Control+8
    .endm

    .macro LaRestoreFloat Base, Registers, Control
    .irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    fld.d $f\i, \Base, \Registers+8*\i
    .endr
    .irp i,0,1,2,3,4,5,6,7
    ld.bu $t0, \Base, \Control+\i
    movgr2cf $fcc\i, $t0
    .endr
    ld.w $t0, \Base, \Control+8
    movgr2fcsr $fcsr0, $t0
    .endm
