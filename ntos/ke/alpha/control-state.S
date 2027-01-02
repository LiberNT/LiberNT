/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Capture the native OSF PAL processor control snapshot without changing context
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <ksalpha.h>
        .text
        .set noreorder
        .set noat
        .globl KiSaveProcessorControlState,alpha_startup_capture
alpha_startup_capture:
        lda $30,-32($30)
        stq $26,0($30)
        stq $29,8($30)
        stq $16,16($30)
        lda $16,7($31)
        mb
        call_pal 0x35
        mb
        stq $0,24($30)
        ldq $2,16($30)
        lda $3,32($30)
        stq $3,16($2)
        ldq $3,8($30)
        stq $3,24($2)
        lda $3,-8($31)
        ldq $3,0($3)
        srl $3,32,$3
        stq $3,8($2)
        call_pal 0x3c
        ldq $2,16($30)
        stq $0,0($2)
        call_pal 0x36
        ldq $2,16($30)
        ldq $3,24($30)
        bic $0,7,$0
        bis $0,$3,$0
        stq $0,32($2)
        call_pal 0x32
        ldq $2,16($30)
        stq $0,40($2)
        ldq $16,24($30)
        mb
        call_pal 0x35
        mb
        ldq $29,8($30)
        ldq $26,0($30)
        lda $30,32($30)
        ret $31,($26),1
KiSaveProcessorControlState:
        lda $30,-32($30)
        stq $26,0($30)
        stq $29,8($30)
        stq $16,16($30)
        lda $16,7($31)
        mb
        call_pal 0x35
        mb
        stq $0,24($30)
        ldq $2,16($30)
        lda $3,32($30)
        stq $3,PS_SP($2)
        ldq $3,8($30)
        stq $3,PS_GP($2)
        lda $3,-8($31)
        ldq $3,0($3)
        srl $3,32,$3
        stq $3,PS_ROOT_PFN($2)
        call_pal 0x3c
        ldq $2,16($30)
        stq $0,PS_CPU($2)
        call_pal 0x36
        ldq $2,16($30)
        ldq $3,24($30)
        bic $0,7,$0
        bis $0,$3,$0
        stq $0,PS_PS($2)
        call_pal 0x32
        ldq $2,16($30)
        stq $0,PS_SYSVAL($2)
        ldq $16,24($30)
        mb
        call_pal 0x35
        mb
        ldq $29,8($30)
        ldq $26,0($30)
        lda $30,32($30)
        ret $31,($26),1
        .balign 8
        .globl KiAlphaSecondaryTrampoline
KiAlphaSecondaryTrampoline:
        mov $27,$29
        mov $29,$16
        call_pal 0x37
        br $1,.Lalpha_ap_pc
.Lalpha_ap_pc:
        ldq $27,16($1)
        jsr $26,($27),0
.Lalpha_ap_halt:
        call_pal 0
        br .Lalpha_ap_halt
        .quad KiAlphaSecondaryStartup
        .balign 8
        .globl KiAlphaApIpiEntry
KiAlphaApIpiEntry:
        lda $30,-176($30)
        stq $0,0($30)
        stq $1,8($30)
        stq $2,16($30)
        stq $3,24($30)
        stq $4,32($30)
        stq $5,40($30)
        stq $6,48($30)
        stq $7,56($30)
        stq $8,64($30)
        stq $16,72($30)
        stq $17,80($30)
        stq $18,88($30)
        stq $19,96($30)
        stq $20,104($30)
        stq $21,112($30)
        stq $22,120($30)
        stq $23,128($30)
        stq $24,136($30)
        stq $25,144($30)
        stq $26,152($30)
        stq $27,160($30)
        stq $28,168($30)
        br $1,.Lalpha_ipi_pc
.Lalpha_ipi_pc:
        ldq $27,8($1)
        br $31,.Lalpha_ipi_call
        .quad KiAlphaApHandleInterrupt
.Lalpha_ipi_call:
        jsr $26,($27),0
        ldq $0,0($30)
        ldq $1,8($30)
        ldq $2,16($30)
        ldq $3,24($30)
        ldq $4,32($30)
        ldq $5,40($30)
        ldq $6,48($30)
        ldq $7,56($30)
        ldq $8,64($30)
        ldq $16,72($30)
        ldq $17,80($30)
        ldq $18,88($30)
        ldq $19,96($30)
        ldq $20,104($30)
        ldq $21,112($30)
        ldq $22,120($30)
        ldq $23,128($30)
        ldq $24,136($30)
        ldq $25,144($30)
        ldq $26,152($30)
        ldq $27,160($30)
        ldq $28,168($30)
        lda $30,176($30)
        call_pal 0x3f
