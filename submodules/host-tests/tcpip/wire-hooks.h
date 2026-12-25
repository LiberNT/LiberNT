/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     TCP input hooks for the wire tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "test-hooks.h"
#include "mptcp.h"
#define LWIP_HOOK_TCP_UNMATCHED_SYN MpUnmatchedSyn
u8_t TestOptionLength(const struct tcp_pcb *Pcb, u8_t Length);
#define LWIP_HOOK_TCP_OUT_TCPOPT_LENGTH TestOptionLength
u32_t *TestOptions(const struct tcp_pcb *Pcb, u32_t *Options);
#define LWIP_HOOK_TCP_OUT_ADD_TCPOPTS(packet, header, pcb, options) TestOptions(pcb, options)
