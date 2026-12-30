/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IP receive and IPv4 reassembly lifetime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <ip.h>

VOID Ip4StartReassembly(ULONGLONG Limit);
VOID Ip4FlushReassembly(PIP_INTERFACE Interface);
VOID IPDatagramReassemblyTimeout(VOID);
BOOLEAN Ip4Reassemble(PIP_INTERFACE Interface, PIP_PACKET Packet);
BOOLEAN IPTryReceiveTcp(PIP_INTERFACE Interface, PVOID Data, UINT Length);
VOID IPReceive(PIP_INTERFACE Interface, PIP_PACKET Packet);
