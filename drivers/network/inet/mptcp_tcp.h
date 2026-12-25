/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Multipath TCP hooks for the primary TCP subflow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <lwip/arch.h>

struct tcp_pcb;
struct tcp_pcb_listen;
struct tcp_hdr;
struct pbuf;

int MpTcpCanHash(void);
int MpTcpCoreHeld(void);
int MpTcpPending(const struct tcp_pcb *Pcb);
int MpTcpConnect(struct tcp_pcb *Pcb);
void MpTcpListen(struct tcp_pcb *Pcb);
int MpTcpListenerMatches(const struct tcp_pcb *Listener, int Multipath);
void MpTcpPassive(struct tcp_pcb_listen *Listener, struct tcp_pcb *Child, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length);
int MpTcpInput(struct tcp_pcb *Pcb, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length, const struct pbuf *Packet);
int MpTcpEstablished(const struct tcp_pcb *Pcb);
u8_t MpTcpAckLength(const struct tcp_pcb *Pcb, u8_t Base);
u8_t MpTcpLength(const struct tcp_pcb *Pcb, u8_t Base);
u32_t *MpTcpOptions(struct pbuf *Packet, const struct tcp_hdr *Header, const struct tcp_pcb *Pcb, u32_t *Options);

#define LWIP_HOOK_TCP_PASSIVE MpTcpPassive
#define LWIP_HOOK_TCP_INPUT MpTcpInput
#define LWIP_HOOK_TCP_ACK_LENGTH MpTcpAckLength
#define LWIP_HOOK_TCP_OUT_TCPOPT_LENGTH MpTcpLength
#define LWIP_HOOK_TCP_OUT_ADD_TCPOPTS MpTcpOptions
#define LWIP_HOOK_TCP_HANDSHAKE_PENDING MpTcpPending
#define LWIP_HOOK_TCP_SEPARATE_FIN MpTcpEstablished
