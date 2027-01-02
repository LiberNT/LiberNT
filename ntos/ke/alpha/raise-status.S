#include "seh-format.h"
        .text
        .set noreorder
        .set noat
        .globl ExRaiseStatus,RtlRaiseStatus
ExRaiseStatus:
RtlRaiseStatus:
        br $31,KiAlphaRaiseStatus
.Lalpha_raise_status_end:
        .section .pdata,"dr"
        .align 3
        .quad ExRaiseStatus,.Lalpha_raise_status_end,0,0,ExRaiseStatus
        .section .aunwind,"dr"
        .align 3
        .quad ALPHA_UNWIND_MAGIC,ExRaiseStatus,0,0,0,30
