/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x86 interlocked singly linked lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ks386.inc>

/*
 * The header holds the first entry, then the depth and the sequence. A push
 * counts the sequence up, so that a pop notices an entry that left the list and
 * came back.
 */
#define DEPTH_AND_SEQUENCE_ONE HEX(10001)
#define SEQUENCE_MASK HEX(0FFFF0000)

.code

/* PSLIST_ENTRY NTAPI RtlInterlockedPushEntrySList(PSLIST_HEADER SListHead, PSLIST_ENTRY SListEntry) */
PUBLIC _RtlInterlockedPushEntrySList@8
FUNC _RtlInterlockedPushEntrySList@8
    FPO 0, 2, 2, 2, 0, FRAME_FPO
    push ebx
    push ebp
    mov ebp, [esp + 12]
    mov ebx, [esp + 16]
    mov eax, [ebp]
    mov edx, [ebp + 4]
PushRetry:
    mov [ebx], eax
    lea ecx, [edx + DEPTH_AND_SEQUENCE_ONE]
    lock cmpxchg8b qword ptr [ebp]
    jnz PushRetry
    pop ebp
    pop ebx
    ret 8
ENDFUNC

/*
 * PSLIST_ENTRY NTAPI RtlInterlockedPopEntrySList(PSLIST_HEADER SListHead)
 *
 * Another thread can pop and free the first entry before its link is read. The
 * kernel (KiCheckForSListFault) compares eax and edx with the header in ebp and
 * continues such a fault at the Resume label.
 */
PUBLIC _RtlInterlockedPopEntrySList@4
PUBLIC _ExpInterlockedPopEntrySListResume@0
PUBLIC _ExpInterlockedPopEntrySListFault@0
PUBLIC _ExpInterlockedPopEntrySListEnd@0
FUNC _RtlInterlockedPopEntrySList@4
    FPO 0, 1, 2, 2, 0, FRAME_FPO
    push ebx
    push ebp
    mov ebp, [esp + 12]
GLOBAL_LABEL _ExpInterlockedPopEntrySListResume@0
    mov eax, [ebp]
    mov edx, [ebp + 4]
PopRetry:
    test eax, eax
    jz PopDone
    lea ecx, [edx - 1]
GLOBAL_LABEL _ExpInterlockedPopEntrySListFault@0
    mov ebx, [eax]
    lock cmpxchg8b qword ptr [ebp]
GLOBAL_LABEL _ExpInterlockedPopEntrySListEnd@0
    jnz PopRetry
PopDone:
    pop ebp
    pop ebx
    ret 4
ENDFUNC

/* PSLIST_ENTRY NTAPI RtlInterlockedFlushSList(PSLIST_HEADER SListHead) */
PUBLIC _RtlInterlockedFlushSList@4
FUNC _RtlInterlockedFlushSList@4
    FPO 0, 1, 2, 2, 0, FRAME_FPO
    push ebx
    push ebp
    mov ebp, [esp + 12]
    mov eax, [ebp]
    mov edx, [ebp + 4]
    xor ebx, ebx
FlushRetry:
    test eax, eax
    jz FlushDone
    mov ecx, edx
    and ecx, SEQUENCE_MASK
    lock cmpxchg8b qword ptr [ebp]
    jnz FlushRetry
FlushDone:
    pop ebp
    pop ebx
    ret 4
ENDFUNC

END
