/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream injection, send backpressure and poll callbacks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "stream.h"
#include "../lwip_glue/wfpreceive.h"
#include "../lwip_glue/wfpsend.h"

void
LibTCPWfpCompleteInjection(PTCP_WFP_INJECTION Injection, NTSTATUS Status)
{
    PWFP_SHIM_COMPLETE Complete = Injection->Complete;
    PVOID Context = Injection->Context;

    ASSERT(Complete != NULL);
    ExFreePoolWithTag(Injection, PACKET_BUFFER_TAG);
    Complete(Context, Status);
}

VOID
LibTCPWfpFlushInjections(PCONNECTION_ENDPOINT Connection, NTSTATUS Status)
{
    PLIST_ENTRY Entry;

    ASSERT(!NT_SUCCESS(Status));

    while (!IsListEmpty(&Connection->WfpInjectQueue))
    {
        Entry = RemoveHeadList(&Connection->WfpInjectQueue);
        LibTCPWfpCompleteInjection(CONTAINING_RECORD(Entry, TCP_WFP_INJECTION, Link), Status);
    }
}

static
BOOLEAN
LibTCPWfpFinishSendDisconnect(PCONNECTION_ENDPOINT Connection, PTCP_PCB pcb, PTCP_WFP_INJECTION Injection)
{
    err_t Error;

    ASSERT(LibTCPCoreHeld());
    ASSERT(Connection->SocketContext == pcb);

    ASSERT(!Connection->WfpSendFinHeld || Connection->SendShutdown);
    ASSERT(Injection || Connection->WfpSendFinQueued);

    if (Connection->SendShutdown && !Connection->WfpSendFinHeld)
    {
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
        return TRUE;
    }

    Error = tcp_shutdown(pcb, FALSE, TRUE);
    if (Error != ERR_OK)
    {
        if (Injection)
            LibTCPWfpCompleteInjection(Injection, TCPTranslateError(Error));
        else
            LibTCPRetrySend(pcb);
        return TRUE;
    }

    Connection->SendShutdown = TRUE;
    Connection->WfpSendFinHeld = FALSE;
    Connection->WfpSendFinQueued = FALSE;
    if (Injection)
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
    if (LibTCPWfpDetachEnded(Connection, pcb))
        return FALSE;
    if (!Connection->ReceiveShutdown)
        return TRUE;

    /* The PCB is not ours anymore */
    Connection->SocketContext = NULL;
    tcp_arg(pcb, NULL);
    LibTCPWfpEndConnection(Connection, ERR_CLSD);
    return FALSE;
}

static err_t
LibTCPWfpDrainInjections(PCONNECTION_ENDPOINT Connection)
{
    PTCP_WFP_INJECTION Injection;
    PTCP_PCB pcb = NULL;
    BOOLEAN Wrote = FALSE;
    err_t Error;
    u16_t Chunk;

    ASSERT(LibTCPCoreHeld());

    while (!IsListEmpty(&Connection->WfpInjectQueue))
    {
        pcb = Connection->SocketContext;
        if (pcb == NULL)
        {
            LibTCPWfpFlushInjections(Connection, STATUS_CONNECTION_ABORTED);
            return ERR_CLSD;
        }

        Injection = CONTAINING_RECORD(Connection->WfpInjectQueue.Flink, TCP_WFP_INJECTION, Link);
        ASSERT(Injection->Flags & WFP_SHIM_STREAM_SEND);
        ASSERT(Injection->Offset <= Injection->Length);
        if (Injection->Offset < Injection->Length)
        {
            Chunk = (u16_t)min(min(Injection->Length - Injection->Offset, (ULONG)tcp_sndbuf(pcb)), 0xFFFF);
            if (Chunk == 0)
                break;

            Error = tcp_write(pcb, Injection->Data + Injection->Offset, Chunk, TCP_WRITE_FLAG_COPY);
            if (Error == ERR_MEM)
            {
                LibTCPRetrySend(pcb);
                break;
            }
            if (Error != ERR_OK)
            {
                RemoveEntryList(&Injection->Link);
                LibTCPWfpCompleteInjection(Injection, TCPTranslateError(Error));
                continue;
            }

            Injection->Offset += Chunk;
            Wrote = TRUE;
            continue;
        }

        RemoveEntryList(&Injection->Link);
        if (Injection->Flags & WFP_SHIM_STREAM_ABORT)
        {
            LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
            StreamAbort(Connection, pcb, STATUS_CONNECTION_RESET);
            return ERR_ABRT;
        }
        if (Injection->Flags & WFP_SHIM_STREAM_DISCONNECT)
        {
            if (!LibTCPWfpFinishSendDisconnect(Connection, pcb, Injection))
                return ERR_CLSD;
            continue;
        }
        LibTCPWfpCompleteInjection(Injection, STATUS_SUCCESS);
    }

    pcb = Connection->SocketContext;
    if (Wrote && pcb != NULL)
        tcp_output(pcb);

    if (!pcb)
        return ERR_CLSD;
    if (!IsListEmpty(&Connection->WfpInjectQueue))
        return ERR_INPROGRESS;
    if (Connection->WfpSendFinQueued && !LibTCPWfpFinishSendDisconnect(Connection, pcb, NULL))
        return ERR_CLSD;
    return ERR_OK;
}

NTSTATUS
NTAPI
LibTCPWfpInjectStream(
    _In_ ULONG64 EndpointId,
    _In_ ULONG StreamFlags,
    _In_reads_bytes_opt_(Length) const VOID *Data,
    _In_ ULONG Length,
    _In_ PWFP_SHIM_COMPLETE Complete,
    _In_ PVOID Context)
{
    PTCP_WFP_INJECTION Injection;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Data != NULL || Length == 0);
    ASSERT(Complete != NULL);

    Injection = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Injection), PACKET_BUFFER_TAG);
    if (Injection == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Injection, sizeof(*Injection));
    Injection->EndpointId = EndpointId;
    Injection->Flags = StreamFlags;
    Injection->Data = Data;
    Injection->Length = Length;
    Injection->Complete = Complete;
    Injection->Context = Context;

    if (tcpip_try_callback(LibTCPWfpInjectCallback, Injection) != ERR_OK)
    {
        ExFreePoolWithTag(Injection, PACKET_BUFFER_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    return STATUS_SUCCESS;
}

err_t
StreamPoll(PVOID Context, PTCP_PCB Pcb)
{
    PCONNECTION_ENDPOINT Connection = Context;
    err_t Result;

    ASSERT(LibTCPCoreHeld());
    if (!Connection)
        return ERR_OK;
    ASSERT(Connection->SocketContext == Pcb);
    Result = LibTCPWfpDrainInjections(Connection);
    if (Result == ERR_ABRT)
        return ERR_ABRT;
    if (Result == ERR_OK)
        return TCPSendEventHandler(Connection, tcp_sndbuf(Pcb));
    return ERR_OK;
}
