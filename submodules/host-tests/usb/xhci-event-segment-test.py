#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check the event ring segment reported to an xHCI controller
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
defines = ''.join(re.findall(r'(?m)^#define XHCI_(?:ERST|EVENT_RING|ERDP|TRB_TYPE|TRB_CYCLE|EP0_STALL)\w*[ \t].*\n',
                             (driver / 'hardware.h').read_text() + source))
service = re.search(r'(?ms)^static\nVOID\nXHCI_ServiceEventRing\(.*?^\}\n', source)[0]
trb_type = re.search(r'(?ms)^XHCI_GetTrbType\(.*?^\}\n', source)[0]
fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define _In_
#define _Inout_opt_
#define FALSE 0
#define TRUE 1
#define VOID void
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define HIGH_LEVEL 15
#define USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT 0
#define ASSERT(x) do { if (!(x)) { printf("assertion failed: %s\n", #x); exit(3); } } while (0)
#define DPRINT1(...) ((void)0)
#define XHCI_DBG(...) ((void)0)
typedef unsigned char BOOLEAN, KIRQL, *PBOOLEAN;
typedef unsigned int ULONG;
typedef int LONG;
typedef uint64_t ULONGLONG;
typedef void *PVOID;
typedef struct { ULONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef int KSPIN_LOCK, LIST_ENTRY;
''' + defines + r'''
typedef struct { ULONG Parameter1, Parameter2, Status, Control; } XHCI_TRB, *PXHCI_TRB;
typedef struct { LIST_ENTRY ListEntry; } XHCI_TRANSFER, *PXHCI_TRANSFER;
typedef struct {
    BOOLEAN DefaultControl;
    LONG Ep0StallResetHeld;
    KSPIN_LOCK Lock;
    PXHCI_TRANSFER StalledEp0Transfer;
} XHCI_ENDPOINT, *PXHCI_ENDPOINT;
typedef struct { ULONG Count; PXHCI_ENDPOINT Endpoints[8]; PXHCI_TRANSFER Transfers[8]; } XHCI_EP0_RESET_LIST;
typedef struct { ULONG ErdpLow, ErdpHigh; } XHCI_INTERRUPTER_REGISTER_SET, *PXHCI_INTERRUPTER_REGISTER_SET;
typedef struct { XHCI_INTERRUPTER_REGISTER_SET Interrupter[1]; } REGISTERS;
typedef struct {
    REGISTERS *RuntimeRegisters;
    PXHCI_TRB EventRing;
    ULONG EventRingTrbCount, EventRingDequeueIndex, EventRingCycleState, ErstEntryCount;
    PHYSICAL_ADDRESS EventRingPhysical;
    ULONGLONG EventRingDequeuePointer;
    LONG EventClaimTicket, *EventTicketOnCpu;
    ULONG EventTicketCpuCount;
    BOOLEAN FatalError, RhIrqEnabled, RhPendingInvalidate, StoppingOrRemoved;
    KSPIN_LOCK EventRingLock, DeferredTransferLock;
    LIST_ENTRY DeferredTransferList;
} XHCI_EXTENSION, *PXHCI_EXTENSION;
static struct {
    void (*UsbPortInvalidateRootHub)(PVOID);
    void (*UsbPortInvalidateEndpoint)(PVOID, PVOID);
    void (*UsbPortInvalidateController)(PVOID, ULONG);
} XhciRegPacket;
static KIRQL Irql;
static ULONG Handled;
static KIRQL KeGetCurrentIrql(void) { return Irql; }
static ULONG KeGetCurrentProcessorNumberEx(void *Number) { return 0; }
static void KeMemoryBarrier(void) { }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Old) { *Old = Irql; Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { Irql = Old; }
static void KeAcquireSpinLockAtDpcLevel(KSPIN_LOCK *Lock) { }
static void KeReleaseSpinLockFromDpcLevel(KSPIN_LOCK *Lock) { }
static LONG InterlockedExchange(LONG *Target, LONG Value) { LONG Old = *Target; *Target = Value; return Old; }
static void InsertTailList(LIST_ENTRY *Head, LIST_ENTRY *Entry) { }
static void XHCI_WRITE_REGISTER_ULONG(ULONG *Register, ULONG Value) { *Register = Value; }
static void XHCI_AcknowledgeInterrupter(PXHCI_EXTENSION Extension) { }
static void XHCI_TraceCommandRingState(PXHCI_EXTENSION E, const char *Text, ULONGLONG Pointer, ULONG Type) { }
static void XHCI_HandleTransferEvent(PXHCI_EXTENSION E, PXHCI_TRB Trb, BOOLEAN Callbacks, XHCI_EP0_RESET_LIST *List) { Handled++; }
static void XHCI_HandleCommandCompletion(PXHCI_EXTENSION E, PXHCI_TRB Trb) { }
static void XHCI_HandlePortStatusChangeEvent(PXHCI_EXTENSION E, PXHCI_TRB Trb, BOOLEAN Notify) { }
static BOOLEAN XHCI_HasActiveTransfersLocked(PXHCI_ENDPOINT Endpoint) { return FALSE; }
static void XHCI_PerformEndpointResetSequence(PXHCI_EXTENSION E, PXHCI_ENDPOINT Endpoint, BOOLEAN Wait) { }
static void XHCI_ScheduleTransferPoll(PXHCI_EXTENSION E) { }
static void XHCI_DereferenceEndpointWork(PXHCI_ENDPOINT Endpoint) { }
static void XHCI_DrainDeferredTransferCompletions(PXHCI_EXTENSION E) { }
static ULONG
''' + trb_type + service + r'''
int main(void)
{
    static const ULONG SegmentCounts[] = {1, 2, XHCI_ERST_MAX_ENTRIES};
    static XHCI_TRB Ring[XHCI_EVENT_RING_TRBS];
    ULONG Which, Event, Failures = 0;

    for (Which = 0; Which < 3; Which++)
    {
        REGISTERS Registers = {0};
        LONG Ticket = 0;
        XHCI_EXTENSION Extension = {0};
        ULONG Trbs = SegmentCounts[Which] * XHCI_EVENT_RING_SEGMENT_TRBS, Cycle = 1, Wrong = 0;

        memset(Ring, 0, sizeof(Ring));
        Extension.RuntimeRegisters = &Registers;
        Extension.EventRing = Ring;
        Extension.EventRingTrbCount = Trbs;
        Extension.ErstEntryCount = SegmentCounts[Which];
        Extension.EventRingCycleState = 1;
        Extension.EventRingPhysical.QuadPart = 0x1fffff000ULL;
        Extension.EventTicketOnCpu = &Ticket;
        Extension.EventTicketCpuCount = 1;
        Handled = 0;
        for (Event = 0; Event < 2 * Trbs; Event++)
        {
            ULONG Next = (Event + 1) % Trbs, Segment = Next / XHCI_EVENT_RING_SEGMENT_TRBS, Low;
            ULONGLONG Pointer = Extension.EventRingPhysical.QuadPart + (ULONGLONG)Next * sizeof(XHCI_TRB);

            Ring[Event % Trbs].Control = (XHCI_TRB_TYPE_TRANSFER_EVENT << XHCI_TRB_TYPE_SHIFT) | Cycle;
            if (Next == 0)
                Cycle ^= 1;
            XHCI_ServiceEventRing(&Extension, TRUE, FALSE);
            Low = Registers.Interrupter[0].ErdpLow;
            if ((((ULONGLONG)Registers.Interrupter[0].ErdpHigh << 32) | (Low & ~0xFu)) != Pointer ||
                !(Low & XHCI_ERDP_BUSY) || Handled != Event + 1)
            {
                printf("event %u of %u segments: dequeue pointer %08x%08x, %u handled\n", Event, SegmentCounts[Which],
                       Registers.Interrupter[0].ErdpHigh, Low, Handled);
                return 2;
            }
            if ((Low & 7) != Segment)
                Wrong++;
        }
        if (Wrong)
        {
            printf("%u segments: %u of %u updates name the wrong event ring segment\n", SegmentCounts[Which], Wrong, 2 * Trbs);
            Failures++;
        }
    }
    return Failures != 0;
}
'''
with tempfile.TemporaryDirectory() as work:
    exe = pathlib.Path(work) / 'test'
    subprocess.run([args.cc, '-std=gnu99', '-x', 'c', '-', '-o', str(exe)], input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
