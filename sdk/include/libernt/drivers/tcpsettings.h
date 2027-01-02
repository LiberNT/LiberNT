/*
 * PROJECT:     LiberNT network
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the Winsock helper sets on a connection of the TCP transport
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

/* IDs of INFO_TYPE_CONNECTION. Each takes a ULONG, unless it says something else */
#define TCP_SET_PROBING 2           /* Whether a silent peer is asked if it is still there */
#define TCP_SET_PROBE_TIMES 3       /* A struct tcp_keepalive */
#define TCP_SET_PROBE_COUNT 4       /* Questions without an answer until the connection is lost */
#define TCP_SET_INITIAL_RTO 5       /* Low word: round trip in ms. High word: number of SYNs. Zero is the default of either */
