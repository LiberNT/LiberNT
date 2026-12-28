/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of a sent TCP stream that waits for a stream filter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

BOOLEAN LibTCPWfpEndSend(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, BOOLEAN Blocked, BOOLEAN Close);
VOID LibTCPWfpLinger(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb);
VOID LibTCPRetrySend(PTCP_PCB pcb);
