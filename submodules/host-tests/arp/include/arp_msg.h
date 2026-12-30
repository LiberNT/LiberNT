/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fallback message ID definitions for arp.c when arp_msg.h is not generated
 * COPYRIGHT:   Copyright 2026 John Fabienke <jfabienke@arqitekta.com>
 */

#ifndef ARP_MSG_H_HOST_FALLBACK
#define ARP_MSG_H_HOST_FALLBACK

#define MSG_ARP_SYNTAX         10000
#define MSG_ARP_BAD_IP_ADDRESS 10001
#define MSG_ARP_BAD_ARGUMENT   10002
#define MSG_ARP_INTERFACE      10003
#define MSG_ARP_NO_MEMORY      10004
#define MSG_ARP_OTHER          10005
#define MSG_ARP_INVALID        10006
#define MSG_ARP_DYNAMIC        10007
#define MSG_ARP_STATIC         10008
#define MSG_ARP_ENTRY_FORMAT   10009
#define MSG_ARP_NO_ENTRIES     10010

#endif
