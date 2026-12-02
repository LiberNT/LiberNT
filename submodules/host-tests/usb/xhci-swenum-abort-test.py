#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     xHCI deferred SET_ADDRESS work never touches or completes a transfer USBPORT aborted and freed
# COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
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
source_root = pathlib.Path(args.root)
root = source_root / 'drivers/usb/usbxhci'

source = (root / 'usbxhci.c').read_text()
header = (root / 'usbxhci.h').read_text()
usb = (source_root / 'sdk/include/psdk/usb.h').read_text()


def extract(pattern, what):
    match = re.search(pattern, source)
    if not match:
        raise RuntimeError(what + ' not found in usbxhci.c')
    return match.group(0)


work = extract(r'(?ms)^typedef struct _XHCI_SWENUM_WORK \{.*?\} XHCI_SWENUM_WORK, \*PXHCI_SWENUM_WORK;\n',
               'XHCI_SWENUM_WORK')
functions = ''
for prototype in (r'static VOID\nXHCI_DereferenceEndpointForSwEnum\(',
                  r'static VOID\nXHCI_AttachSwEnumTransfer\(',
                  r'static BOOLEAN\nXHCI_DetachSwEnumTransferLocked\(',
                  r'static BOOLEAN\nXHCI_IsSwEnumWorkCanceled\(',
                  r'static VOID\nXHCI_CompleteSwEnumTransfer\(',
                  r'static VOID NTAPI\nXHCI_SwEnumWorker\('):
    functions += extract(r'(?ms)^' + prototype + r'.*?^\}\n', prototype.split('\\n')[-1]) + '\n'

constants = ''
for match in re.finditer(r'(?m)^#define (XHCI_TRANSFER_FLAG_\w+)\s+(\S+)', header):
    constants += f'#define {match.group(1)} {match.group(2)}\n'
for name in ('USBD_STATUS_SUCCESS', 'USBD_STATUS_DEV_NOT_RESPONDING', 'USBD_STATUS_CANCELED'):
    match = re.search(r'(?m)^#define ' + name + r'\s+\(\(USBD_STATUS\)(\w+)L\)', usb)
    if not match:
        raise RuntimeError(name + ' not found in usb.h')
    constants += f'#define {name} {match.group(1)}u\n'

fixture = constants + r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL;
typedef unsigned int ULONG;
typedef int LONG;
typedef void VOID, *PVOID;
typedef int MPSTATUS;
typedef int KSPIN_LOCK;
#define TRUE 1
#define FALSE 0
#define NTAPI
#define _In_
#define _In_opt_
#define _Inout_
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define MP_STATUS_SUCCESS 0
#define MP_STATUS_FAILURE 6
#define XHCI_TAG 0
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define ASSERT(e) do { if (!(e)) { printf("assertion failed: %s (line %d)\n", #e, __LINE__); exit(2); } } while (0)
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedAnd(p, v) __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedDecrement(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedBitTestAndSet(p, b) ((__atomic_fetch_or((p), 1 << (b), __ATOMIC_SEQ_CST) >> (b)) & 1)
typedef struct { int Unused; } WORK_QUEUE_ITEM;
typedef struct { ULONG DeviceAddress; } USBPORT_ENDPOINT_PROPERTIES, *PUSBPORT_ENDPOINT_PROPERTIES;
typedef struct { int Unused; } USBPORT_TRANSFER_PARAMETERS, *PUSBPORT_TRANSFER_PARAMETERS;
typedef struct _XHCI_ENDPOINT *PXHCI_ENDPOINT;
typedef struct { UCHAR SlotId; BOOLEAN InUse; BOOLEAN Addressed; UCHAR UsbDeviceAddress; PXHCI_ENDPOINT EndpointTable[32]; } XHCI_DEVICE_SLOT, *PXHCI_DEVICE_SLOT;
typedef struct { volatile LONG StoppingOrRemoved; BOOLEAN FatalError; unsigned long long *Dcbaa; volatile LONG SwEnumWorkerCount; } XHCI_EXTENSION, *PXHCI_EXTENSION;
typedef struct _XHCI_ENDPOINT { KSPIN_LOCK Lock; PXHCI_DEVICE_SLOT Slot; USBPORT_ENDPOINT_PROPERTIES EndpointProperties; UCHAR EndpointId; volatile LONG SwEnumRefCount; struct _XHCI_TRANSFER *Active; } XHCI_ENDPOINT;
typedef struct _XHCI_TRANSFER { struct _XHCI_SWENUM_WORK *SwEnumWork; PUSBPORT_TRANSFER_PARAMETERS TransferParameters; ULONG BytesTransferred; ULONG UsbdStatus; ULONG Flags; UCHAR NewAddress; } XHCI_TRANSFER, *PXHCI_TRANSFER;

static KIRQL CurrentIrql;
static int LocksHeld;
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *OldIrql) { ASSERT(*Lock == 0); *Lock = 1; LocksHeld++; *OldIrql = CurrentIrql; CurrentIrql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql) { ASSERT(*Lock == 1); *Lock = 0; LocksHeld--; CurrentIrql = OldIrql; }
static KIRQL KeGetCurrentIrql(void) { return CurrentIrql; }
static BOOLEAN XHCI_IsLockIrql(void) { return CurrentIrql == DISPATCH_LEVEL; }
static void ExFreePoolWithTag(void *P, ULONG Tag) { (void)Tag; free(P); }

static XHCI_DEVICE_SLOT Slot;
static PXHCI_DEVICE_SLOT XHCI_GetSlot(PXHCI_EXTENSION Extension, UCHAR SlotId) { (void)Extension; return SlotId == Slot.SlotId ? &Slot : NULL; }
static void XHCI_UpdateDeviceAddressMap(PXHCI_EXTENSION Extension, PXHCI_DEVICE_SLOT S, UCHAR NewAddress) { (void)Extension; S->UsbDeviceAddress = NewAddress; }
static void XHCI_RemoveActiveTransferLocked(PXHCI_ENDPOINT Endpoint, PXHCI_TRANSFER Transfer) { ASSERT(XHCI_IsLockIrql()); if (Endpoint->Active == Transfer) Endpoint->Active = NULL; }
static void XHCI_HandleEnumerationTransfer(PXHCI_EXTENSION Extension, PXHCI_ENDPOINT Endpoint, PXHCI_TRANSFER Transfer) { (void)Extension; (void)Endpoint; (void)Transfer; }

static int Completions;
static ULONG CompletedStatus;
static ULONG CompletedLength;
static void UsbPortCompleteTransfer(PVOID Extension, PVOID Endpoint, PVOID Parameters, ULONG Status, ULONG Length)
{
    (void)Extension; (void)Parameters;
    ASSERT(((PXHCI_ENDPOINT)Endpoint)->Lock == 1);
    Completions++;
    CompletedStatus = Status;
    CompletedLength = Length;
}
static struct { void (*UsbPortCompleteTransfer)(PVOID, PVOID, PVOID, ULONG, ULONG); } XhciRegPacket = { UsbPortCompleteTransfer };

static void (*DuringAddressDevice)(void);
static int AddressDeviceCalls;
static MPSTATUS XHCI_AddressDeviceSlot(PXHCI_EXTENSION Extension, PXHCI_DEVICE_SLOT S, PUSBPORT_ENDPOINT_PROPERTIES Properties, BOOLEAN DisableOnFailure)
{
    (void)Extension; (void)Properties; (void)DisableOnFailure;
    AddressDeviceCalls++;
    if (DuringAddressDevice)
        DuringAddressDevice();
    S->Addressed = TRUE;
    return MP_STATUS_SUCCESS;
}
''' + work + functions + r'''
static XHCI_EXTENSION Extension;
static XHCI_ENDPOINT Endpoint;
static USBPORT_TRANSFER_PARAMETERS Parameters;
static PXHCI_TRANSFER Transfer;
static PXHCI_SWENUM_WORK Work;
static int Failures;

static void Check(const char *Case, int Condition, const char *What)
{
    if (!Condition)
    {
        printf("%s: %s\n", Case, What);
        Failures++;
    }
}

static void Queue(BOOLEAN NeedsAddressDevice, ULONG Status, ULONG Length)
{
    memset(&Extension, 0, sizeof(Extension));
    memset(&Endpoint, 0, sizeof(Endpoint));
    memset(&Slot, 0, sizeof(Slot));
    Slot.SlotId = 3;
    Slot.InUse = TRUE;
    Endpoint.Slot = &Slot;
    Endpoint.EndpointId = 1;
    Completions = 0;
    AddressDeviceCalls = 0;
    DuringAddressDevice = NULL;
    CurrentIrql = DISPATCH_LEVEL;

    Transfer = calloc(1, sizeof(*Transfer));
    Transfer->TransferParameters = &Parameters;
    Transfer->Flags = XHCI_TRANSFER_FLAG_SET_ADDRESS;
    Transfer->NewAddress = 7;
    Endpoint.Active = Transfer;

    Work = calloc(1, sizeof(*Work));
    Work->Extension = &Extension;
    Work->Endpoint = &Endpoint;
    Work->SlotId = Slot.SlotId;
    Work->NewAddress = Transfer->NewAddress;
    Work->NeedsAddressDevice = NeedsAddressDevice;
    Work->UsbdStatus = Status;
    Work->BytesTransferred = Length;
    Endpoint.SwEnumRefCount = 1;
    Extension.SwEnumWorkerCount = 1;
    XHCI_AttachSwEnumTransfer(&Endpoint, Transfer, Work);
    CurrentIrql = PASSIVE_LEVEL;
}

static BOOLEAN AbortAndFree(void)
{
    KIRQL OldIrql;
    BOOLEAN Detached;

    KeAcquireSpinLock(&Endpoint.Lock, &OldIrql);
    Detached = XHCI_DetachSwEnumTransferLocked(&Endpoint, Transfer);
    KeReleaseSpinLock(&Endpoint.Lock, OldIrql);
    if (Detached)
    {
        Check("abort", Endpoint.Active == NULL, "aborted transfer left on the active list");
        Check("abort", Transfer->UsbdStatus == USBD_STATUS_CANCELED, "aborted transfer not canceled");
        free(Transfer);
        Transfer = NULL;
    }
    return Detached;
}

static void RunWorker(void)
{
    XHCI_SwEnumWorker(Work);
    Check("worker", LocksHeld == 0, "endpoint lock left held");
    Check("worker", Endpoint.SwEnumRefCount == 0, "endpoint SW-enum reference not released");
    Check("worker", Extension.SwEnumWorkerCount == 0, "worker count not released");
}

static void AbortDuringAddressDevice(void)
{
    Check("abort during ADDRESS_DEVICE", AbortAndFree(), "abort could not take the transfer from the worker");
}

int main(void)
{
    Queue(TRUE, USBD_STATUS_SUCCESS, 0);
    Check("abort before the worker runs", AbortAndFree(), "abort could not take the transfer from the worker");
    RunWorker();
    Check("abort before the worker runs", Completions == 0, "worker completed a transfer USBPORT already aborted");

    Queue(TRUE, USBD_STATUS_SUCCESS, 0);
    DuringAddressDevice = AbortDuringAddressDevice;
    RunWorker();
    Check("abort during ADDRESS_DEVICE", AddressDeviceCalls == 1, "ADDRESS_DEVICE not issued");
    Check("abort during ADDRESS_DEVICE", Completions == 0, "worker completed a transfer USBPORT already aborted");

    Queue(TRUE, USBD_STATUS_SUCCESS, 0);
    RunWorker();
    Check("worker wins", Completions == 1, "transfer not completed exactly once");
    Check("worker wins", CompletedStatus == USBD_STATUS_SUCCESS, "SET_ADDRESS not completed with success");
    Check("worker wins", Endpoint.Active == NULL, "completed transfer left on the active list");
    Check("worker wins", Transfer->SwEnumWork == NULL, "transfer still points at freed work");
    Check("worker wins", !(Transfer->Flags & XHCI_TRANSFER_FLAG_SWENUM_PENDING), "transfer still pending");
    Check("abort after the worker completed", !AbortAndFree(), "abort detached a transfer already completed to USBPORT");
    Check("abort after the worker completed", Completions == 1, "abort caused a second completion");
    free(Transfer);

    Queue(FALSE, USBD_STATUS_SUCCESS, 18);
    RunWorker();
    Check("debug hub result", Completions == 1 && CompletedStatus == USBD_STATUS_SUCCESS && CompletedLength == 18,
          "queued result not carried to USBPORT");
    free(Transfer);

    Queue(TRUE, USBD_STATUS_SUCCESS, 0);
    Transfer->Flags |= XHCI_TRANSFER_FLAG_SWENUM_CANCELED;
    RunWorker();
    Check("canceled by controller stop", AddressDeviceCalls == 0, "ADDRESS_DEVICE issued for a canceled transfer");
    Check("canceled by controller stop", Completions == 1 && CompletedStatus == USBD_STATUS_CANCELED,
          "canceled transfer not completed once as canceled");
    free(Transfer);

    return Failures != 0;
}
'''

with tempfile.TemporaryDirectory() as temp:
    c_file = pathlib.Path(temp) / 'xhci_swenum_abort.c'
    exe = pathlib.Path(temp) / 'xhci_swenum_abort'
    c_file.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu99', '-Wall', '-Werror', '-Wno-unused-function', '-g',
                    '-fsanitize=address', str(c_file), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)], capture_output=True, text=True)
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    sys.exit(result.returncode)
