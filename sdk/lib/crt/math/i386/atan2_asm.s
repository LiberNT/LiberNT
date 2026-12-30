
#include <asm.inc>

PUBLIC _atan2

.code
_atan2:
    push ebp
    mov ebp, esp

    sub esp, 8

    fld qword ptr [ebp + 8]
    fld qword ptr [ebp + 16]
    fpatan

    /* The result leaves rounded to double: fpatan ignores the precision control */
    fstp qword ptr [esp]
    fld qword ptr [esp]

    mov esp, ebp
    pop ebp
    ret

END
