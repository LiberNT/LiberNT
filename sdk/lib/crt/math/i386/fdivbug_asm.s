/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x87 division and transcendental helper entry points
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>

.code

PUBLIC __adj_fdiv_m16i
__adj_fdiv_m16i:
    fild word ptr [esp + 4]
    fdivp st(1), st
    ret 4

PUBLIC __adj_fdiv_m32
__adj_fdiv_m32:
    push eax
    mov eax, dword ptr [esp + 8]
    and eax, HEX(7f800000)
    cmp eax, HEX(7f800000)
    je .fdiv_m32_raw
    fld dword ptr [esp + 8]
    fdivp st(1), st
    pop eax
    ret 4
.fdiv_m32_raw:
    fdiv dword ptr [esp + 8]
    pop eax
    ret 4

PUBLIC __adj_fdiv_m32i
__adj_fdiv_m32i:
    fild dword ptr [esp + 4]
    fdivp st(1), st
    ret 4

PUBLIC __adj_fdiv_m64
__adj_fdiv_m64:
    push eax
    mov eax, dword ptr [esp + 12]
    and eax, HEX(7ff00000)
    cmp eax, HEX(7ff00000)
    je .fdiv_m64_raw
    fld qword ptr [esp + 8]
    fdivp st(1), st
    pop eax
    ret 8
.fdiv_m64_raw:
    fdiv qword ptr [esp + 8]
    pop eax
    ret 8

PUBLIC __adj_fdiv_r
__adj_fdiv_r:
    and eax, HEX(3f)
    cmp eax, 0
    je .fdiv_r_case_0
    cmp eax, 1
    je .fdiv_r_case_1
    cmp eax, 2
    je .fdiv_r_case_2
    cmp eax, 3
    je .fdiv_r_case_3
    cmp eax, 4
    je .fdiv_r_case_4
    cmp eax, 5
    je .fdiv_r_case_5
    cmp eax, 6
    je .fdiv_r_case_6
    cmp eax, 7
    je .fdiv_r_case_7
    cmp eax, 8
    je .fdiv_r_case_8
    cmp eax, 9
    je .fdiv_r_case_9
    cmp eax, 10
    je .fdiv_r_case_10
    cmp eax, 11
    je .fdiv_r_case_11
    cmp eax, 12
    je .fdiv_r_case_12
    cmp eax, 13
    je .fdiv_r_case_13
    cmp eax, 14
    je .fdiv_r_case_14
    cmp eax, 15
    je .fdiv_r_case_15
    cmp eax, 16
    je .fdiv_r_case_16
    cmp eax, 17
    je .fdiv_r_case_17
    cmp eax, 18
    je .fdiv_r_case_18
    cmp eax, 19
    je .fdiv_r_case_19
    cmp eax, 20
    je .fdiv_r_case_20
    cmp eax, 21
    je .fdiv_r_case_21
    cmp eax, 22
    je .fdiv_r_case_22
    cmp eax, 23
    je .fdiv_r_case_23
    cmp eax, 24
    je .fdiv_r_case_24
    cmp eax, 25
    je .fdiv_r_case_25
    cmp eax, 26
    je .fdiv_r_case_26
    cmp eax, 27
    je .fdiv_r_case_27
    cmp eax, 28
    je .fdiv_r_case_28
    cmp eax, 29
    je .fdiv_r_case_29
    cmp eax, 30
    je .fdiv_r_case_30
    cmp eax, 31
    je .fdiv_r_case_31
    cmp eax, 32
    je .fdiv_r_case_32
    cmp eax, 33
    je .fdiv_r_case_33
    cmp eax, 34
    je .fdiv_r_case_34
    cmp eax, 35
    je .fdiv_r_case_35
    cmp eax, 36
    je .fdiv_r_case_36
    cmp eax, 37
    je .fdiv_r_case_37
    cmp eax, 38
    je .fdiv_r_case_38
    cmp eax, 39
    je .fdiv_r_case_39
    cmp eax, 40
    je .fdiv_r_case_40
    cmp eax, 41
    je .fdiv_r_case_41
    cmp eax, 42
    je .fdiv_r_case_42
    cmp eax, 43
    je .fdiv_r_case_43
    cmp eax, 44
    je .fdiv_r_case_44
    cmp eax, 45
    je .fdiv_r_case_45
    cmp eax, 46
    je .fdiv_r_case_46
    cmp eax, 47
    je .fdiv_r_case_47
    cmp eax, 48
    je .fdiv_r_case_48
    cmp eax, 49
    je .fdiv_r_case_49
    cmp eax, 50
    je .fdiv_r_case_50
    cmp eax, 51
    je .fdiv_r_case_51
    cmp eax, 52
    je .fdiv_r_case_52
    cmp eax, 53
    je .fdiv_r_case_53
    cmp eax, 54
    je .fdiv_r_case_54
    cmp eax, 55
    je .fdiv_r_case_55
    cmp eax, 56
    je .fdiv_r_case_56
    cmp eax, 57
    je .fdiv_r_case_57
    cmp eax, 58
    je .fdiv_r_case_58
    cmp eax, 59
    je .fdiv_r_case_59
    cmp eax, 60
    je .fdiv_r_case_60
    cmp eax, 61
    je .fdiv_r_case_61
    cmp eax, 62
    je .fdiv_r_case_62
    cmp eax, 63
    je .fdiv_r_case_63
    int 6

.fdiv_r_case_0:
    fdiv st, st(0)
    ret

.fdiv_r_case_1:
    int 6
    ret

.fdiv_r_case_2:
    fdivr st, st(0)
    ret

.fdiv_r_case_3:
    int 6
    ret

.fdiv_r_case_4:
    sub esp, 4
    fnstcw [esp]
    fdiv st(0), st
    fldcw [esp]
    add esp, 4
    ret

.fdiv_r_case_5:
    fdivp st(0), st
    ret

.fdiv_r_case_6:
    sub esp, 4
    fnstcw [esp]
    fdivr st(0), st
    fldcw [esp]
    add esp, 4
    ret

.fdiv_r_case_7:
    fdivrp st(0), st
    ret

.fdiv_r_case_8:
    fdiv st, st(1)
    fxch st(1)
    fxch st(1)
    ret

.fdiv_r_case_9:
    int 6
    ret

.fdiv_r_case_10:
    fdivr st, st(1)
    fxch st(1)
    fxch st(1)
    ret

.fdiv_r_case_11:
    int 6
    ret

.fdiv_r_case_12:
    sub esp, 16
    fdiv st(1), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_13:
    fdivp st(1), st
    ret

.fdiv_r_case_14:
    sub esp, 16
    fdivr st(1), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_15:
    fxch st(1)
    fdivp st(1), st
    ret

.fdiv_r_case_16:
    fdiv st, st(2)
    fxch st(2)
    fxch st(2)
    ret

.fdiv_r_case_17:
    int 6
    ret

.fdiv_r_case_18:
    fdivr st, st(2)
    fxch st(2)
    fxch st(2)
    ret

.fdiv_r_case_19:
    int 6
    ret

.fdiv_r_case_20:
    sub esp, 16
    fdiv st(2), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_21:
    fdivp st(2), st
    fxch st(1)
    fxch st(1)
    ret

.fdiv_r_case_22:
    sub esp, 16
    fdivr st(2), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_23:
    fxch st(2)
    fdivp st(2), st
    fxch st(1)
    fxch st(1)
    ret

.fdiv_r_case_24:
    fdiv st, st(3)
    fxch st(3)
    fxch st(3)
    ret

.fdiv_r_case_25:
    int 6
    ret

.fdiv_r_case_26:
    fdivr st, st(3)
    fxch st(3)
    fxch st(3)
    ret

.fdiv_r_case_27:
    int 6
    ret

.fdiv_r_case_28:
    sub esp, 16
    fdiv st(3), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_29:
    fdivp st(3), st
    fxch st(2)
    fxch st(2)
    ret

.fdiv_r_case_30:
    sub esp, 16
    fdivr st(3), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_31:
    fxch st(3)
    fdivp st(3), st
    fxch st(2)
    fxch st(2)
    ret

.fdiv_r_case_32:
    fdiv st, st(4)
    fxch st(4)
    fxch st(4)
    ret

.fdiv_r_case_33:
    int 6
    ret

.fdiv_r_case_34:
    fdivr st, st(4)
    fxch st(4)
    fxch st(4)
    ret

.fdiv_r_case_35:
    int 6
    ret

.fdiv_r_case_36:
    sub esp, 16
    fdiv st(4), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_37:
    fdivp st(4), st
    fxch st(3)
    fxch st(3)
    ret

.fdiv_r_case_38:
    sub esp, 16
    fdivr st(4), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_39:
    fxch st(4)
    fdivp st(4), st
    fxch st(3)
    fxch st(3)
    ret

.fdiv_r_case_40:
    fdiv st, st(5)
    fxch st(5)
    fxch st(5)
    ret

.fdiv_r_case_41:
    int 6
    ret

.fdiv_r_case_42:
    fdivr st, st(5)
    fxch st(5)
    fxch st(5)
    ret

.fdiv_r_case_43:
    int 6
    ret

.fdiv_r_case_44:
    sub esp, 16
    fdiv st(5), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_45:
    fdivp st(5), st
    fxch st(4)
    fxch st(4)
    ret

.fdiv_r_case_46:
    sub esp, 16
    fdivr st(5), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_47:
    fxch st(5)
    fdivp st(5), st
    fxch st(4)
    fxch st(4)
    ret

.fdiv_r_case_48:
    fdiv st, st(6)
    fxch st(6)
    fxch st(6)
    ret

.fdiv_r_case_49:
    int 6
    ret

.fdiv_r_case_50:
    fdivr st, st(6)
    fxch st(6)
    fxch st(6)
    ret

.fdiv_r_case_51:
    int 6
    ret

.fdiv_r_case_52:
    sub esp, 16
    fdiv st(6), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_53:
    fdivp st(6), st
    fxch st(5)
    fxch st(5)
    ret

.fdiv_r_case_54:
    sub esp, 16
    fdivr st(6), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_55:
    fxch st(6)
    fdivp st(6), st
    fxch st(5)
    fxch st(5)
    ret

.fdiv_r_case_56:
    fdiv st, st(7)
    fxch st(7)
    fxch st(7)
    ret

.fdiv_r_case_57:
    int 6
    ret

.fdiv_r_case_58:
    fdivr st, st(7)
    fxch st(7)
    fxch st(7)
    ret

.fdiv_r_case_59:
    int 6
    ret

.fdiv_r_case_60:
    sub esp, 16
    fdiv st(7), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_61:
    fdivp st(7), st
    fxch st(6)
    fxch st(6)
    ret

.fdiv_r_case_62:
    sub esp, 16
    fdivr st(7), st
    fstp tbyte ptr [esp + 4]
    fld tbyte ptr [esp + 4]
    add esp, 16
    ret

.fdiv_r_case_63:
    fxch st(7)
    fdivp st(7), st
    fxch st(6)
    fxch st(6)
    ret

PUBLIC __adj_fdivr_m16i
__adj_fdivr_m16i:
    fild word ptr [esp + 4]
    fxch st(1)
    fdivp st(1), st
    ret 4

PUBLIC __adj_fdivr_m32
__adj_fdivr_m32:
    fld dword ptr [esp + 4]
    fxch st(1)
    fdivp st(1), st
    ret 4

PUBLIC __adj_fdivr_m32i
__adj_fdivr_m32i:
    fild dword ptr [esp + 4]
    fxch st(1)
    fdivp st(1), st
    ret 4

PUBLIC __adj_fdivr_m64
__adj_fdivr_m64:
    fld qword ptr [esp + 4]
    fxch st(1)
    fdivp st(1), st
    ret 8

PUBLIC __adj_fpatan
__adj_fpatan:
    fpatan
    ret

PUBLIC __adj_fprem
__adj_fprem:
    fprem
    ret

PUBLIC __adj_fprem1
__adj_fprem1:
    push eax
    sub esp, 12
    fxch st(1)
    fstp tbyte ptr [esp]
    fld tbyte ptr [esp]
    fxch st(1)
    mov eax, dword ptr [esp]
    or eax, dword ptr [esp + 4]
    jne .adj_fprem1_nonzero
    movzx eax, word ptr [esp + 8]
    and eax, HEX(7fff)
    jne .adj_fprem1_nonzero
    add esp, 12
    fprem
    pop eax
    ret
.adj_fprem1_nonzero:
    add esp, 12
    fprem1
    pop eax
    ret

PUBLIC __adj_fptan
__adj_fptan:
    fptan
    ret

PUBLIC __safe_fdiv
__safe_fdiv:
    fdivp st(1), st
    ret

PUBLIC __safe_fdivr
__safe_fdivr:
    fxch st(1)
    fdivp st(1), st
    ret

PUBLIC __safe_fprem
__safe_fprem:
    fprem
    ret

PUBLIC __safe_fprem1
__safe_fprem1:
    push eax
    sub esp, 12
    fxch st(1)
    fstp tbyte ptr [esp]
    fld tbyte ptr [esp]
    fxch st(1)
    mov eax, dword ptr [esp]
    or eax, dword ptr [esp + 4]
    jne .safe_fprem1_nonzero
    movzx eax, word ptr [esp + 8]
    and eax, HEX(7fff)
    jne .safe_fprem1_nonzero
    add esp, 12
    fprem
    pop eax
    ret
.safe_fprem1_nonzero:
    add esp, 12
    fprem1
    pop eax
    ret

END
