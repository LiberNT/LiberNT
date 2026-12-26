/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Multipath TCP hooks for TCP control blocks and connection ownership
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <lwip/arch.h>
#include <libernt/mptcp.h>
#include <lwip/err.h>
#include <lwip/ip_addr.h>

struct tcp_pcb;
struct tcp_pcb_listen;
struct tcp_hdr;
struct pbuf;

int MpTcpCanHash(void);
int MpTcpCoreHeld(void);
int MpTcpPending(const struct tcp_pcb *Pcb);
int MpTcpConnect(struct tcp_pcb *Pcb, int Pinned);
void MpTcpListen(struct tcp_pcb *Pcb);
void MpTcpSetPolicy(struct tcp_pcb *Pcb, MP_POLICY *Policy, int Userspace);
int MpTcpManage(const MP_COMMAND *Command);
int MpTcpListenerMatches(const struct tcp_pcb *Listener, int Multipath);
void MpTcpPassive(struct tcp_pcb_listen *Listener, struct tcp_pcb *Child, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length);
int MpTcpInput(struct tcp_pcb *Pcb, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length, const struct pbuf *Packet);
int MpTcpEstablished(const struct tcp_pcb *Pcb);
void MpTcpSnapshot(const struct tcp_pcb *Pcb, MP_SOCKET_INFO *Info);
u8_t MpTcpAckLength(const struct tcp_pcb *Pcb, u8_t Base);
u8_t MpTcpLength(const struct tcp_pcb *Pcb, u8_t Base);
void MpTcpTimeWait(struct tcp_pcb *Pcb);
void MpTcpSent(const struct tcp_pcb *Pcb, u32_t Seq, u16_t Size);
u32_t *MpTcpOptions(struct pbuf *Packet, const struct tcp_hdr *Header, const struct tcp_pcb *Pcb, u32_t *Options);

int MpTcpSource(struct tcp_pcb *Owner, const ip_addr_t *Remote, ip_addr_t *Local);
int MpTcpAlternate(struct tcp_pcb *Owner, unsigned Position, ip_addr_t *Local, u32_t Interface);
void MpTcpLinkState(const ip_addr_t *Local, int Up);
const ip_addr_t *MpTcpAddress(const struct tcp_pcb *Pcb, int Remote);
u16_t MpTcpPort(const struct tcp_pcb *Pcb, int Remote);
void MpTcpReleasePort(struct tcp_pcb *Child, u16_t Port);
int MpTcpAllowPath(struct tcp_pcb *Owner, struct tcp_pcb *Child);
int MpTcpPromote(struct tcp_pcb *Owner, struct tcp_pcb *Child);
struct tcp_pcb *MpTcpJoin(struct tcp_pcb_listen *Listener, const struct tcp_hdr *Header, u16_t First, const u8_t *Second, u16_t Length);
void MpTcpTimer(struct tcp_pcb *Pcb);
void MpTcpLost(struct tcp_pcb *Pcb);
int MpTcpJoined(const struct tcp_pcb *Pcb);
int MpTcpDataFin(struct tcp_pcb *Pcb, int TcpFin);
err_t MpTcpVerified(struct tcp_pcb *Pcb, struct pbuf **Packet, int Fin);
int MpTcpPaired(const struct tcp_pcb *Pcb);
int MpTcpWrite(struct tcp_pcb *Pcb, const void *Data, u16_t Size, u8_t Flags, err_t *Result);
int MpTcpDeferFin(struct tcp_pcb *Pcb);
int MpTcpIncrease(struct tcp_pcb *Pcb, u32_t Acked);
err_t MpTcpDeliver(struct tcp_pcb *Pcb);
void MpTcpResume(struct tcp_pcb *Pcb);
u16_t MpTcpCredit(struct tcp_pcb *Pcb, u16_t Length);

#define LWIP_HOOK_TCP_JOIN MpTcpJoin
#define LWIP_HOOK_TCP_JOINED MpTcpJoined
#define LWIP_HOOK_TCP_PATH_TIMER MpTcpTimer
#define LWIP_HOOK_TCP_PATH_LOST MpTcpLost
#define LWIP_HOOK_TCP_PATH_WRITE MpTcpWrite
#define LWIP_HOOK_TCP_PATH_DEFER_FIN MpTcpDeferFin
#define LWIP_HOOK_TCP_PATH_INCREASE MpTcpIncrease
#define LWIP_HOOK_TCP_DATA_FIN MpTcpDataFin
#define LWIP_HOOK_TCP_VERIFIED MpTcpVerified
#define LWIP_HOOK_TCP_PATH_PAIRED MpTcpPaired
#define LWIP_HOOK_TCP_PATH_DELIVER MpTcpDeliver
#define LWIP_HOOK_TCP_PATH_RESUME MpTcpResume
#define LWIP_HOOK_TCP_PATH_CREDIT MpTcpCredit
#define LWIP_HOOK_TCP_PASSIVE MpTcpPassive
#define LWIP_HOOK_TCP_INPUT MpTcpInput
#define LWIP_HOOK_TCP_ACK_LENGTH MpTcpAckLength
#define LWIP_HOOK_TCP_OUT_TCPOPT_LENGTH MpTcpLength
#define LWIP_HOOK_TCP_OUT_ADD_TCPOPTS MpTcpOptions
#define LWIP_HOOK_TCP_TIME_WAIT MpTcpTimeWait
#define LWIP_HOOK_TCP_SENT_SEGMENT MpTcpSent
#define LWIP_HOOK_TCP_HANDSHAKE_PENDING MpTcpPending
#define LWIP_HOOK_TCP_SEPARATE_FIN MpTcpEstablished
