/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The amd64 side of the host kernel runtime a test controls
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The IRQL is CR8 of the calling host thread */
#define HostIrql HostCr8
