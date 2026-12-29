/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private echo request that names the source address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Requires psdk/ipexport.h and tcpioctl.h. */

typedef struct _ICMP_ECHO_REQUEST_FROM
{
    ICMP_ECHO_REQUEST Request; /* The data and options follow this structure, not this member. */
    IPAddr SourceAddress;
} ICMP_ECHO_REQUEST_FROM, *PICMP_ECHO_REQUEST_FROM;

/* IOCTL_ICMP_ECHO_REQUEST, but the input is an ICMP_ECHO_REQUEST_FROM. */
#define IOCTL_ICMP_ECHO_REQUEST_FROM _TCP_CTL_CODE(0x817, METHOD_BUFFERED, FILE_ANY_ACCESS)
