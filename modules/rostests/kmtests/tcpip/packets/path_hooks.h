/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run the production subflow hooks on the kernel packet link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "mptcp.h"
#include "mptcp_tcp.h"
#define LWIP_HOOK_TCP_UNMATCHED_SYN MpUnmatchedSyn
