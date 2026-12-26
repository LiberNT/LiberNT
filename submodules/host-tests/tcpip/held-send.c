/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Data a stream filter puts into a sent stream goes out before the end, also after the program closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wfp-glue.h"

#define FLOOD_LENGTH (3 * TCP_SND_BUF + 5)

static UCHAR Flood[FLOOD_LENGTH];
static ULONG Sent, Wrong;
static int Fins;

static int Active(const struct tcp_pcb *Pcb)
{
    const struct tcp_pcb *Entry;

    for (Entry = tcp_active_pcbs; Entry; Entry = Entry->next)
        if (Entry == Pcb)
            return 1;
    return 0;
}

/* Takes what lwIP has queued, as the peer would, and checks it */
static void Take(struct tcp_pcb *Pcb)
{
    struct tcp_seg *Segment;
    u16_t Offset, Header;

    for (Segment = Pcb->unsent; Segment; Segment = Segment->next)
    {
        Header = (u16_t)(Segment->p->tot_len - Segment->len);
        HOST_CHECK(Fins == 0);
        for (Offset = 0; Offset < Segment->len; Offset++, Sent++)
        {
            if (Sent >= FLOOD_LENGTH || pbuf_get_at(Segment->p, (u16_t)(Header + Offset)) != Flood[Sent])
                Wrong++;
        }
        if (TCPH_FLAGS(Segment->tcphdr) & TCP_FIN)
            Fins++;
    }
    tcp_segs_free(Pcb->unsent);
    Pcb->unsent = NULL;
    Pcb->unsent_oversize = 0;
    Pcb->snd_queuelen = 0;
    Pcb->snd_buf = TCP_SND_BUF;
}

static struct tcp_pcb *Start(PCONNECTION_ENDPOINT Connection, enum tcp_state State, int Blocked)
{
    struct tcp_pcb *Pcb = Open(Connection, State);
    ULONG Index;

    for (Index = 0; Index < FLOOD_LENGTH; Index++)
        Flood[Index] = (UCHAR)(Index ^ (Index >> 8));
    Pcb->mss = 1000;
    Pcb->snd_wnd = Pcb->snd_wnd_max = 0xFFFF;
    Answer = Blocked ? WfpShimStreamBlock : WfpShimStreamPermit;
    Sent = Wrong = 0;
    Fins = 0;
    return Pcb;
}

static void Close(PCONNECTION_ENDPOINT Connection)
{
    struct lwip_callback_msg Message;

    Message.Input.Close.Connection = Connection;
    Message.Input.Close.Callback = TRUE;
    LibTCPCloseCallback(&Message);
    HOST_CHECK(Message.Output.Close.Error == ERR_OK);
    HOST_CHECK_MSG(Ends == 1, "the endpoint ended %d times", Ends);
    HOST_CHECK(EndError == ERR_CLSD);
}

static void Shutdown(PCONNECTION_ENDPOINT Connection, int Receive)
{
    struct lwip_callback_msg Message;

    Message.Input.Shutdown.Connection = Connection;
    Message.Input.Shutdown.shut_rx = Receive;
    Message.Input.Shutdown.shut_tx = 1;
    LibTCPShutdownCallback(&Message);
    HOST_CHECK(Message.Output.Shutdown.Error == ERR_OK);
}

static void Queue(ULONG Flags)
{
    PTCP_WFP_INJECTION Injection = calloc(1, sizeof(*Injection));

    if (!Injection)
        abort();
    Injection->Flags = Flags;
    Injection->Complete = Complete;
    LibTCPWfpInjectCallback(Injection);
}

/* The connection has let go of the PCB and of its own reference */
static void Over(PCONNECTION_ENDPOINT Connection)
{
    HOST_CHECK(Connection->SocketContext == NULL);
    HOST_CHECK_MSG(Connection->References == 1, "%d references left", Connection->References);
    HOST_CHECK(Ends == 1);
    HOST_CHECK(IsListEmpty(&Connection->WfpInjectQueue));
    HOST_CHECK(Entries == 0);
}

/* The filter keeps data and end, the program closes, the filter gives both back */
static void CloseHeld(enum tcp_state State, int EndFirst, int PeerEnds)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, State, TRUE);

    if (EndFirst)
        Shutdown(&Connection, FALSE);
    Close(&Connection);
    HOST_CHECK(Classified == 1);
    HOST_CHECK(ClassifiedFlags == (WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT));
    HOST_CHECK_MSG(Pcb->state == State, "state %d became %d while the filter keeps the end", State, Pcb->state);
    HOST_CHECK(Connection.SocketContext == Pcb);
    if (Connection.SocketContext != Pcb)
    {
        ClosePcb(Pcb);
        return;
    }

    if (PeerEnds)
    {
        Answer = WfpShimStreamPermit;
        Pcb->state = CLOSE_WAIT;
        HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_OK);
        HOST_CHECK(Connection.SocketContext == Pcb);
    }

    /* Nobody reads what a filter gives back to the program now */
    Inject(&Connection, 0, Flood, 100);
    HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(Queued(&Connection) == 0);

    Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, 100);
    HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_SUCCESS);
    Take(Pcb);
    HOST_CHECK(Sent == 100 && Wrong == 0 && Fins == 0);
    HOST_CHECK(Connection.SocketContext == Pcb);

    Inject(&Connection, WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT, NULL, 0);
    HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_SUCCESS);
    Take(Pcb);
    HOST_CHECK(Sent == 100 && Fins == 1);
    HOST_CHECK(Pcb->state == (State == CLOSE_WAIT || PeerEnds ? LAST_ACK : FIN_WAIT_1));
    Over(&Connection);
    ClosePcb(Pcb);
}

enum { CLOSE_ONLY, END_THEN_CLOSE, END_BOTH, END_INJECTED };

/* The program ends while injected data still waits for room in the send buffer */
static void EndQueued(enum tcp_state State, int How)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, State, How == END_INJECTED);
    int Rounds;

    Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, FLOOD_LENGTH);
    HOST_CHECK(Completed == 0);
    if (How == END_THEN_CLOSE)
        Shutdown(&Connection, FALSE);
    if (How == END_BOTH)
        Shutdown(&Connection, TRUE);
    else
        Close(&Connection);
    HOST_CHECK_MSG(Pcb->state == State, "the end went out before the data, state %d", Pcb->state);
    HOST_CHECK_MSG(Completed == 0, "the data was given up with %08x", CompletedStatus);
    if (Connection.SocketContext != Pcb || Completed != 0)
    {
        tcp_arg(Pcb, NULL);
        ClosePcb(Pcb);
        return;
    }
    if (How == END_INJECTED)
    {
        Queue(WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT);
        HOST_CHECK(Completed == 0);
    }

    for (Rounds = 0; Rounds < 10 && Connection.SocketContext != NULL; Rounds++)
    {
        HOST_CHECK(Fins == 0);
        Take(Pcb);
        HOST_CHECK(InternalSendEventHandler(&Connection, Pcb, 0) == ERR_OK);
    }
    Take(Pcb);
    HOST_CHECK_MSG(Sent == FLOOD_LENGTH && Wrong == 0, "%u of %u bytes went out, %u wrong", Sent, (unsigned)FLOOD_LENGTH, Wrong);
    HOST_CHECK(Fins == 1);
    HOST_CHECK(Completed == (How == END_INJECTED ? 2 : 1) && CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(Pcb->state == (State == CLOSE_WAIT ? LAST_ACK : FIN_WAIT_1));
    Over(&Connection);
    ClosePcb(Pcb);
}

/* The end only waits, the program goes on receiving */
static void EndSendOnly(void)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, FALSE);
    int Rounds;

    Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, FLOOD_LENGTH);
    Shutdown(&Connection, FALSE);
    for (Rounds = 0; Rounds < 10 && Fins == 0; Rounds++)
    {
        Take(Pcb);
        HOST_CHECK(InternalSendEventHandler(&Connection, Pcb, 0) == ERR_OK);
    }
    HOST_CHECK(Sent == FLOOD_LENGTH && Wrong == 0 && Fins == 1);
    HOST_CHECK(Pcb->state == FIN_WAIT_1);
    HOST_CHECK(Connection.SocketContext == Pcb);
    HOST_CHECK(!Connection.ReceiveShutdown);
    HOST_CHECK(Ends == 0);
    HOST_CHECK(Connection.References == 1);
    ClosePcb(Pcb);
}

/* The connection fails while it waits for the filter */
static void FailHeld(int Injected)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, TRUE);

    Close(&Connection);
    HOST_CHECK(Connection.SocketContext == Pcb);
    if (Connection.SocketContext != Pcb)
    {
        ClosePcb(Pcb);
        return;
    }
    if (Injected)
    {
        Inject(&Connection, WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_ABORT, NULL, 0);
        HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_SUCCESS);
        HOST_CHECK(!Active(Pcb));
    }
    else
    {
        Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, FLOOD_LENGTH);
        HOST_CHECK(Completed == 0);
        InternalErrorEventHandler(&Connection, ERR_RST);
        HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_CONNECTION_ABORTED);
        ClosePcb(Pcb);
    }
    Over(&Connection);
    Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, 100);
    HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_CONNECTION_ABORTED);
}

/* Closing with unread data resets the connection, a credit that is still on the way does not make it unread */
static void CloseUnread(int Credited, int Blocked, int Both)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, Blocked);

    Pcb->rcv_wnd -= 100;
    if (Credited)
    {
        Connection.PendingRecvCredit = 100;
        Connection.CreditFlushQueued = 1;
    }
    if (Both)
        Shutdown(&Connection, TRUE);
    else
        Close(&Connection);
    HOST_CHECK_MSG(Active(Pcb) == Credited, "%s data, the connection was %s", Credited ? "read" : "unread", Active(Pcb) ? "kept" : "reset");
    if (!Active(Pcb))
    {
        Over(&Connection);
        return;
    }
    HOST_CHECK(Pcb->state == (Blocked ? ESTABLISHED : FIN_WAIT_1));
    HOST_CHECK(Connection.PendingRecvCredit == 0);
    if (Blocked)
        Inject(&Connection, WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT, NULL, 0);
    Take(Pcb);
    HOST_CHECK(Fins == 1);
    Over(&Connection);
    ClosePcb(Pcb);
}

/* Memory runs out while nothing is on its way, so no acknowledgement will come */
static void NoMemory(int Closed)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, FALSE);

    Poor = TRUE;
    Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, 100);
    HOST_CHECK(Completed == 0);
    if (Closed)
        Close(&Connection);
    tcp_slowtmr();
    HOST_CHECK(Completed == 0);
    HOST_CHECK(Pcb->unsent == NULL && Pcb->unacked == NULL);

    Poor = FALSE;
    tcp_slowtmr();
    Take(Pcb);
    HOST_CHECK_MSG(Sent == 100 && Wrong == 0, "%u of 100 bytes went out after the shortage", Sent);
    HOST_CHECK(Completed == 1 && CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(Fins == Closed);
    HOST_CHECK(Pcb->poll == NULL);
    if (Closed)
        Over(&Connection);
    else
        HOST_CHECK(Connection.SocketContext == Pcb && Ends == 0);
    if (Completed == 0)
        LibTCPWfpFlushInjections(&Connection, STATUS_CONNECTION_ABORTED);
    ClosePcb(Pcb);
}

static err_t Send(PCONNECTION_ENDPOINT Connection, ULONG Length)
{
    struct lwip_callback_msg Message;

    Message.Input.Send.Connection = Connection;
    Message.Input.Send.Data = Flood + Sent;
    Message.Input.Send.DataLength = Length;
    Message.Input.Send.Flags = 0;
    LibTCPSendCallback(&Message);
    return Message.Output.Send.Error;
}

/* The same for data of the program */
static void NoMemoryToSend(int InFlight)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, FALSE);

    if (InFlight)
        HOST_CHECK(Send(&Connection, 100) == ERR_OK);
    Poor = TRUE;
    HOST_CHECK(Send(&Connection, TCP_SND_BUF / 2) == ERR_INPROGRESS);
    tcp_slowtmr();
    HOST_CHECK_MSG(SendEvents == !InFlight, "%d new tries after the shortage", SendEvents);
    Poor = FALSE;
    Take(Pcb);
    HOST_CHECK(Sent == (InFlight ? 100 : 0));
    HOST_CHECK(Send(&Connection, 100) == ERR_OK);
    Take(Pcb);
    HOST_CHECK(Wrong == 0);
    tcp_slowtmr();
    HOST_CHECK(SendEvents == !InFlight);
    HOST_CHECK(Pcb->poll == NULL);
    ClosePcb(Pcb);
}

/* The filter resets the connection behind its data: lwIP must hear that the PCB is gone */
static void AbortQueued(int Closed)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, Closed);
    err_t Error = ERR_OK;
    int Rounds;

    Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, FLOOD_LENGTH);
    Queue(WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_ABORT);
    if (Closed)
        Close(&Connection);
    HOST_CHECK(Completed == 0);
    HOST_CHECK(Active(Pcb));
    for (Rounds = 0; Rounds < 10 && Active(Pcb); Rounds++)
    {
        HOST_CHECK(Error == ERR_OK);
        Take(Pcb);
        Error = InternalSendEventHandler(&Connection, Pcb, 0);
    }
    HOST_CHECK(!Active(Pcb));
    HOST_CHECK_MSG(Error == ERR_ABRT, "the callback freed the PCB and returned %d", Error);
    HOST_CHECK(Completed == 2 && CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(Fins == 0 && Wrong == 0);
    Over(&Connection);
}

static void RetrySend(void)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, CLOSE_WAIT, TRUE);

    Connection.ReceiveShutdown = TRUE;
    Close(&Connection);
    HOST_CHECK(Connection.WfpLingering && Connection.References == 2);
    RetryFin(&Connection, WFP_SHIM_STREAM_SEND, Flood, 100);
    Take(Pcb);
    HOST_CHECK(Sent == 100 && !Wrong && Fins == 1 && Pcb->state == LAST_ACK);
    HOST_CHECK(!Connection.WfpLingering);
    Over(&Connection);
    ClosePcb(Pcb);
}

/* The filter drops the connection at the program's end, which it may have kept before */
static void DropFin(int ShutdownFirst, int QueuedData)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, TRUE);
    struct lwip_callback_msg Message;

    if (QueuedData)
        Inject(&Connection, WFP_SHIM_STREAM_SEND, Flood, FLOOD_LENGTH);
    Answer = WfpShimStreamDrop;
    if (ShutdownFirst)
    {
        Message.Input.Shutdown.Connection = &Connection;
        Message.Input.Shutdown.shut_rx = FALSE;
        Message.Input.Shutdown.shut_tx = TRUE;
        LibTCPShutdownCallback(&Message);
        HOST_CHECK(Message.Output.Shutdown.Error == ERR_ABRT);
        HOST_CHECK(Connection.ReceiveShutdown && Connection.ReceiveShutdownStatus == STATUS_CONNECTION_ABORTED);
        HOST_CHECK(Ends == 1 && Connection.References == 1);
    }
    Message.Input.Close.Connection = &Connection;
    Message.Input.Close.Callback = TRUE;
    LibTCPCloseCallback(&Message);
    HOST_CHECK(Message.Output.Close.Error == ERR_OK);
    HOST_CHECK(Classified == 1 && ClassifiedFlags == (WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT));
    HOST_CHECK(!Active(Pcb));
    HOST_CHECK(!Connection.WfpLingering && !Connection.WfpSendFinHeld && !Connection.WfpSendFinQueued);
    HOST_CHECK(!QueuedData || (Completed == 1 && CompletedStatus == STATUS_CONNECTION_ABORTED));
    Over(&Connection);
    LibTCPCloseCallback(&Message);
    HOST_CHECK(Ends == 1 && Connection.References == 1);
    if (Active(Pcb))
    {
        LibTCPWfpFlushInjections(&Connection, STATUS_CONNECTION_ABORTED);
        ClosePcb(Pcb);
    }
}

/* The filter drops the connection at data the program sends, at once or when the stack has room for it again */
static void DropData(int Waiting)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, FALSE);
    struct lwip_callback_msg Message;

    Answer = WfpShimStreamDrop;
    if (Waiting)
    {
        SendWaiting = 100;
        HOST_CHECK(InternalSendEventHandler(&Connection, Pcb, 1000) == ERR_ABRT);
        HOST_CHECK(SendEvents == 1);
        SendWaiting = 0;
    }
    else
    {
        Message.Input.Send.Connection = &Connection;
        Message.Input.Send.Data = Flood;
        Message.Input.Send.DataLength = 100;
        Message.Input.Send.Flags = 0;
        LibTCPSendCallback(&Message);
        HOST_CHECK(Message.Output.Send.Error == ERR_ABRT);
    }
    HOST_CHECK(Classified == 1 && ClassifiedFlags == WFP_SHIM_STREAM_SEND);
    HOST_CHECK(!Active(Pcb));
    HOST_CHECK(EndError == ERR_ABRT);
    HOST_CHECK(Connection.SendShutdown && Connection.ReceiveShutdown && Connection.ReceiveShutdownStatus == STATUS_CONNECTION_ABORTED);
    Over(&Connection);
    if (Active(Pcb))
        ClosePcb(Pcb);
}

static void DropWhileLingering(void)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Start(&Connection, ESTABLISHED, TRUE);

    Close(&Connection);
    HOST_CHECK(Connection.References == 2 && Connection.WfpLingering);
    Pcb->state = CLOSE_WAIT;
    Answer = WfpShimStreamDrop;
    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_ABRT);
    HOST_CHECK(!Active(Pcb));
    HOST_CHECK(!Connection.WfpLingering && !Connection.WfpSendFinHeld);
    Over(&Connection);
    if (Active(Pcb))
        ClosePcb(Pcb);
}

int main(void)
{
    int How, State;

    RetrySend();
    DropFin(FALSE, FALSE);
    DropFin(FALSE, TRUE);
    DropFin(TRUE, FALSE);
    DropFin(TRUE, TRUE);
    DropWhileLingering();
    DropData(FALSE);
    DropData(TRUE);
    for (State = 0; State < 2; State++)
    {
        CloseHeld(State ? CLOSE_WAIT : ESTABLISHED, FALSE, FALSE);
        CloseHeld(State ? CLOSE_WAIT : ESTABLISHED, TRUE, FALSE);
        for (How = CLOSE_ONLY; How <= END_INJECTED; How++)
            EndQueued(State ? CLOSE_WAIT : ESTABLISHED, How);
    }
    CloseHeld(ESTABLISHED, FALSE, TRUE);
    CloseHeld(ESTABLISHED, TRUE, TRUE);
    EndSendOnly();
    FailHeld(FALSE);
    FailHeld(TRUE);
    for (State = 0; State < 8; State++)
        CloseUnread(State & 1, (State & 2) != 0, (State & 4) != 0);
    for (State = 0; State < 2; State++)
    {
        NoMemory(State);
        NoMemoryToSend(State);
        AbortQueued(State);
    }
    return HOST_CHECK_DONE();
}
