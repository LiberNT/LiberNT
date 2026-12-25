/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Received TCP data a stream filter keeps outlives the PCB and never gets a hole
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wfp-glue.h"

/* The program has ended, the filter keeps the peer's end and lwIP lets TIME_WAIT run out */
static void HeldPastTimeWait(int Release)
{
    static const char Data[] = "held";
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, TIME_WAIT);
    struct lwip_callback_msg Message;

    Connection.SendShutdown = TRUE;
    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_OK);
    HOST_CHECK(ClassifiedFlags == WFP_SHIM_STREAM_DISCONNECT);
    HOST_CHECK(!Connection.ReceiveShutdown);
    HOST_CHECK(Ends == 0);

    tcp_ticks += 2 * TCP_MSL / TCP_SLOW_INTERVAL + 1;
    tcp_slowtmr();
    HOST_CHECK(tcp_tw_pcbs == NULL);
    HOST_CHECK_MSG(Connection.SocketContext == NULL, "the connection still points to the PCB lwIP has freed");
    if (Connection.SocketContext != NULL)
        return;

    if (Release)
    {
        Inject(&Connection, 0, Data, sizeof(Data));
        HOST_CHECK(Completed == 1);
        HOST_CHECK(CompletedStatus == STATUS_SUCCESS);
        HOST_CHECK(Queued(&Connection) == sizeof(Data));
        HOST_CHECK(RecvEvents == 1);
        HOST_CHECK(!Connection.ReceiveShutdown);
        HOST_CHECK(Ends == 0);
        Inject(&Connection, WFP_SHIM_STREAM_DISCONNECT, NULL, 0);
        HOST_CHECK(Completed == 1);
        HOST_CHECK(CompletedStatus == STATUS_SUCCESS);
        HOST_CHECK(Connection.ReceiveShutdown);
        HOST_CHECK(Connection.ReceiveShutdownStatus == STATUS_SUCCESS);
        HOST_CHECK(Queued(&Connection) == sizeof(Data));
        HOST_CHECK(Ends == 1);
        HOST_CHECK(EndError == ERR_CLSD);
        LibTCPEmptyQueue(&Connection);
    }
    else
    {
        Message.Input.Close.Connection = &Connection;
        Message.Input.Close.Callback = TRUE;
        LibTCPCloseCallback(&Message);
        HOST_CHECK(Message.Output.Close.Error == ERR_OK);
        HOST_CHECK(Ends == 1);
    }

    /* Nothing goes to a connection that is over */
    Inject(&Connection, 0, Data, sizeof(Data));
    HOST_CHECK(Completed == 1);
    HOST_CHECK(CompletedStatus == STATUS_CONNECTION_ABORTED);
    HOST_CHECK(Queued(&Connection) == 0);
    HOST_CHECK(Ends == 1);
}

/* The peer's end is kept first and the program ends afterwards, so the last ACK frees the PCB */
static void HeldPastLastAck(ULONG ReleaseFlags, NTSTATUS Expected, err_t ExpectedEnd)
{
    static const char Data[] = "held";
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, CLOSE_WAIT);
    struct lwip_callback_msg Message;

    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_OK);
    HOST_CHECK(Connection.SocketContext == Pcb);
    HOST_CHECK(!Connection.ReceiveShutdown);

    Answer = WfpShimStreamPermit;
    Message.Input.Shutdown.Connection = &Connection;
    Message.Input.Shutdown.shut_rx = FALSE;
    Message.Input.Shutdown.shut_tx = TRUE;
    LibTCPShutdownCallback(&Message);
    HOST_CHECK(Message.Output.Shutdown.Error == ERR_OK);
    HOST_CHECK(Connection.SendShutdown);
    HOST_CHECK(Pcb->state == LAST_ACK);
    HOST_CHECK(Ends == 0);

    /* What tcp_input() does when the ACK of the last FIN arrives */
    InternalErrorEventHandler(Pcb->callback_arg, ERR_CLSD);
    HOST_CHECK_MSG(!Connection.ReceiveShutdown, "the end the filter keeps reached the program");
    HOST_CHECK(Ends == 0);
    HOST_CHECK(RecvEvents == 0);
    ClosePcb(Pcb);

    Inject(&Connection, ReleaseFlags, Data, sizeof(Data));
    HOST_CHECK(Completed == 1);
    HOST_CHECK_MSG(CompletedStatus == STATUS_SUCCESS, "the data the filter gives back was refused with 0x%08x",
                   (unsigned)CompletedStatus);
    HOST_CHECK(Queued(&Connection) == sizeof(Data));
    HOST_CHECK(Connection.ReceiveShutdown);
    HOST_CHECK(Connection.ReceiveShutdownStatus == Expected);
    HOST_CHECK(Ends == 1);
    HOST_CHECK(EndError == ExpectedEnd);
    LibTCPEmptyQueue(&Connection);
}

/* Memory runs out at every possible point of a block that takes three queue entries */
static void NoHole(void)
{
    enum { Length = 0xFFFF * 2 + 100 };
    UCHAR *Data = calloc(1, Length);
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, ESTABLISHED);
    int Left;

    if (!Data)
        abort();
    for (Left = 0; Left < 3; Left++)
    {
        AllocationsLeft = Left;
        Inject(&Connection, WFP_SHIM_STREAM_DISCONNECT, Data, Length);
        HOST_CHECK(Completed == 1);
        HOST_CHECK(CompletedStatus == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK_MSG(Queued(&Connection) == 0, "%u of %u bytes stayed in the stream", Queued(&Connection), Length);
        HOST_CHECK(!Connection.ReceiveShutdown);
        LibTCPEmptyQueue(&Connection);
        HOST_CHECK(Entries == 0);
    }

    AllocationsLeft = 3;
    Inject(&Connection, 0, Data, Length);
    HOST_CHECK(Completed == 1);
    HOST_CHECK(CompletedStatus == STATUS_SUCCESS);
    HOST_CHECK(Queued(&Connection) == Length);
    LibTCPEmptyQueue(&Connection);
    HOST_CHECK(Entries == 0);
    free(Data);
    ClosePcb(Pcb);
}

/* A segment there is no memory for stays with lwIP, without having been shown to the filter */
static void RefusedSegment(int Pieces, int Left, int NoPool)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, ESTABLISHED);
    struct pbuf *Packet = pbuf_alloc(PBUF_RAW, 100, PBUF_RAM);

    if (!Packet)
        abort();
    if (Pieces > 1)
        pbuf_cat(Packet, pbuf_alloc(PBUF_RAW, 100, PBUF_RAM));
    Answer = WfpShimStreamPermit;
    AllocationsLeft = Left;
    PoolEmpty = NoPool;
    HOST_CHECK_MSG(InternalRecvEventHandler(&Connection, Pcb, Packet, ERR_OK) == ERR_MEM,
                   "a segment of %d pieces went on with %d allocations", Pieces, Left);
    HOST_CHECK_MSG(Classified == 0, "the filter saw a segment that comes again");
    HOST_CHECK_MSG(Queued(&Connection) == 0, "the segment passed the filter by");
    PoolEmpty = FALSE;
    if (Queued(&Connection) == 0)
    {
        HOST_CHECK(Entries == 0);
        AllocationsLeft = -1;
        HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, Packet, ERR_OK) == ERR_OK);
        HOST_CHECK(Classified == 1);
        HOST_CHECK(Queued(&Connection) == Packet->tot_len);
    }
    LibTCPEmptyQueue(&Connection);
    HOST_CHECK(Entries == 0);
    ClosePcb(Pcb);
}

static void RetryReceive(void)
{
    static const char Data[] = "last";
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, TIME_WAIT);

    Connection.SendShutdown = TRUE;
    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, NULL, ERR_OK) == ERR_OK);
    HOST_CHECK(!Connection.SocketContext && Connection.WfpReceiveFinHeld);
    RetryFin(&Connection, 0, Data, sizeof(Data));
    HOST_CHECK(Queued(&Connection) == sizeof(Data) && RecvEvents == 1);
    HOST_CHECK(Connection.ReceiveShutdown && Connection.ReceiveShutdownStatus == STATUS_SUCCESS);
    LibTCPEmptyQueue(&Connection);
    HOST_CHECK(Entries == 0);
    ClosePcb(Pcb);
}

/* The filter drops the connection when the peer sends data or ends: the PCB is gone and the program is told once */
static void DropReceive(int End, int SendEnded)
{
    CONNECTION_ENDPOINT Connection;
    struct tcp_pcb *Pcb = Open(&Connection, SendEnded ? TIME_WAIT : ESTABLISHED);
    struct pbuf *Segment = End ? NULL : pbuf_alloc(PBUF_RAW, 100, PBUF_RAM);

    Connection.SendShutdown = SendEnded;
    Answer = WfpShimStreamDrop;
    HOST_CHECK(InternalRecvEventHandler(&Connection, Pcb, Segment, ERR_OK) == ERR_ABRT);
    HOST_CHECK(Classified == 1);
    HOST_CHECK(Ends == 1 && EndError == ERR_RST && RecvEvents == 0);
    HOST_CHECK(Connection.SocketContext == NULL && Connection.References == 1);
    HOST_CHECK(Connection.ReceiveShutdown && Connection.ReceiveShutdownStatus == STATUS_CONNECTION_RESET);
    HOST_CHECK(Connection.SendShutdown && !Connection.WfpReceiveFinHeld);
    HOST_CHECK(Entries == 0 && IsListEmpty(&Connection.PacketQueue));
    HOST_CHECK(tcp_active_pcbs == NULL && tcp_tw_pcbs == NULL);
}

int main(void)
{
    RetryReceive();
    DropReceive(FALSE, FALSE);
    DropReceive(TRUE, FALSE);
    DropReceive(TRUE, TRUE);
    HeldPastTimeWait(TRUE);
    HeldPastTimeWait(FALSE);
    HeldPastLastAck(WFP_SHIM_STREAM_DISCONNECT, STATUS_SUCCESS, ERR_CLSD);
    HeldPastLastAck(WFP_SHIM_STREAM_ABORT, STATUS_CONNECTION_RESET, ERR_ABRT);
    NoHole();
    RefusedSegment(1, 0, FALSE);
    RefusedSegment(2, 0, FALSE);
    RefusedSegment(2, 1, FALSE);
    RefusedSegment(2, -1, TRUE);
    return HOST_CHECK_DONE();
}
