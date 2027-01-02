#include "seh-format.h"
        .text
        .set noreorder
        .set noat
        .globl KiAlphaUserCopyFilter,KiAlphaCopyMemoryProtected
        .globl KiAlphaInvokeSystemService,KiAlphaZwSystemService

KiAlphaUserCopyFilter:
        cmpeq $17,0,$0
        ret $31,($26),1
.Lalpha_copy_filter_end:

KiAlphaCopyMemoryProtected:
        ldgp $29,0($27)
        lda $30,-96($30)
        stq $26,64($30)
        stq $9,72($30)
        stq $10,80($30)
        stq $11,88($30)
.Lalpha_copy_prolog_end:
        mov $16,$9
        mov $17,$10
        mov $18,$11
        stq $31,0($30)
        stq $30,8($30)
        lda $0,.Lalpha_copy_try_begin
        stq $0,16($30)
        lda $0,.Lalpha_copy_try_end
        stq $0,24($30)
        lda $0,KiAlphaUserCopyFilter
        stq $0,32($30)
        lda $0,.Lalpha_copy_catch
        stq $0,40($30)
        stq $31,48($30)
        mov $30,$16
        lda $27,AlphaPsehPush
        jsr $26,($27),AlphaPsehPush
        ldgp $29,0($26)
        beq $0,.Lalpha_copy_no_pseh
.Lalpha_copy_try_begin:
        beq $11,.Lalpha_copy_done
        or $9,$10,$1
        and $1,7,$1
        bne $1,.Lalpha_copy_bytes
.Lalpha_copy_quads:
        cmpult $11,8,$1
        bne $1,.Lalpha_copy_bytes
        ldq $0,0($10)
        stq $0,0($9)
        lda $10,8($10)
        lda $9,8($9)
        subq $11,8,$11
        br $31,.Lalpha_copy_quads
.Lalpha_copy_bytes:
        beq $11,.Lalpha_copy_done
        ldbu $0,0($10)
        stb $0,0($9)
        lda $10,1($10)
        lda $9,1($9)
        subq $11,1,$11
        br $31,.Lalpha_copy_bytes
.Lalpha_copy_done:
        nop
.Lalpha_copy_try_end:
        mov $30,$16
        mov $31,$17
        lda $27,AlphaPsehFinish
        jsr $26,($27),AlphaPsehFinish
        ldgp $29,0($26)
        mov $31,$0
        br $31,.Lalpha_copy_epilog
.Lalpha_copy_catch:
        ldl $0,48($30)
        br $31,.Lalpha_copy_epilog
.Lalpha_copy_no_pseh:
        ldah $0,-16384($31)
        lda $0,187($0)
.Lalpha_copy_epilog:
        ldq $26,64($30)
        ldq $9,72($30)
        ldq $10,80($30)
        ldq $11,88($30)
        lda $30,96($30)
        ret $31,($26),1
.Lalpha_copy_end:

KiAlphaInvokeSystemService:
        ldgp $29,0($27)
        lda $30,-224($30)
        stq $26,208($30)
.Lalpha_invoke_prolog_end:
        .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25
        ldq $0,48+8*\n($17)
        stq $0,8*\n($30)
        .endr
        mov $16,$27
        ldq $16,0($17)
        ldq $18,16($17)
        ldq $19,24($17)
        ldq $20,32($17)
        ldq $21,40($17)
        ldq $17,8($17)
        jsr $26,($27),0
        ldgp $29,0($26)
        ldq $26,208($30)
        lda $30,224($30)
        ret $31,($26),1
.Lalpha_invoke_end:

KiAlphaZwSystemService:
        ldgp $29,0($27)
        lda $30,-384($30)
        stq $26,336($30)
        stq $9,344($30)
        stq $10,352($30)
        stq $11,360($30)
.Lalpha_zw_prolog_end:
        mov $0,$9
        mov $1,$10
        stq $16,208($30)
        stq $17,216($30)
        stq $18,224($30)
        stq $19,232($30)
        stq $20,240($30)
        stq $21,248($30)
        cmple $10,6,$0
        bne $0,.Lalpha_zw_args_done
        subq $10,6,$2
        mov $30,$3
        lda $4,384($30)
.Lalpha_zw_copy_loop:
        ldq $0,0($4)
        stq $0,0($3)
        lda $4,8($4)
        lda $3,8($3)
        subq $2,1,$2
        bne $2,.Lalpha_zw_copy_loop
.Lalpha_zw_args_done:
        lda $16,256($30)
        mov $30,$17
        lda $18,.Lalpha_zw_try_begin
        lda $19,.Lalpha_zw_try_end
        lda $27,KiAlphaZwEnter
        jsr $26,($27),KiAlphaZwEnter
        ldgp $29,0($26)
.Lalpha_zw_try_begin:
        ldq $16,208($30)
        ldq $17,216($30)
        ldq $18,224($30)
        ldq $19,232($30)
        ldq $20,240($30)
        ldq $21,248($30)
        mov $9,$27
        jsr $26,($27),0
        ldgp $29,0($26)
.Lalpha_zw_try_end:
        mov $0,$11
        lda $16,256($30)
        lda $27,KiAlphaZwLeave
        jsr $26,($27),KiAlphaZwLeave
        ldgp $29,0($26)
        mov $11,$0
        ldq $26,336($30)
        ldq $9,344($30)
        ldq $10,352($30)
        ldq $11,360($30)
        lda $30,384($30)
        ret $31,($26),1
.Lalpha_zw_end:

        .section .pdata,"dr"
        .align 3
        .quad KiAlphaUserCopyFilter,.Lalpha_copy_filter_end,0,0,KiAlphaUserCopyFilter
        .quad KiAlphaCopyMemoryProtected,.Lalpha_copy_end,0,0,.Lalpha_copy_prolog_end
        .quad KiAlphaInvokeSystemService,.Lalpha_invoke_end,0,0,.Lalpha_invoke_prolog_end
        .quad KiAlphaZwSystemService,.Lalpha_zw_end,0,0,.Lalpha_zw_prolog_end

        .section .aunwind,"dr"
        .align 3
        .quad ALPHA_UNWIND_MAGIC,KiAlphaUserCopyFilter,0,0,0,30
        .quad ALPHA_UNWIND_MAGIC,KiAlphaCopyMemoryProtected,96,64,0x4000e00,30
        .quad ALPHA_UNWIND_MAGIC,KiAlphaInvokeSystemService,224,208,0x4000000,30
        .quad ALPHA_UNWIND_MAGIC,KiAlphaZwSystemService,384,336,0x4000e00,30

        .section .astate,"dr"
        .align 3
        .quad ALPHA_PC_STATE_MAGIC,KiAlphaCopyMemoryProtected,.Lalpha_copy_prolog_end,.Lalpha_copy_epilog

#ifdef __ELF__
        .section .note.GNU-stack,"",@progbits
#endif
