/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     TCP input hooks for the wire tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "test-hooks.h"
#include "mptcp.h"
#define LWIP_HOOK_TCP_UNMATCHED_SYN MpUnmatchedSyn
