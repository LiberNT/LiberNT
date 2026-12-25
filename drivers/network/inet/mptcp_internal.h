/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Core-locked MPTCP connection and subflow ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <lwip/priv/tcp_priv.h>
#include <lwip/mem.h>
#include <string.h>
#include "mptcp.h"
#include "mptcp_tcp.h"

typedef struct _MP_PRIMARY MP_PRIMARY;
typedef struct _MP_PATHS MP_PATHS;

typedef struct
{
    MP_PRIMARY *Root;
    struct tcp_pcb *Pcb;
    u32_t LocalIsn;
    u32_t RemoteIsn;
    u8_t Index;
    u16_t Duplicate;
    MP_MAPPING Span;
} MP_LEG;

struct _MP_PRIMARY
{
    MP_CONNECTION Connection;
    MP_COVERAGE Coverage;
    MP_OPTION Handshake;
    MP_LEG Leg[2];
    MP_PRIMARY *Next;
    MP_PATHS *Paths;
    u8_t Owner;
    u8_t Registered;
    u8_t Reserved;
    u8_t DssReceived;
    u8_t DssSent;
    u8_t Attempted;
    u8_t EofDelivered;
    u16_t BoundPort;
};

MP_LEG *MpLeg(const struct tcp_pcb *Pcb);
void MpInstall(MP_PRIMARY *State, struct tcp_pcb *Pcb, u8_t Index);
MP_PRIMARY *MpLookup(const u8_t *Token);
void MpDetachPath(MP_LEG *Leg);
int MpPathInput(MP_LEG *Leg, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length, const struct pbuf *Packet);
u8_t MpPathLength(MP_LEG *Leg, int Ack);
int MpPathOutput(MP_LEG *Leg, const struct tcp_hdr *Header, const struct pbuf *Packet, MP_OPTION *Output);
const u8_t *MpPayload(const struct pbuf *Packet, u16_t Offset, int CopyData, void **Copy);
