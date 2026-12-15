#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An endpoint reset never rings the reserved stream 0 of a stream endpoint
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root) / 'drivers/usb/usbxhci'

source = (root / 'usbxhci.c').read_text()
function = re.search(r'(?ms)^static\nVOID\nXHCI_PerformEndpointResetSequence\(.*?^\}\n', source)
if not function:
    raise RuntimeError('XHCI_PerformEndpointResetSequence not found in usbxhci.c')

fixture = r'''
#include <stdio.h>
#include <stddef.h>
#include <string.h>
typedef void VOID, *PVOID;
typedef unsigned char UCHAR, BOOLEAN, KIRQL;
typedef int LONG, KSPIN_LOCK;
typedef unsigned int ULONG, MPSTATUS;
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define MP_STATUS_SUCCESS 0
#define USBD_STATUS_CANCELED 0xC0010000
#define XHCI_EPCTX_STATE_MASK 7
#define XHCI_EPCTX_STATE_DISABLED 0
#define XHCI_EPCTX_STATE_RUNNING 1
#define XHCI_EPCTX_STATE_HALTED 2
#define XHCI_EPCTX_STATE_STOPPED 3
#define XHCI_EPCTX_STATE_ERROR 4
#define DPRINT1(...) ((void)0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { ULONG EpInfo; } XHCI_ENDPOINT_CONTEXT, *PXHCI_ENDPOINT_CONTEXT;
typedef struct { ULONG EnqueueIndex, DequeueIndex, CycleState; } XHCI_RING;
typedef struct { PVOID VirtualAddress; } XHCI_COMMON;
typedef struct { BOOLEAN InUse, DisablePending; XHCI_COMMON DeviceContext; ULONG Ep0RingEnqueueIndex, Ep0RingDequeueIndex, Ep0RingCycleState; } XHCI_DEVICE_SLOT, *PXHCI_DEVICE_SLOT;
struct _XHCI_TRANSFER;
typedef struct { PXHCI_DEVICE_SLOT Slot; UCHAR SlotId, EndpointId; BOOLEAN UsesStaticRing, StreamsEnabled; XHCI_RING TransferRing; LONG ResetDataToggle; KSPIN_LOCK Lock; LIST_ENTRY ActiveTransferList; struct _XHCI_TRANSFER *ActiveTransfer; } XHCI_ENDPOINT, *PXHCI_ENDPOINT;
typedef struct _XHCI_TRANSFER { LIST_ENTRY EndpointListEntry; PXHCI_ENDPOINT Endpoint; ULONG BytesTransferred, UsbdStatus; } XHCI_TRANSFER, *PXHCI_TRANSFER;
typedef struct { BOOLEAN FatalError, StoppingOrRemoved; } XHCI_EXTENSION, *PXHCI_EXTENSION;

static XHCI_ENDPOINT_CONTEXT Context;
static int Doorbells, ReservedDoorbells, Configured, Dequeued, Failures;
static PXHCI_ENDPOINT Current;

#define ASSERT(e) do { if (!(e)) { printf("assertion failed: %s\n", #e); Failures++; } } while (0)
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static int IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry) { Entry->Flink = Head; Entry->Blink = Head->Blink; Head->Blink->Flink = Entry; Head->Blink = Entry; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head) { PLIST_ENTRY Entry = Head->Flink; Head->Flink = Entry->Flink; Entry->Flink->Blink = Head; return Entry; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Irql) { ASSERT(!*Lock); *Lock = 1; *Irql = 0; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Irql) { (void)Irql; ASSERT(*Lock); *Lock = 0; }
static LONG InterlockedExchange(LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
static PXHCI_ENDPOINT_CONTEXT XHCI_GetDeviceEndpointContextVa(PXHCI_EXTENSION E, PVOID D, ULONG I) { (void)E; (void)D; (void)I; return &Context; }
static MPSTATUS XHCI_ResetEndpoint(PXHCI_EXTENSION E, PXHCI_DEVICE_SLOT S, UCHAR I) { (void)E; (void)S; (void)I; Context.EpInfo = XHCI_EPCTX_STATE_STOPPED; return MP_STATUS_SUCCESS; }
static MPSTATUS XHCI_StopEndpoint(PXHCI_EXTENSION E, PXHCI_DEVICE_SLOT S, UCHAR I) { (void)E; (void)S; (void)I; Context.EpInfo = XHCI_EPCTX_STATE_STOPPED; return MP_STATUS_SUCCESS; }
static void XHCI_StartEndpoint(PXHCI_EXTENSION E, PXHCI_DEVICE_SLOT S, UCHAR I) { (void)E; (void)S; (void)I; }
static void XHCI_ResetEndpointRing(PXHCI_ENDPOINT Endpoint) { memset(&Endpoint->TransferRing, 0, sizeof(Endpoint->TransferRing)); }
static MPSTATUS XHCI_ConfigureSlotEndpoint(PXHCI_EXTENSION E, PXHCI_DEVICE_SLOT S, PXHCI_ENDPOINT P, UCHAR I, BOOLEAN R) { (void)E; (void)S; (void)P; (void)I; (void)R; Configured++; return MP_STATUS_SUCCESS; }
static MPSTATUS XHCI_SetEndpointDequeue(PXHCI_EXTENSION E, PXHCI_DEVICE_SLOT S, UCHAR I, XHCI_RING *R) { (void)E; (void)S; (void)I; (void)R; Dequeued++; return MP_STATUS_SUCCESS; }
static BOOLEAN XHCI_EndpointActiveListReady(PXHCI_ENDPOINT Endpoint) { return Endpoint->ActiveTransferList.Flink != NULL; }
static BOOLEAN XHCI_HasActiveTransfersLocked(PXHCI_ENDPOINT Endpoint) { return Endpoint->ActiveTransfer || !IsListEmpty(&Endpoint->ActiveTransferList); }
static void XHCI_DisarmTransferPoll(PXHCI_EXTENSION E, PXHCI_TRANSFER T) { (void)E; (void)T; }
static void XHCI_FreeIsoTransferContext(PXHCI_TRANSFER T) { (void)T; }
static void XHCI_ReleaseBounceBuffer(PXHCI_TRANSFER T) { (void)T; }
static void XHCI_QueueDeferredTransferCompletion(PXHCI_EXTENSION E, PXHCI_TRANSFER T) { (void)E; (void)T; }
static void XHCI_RingEndpointDoorbell(PXHCI_EXTENSION E, UCHAR Slot, UCHAR EndpointId, ULONG StreamId)
{
    (void)E; (void)Slot; (void)EndpointId;
    Doorbells++;
    if (Current->StreamsEnabled && StreamId == 0)
        ReservedDoorbells++;
}
''' + function.group(0) + r'''
static void Run(const char *Case, BOOLEAN Streams, ULONG State, LONG ResetToggle, BOOLEAN Ring, int Expected)
{
    XHCI_EXTENSION Extension = { 0 };
    XHCI_DEVICE_SLOT Slot = { 0 };
    XHCI_ENDPOINT Endpoint = { 0 };

    Slot.InUse = TRUE;
    Slot.DeviceContext.VirtualAddress = &Context;
    Endpoint.Slot = &Slot;
    Endpoint.SlotId = 1;
    Endpoint.EndpointId = 5;
    Endpoint.StreamsEnabled = Streams;
    Endpoint.ResetDataToggle = ResetToggle;
    InitializeListHead(&Endpoint.ActiveTransferList);
    Context.EpInfo = State;
    Current = &Endpoint;
    Doorbells = ReservedDoorbells = Configured = Dequeued = 0;

    XHCI_PerformEndpointResetSequence(&Extension, &Endpoint, Ring);
    if (Doorbells != Expected || ReservedDoorbells || Endpoint.ResetDataToggle)
    {
        printf("%s: %d doorbells (expected %d), %d on reserved stream 0, toggle reset %s\n",
               Case, Doorbells, Expected, ReservedDoorbells, Endpoint.ResetDataToggle ? "pending" : "done");
        Failures++;
    }
    if (Streams ? (Configured != 1 || Dequeued != 0) : Dequeued != 1)
    {
        printf("%s: configured %d times, dequeue set %d times\n", Case, Configured, Dequeued);
        Failures++;
    }
}

int main(void)
{
    Run("stream endpoint, running, pipe reset", TRUE, XHCI_EPCTX_STATE_RUNNING, 1, TRUE, 0);
    Run("stream endpoint, halted", TRUE, XHCI_EPCTX_STATE_HALTED, 0, TRUE, 0);
    Run("stream endpoint, caller rings nothing", TRUE, XHCI_EPCTX_STATE_STOPPED, 1, FALSE, 0);
    Run("plain endpoint, running, pipe reset", FALSE, XHCI_EPCTX_STATE_RUNNING, 1, TRUE, 1);
    Run("plain endpoint, halted", FALSE, XHCI_EPCTX_STATE_HALTED, 1, TRUE, 1);
    Run("plain endpoint, caller rings nothing", FALSE, XHCI_EPCTX_STATE_STOPPED, 1, FALSE, 0);

    if (Failures)
        return 1;
    printf("xhci stream reset: 6 cases passed\n");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory)
    (path / 'reset.c').write_text(fixture)
    result = subprocess.run([args.cc, '-std=gnu11', '-Wall', '-o', str(path / 'reset'), str(path / 'reset.c')],
                            capture_output=True, text=True)
    if result.returncode:
        print(result.stderr)
        sys.exit(1)
    sys.exit(subprocess.run([str(path / 'reset')]).returncode)
