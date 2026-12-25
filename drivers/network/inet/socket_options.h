/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared IPv4 and IPv6 group membership control
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <tcpip_undoc.h>

NTSTATUS InetChangeMembership(PVOID Owner, PIP_MEMBERSHIP_REQUEST Request);
