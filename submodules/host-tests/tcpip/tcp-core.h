/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the lwIP TCP core needs from the driver around it, for one link
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/network/tcpip/ip/precomp.h"
#include <lwip/priv/tcp_priv.h>
#include <lwip/inet_chksum.h>
#include <lwip/ip.h>
#include <lwip/sys.h>
#include LWIP_HOOK_FILENAME
#include <hostrt.h>

struct ip_globals ip_data;
static struct netif Link;
static sys_prot_t Protected;

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }
int MpTcpCoreHeld(void) { return TRUE; }
u16_t LibIP4PathMtu(const struct tcp_pcb *Pcb, struct netif *Interface) { return Interface->mtu; }
void LibTCPConfirmV4(const struct tcp_pcb *Pcb, const struct pbuf *Packet) { }
err_t LibTCPWfpInPacket(struct tcp_pcb *Pcb, struct tcp_hdr *Header) { return ERR_OK; }
err_t LibTCPJoinOnly(void *Context, struct tcp_pcb *Child, err_t Error) { return ERR_VAL; }
u32_t sys_now(void) { return 1; }
ULONG Random(void) { return 1; }
void sys_arch_protect(sys_prot_t *Level) { *Level = ++Protected; }
void sys_arch_unprotect(sys_prot_t Level) { HOST_CHECK(Level == Protected && Protected > 0); Protected--; }
struct netif *ip4_route(const ip4_addr_t *Address) { return &Link; }
struct netif *netif_get_by_index(u8_t Index) { return &Link; }
void tcp_timer_needed(void) { }
