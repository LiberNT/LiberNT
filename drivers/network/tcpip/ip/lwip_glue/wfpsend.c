/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of a sent TCP stream that waits for a stream filter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <debug.h>
#include <lwip/tcpip.h>
#include <lwip/priv/tcp_priv.h>

#include "lwip_glue.h"
#include "wfpsend.h"

/* Returns TRUE when the FIN has to wait: a filter keeps it, or data that a filter has put into the stream goes out first */
BOOLEAN
LibTCPWfpEndSend(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, BOOLEAN Blocked, BOOLEAN Close)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL);
    ASSERT(Connection->SocketContext == pcb);
    ASSERT(!Connection->WfpSendFinHeld || Connection->SendShutdown);
    ASSERT(!Connection->WfpSendFinQueued || Connection->WfpSendFinHeld);

    if (Connection->SendShutdown ? !Connection->WfpSendFinHeld : (!Blocked && IsListEmpty(&Connection->WfpInjectQueue)))
        return FALSE;

    /* A close that leaves received data unread resets the connection, which does not wait for anything */
    if (Close && (pcb->refused_data != NULL || pcb->rcv_wnd != TCP_WND_MAX(pcb) || tcp_shutdown(pcb, TRUE, FALSE) != ERR_OK))
    {
        Connection->WfpSendFinHeld = FALSE;
        Connection->WfpSendFinQueued = FALSE;
        return FALSE;
    }

    if (!Connection->SendShutdown)
    {
        Connection->SendShutdown = TRUE;
        Connection->WfpSendFinHeld = TRUE;
        Connection->WfpSendFinQueued = !Blocked;
    }
    return TRUE;
}

/* The program has closed its socket: the endpoint ends now, the connection when its FIN is out or when it fails */
VOID
LibTCPWfpLinger(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb)
{
    ASSERT(LibTCPCoreHeld());
    ASSERT(pcb != NULL);
    ASSERT(Connection->SocketContext == pcb);
    ASSERT(Connection->WfpSendFinHeld);
    ASSERT(!Connection->WfpLingering);

    ReferenceObject(Connection);
    Connection->WfpLingering = TRUE;
    Connection->ReceiveShutdown = TRUE;
    Connection->ReceiveShutdownStatus = STATUS_FILE_CLOSED;
    Connection->WfpReceiveFinHeld = FALSE;

    Connection->SocketContext = NULL;
    TCPFinEventHandler(Connection, ERR_CLSD);
    Connection->SocketContext = pcb;
}

static
err_t
LibTCPPollSend(void *arg, PTCP_PCB pcb)
{
    tcp_poll(pcb, NULL, 0);
    return pcb->sent != NULL ? pcb->sent(arg, pcb, 0) : ERR_OK;
}

/* Memory ran out: without data in flight no acknowledgement will start the next try */
VOID
LibTCPRetrySend(PTCP_PCB pcb)
{
    ASSERT(LibTCPCoreHeld());

    if (pcb->unsent == NULL && pcb->unacked == NULL)
        tcp_poll(pcb, LibTCPPollSend, 1);
}
