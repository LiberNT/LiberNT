/*
 * PROJECT:     LiberNT msvcrt.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     fabs, _fpclass and the _hypot core of the 32-bit msvcrt.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <asm.inc>

.code

PUBLIC _fabs
_fabs:
    fld qword ptr [esp + 4]
    fxam
    fnstsw ax
    and ah, HEX(45)
    cmp ah, HEX(01)
    je fabs_nan
    fabs
fabs_nan:
    ret

PUBLIC __fpclass
__fpclass:
    mov edx, [esp + 8]
    mov ecx, edx
    and ecx, HEX(7FF00000)
    mov eax, edx
    and eax, HEX(000FFFFF)
    or eax, [esp + 4]
    cmp ecx, HEX(7FF00000)
    je fpclass_special
    test ecx, ecx
    jz fpclass_small
    mov eax, HEX(0100)
    test edx, edx
    jns fpclass_done
    mov eax, HEX(0008)
    ret
fpclass_small:
    test eax, eax
    jz fpclass_zero
    mov eax, HEX(0080)
    test edx, edx
    jns fpclass_done
    mov eax, HEX(0010)
    ret
fpclass_zero:
    mov eax, HEX(0040)
    test edx, edx
    jns fpclass_done
    mov eax, HEX(0020)
    ret
fpclass_special:
    test eax, eax
    jnz fpclass_nan
    mov eax, HEX(0200)
    test edx, edx
    jns fpclass_done
    mov eax, HEX(0004)
    ret
fpclass_nan:
    fld qword ptr [esp + 4]
    fstp st
    mov eax, HEX(0002)
fpclass_done:
    ret

PUBLIC _msvcrt_x87_hypot
_msvcrt_x87_hypot:
    push ebp
    mov ebp, esp
    sub esp, 16
    fnstcw [ebp - 4]
    mov ax, [ebp - 4]
    or ax, HEX(0300)
    mov [ebp - 8], ax
    fldcw [ebp - 8]
    fld qword ptr [ebp + 8]
    fmul st, st
    fld qword ptr [ebp + 16]
    fmul st, st
    faddp st(1), st
    fsqrt
    fstp qword ptr [ebp - 16]
    fldcw [ebp - 4]
    fld qword ptr [ebp - 16]
    mov esp, ebp
    pop ebp
    ret

END
