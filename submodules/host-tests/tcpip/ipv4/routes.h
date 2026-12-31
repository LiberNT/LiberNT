/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The interfaces and next hops that the IPv4 routing tests share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/network/tcpip/ip/precomp.h"
#include <nldef.h>
#include <hostrt.h>

/* Blocks of the pool that are in use */
#define Allocations (HostPoolAllocations - HostPoolFrees)

extern NEIGHBOR_CACHE_ENTRY Hops[4];
extern ULONG References, Changes;
