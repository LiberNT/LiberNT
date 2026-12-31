/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM64 interlocked singly linked lists
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <asm.h>
#include <ksarm64.h>

/*
 * The header holds the depth and sequence (+0) and the first entry (+8). The
 * exclusive monitor detects every change, so no operation has to count up the
 * sequence. A store between the exclusive pair could clear the monitor when
 * the entry shares its granule with the header, so a push links the entry
 * first.
 */

    .text
    .align 4

    .global RtlInterlockedPushEntrySList
    .global ExpInterlockedPushEntrySList
    .seh_proc RtlInterlockedPushEntrySList
RtlInterlockedPushEntrySList:
ExpInterlockedPushEntrySList:
    .seh_endprologue
    ldr     x9, [x0, #8]
1:
    str     x9, [x1]
2:
    ldaxp   x8, x10, [x0]
    cmp     x10, x9
    b.ne    3f
    add     x8, x8, #1
    stlxp   w11, x8, x1, [x0]
    cbnz    w11, 2b
    dmb     ish
    mov     x0, x9
    ret
3:
    mov     x9, x10
    b       1b
    .seh_endproc

    .global RtlInterlockedPushListSList
    .seh_proc RtlInterlockedPushListSList
RtlInterlockedPushListSList:
    .seh_endprologue
    ldr     x9, [x0, #8]
1:
    str     x9, [x2]
2:
    ldaxp   x8, x10, [x0]
    cmp     x10, x9
    b.ne    3f
    add     x8, x8, w3, uxtw
    stlxp   w11, x8, x1, [x0]
    cbnz    w11, 2b
    dmb     ish
    mov     x0, x9
    ret
3:
    mov     x9, x10
    b       1b
    .seh_endproc

/*
 * Another thread can pop and free the first entry before its link is read. The
 * trap handler then continues at the Resume label (KiArm64RestartEntryPop) and
 * needs the header in x0 there.
 */
    .global RtlInterlockedPopEntrySList
    .global ExpInterlockedPopEntrySList
    .global ExpInterlockedPopEntrySListResume
    .global ExpInterlockedPopEntrySListFault
    .global ExpInterlockedPopEntrySListEnd
    .seh_proc RtlInterlockedPopEntrySList
RtlInterlockedPopEntrySList:
ExpInterlockedPopEntrySList:
    .seh_endprologue
ExpInterlockedPopEntrySListResume:
    ldaxp   x8, x9, [x0]
    cbz     x9, 1f
    sub     x8, x8, #1
ExpInterlockedPopEntrySListFault:
    ldr     x10, [x9]
    stlxp   w11, x8, x10, [x0]
ExpInterlockedPopEntrySListEnd:
    cbnz    w11, ExpInterlockedPopEntrySListResume
1:
    dmb     ish
    mov     x0, x9
    ret
    .seh_endproc

    .global RtlInterlockedFlushSList
    .global ExpInterlockedFlushSList
    .seh_proc RtlInterlockedFlushSList
RtlInterlockedFlushSList:
ExpInterlockedFlushSList:
    .seh_endprologue
1:
    ldaxp   x8, x9, [x0]
    stlxp   w10, xzr, xzr, [x0]
    cbnz    w10, 1b
    dmb     ish
    mov     x0, x9
    ret
    .seh_endproc

/* EOF */
