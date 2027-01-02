/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The instructions of an architecture no host has: the mirrored headers and <hostasmsource.h> call these instead
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* lp64mirror.cmake turns an instruction in a header into one of these calls; hostarch.c has weak defaults */
UCHAR *HostProcessorBlock(ULONG Offset);
VOID HostInstruction(const char *Text);
ULONG64 HostReadInstruction(const char *Text);
LONG _InterlockedAdd(LONG volatile *Addend, LONG Value);
LONG64 _InterlockedAdd64(LONG64 volatile *Addend, LONG64 Value);
