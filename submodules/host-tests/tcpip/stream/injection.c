/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream abort after backpressure and nonblocking dispatch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/stream/inject.c"
#include <hostrt.h>

static unsigned Fins, BlockingPosts, Attempts, Completions, Aborts, SendEvents;
static void *InjectionContext;

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }
NTSTATUS TCPTranslateError(INT8 Error) { return Error == ERR_OK ? STATUS_SUCCESS : STATUS_FILE_CLOSED; }
err_t tcp_shutdown(struct tcp_pcb *Pcb, int Receive, int Send) { HOST_CHECK(!Receive && Send); ++Fins; return ERR_OK; }
void tcp_arg(struct tcp_pcb *Pcb, void *Context) { }
err_t tcp_output(struct tcp_pcb *Pcb) { return ERR_OK; }
err_t tcpip_callback(tcpip_callback_fn Callback, void *Context) { ++BlockingPosts; return ERR_MEM; }

err_t tcp_write(struct tcp_pcb *Pcb, const void *Data, u16_t Size, u8_t Flags)
{
    HOST_CHECK(Size <= tcp_sndbuf(Pcb) && (Flags & TCP_WRITE_FLAG_COPY));
    Pcb->snd_buf -= Size;
    return ERR_OK;
}

err_t tcpip_try_callback(tcpip_callback_fn Callback, void *Context)
{
    HOST_CHECK(Callback != NULL);
    ++Attempts;
    if (Attempts == 1)
        return ERR_MEM;
    InjectionContext = Context;
    return ERR_OK;
}

void LibTCPWfpInjectCallback(PVOID Context)
{
    HOST_CHECK(Context == InjectionContext);
}

BOOLEAN LibTCPWfpDetachEnded(PCONNECTION_ENDPOINT Socket, PTCP_PCB Pcb)
{
    HOST_CHECK(Socket->SocketContext == Pcb && !Socket->WfpReceiveFinHeld);
    return FALSE;
}

void LibTCPRetrySend(PTCP_PCB Pcb)
{
    HOST_CHECK_MSG(FALSE, "a write was put off");
}

void LibTCPWfpEndConnection(PCONNECTION_ENDPOINT Context, err_t Error)
{
    HOST_CHECK(Context && Error == ERR_CLSD);
}

err_t TCPSendEventHandler(PVOID Context, u16_t Space)
{
    HOST_CHECK(Context);
    UNREFERENCED_PARAMETER(Space);
    ++SendEvents;
    return ERR_OK;
}

void StreamAbort(PCONNECTION_ENDPOINT Socket, PTCP_PCB Pcb, NTSTATUS Status)
{
    HOST_CHECK(Socket->SocketContext == Pcb);
    HOST_CHECK(Status == STATUS_CONNECTION_RESET);
    Socket->SocketContext = NULL;
    ++Aborts;
}

static void OnComplete(PVOID Context, NTSTATUS Status)
{
    HOST_CHECK(Context == &Completions);
    HOST_CHECK(Status == STATUS_SUCCESS);
    ++Completions;
}

int main(void)
{
    static CONNECTION_ENDPOINT Socket;
    struct tcp_pcb Pcb = {0};
    PTCP_WFP_INJECTION Request;
    NTSTATUS Status;
    err_t Result;
    const unsigned char Payload = 1;

    InitializeListHead(&Socket.WfpInjectQueue);
    Socket.SocketContext = &Pcb;
    KfRaiseIrql(DISPATCH_LEVEL);
    Status = LibTCPWfpInjectStream(1, WFP_SHIM_STREAM_SEND, &Payload, 1, OnComplete, &Completions);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(!BlockingPosts, "a post that can wait at DISPATCH_LEVEL");
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    KeLowerIrql(PASSIVE_LEVEL);
    Request = ExAllocatePoolZero(NonPagedPool, sizeof(*Request), PACKET_BUFFER_TAG);
    HOST_CHECK(Request);
    Request->Flags = WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_ABORT;
    Request->Data = &Payload;
    Request->Length = 1;
    Request->Complete = OnComplete;
    Request->Context = &Completions;
    InsertTailList(&Socket.WfpInjectQueue, &Request->Link);
    Result = StreamPoll(&Socket, &Pcb);
    HOST_CHECK(Result == ERR_OK && !Aborts && !Completions && !SendEvents);
    Pcb.snd_buf = 1;
    Result = StreamPoll(&Socket, &Pcb);
    HOST_CHECK(Aborts == 1 && Completions == 1 && !SendEvents);
    HOST_CHECK(Result == ERR_ABRT);
    HOST_CHECK(!BlockingPosts && Attempts == 1);
    HOST_CHECK(IsListEmpty(&Socket.WfpInjectQueue));
    /* A permitted FIN must follow the last queued injection, even when
     * only the timer can resume the send. */
    Socket.SocketContext = &Pcb;
    Socket.SendShutdown = Socket.WfpSendFinHeld = Socket.WfpSendFinQueued = TRUE;
    Request = ExAllocatePoolZero(NonPagedPool, sizeof(*Request), PACKET_BUFFER_TAG);
    HOST_CHECK(Request);
    Request->Flags = WFP_SHIM_STREAM_SEND;
    Request->Data = &Payload;
    Request->Length = 1;
    Request->Complete = OnComplete;
    Request->Context = &Completions;
    InsertTailList(&Socket.WfpInjectQueue, &Request->Link);
    Result = StreamPoll(&Socket, &Pcb);
    HOST_CHECK(Result == ERR_OK && Fins == 0 && Completions == 1);
    Pcb.snd_buf = 1;
    Result = StreamPoll(&Socket, &Pcb);
    HOST_CHECK(Result == ERR_OK && Fins == 1 && Completions == 2);
    HOST_CHECK(!Socket.WfpSendFinQueued && !Socket.WfpSendFinHeld);
    HOST_CHECK(Socket.SocketContext == &Pcb && IsListEmpty(&Socket.WfpInjectQueue));
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
