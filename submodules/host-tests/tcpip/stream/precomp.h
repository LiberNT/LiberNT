/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bindings for the TCP timer translation unit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>
#include <lwip/priv/tcp_priv.h>

typedef uint32_t ULONG;
typedef struct tcp_pcb *PTCP_PCB;
typedef struct { ULONG InitialRto; } CONNECTION_ENDPOINT, *PCONNECTION_ENDPOINT;
#define MAXUCHAR UINT8_MAX
#define MAXUSHORT UINT16_MAX
#define MAXSHORT INT16_MAX
#define C_ASSERT(e) _Static_assert(e, #e)
#define ASSERT(e) LWIP_ASSERT(#e, e)
#define LibTCPCoreHeld() 1
#define ReadULongAcquire(p) (*(p))
