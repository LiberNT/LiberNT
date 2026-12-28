/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Initial SYN and SYN-ACK retransmission policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lwip/priv/tcp_priv.h>

void
LibTCPInitialRto(PTCP_PCB pcb)
{
    PCONNECTION_ENDPOINT Connection;
    ULONG InitialRto, Rtt, Attempts;

    C_ASSERT((MAXUSHORT + TCP_SLOW_INTERVAL - 1) / TCP_SLOW_INTERVAL <= MAXSHORT);
    C_ASSERT(TCP_SYNMAXRTX < MAXUCHAR);
    C_ASSERT(TCP_MAXRTX < MAXUCHAR);
    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL);
    ASSERT(pcb->state == CLOSED || pcb->state == SYN_RCVD);
    Connection = pcb->callback_arg;
    if (!Connection)
        return;

    InitialRto = ReadULongAcquire(&Connection->InitialRto);
    Rtt = InitialRto & MAXUSHORT;
    Attempts = InitialRto >> 16;
    if (Rtt && !Attempts)
        Attempts = (pcb->state == SYN_RCVD ? TCP_MAXRTX : TCP_SYNMAXRTX) + 1;
    ASSERT(Attempts <= MAXUCHAR);
    pcb->rto = Rtt ? (s16_t)((Rtt + TCP_SLOW_INTERVAL - 1) / TCP_SLOW_INTERVAL) : pcb->sv;
    pcb->syn_attempts = (u8_t)Attempts;
    ASSERT(pcb->rto > 0);
}
