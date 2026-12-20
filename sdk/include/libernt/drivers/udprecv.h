/*
 * PROJECT:     LiberNT TCP/IP
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel-only request that sizes the receive queue of a UDP address object
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _LIBERNT_UDPRECV_H_
#define _LIBERNT_UDPRECV_H_

/* IOCTL_TCP_SET_INFORMATION_EX id, IN: ULONG receive window in bytes; tcpip refuses it from user mode */
#define AO_OPTION_UDP_RECEIVE_WINDOW    0x00010001

#endif /* _LIBERNT_UDPRECV_H_ */
