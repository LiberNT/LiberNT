/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Use the driver hooks for primary TCP subflows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "test-hooks.h"
#include "mptcp.h"
#include "mptcp_tcp.h"
#define LWIP_HOOK_TCP_UNMATCHED_SYN MpUnmatchedSyn
