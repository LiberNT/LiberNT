/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Core-locked MPTCP connection and subflow ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <lwip/priv/tcp_priv.h>
#include <lwip/mem.h>
#include <lwip/sys.h>
#include <string.h>
#include "mptcp.h"
#include "mptcp_tcp.h"

typedef struct _MP_PRIMARY MP_PRIMARY;
typedef struct _MP_PATHS MP_PATHS;

#define MP_PATH_COUNT LIBERNT_MPTCP_PATHS

typedef struct
{
    ip_addr_t Address;
    u16_t Port;
    u8_t Id;
    u8_t Slot;
    u8_t Attempts;
    u16_t Retry;
} MP_TARGET;

typedef struct
{
    ip_addr_t Address;
    u16_t Retry;
    u8_t Attempts;
    u8_t Acked;
    u8_t Id;
    u8_t Managed;
    u8_t Flags;
    u16_t Port;
    u32_t Interface;
    u16_t JoinRetry;
} MP_LOCAL;

typedef struct
{
    MP_PRIMARY *Root;
    struct tcp_pcb *Pcb;
    MP_TRAFFIC Traffic;
    u32_t HighSequence;
    u32_t SampleStart;
    u32_t SampleEnd;
    u32_t Rtt;
    u32_t Deviation;
    u8_t Measuring;
    u32_t LocalIsn;
    u32_t RemoteIsn;
    u8_t Index;
    u16_t Duplicate;
    MP_MAPPING Span;
    struct pbuf *Staged;
    u16_t Filled;
    u8_t Failed;
    MP_OPTION Join;
    MP_OPTION Proof;
    u16_t BoundPort;
    u16_t Retry;
    u8_t Retries;
    u8_t Down;
    u8_t Joined;
    u8_t LocalBackup;
    u32_t Interface;
} MP_LEG;

struct _MP_PRIMARY
{
    MP_CONNECTION Connection;
    MP_POLICY *Policy;
    u8_t Userspace;
    MP_COVERAGE Coverage;
    uint64_t Retransmitted;
    u32_t Retransmits;
    u32_t LastSent;
    u32_t LastReceived;
    u32_t LastAck;
    MP_OPTION Handshake;
    MP_LEG Leg[MP_PATH_COUNT];
    MP_TARGET Remote[MP_PATH_COUNT - 1];
    MP_LOCAL Local[MP_MAX_ENDPOINTS];
    MP_OPTION Signal;
    u8_t SignalLeg;
    u8_t Alive;
    MP_PRIMARY *Next;
    MP_PATHS *Paths;
    u8_t Owner;
    u8_t Registered;
    u8_t Reserved;
    u8_t DssReceived;
    u8_t DssSent;
    u8_t Attempted;
    u8_t EofDelivered;
    u8_t Pinned;
    u8_t Created;
    u8_t Established;
};

MP_POLICY *MpListenerPolicy(const struct tcp_pcb_listen *Listener);
uint64_t MpReceiveSequence(const MP_PRIMARY *State);
MP_LEG *MpLeg(const struct tcp_pcb *Pcb);
void MpInstall(MP_PRIMARY *State, struct tcp_pcb *Pcb, u8_t Index);
MP_PRIMARY *MpLookup(const u8_t *Token);
void MpPathEvent(MP_LEG *Leg, u8_t Kind, const MP_TARGET *Target);
void MpDetachPath(MP_LEG *Leg);
void MpPathSignal(MP_LEG *Leg, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length);
int MpStageMapping(MP_LEG *Leg, MP_CONNECTION *Next, const MP_OPTION *Option, const u8_t *Data, u16_t Size, u32_t Relative, int Fin, MP_MAPPING *Map);
int MpPathInput(MP_LEG *Leg, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length, const struct pbuf *Packet);
u8_t MpPathLength(MP_LEG *Leg, int Ack);
int MpPathOutput(MP_LEG *Leg, const struct tcp_hdr *Header, const struct pbuf *Packet, MP_OPTION *Output);
const u8_t *MpPayload(const struct pbuf *Packet, u16_t Offset, int CopyData, void **Copy);
