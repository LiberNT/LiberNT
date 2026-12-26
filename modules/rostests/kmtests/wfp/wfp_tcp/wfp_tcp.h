/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform stream test declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#ifndef _KMTEST_WFP_TCP_H_
#define _KMTEST_WFP_TCP_H_

#define IOCTL_WFPTCP_SETUP     1
#define IOCTL_WFPTCP_CONNECTED 2
#define IOCTL_WFPTCP_EXCHANGED 3
#define IOCTL_WFPTCP_CLOSED    4
#define IOCTL_WFPTCP_TEARDOWN  5
#define IOCTL_WFPTCP_SHUTDOWN  6
#define IOCTL_WFPTCP_PROXY     7
#define IOCTL_WFPTCP_PROXIED   8
#define IOCTL_WFPTCP_PROXY_DEFER 9
#define IOCTL_WFPTCP_DEFERRED  10

#define IOCTL_WFPTCP_ARM_CLONE   11
#define IOCTL_WFPTCP_CHECK_CLONE 12
#define IOCTL_WFPTCP_PROXY_CLONE 13
#define IOCTL_WFPTCP_CLONED      14

#define IOCTL_WFPTCP_HOLD_DATA   15
#define IOCTL_WFPTCP_HOLD_ALL    16
#define IOCTL_WFPTCP_HELD        17
#define IOCTL_WFPTCP_RELEASE     18
#define IOCTL_WFPTCP_RELEASE_LATE 19
#define IOCTL_WFPTCP_RELEASED    20
#define IOCTL_WFPTCP_FLOOD       21
#define IOCTL_WFPTCP_FLOODED     22
#define IOCTL_WFPTCP_HOLD_SEND   23
#define IOCTL_WFPTCP_HOLD_SEND_DATA 24
#define IOCTL_WFPTCP_GONE        25
#define IOCTL_WFPTCP_ARM_DROP    26
#define IOCTL_WFPTCP_DROPPED     27

#define WFPTCP_DROP_SEND_DATA    0
#define WFPTCP_DROP_SEND_END     1
#define WFPTCP_DROP_RECEIVE_DATA 2
#define WFPTCP_DROP_RECEIVE_END  3
#define WFPTCP_DROP_TERMINATING  0x10

#define WFPTCP_FLOOD_BLOCKS      32
#define WFPTCP_FLOOD_BLOCK_SIZE  0x10000
#define WFPTCP_FLOOD_BYTE(Offset) ((unsigned char)((Offset) ^ ((Offset) >> 8) ^ ((Offset) >> 16)))

#define WFPTCP_SERVER_PORT 47341

#endif
