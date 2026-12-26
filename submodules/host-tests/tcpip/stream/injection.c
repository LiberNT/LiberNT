/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream abort after backpressure and nonblocking dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "test.h"

#define NT_SUCCESS(x) ((x) >= 0)
#define STATUS_INSUFFICIENT_RESOURCES (-2)
#define STATUS_CONNECTION_ABORTED (-3)
#define STATUS_CONNECTION_RESET (-4)
#define ERR_ABRT (-13)
#define ERR_CLSD (-15)
#define ERR_MEM (-1)
#define ERR_INPROGRESS (-5)
#define TCP_WRITE_FLAG_COPY 1
#define min(x, y) ((x) < (y) ? (x) : (y))
#define ExAllocatePoolWithTag(p, n, t) malloc(n)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define _In_
#define _In_reads_bytes_opt_(n)
#define WFP_SHIM_STREAM_SEND 1
#define WFP_SHIM_STREAM_ABORT 2
#define WFP_SHIM_STREAM_DISCONNECT 4
#define tcp_sndbuf(p) ((p)->Space)
#define tcp_shutdown(p, r, w) (++Fins, ERR_OK)
#define tcp_arg(p, v) ((void)(p))
#define tcp_output(p) ((void)(p))
#define TCPTranslateError(e) (e)
#define tcp_write(p, data, n, flags) ((p)->Space -= (n), ERR_OK)
#define tcpip_callback(f, c) (++BlockingPosts, ERR_MEM)

static unsigned Fins, BlockingPosts, Attempts, Completions, Aborts, SendEvents;
static void *InjectionContext;

static err_t tcpip_try_callback(void (*Callback)(PVOID), PVOID Context)
{
    ASSERT(Callback != NULL);
    ++Attempts;
    if (Attempts == 1)
        return ERR_MEM;
    InjectionContext = Context;
    return ERR_OK;
}

#include "inject.c"

void LibTCPWfpInjectCallback(PVOID Context)
{
    ASSERT(Context == InjectionContext);
}

BOOLEAN LibTCPWfpDetachEnded(PCONNECTION_ENDPOINT Socket, PTCP_PCB Pcb)
{
    ASSERT(Socket->SocketContext == Pcb && !Socket->WfpReceiveFinHeld);
    return FALSE;
}

void LibTCPRetrySend(PTCP_PCB Pcb)
{
    ASSERT(FALSE);
}

void LibTCPWfpEndConnection(PCONNECTION_ENDPOINT Context, err_t Error)
{
    ASSERT(Context && Error == ERR_CLSD);
}

err_t TCPSendEventHandler(PVOID Context, u16_t Space)
{
    ASSERT(Context);
    UNREFERENCED_PARAMETER(Space);
    ++SendEvents;
    return ERR_OK;
}

void StreamAbort(PCONNECTION_ENDPOINT Socket, PTCP_PCB Pcb, NTSTATUS Status)
{
    ASSERT(Socket->SocketContext == Pcb);
    ASSERT(Status == STATUS_CONNECTION_RESET);
    Socket->SocketContext = NULL;
    ++Aborts;
}

static void OnComplete(PVOID Context, NTSTATUS Status)
{
    ASSERT(Context == &Completions);
    ASSERT(Status == STATUS_SUCCESS);
    ++Completions;
}

int main(void)
{
    CONNECTION_ENDPOINT Socket = {0};
    struct tcp_pcb Pcb = {0};
    PTCP_WFP_INJECTION Request;
    NTSTATUS Status;
    err_t Result;
    const unsigned char Payload = 1;

    InitializeListHead(&Socket.WfpInjectQueue);
    Socket.SocketContext = &Pcb;
    Level = DISPATCH_LEVEL;
    Status = LibTCPWfpInjectStream(1, WFP_SHIM_STREAM_SEND, &Payload, 1, OnComplete, &Completions);
    ASSERT(Status == STATUS_INSUFFICIENT_RESOURCES);
    unsigned Blocked = BlockingPosts;
    if (Blocked)
        fprintf(stderr, "Blocking mailbox post at DISPATCH_LEVEL\n");

    Level = PASSIVE_LEVEL;
    Request = calloc(1, sizeof(*Request));
    ASSERT(Request);
    Request->Flags = WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_ABORT;
    Request->Data = &Payload;
    Request->Length = 1;
    Request->Complete = OnComplete;
    Request->Context = &Completions;
    InsertTailList(&Socket.WfpInjectQueue, &Request->Link);
    Result = StreamPoll(&Socket, &Pcb);
    ASSERT(Result == ERR_OK && !Aborts && !Completions && !SendEvents);
    Pcb.Space = 1;
    Result = StreamPoll(&Socket, &Pcb);
    ASSERT(Aborts == 1 && Completions == 1 && !SendEvents);
    ASSERT(Result == ERR_ABRT);
    ASSERT(!Blocked && Attempts == 1);
    ASSERT(IsListEmpty(&Socket.WfpInjectQueue));
    /* A permitted FIN must follow the last queued injection, even when
     * only the timer can resume the send. */
    Socket.SocketContext = &Pcb;
    Socket.SendShutdown = Socket.WfpSendFinHeld = Socket.WfpSendFinQueued = TRUE;
    Request = calloc(1, sizeof(*Request));
    ASSERT(Request);
    Request->Flags = WFP_SHIM_STREAM_SEND;
    Request->Data = &Payload;
    Request->Length = 1;
    Request->Complete = OnComplete;
    Request->Context = &Completions;
    InsertTailList(&Socket.WfpInjectQueue, &Request->Link);
    Result = StreamPoll(&Socket, &Pcb);
    ASSERT(Result == ERR_OK && Fins == 0 && Completions == 1);
    Pcb.Space = 1;
    Result = StreamPoll(&Socket, &Pcb);
    ASSERT(Result == ERR_OK && Fins == 1 && Completions == 2);
    ASSERT(!Socket.WfpSendFinQueued && !Socket.WfpSendFinHeld);
    ASSERT(Socket.SocketContext == &Pcb && IsListEmpty(&Socket.WfpInjectQueue));
    return 0;
}
