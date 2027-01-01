/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The IRQL of a source of an architecture no host has, in the processor block of the calling host thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

PUCHAR HostCurrentIrql(VOID);
#define HostIrql (*HostCurrentIrql())
extern _Thread_local BOOLEAN HostInterruptsMasked;
