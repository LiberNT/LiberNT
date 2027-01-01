/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     x64 interlocked singly linked lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.inc>
#include <ksamd64.inc>

/*
 * The header holds the depth and the sequence in its first half and the first
 * entry in the second. A push counts the sequence up, so that a pop notices an
 * entry that left the list and came back.
 */
#define ENTRY_MASK -16
#define SEQUENCE_MASK -65536
#define HEADER_TYPE 1
#define DEPTH_AND_SEQUENCE_ONE HEX(20001)

.code64

/* PSLIST_ENTRY RtlInterlockedPushEntrySList(PSLIST_HEADER SListHead, PSLIST_ENTRY SListEntry) */
PUBLIC RtlInterlockedPushEntrySList
PUBLIC ExpInterlockedPushEntrySList
FUNC RtlInterlockedPushEntrySList
GLOBAL_LABEL ExpInterlockedPushEntrySList
    push rbx
    .PUSHREG rbx
    .ENDPROLOG

    mov r8, rcx
    mov r9, rdx
    mov rax, [r8]
    mov rdx, [r8 + 8]
    lea rcx, [r9 + HEADER_TYPE]
PushRetry:
    mov r10, rdx
    and r10, ENTRY_MASK
    mov [r9], r10
    lea rbx, [rax + DEPTH_AND_SEQUENCE_ONE]
    lock cmpxchg16b [r8]
    jnz PushRetry

    mov rax, r10
    pop rbx
    ret
ENDFUNC

/*
 * PSLIST_ENTRY RtlInterlockedPopEntrySList(PSLIST_HEADER SListHead)
 *
 * Another thread can pop and free the first entry before its link is read.
 * The kernel continues such a fault at the Resume label, which needs r8.
 */
PUBLIC RtlInterlockedPopEntrySList
PUBLIC ExpInterlockedPopEntrySList
PUBLIC ExpInterlockedPopEntrySListResume
PUBLIC ExpInterlockedPopEntrySListFault
PUBLIC ExpInterlockedPopEntrySListEnd
FUNC RtlInterlockedPopEntrySList
GLOBAL_LABEL ExpInterlockedPopEntrySList
    push rbx
    .PUSHREG rbx
    .ENDPROLOG

    mov r8, rcx
GLOBAL_LABEL ExpInterlockedPopEntrySListResume
    mov rax, [r8]
    mov rdx, [r8 + 8]
PopRetry:
    mov r9, rdx
    and r9, ENTRY_MASK
    jz PopDone
    lea rbx, [rax - 1]
GLOBAL_LABEL ExpInterlockedPopEntrySListFault
    mov rcx, [r9]
    or rcx, HEADER_TYPE
    lock cmpxchg16b [r8]
GLOBAL_LABEL ExpInterlockedPopEntrySListEnd
    jnz PopRetry
PopDone:
    mov rax, r9
    pop rbx
    ret
ENDFUNC

/* PSLIST_ENTRY RtlInterlockedFlushSList(PSLIST_HEADER SListHead) */
PUBLIC RtlInterlockedFlushSList
PUBLIC ExpInterlockedFlushSList
FUNC RtlInterlockedFlushSList
GLOBAL_LABEL ExpInterlockedFlushSList
    push rbx
    .PUSHREG rbx
    .ENDPROLOG

    mov r8, rcx
    mov rax, [r8]
    mov rdx, [r8 + 8]
    mov ecx, HEADER_TYPE
FlushRetry:
    mov r9, rdx
    and r9, ENTRY_MASK
    jz FlushDone
    mov rbx, rax
    and rbx, SEQUENCE_MASK
    lock cmpxchg16b [r8]
    jnz FlushRetry
FlushDone:
    mov rax, r9
    pop rbx
    ret
ENDFUNC

END
