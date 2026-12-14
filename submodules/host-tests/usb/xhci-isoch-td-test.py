#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the TRBs of isochronous packets whose buffer is not contiguous
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
driver = pathlib.Path(args.root) / 'drivers/usb/usbxhci'
source = (driver / 'usbxhci.c').read_text()
header = (driver / 'hardware.h').read_text()
defines = ''.join(re.findall(r'(?m)^#define XHCI_(?:TRB_|MAX_TRB_)\w*[ \t].*\n', header))


def function(name):
    return re.search(r'(?ms)^' + name + r'\([^;{]*?\)\n\{.*?^\}\n', source)[0]


fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define _In_
#define _In_opt_
#define _Out_
#define _Inout_
#define FALSE 0
#define TRUE 1
#define VOID void
#define NonPagedPool 0
#define XHCI_TAG 0
#define MAXULONG 0xFFFFFFFFu
#define MP_STATUS_SUCCESS 0
#define MP_STATUS_FAILURE 1
#define MP_STATUS_NO_RESOURCES 2
#define MP_STATUS_ERROR 5
#define USBD_START_ISO_TRANSFER_ASAP 4
#define USBD_TRANSFER_DIRECTION_IN 1
#define USBD_STATUS_BAD_START_FRAME 0xC0000A00u
#define USBD_STATUS_REQUEST_FAILED 0x80000500u
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); exit(3); } } while (0)
#define DPRINT1(...) ((void)0)
#define KeMemoryBarrier() ((void)0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
typedef unsigned char BOOLEAN, KIRQL;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef int LONG;
typedef uint64_t ULONGLONG;
typedef size_t SIZE_T;
typedef int MPSTATUS, KSPIN_LOCK;
typedef struct { ULONGLONG QuadPart; } PHYSICAL_ADDRESS;
''' + defines + r'''
typedef struct { ULONG Parameter1, Parameter2, Status, Control; } XHCI_TRB, *PXHCI_TRB;
typedef struct { PXHCI_TRB Base; ULONG EnqueueIndex, CycleState; } XHCI_RING, *PXHCI_RING;
typedef struct { ULONG TotalMaxPacketSize, TransactionPerMicroframe, MaxPacketSize; } PROPERTIES;
typedef struct { PROPERTIES EndpointProperties; KSPIN_LOCK Lock; XHCI_RING Ring; ULONG InterruptTarget, SlotId, DoorbellTarget; } XHCI_ENDPOINT, *PXHCI_ENDPOINT;
typedef struct { ULONG InterrupterCount; } XHCI_EXTENSION, *PXHCI_EXTENSION;
typedef struct { ULONG TransferFlags, TransferBufferLength; } USBPORT_TRANSFER_PARAMETERS, *PUSBPORT_TRANSFER_PARAMETERS;
typedef struct { PHYSICAL_ADDRESS SgPhysicalAddress; ULONG SgTransferLength, SgOffset; } USBPORT_SCATTER_GATHER_ELEMENT, *PUSBPORT_SCATTER_GATHER_ELEMENT;
typedef struct { ULONG SgElementCount; USBPORT_SCATTER_GATHER_ELEMENT SgElement[4]; } USBPORT_SCATTER_GATHER_LIST, *PUSBPORT_SCATTER_GATHER_LIST;
typedef struct { ULONG Offset, Length, ActualLength, Status; } USBPORT_ISO_BLOCK_PACKET, *PUSBPORT_ISO_BLOCK_PACKET;
typedef struct { ULONG TransferFlags, NumberOfPackets; PUSBPORT_SCATTER_GATHER_LIST SgList; USBPORT_ISO_BLOCK_PACKET Packets[4]; } USBPORT_ISO_BLOCK, *PUSBPORT_ISO_BLOCK;
typedef struct { ULONGLONG FirstTrbPointer, LastTrbPointer; ULONG Length; } XHCI_ISO_PACKET_CONTEXT, *PXHCI_ISO_PACKET_CONTEXT;
typedef struct {
    PUSBPORT_TRANSFER_PARAMETERS TransferParameters;
    PUSBPORT_ISO_BLOCK IsoBlock;
    PXHCI_ISO_PACKET_CONTEXT IsoPacketContext;
    void *BounceBuffer;
    PHYSICAL_ADDRESS BouncePhysicalAddress;
    ULONG BounceLength, IsoPacketCount, IsoPacketsCompleted, IsoCompletedLength, StreamId, UsbdStatus;
    ULONGLONG TdFirstTrbPointer, CompletionTrbPointer;
} XHCI_TRANSFER, *PXHCI_TRANSFER;

static BOOLEAN Bounce;
static ULONG Doorbells;
static XHCI_TRB Trbs[16];

#define KeAcquireSpinLock(Lock, Irql) (*(Irql) = 0, ++*(Lock))
#define KeReleaseSpinLock(Lock, Irql) ((void)(Irql), --*(Lock))
#define ExAllocatePoolWithTag(Type, Size, Tag) malloc(Size)
#define XHCI_SelectStreamRing(Endpoint, StreamId) (&(Endpoint)->Ring)
#define XHCI_UsesNonCoherentBounce(Extension, SgList) (Bounce)
#define XHCI_Requires32BitDma(Extension) (FALSE)
#define XHCI_SgListHasHighAddress(SgList, HighAddress) ((void)(HighAddress), FALSE)
#define XHCI_CopySgListToBuffer(SgList, Buffer, Length) (Length)
#define XHCI_GetEndpointMaxPacketSize(Extension, Endpoint) ((Endpoint)->EndpointProperties.MaxPacketSize)
#define XHCI_RingHasSpace(Ring, Needed) ((Ring)->EnqueueIndex + (Needed) <= 16)
#define XHCI_CalcTrbTdSize(Extension, MaxPacketSize, TdLength, Before, Length) ((void)(MaxPacketSize), 0)
#define XHCI_PublishTrbControl(Trb, Value) ((Trb)->Control = (Value))
#define XHCI_AdvanceTransferRing(Ring) ((Ring)->EnqueueIndex++)
#define XHCI_SelectDoorbellStreamId(Endpoint, Transfer) (0)
#define XHCI_InsertActiveTransferLocked(Endpoint, Transfer) ((void)0)
#define XHCI_RemoveActiveTransferLocked(Endpoint, Transfer) ((void)0)
#define XHCI_ArmTransferPoll(Extension, Transfer) ((void)0)
#define XHCI_DisarmTransferPoll(Extension, Transfer) ((void)0)
#define XHCI_RingEndpointDoorbell(Extension, Slot, Target, Stream) ((void)(Stream), Doorbells++)
#define XHCI_FreeIsoTransferContext(Transfer) ((void)0)
#define XHCI_ReleaseBounceBuffer(Transfer) ((void)0)

static PXHCI_TRB XHCI_GetTransferRingTrb(PXHCI_RING Ring, ULONGLONG *PhysicalAddress, BOOLEAN Chained)
{
    (void)Chained;
    *PhysicalAddress = 0x1000 + Ring->EnqueueIndex * sizeof(XHCI_TRB);
    return &Ring->Base[Ring->EnqueueIndex];
}

static MPSTATUS XHCI_PrepareBounceBuffer(PXHCI_EXTENSION Extension, PXHCI_TRANSFER Transfer, ULONG Length, BOOLEAN DataIn)
{
    static char Buffer[1024];

    (void)Extension;
    (void)DataIn;
    Transfer->BounceBuffer = Buffer;
    Transfer->BounceLength = Length;
    Transfer->BouncePhysicalAddress.QuadPart = 0x2FFB0;
    return MP_STATUS_SUCCESS;
}

static ULONG
'''

harness = r'''
static int Failures;

static void Run(const char *Case, BOOLEAN UseBounce, ULONG Direction)
{
    /* The second of three 192-byte packets crosses a page, or with the bounce buffer the first crosses 64 KB. */
    static const struct { ULONG Length; BOOLEAN First, Last; } Split[] =
        { { 192, 1, 1 }, { 128, 1, 0 }, { 64, 0, 1 }, { 192, 1, 1 }, { 0, 1, 1 } };
    static const struct { ULONG Length; BOOLEAN First, Last; } Bounced[] =
        { { 80, 1, 0 }, { 112, 0, 1 }, { 192, 1, 1 }, { 192, 1, 1 }, { 0, 1, 1 } };
    USBPORT_SCATTER_GATHER_LIST List = { 2, { { { 0x12EC0 }, 320, 0 }, { { 0x45000 }, 256, 320 } } };
    USBPORT_ISO_BLOCK Block = { USBD_START_ISO_TRANSFER_ASAP, 4, &List, { { 0, 192, 0, 0 }, { 192, 192, 0, 0 }, { 384, 192, 0, 0 }, { 576, 0, 0, 0 } } };
    USBPORT_TRANSFER_PARAMETERS Parameters = { Direction, 576 };
    XHCI_ENDPOINT Endpoint = { { 192, 1, 192 }, 0, { Trbs, 0, XHCI_TRB_CYCLE }, 0, 14, 2 };
    XHCI_EXTENSION Extension = { 1 };
    XHCI_TRANSFER Transfer = { &Parameters };
    ULONG Index;

    Bounce = UseBounce;
    Doorbells = 0;
    memset(Trbs, 0, sizeof(Trbs));
    if (XHCI_SubmitIsochronousTransfer(&Extension, &Endpoint, &Transfer, &Block) != MP_STATUS_SUCCESS ||
        Endpoint.Ring.EnqueueIndex != 5 || Doorbells != 1 || Endpoint.Lock != 0)
    {
        printf("FAIL %s: %u TRBs, %u doorbells\n", Case, Endpoint.Ring.EnqueueIndex, Doorbells);
        Failures++;
        return;
    }
    for (Index = 0; Index < 5; Index++)
    {
        ULONG Length = UseBounce ? Bounced[Index].Length : Split[Index].Length;
        BOOLEAN First = UseBounce ? Bounced[Index].First : Split[Index].First;
        BOOLEAN Last = UseBounce ? Bounced[Index].Last : Split[Index].Last;
        ULONG Control = Trbs[Index].Control;
        ULONG Type = (Control & XHCI_TRB_TYPE_MASK) >> XHCI_TRB_TYPE_SHIFT;

        if (Type != (First ? XHCI_TRB_TYPE_ISOCH : XHCI_TRB_TYPE_NORMAL) ||
            ((Control & XHCI_TRB_SIA) != 0) != First ||
            ((Control & XHCI_TRB_CHAIN_BIT) == 0) != Last ||
            ((Control & XHCI_TRB_IOC) != 0) != Last ||
            (Trbs[Index].Status & XHCI_TRB_LEN_MASK) != Length)
        {
            printf("FAIL %s: TRB %u has type %u, control 0x%08x and %u bytes\n", Case, Index, Type, Control,
                   Trbs[Index].Status & XHCI_TRB_LEN_MASK);
            Failures++;
        }
    }
    free(Transfer.IsoPacketContext);
}

int main(void)
{
    Run("playback", FALSE, 0);
    Run("recording", FALSE, USBD_TRANSFER_DIRECTION_IN);
    Run("playback through a bounce buffer", TRUE, 0);
    Run("recording through a bounce buffer", TRUE, USBD_TRANSFER_DIRECTION_IN);
    printf("%s: %d failure(s)\n", Failures ? "FAIL" : "PASS", Failures);
    return Failures != 0;
}
'''

code = (fixture + function('XHCI_CalcTrbTransferChunk') + '\nstatic BOOLEAN\n' + function('XHCI_CountIsoTransferTrbs') +
        '\nstatic MPSTATUS\n' + function('XHCI_SubmitIsochronousTransfer') + harness)
with tempfile.TemporaryDirectory() as work:
    unit = pathlib.Path(work) / 'isoch-td.c'
    program = pathlib.Path(work) / 'isoch-td'
    unit.write_text(code)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-value', '-Wno-unused-variable', '-Wno-unused-but-set-variable',
                    '-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(unit), '-o', str(program)], check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
