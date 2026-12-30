/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream directions end when TCP delivers an injected disconnect
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/netio/wfp/engine.c"
#include "drivers/network/netio/wfp/flow.c"
#include "drivers/network/netio/wfp/packet.c"
#include <hostrt.h>

typedef struct _REQUEST
{
    NET_BUFFER_LIST List;
    NET_BUFFER Buffer;
    PWFP_SHIM_COMPLETE Complete;
    PVOID Context;
    ULONG Callbacks;
    BOOLEAN Ended;
} REQUEST;

static WFP_FLOW Flow;
static WFP_INJECTION Handle;
static REQUEST *Submitting;
static ULONG Classifications;
static BOOLEAN Send, Reject, Hold, Drop;
static UCHAR Bytes[] = {1, 2, 3};

PVOID NTAPI
NdisGetDataBuffer(PNET_BUFFER Buffer, ULONG Length, PVOID Storage, UINT Alignment, UINT Offset)
{
    HOST_CHECK(Buffer == &Submitting->Buffer && Length == sizeof(Bytes));
    return Bytes;
}

static VOID NTAPI
Classify(const FWPS_INCOMING_VALUES0 *Values, const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
         PVOID LayerData, const FWPS_FILTER0 *Filter, UINT64 Context, FWPS_CLASSIFY_OUT0 *Out)
{
    FWPS_STREAM_CALLOUT_IO_PACKET0 *Packet = LayerData;

    HOST_CHECK(Metadata->flowHandle == Flow.Id);
    HOST_CHECK(Filter->action.type != 0);
    HOST_CHECK(Packet->streamData->dataLength == (Submitting ? sizeof(Bytes) : 0));
    ++Classifications;
    Out->actionType = Hold ? FWP_ACTION_BLOCK : FWP_ACTION_PERMIT;
    if (Drop)
    {
        Packet->streamAction = FWPS_STREAM_ACTION_DROP_CONNECTION;
        Out->actionType = FWP_ACTION_NONE;
    }
}

static NTSTATUS NTAPI
Submit(ULONG64 Endpoint, ULONG Flags, const VOID *Data, ULONG Length, PWFP_SHIM_COMPLETE Complete, PVOID Context)
{
    HOST_CHECK(Endpoint == Flow.EndpointId);
    if (Drop)
    {
        HOST_CHECK(Flags & WFP_SHIM_STREAM_ABORT);
        HOST_CHECK(!(Flags & WFP_SHIM_STREAM_DISCONNECT));
        HOST_CHECK(!Length && !Data);
    }
    else
    {
        HOST_CHECK(Flags == (WFP_SHIM_STREAM_DISCONNECT | (Send ? WFP_SHIM_STREAM_SEND : WFP_SHIM_STREAM_PUSH)));
        HOST_CHECK(Length == sizeof(Bytes) && !memcmp(Data, Bytes, sizeof(Bytes)));
    }
    HOST_CHECK(Handle.Pending > 0);
    if (Reject)
        return STATUS_INSUFFICIENT_RESOURCES;
    Submitting->Complete = Complete;
    Submitting->Context = Context;
    return STATUS_SUCCESS;
}

static VOID NTAPI
Completed(HANDLE Context, PNET_BUFFER_LIST List, BOOLEAN Dispatch)
{
    REQUEST *Request = Context;

    HOST_CHECK(List == &Request->List);
    HOST_CHECK(Dispatch == (KeGetCurrentIrql() == DISPATCH_LEVEL));
    HOST_CHECK(Handle.Pending > 0);
    ++Request->Callbacks;
    Request->Ended = Flow.SendEnded && Flow.ReceiveEnded;
}

static NTSTATUS
Inject(REQUEST *Request)
{
    ULONG Flags = Send ? FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT :
                         FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT;
    NTSTATUS Status;

    Submitting = Request;
    NET_BUFFER_LIST_FIRST_NB(&Request->List) = &Request->Buffer;
    NET_BUFFER_DATA_LENGTH(&Request->Buffer) = sizeof(Bytes);
    Status = FwpsStreamInjectAsync0(&Handle, NULL, 0, Flow.Id, 1, FWPS_LAYER_STREAM_V4, Flags, &Request->List, sizeof(Bytes), Completed, Request);
    Submitting = NULL;
    return Status;
}

static VOID
Finish(REQUEST *Request, NTSTATUS Status, BOOLEAN Ended)
{
    HOST_CHECK(Request->Complete != NULL);
    if (Request->Complete)
        Request->Complete(Request->Context, Status);
    HOST_CHECK(Request->Callbacks == 1 && Request->List.Status == Status);
    HOST_CHECK(Request->Ended == Ended);
}

static VOID
Begin(BOOLEAN Sending)
{
    Send = Sending;
    Flow.SendEnded = Flow.ReceiveEnded = FALSE;
    HOST_CHECK(WfpShimClassifyStream(Flow.EndpointId, WFP_SHIM_STREAM_DISCONNECT | (Send ? 0 : WFP_SHIM_STREAM_SEND), NULL, 0) == WfpShimStreamPermit);
    HOST_CHECK(Flow.SendEnded == !Send && Flow.ReceiveEnded == Send);
    Classifications = 0;
}

static VOID
Retry(BOOLEAN Sending, BOOLEAN Immediate)
{
    REQUEST First = {0}, Second = {0}, Late = {0};
    NTSTATUS Status;

    Begin(Sending);
    Reject = Immediate;
    Status = Inject(&First);
    Reject = FALSE;
    HOST_CHECK(First.Callbacks == 0);
    if (Immediate)
        HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !First.Complete);
    else
    {
        HOST_CHECK(Status == STATUS_SUCCESS && Handle.Pending == 1);
        Finish(&First, STATUS_INSUFFICIENT_RESOURCES, FALSE);
    }
    HOST_CHECK(Handle.Pending == 0);
    HOST_CHECK(Flow.SendEnded == !Send && Flow.ReceiveEnded == Send);
    Status = Inject(&Second);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "send %u immediate %u retry %08x", Send, Immediate, Status);
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(Flow.SendEnded == !Send && Flow.ReceiveEnded == Send);
        Finish(&Second, STATUS_SUCCESS, TRUE);
        HOST_CHECK(Inject(&Late) == STATUS_NOT_FOUND && !Late.Callbacks);
        HOST_CHECK(Classifications == 2 && Handle.Pending == 0);
    }
}

static VOID
Overlap(BOOLEAN Sending)
{
    REQUEST First = {0}, Second = {0}, Late = {0};

    Begin(Sending);
    HOST_CHECK(Inject(&First) == STATUS_SUCCESS);
    HOST_CHECK(Inject(&Second) == STATUS_SUCCESS);
    if (Second.Complete)
        Finish(&Second, STATUS_SUCCESS, TRUE);
    Finish(&First, STATUS_INSUFFICIENT_RESOURCES, TRUE);
    HOST_CHECK(Inject(&Late) == STATUS_NOT_FOUND);
    HOST_CHECK(Handle.Pending == 0 && !Late.Callbacks);
}

static VOID
ReplacedFlow(VOID)
{
    REQUEST First = {0};

    Begin(FALSE);
    HOST_CHECK(Inject(&First) == STATUS_SUCCESS);
    RemoveEntryList(&Flow.Link);
    ++Flow.Id;
    Flow.ReceiveEnded = FALSE;
    InsertTailList(&WfpFlows, &Flow.Link);
    Finish(&First, STATUS_SUCCESS, FALSE);
    HOST_CHECK(!Flow.ReceiveEnded && !Handle.Pending);
}

static VOID
Blocked(PWFP_FILTER Filter)
{
    REQUEST Request = {0}, Discard = {0};
    ULONG Flags = WFP_SHIM_STREAM_SEND | WFP_SHIM_STREAM_DISCONNECT;


    Begin(TRUE);
    Hold = TRUE;
    HOST_CHECK(Inject(&Request) == STATUS_SUCCESS);
    HOST_CHECK(!Request.Complete && Request.Callbacks == 1 && !Request.Ended);
    HOST_CHECK(!Flow.SendEnded && Flow.ReceiveEnded && Handle.Pending == 0);
    HOST_CHECK(WfpShimClassifyStream(Flow.EndpointId, Flags, NULL, 0) == WfpShimStreamBlock);
    Hold = FALSE;
    Drop = TRUE;
    HOST_CHECK(WfpShimClassifyStream(Flow.EndpointId, Flags, NULL, 0) == WfpShimStreamDrop);
    Filter->Runtime.action.type = FWP_ACTION_CALLOUT_TERMINATING;
    HOST_CHECK(WfpShimClassifyStream(Flow.EndpointId, Flags, NULL, 0) == WfpShimStreamDrop);
    Filter->Runtime.action.type = FWP_ACTION_CALLOUT_UNKNOWN;
    HOST_CHECK(!Flow.SendEnded && Flow.ReceiveEnded);
    HOST_CHECK(Inject(&Discard) == STATUS_SUCCESS);
    HOST_CHECK(Discard.Complete != NULL && !Discard.Callbacks);
    if (Discard.Complete)
        Finish(&Discard, STATUS_SUCCESS, FALSE);
    Filter->Runtime.action.type = FWP_ACTION_CALLOUT_INSPECTION;
    HOST_CHECK(WfpShimClassifyStream(Flow.EndpointId, Flags, NULL, 0) == WfpShimStreamPermit);
    HOST_CHECK(Flow.SendEnded && Flow.ReceiveEnded);
    HOST_CHECK(!Handle.Pending);
    Drop = FALSE;
}

int
main(void)
{
    WFP_SHIM_DISPATCH Dispatch = {.InjectStream = Submit};
    WFP_SUBLAYER Layer = {0};
    WFP_CALLOUT Callout = {.Id = 2, .Registered = TRUE, .ClassifyFn = Classify};
    WFP_FILTER Filter = {.References = 1, .LayerId = FWPS_LAYER_STREAM_V4, .SubLayer = &Layer, .Callout = &Callout};

    KeInitializeSpinLock(&WfpLock);
    WfpShimRegister(&Dispatch);
    Flow.Id = 42;
    Flow.EndpointId = 17;
    Flow.Protocol = IPPROTO_TCP;
    InitializeListHead(&Flow.Contexts);
    InsertTailList(&WfpFlows, &Flow.Link);
    InsertTailList(&WfpInjections, &Handle.Link);
    Filter.Runtime.action.type = FWP_ACTION_CALLOUT_UNKNOWN;
    InsertTailList(&WfpFilters, &Filter.Link);
    WfpLayerFilters[Filter.LayerId] = 1;
    Retry(FALSE, TRUE);
    Retry(FALSE, FALSE);
    Retry(TRUE, TRUE);
    Retry(TRUE, FALSE);
    Overlap(FALSE);
    Overlap(TRUE);
    ReplacedFlow();
    Blocked(&Filter);
    HOST_CHECK(!Callout.Active && Filter.References == 1);
    RemoveEntryList(&Filter.Link);
    RemoveEntryList(&Handle.Link);
    RemoveEntryList(&Flow.Link);
    WfpShimRegister(NULL);
    return HOST_CHECK_DONE();
}
