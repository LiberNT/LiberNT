/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel snapshot of one multipath connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdint.h>

#define IOCTL_LIBERNT_MPTCP_QUERY _TCP_CTL_CODE(0x814, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define LIBERNT_MPTCP_PATHS 4

typedef struct _MP_PATH_INFO
{
    uint8_t Local[16];
    uint8_t Remote[16];
    uint16_t LocalPort;
    uint16_t RemotePort;
    uint8_t Id;
    uint8_t Ipv6;
    uint8_t Retries;
    uint16_t Mss;
    uint32_t Rto;
    uint32_t Rtt;
    uint32_t RttVariance;
    uint32_t Cwnd;
    uint32_t Ssthresh;
    uint32_t Unacked;
} MP_PATH_INFO;

typedef struct _MP_SOCKET_INFO
{
    uint64_t SendNext;
    uint64_t SendUna;
    uint64_t ReceiveNext;
    uint64_t Sent;
    uint64_t Received;
    uint64_t Acked;
    uint32_t Token;
    uint8_t Established;
    uint8_t Checksum;
    uint8_t Count;
    uint8_t Announced;
    uint8_t Accepted;
    MP_PATH_INFO Paths[LIBERNT_MPTCP_PATHS];
} MP_SOCKET_INFO;
