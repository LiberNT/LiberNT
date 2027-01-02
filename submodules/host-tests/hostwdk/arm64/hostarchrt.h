/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARM64 side of the host kernel runtime a test controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The IRQL is in the processor block of the calling host thread */
PUCHAR HostCurrentIrql(VOID);
#define HostIrql (*HostCurrentIrql())
