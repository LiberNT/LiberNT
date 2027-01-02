/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Taking the first entry of an x86 sequenced list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

.code

/*
 * PSLIST_ENTRY FASTCALL InterlockedPopEntrySList(PSLIST_HEADER)
 * PSLIST_ENTRY FASTCALL ExInterlockedPopEntrySList(PSLIST_HEADER, PKSPIN_LOCK)
 *
 * Another processor can take the first entry and free it before its link is
 * read here. KiCheckForSListFault recognizes that fault by the two labels, by
 * the instructions between Fault and End, and by the header in ebp, and starts
 * over at Resume.
 */
PUBLIC @InterlockedPopEntrySList@4
PUBLIC @ExInterlockedPopEntrySList@8
PUBLIC _ExpInterlockedPopEntrySListResume@0
PUBLIC _ExpInterlockedPopEntrySListFault@0
PUBLIC _ExpInterlockedPopEntrySListEnd@0

@InterlockedPopEntrySList@4:
@ExInterlockedPopEntrySList@8:
    xchg ebp, ecx
    push ecx
    push ebx

_ExpInterlockedPopEntrySListResume@0:
    mov eax, [ebp]
    mov edx, [ebp + 4]
    test eax, eax
    je PopDone

    /* One entry less, in the low half that holds the depth */
    mov ecx, edx
    dec ecx

_ExpInterlockedPopEntrySListFault@0:
    mov ebx, [eax]
_ExpInterlockedPopEntrySListEnd@0:
    lock cmpxchg8b qword ptr [ebp]
    jne _ExpInterlockedPopEntrySListResume@0

PopDone:
    pop ebx
    pop ebp
    ret

END
