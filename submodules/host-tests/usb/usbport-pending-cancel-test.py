# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Cancel a request of the USB port driver before, while and after it is put on the pending list
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT_CORE(...) ((void)0)
#define DPRINT_URB(...) ((void)0)
#define DPRINT(...) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define STATUS_PENDING 0x103
#define BUGCODE_USB_DRIVER 0xFE
#define USB_PORT_TAG 0
#define NonPagedPool 0
#define DISPATCH_LEVEL 2
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define URB_FUNCTION_CONTROL_TRANSFER 8
#define USBD_TRANSFER_DIRECTION_IN 1
#define USBD_DEFAULT_PIPE_TRANSFER 8
#define USBPORT_DMA_DIRECTION_FROM_DEVICE 1
#define USBPORT_DMA_DIRECTION_TO_DEVICE 2
#define USBPORT_TRANSFER_TYPE_CONTROL 1
#define USBPORT_TRANSFER_TYPE_BULK 3
#define KeFlushIoBuffers(m, r, d) ((void)(Flushed = (r) ? 1 : 2))
#define KeBugCheckEx(...) Fail("stops the system")
enum { USBD_STATUS_SUCCESS, USBD_STATUS_PENDING, USBD_STATUS_CANCELED, INVALIDATE_ENDPOINT_WORKER_THREAD };
typedef void *PVOID;
typedef uint8_t BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef int32_t NTSTATUS, LONG, *PLONG, USBD_STATUS;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef int KSPIN_LOCK;
typedef uint64_t USB_DEFAULT_PIPE_SETUP_PACKET;
typedef struct { LONG DeviceHandleLock; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct { ULONG TransferFlags, TransferBufferLength; USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket; } USBPORT_TRANSFER_PARAMETERS, *PUSBPORT_TRANSFER_PARAMETERS;
typedef struct { struct { int Function; USBD_STATUS Status; PVOID UsbdDeviceHandle; } UrbHeader; struct { ULONG TransferFlags, TransferBufferLength; PVOID TransferBuffer, TransferBufferMDL; struct { PVOID Reserved8[8]; } hca; uint8_t SetupPacket[8]; } UrbControlTransfer; } URB, *PURB;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _IRP { KIRQL CancelIrql; BOOLEAN Cancel; PURB Urb; void (*CancelRoutine)(PDEVICE_OBJECT, struct _IRP *); struct { NTSTATUS Status; } IoStatus; int Marked; } IRP, *PIRP;
#define URB_FROM_IRP(i) ((i)->Urb)
typedef struct _USBPORT_IRP_TABLE { struct _USBPORT_IRP_TABLE *LinkNextTable; PIRP irp[0x200]; } USBPORT_IRP_TABLE, *PUSBPORT_IRP_TABLE;
typedef struct { BOOLEAN IsPDO; } USBPORT_COMMON_DEVICE_EXTENSION, *PUSBPORT_COMMON_DEVICE_EXTENSION;
typedef struct { USBPORT_COMMON_DEVICE_EXTENSION CommonExtension; ULONG Flags; KSPIN_LOCK FlushPendingTransferSpinLock, FlushTransferSpinLock; BOOLEAN PendingTransfersStopped; PUSBPORT_IRP_TABLE PendingIrpTable, ActiveIrpTable; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { USBPORT_COMMON_DEVICE_EXTENSION CommonExtension; PDEVICE_OBJECT FdoDevice; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef struct { PDEVICE_OBJECT FdoDevice; ULONG Flags; struct { ULONG TransferType, Direction; } EndpointProperties; KSPIN_LOCK EndpointSpinLock; LIST_ENTRY PendingTransferList, TransferList; LONG FlushPendingLock; } USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct { ULONG Flags, TimeOut; struct { ULONGLONG QuadPart; } Time; PIRP Irp; PURB Urb; PUSBPORT_ENDPOINT Endpoint; LIST_ENTRY TransferLink; USBPORT_TRANSFER_PARAMETERS TransferParameters; ULONG Direction; PVOID TransferBufferMDL; } USBPORT_TRANSFER, *PUSBPORT_TRANSFER;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static USBPORT_IRP_TABLE PendingTable, ActiveTable;
static USBPORT_DEVICE_EXTENSION Fdo = {{FALSE}, 0, 0, 0, FALSE, &PendingTable, &ActiveTable};
static DEVICE_OBJECT Device = {&Fdo};
static USBPORT_RHDEVICE_EXTENSION RootHub = {{TRUE}, &Device};
static DEVICE_OBJECT RootHubDevice = {&RootHub};
static PDEVICE_OBJECT CancelDevice = &RootHubDevice;
static USBPORT_ENDPOINT Endpoint;
static USBPORT_DEVICE_HANDLE Handle = {-1};
static int Flushed, HoldsDevice;

/* What another processor does at one step of the code that is tested. If it
 * needs the lock of the pending requests, it waits until the lock is free. */
enum { Nothing, RoutineSet, InTable, OnList, RoutineTaken };
static int Step;
static void (*Other)(void), (*Waiting)(void);
static void Reached(int s) { if (s == Step) { void (*Run)(void) = Other; Step = Nothing; Run(); } }
static void WithPendingLock(void (*Run)(void)) { if (!Fdo.FlushPendingTransferSpinLock) { Run(); return; } if (Waiting) Fail("two wait for the lock"); Waiting = Run; }

static KSPIN_LOCK CancelLock;
static void Lock(KSPIN_LOCK *l) { if ((*l)++) Fail("waits for a lock it holds"); }
static void Unlock(KSPIN_LOCK *l)
{
    if (!*l) Fail("releases a lock it does not hold");
    *l = 0;
    if (Waiting && l == &Fdo.FlushPendingTransferSpinLock) { void (*Run)(void) = Waiting; Waiting = NULL; Run(); }
}
#define KeAcquireSpinLock(l, i) (*(i) = 0, Lock(l))
#define KeReleaseSpinLock(l, i) Unlock(l)
#define KeAcquireSpinLockAtDpcLevel(l) Lock(l)
#define KeReleaseSpinLockFromDpcLevel(l) Unlock(l)
#define IoReleaseCancelSpinLock(i) Unlock(&CancelLock)
#define KeRaiseIrql(n, o) (*(o) = 0)
#define KeLowerIrql(o) ((void)0)
#define KeQueryInterruptTime() 1000
#define IoMarkIrpPending(i) ((i)->Marked = 1)
static LONG InterlockedIncrement(volatile LONG *p) { return __sync_add_and_fetch(p, 1); }
static LONG InterlockedDecrement(volatile LONG *p) { return __sync_sub_and_fetch(p, 1); }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { return __sync_val_compare_and_swap(p, c, v); }
typedef void (*CANCEL)(PDEVICE_OBJECT, PIRP);
static void USBPORT_CancelPendingTransferIrp(PDEVICE_OBJECT, PIRP);
static void USBPORT_CancelActiveTransferIrp(PDEVICE_OBJECT d, PIRP i) { Fail("cancels an active request"); }
static CANCEL SetRoutine(PIRP i, CANCEL r)
{
    CANCEL Old = i->CancelRoutine;
    i->CancelRoutine = r;
    if (r == USBPORT_CancelPendingTransferIrp) Reached(RoutineSet);
    if (!r && Old == USBPORT_CancelPendingTransferIrp) Reached(RoutineTaken);
    return Old;
}
#define IoSetCancelRoutine(i, r) SetRoutine(i, r)

static int On(PLIST_ENTRY h, PLIST_ENTRY e) { PLIST_ENTRY i; for (i = h->Flink; i != h; i = i->Flink) if (i == e) return 1; return 0; }
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void RemoveEntryList(PLIST_ENTRY e)
{
    if (!Endpoint.EndpointSpinLock) Fail("changes a list without its lock");
    if (!On(&Endpoint.PendingTransferList, e)) Fail("unlinks a transfer that is on no list");
    e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink;
}
static void Link(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void ExInterlockedInsertTailList(PLIST_ENTRY h, PLIST_ENTRY e, KSPIN_LOCK *l) { if (HoldsDevice && Handle.DeviceHandleLock) Fail("queues a request without holding the device"); Lock(l); Link(h, e); Unlock(l); Reached(OnList); }
static PVOID ExAllocatePoolWithTag(int p, size_t n, int t) { return malloc(n); }

/* Request n of the test. Nobody can touch its transfer and its URB once it is completed. */
static struct { PUSBPORT_TRANSFER Transfer; PURB Urb; IRP Irp; int Done; USBD_STATUS Status; } Log[3];
static int Has(PUSBPORT_IRP_TABLE t, PIRP i) { int n, Found = 0; for (n = 0; n < 0x200; n++) Found += t->irp[n] == i; return Found; }
static void USBPORT_CompleteTransferSafe(PUSBPORT_TRANSFER t, USBD_STATUS s)
{
    int n = 0;
    while (Log[n].Transfer != t) n++;
    if (Log[n].Done++) Fail("a request is completed twice");
    if (Fdo.FlushPendingTransferSpinLock || Fdo.FlushTransferSpinLock || Endpoint.EndpointSpinLock || CancelLock) Fail("completes a request with a lock held");
    if (Log[n].Irp.CancelRoutine) Fail("a completed request can still be cancelled");
    if (Has(&PendingTable, &Log[n].Irp) || Has(&ActiveTable, &Log[n].Irp) || On(&Endpoint.PendingTransferList, &t->TransferLink)) Fail("a completed request is still queued");
    if (t->Irp && (!Log[n].Irp.Marked || Log[n].Irp.IoStatus.Status != STATUS_PENDING)) Fail("the request was not marked pending");
    Log[n].Status = s;
    if (t->Irp) mprotect(Log[n].Urb, getpagesize(), PROT_NONE);
    mprotect(t, getpagesize(), PROT_NONE);
}
static void USBPORT_ResetEndpointIdle(PUSBPORT_ENDPOINT e) { }
static void USBPORT_InvalidateEndpointHandler(PDEVICE_OBJECT d, PUSBPORT_ENDPOINT e, int t) { }
static BOOLEAN USBPORT_EndpointWorker(PUSBPORT_ENDPOINT e, BOOLEAN l) { return FALSE; }
static void USBPORT_FlushMapTransfers(PDEVICE_OBJECT d) { }
#define USBPORT_FindUrbInIrpTable(t, u, i) ((void)0)
static BOOLEAN USBPORT_QueueActiveUrbToEndpoint(PUSBPORT_ENDPOINT e, PURB u)
{
    PUSBPORT_TRANSFER t = u->UrbControlTransfer.hca.Reserved8[0];
    t->Flags |= TRANSFER_FLAG_SUBMITED;
    Link(&e->TransferList, &t->TransferLink);
    return FALSE;
}
'''

# Every change of the table of pending requests goes through these
TABLE = r'''
static int TableNeedsLock;
static void Insert(PUSBPORT_IRP_TABLE t, PIRP i)
{
    if (t == &PendingTable && TableNeedsLock && !Fdo.FlushPendingTransferSpinLock) Fail("changes the table of pending requests without its lock");
    USBPORT_InsertIrpInTable(t, i);
    if (t == &PendingTable) Reached(InTable);
}
static PIRP Remove(PUSBPORT_IRP_TABLE t, PIRP i)
{
    if (t == &PendingTable && !Fdo.FlushPendingTransferSpinLock) Fail("changes the table of pending requests without its lock");
    return USBPORT_RemoveIrpFromTable(t, i);
}
#define USBPORT_InsertIrpInTable Insert
#define USBPORT_RemoveIrpFromTable Remove
'''

MAIN = r'''
static PVOID NewPage(void) { return mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); }
static void Prepare(int n)
{
    PUSBPORT_TRANSFER t = Log[n].Transfer = NewPage();
    PURB u = Log[n].Urb = NewPage();
    u->UrbControlTransfer.hca.Reserved8[0] = t;
    t->Urb = u; t->Irp = &Log[n].Irp; t->Endpoint = &Endpoint; t->TimeOut = 5;
    Log[n].Irp.Urb = u;
}
static void Queue(int n) { Prepare(n); USBPORT_QueuePendingTransferIrp(&Log[n].Irp); }
/* The same, the way the driver gets it. The caller holds the device for the routine. */
static void Submit(int n)
{
    PURB u = Log[n].Urb;
    u->UrbHeader.UsbdDeviceHandle = &Handle;
    u->UrbControlTransfer.TransferFlags = USBD_TRANSFER_DIRECTION_IN | USBD_DEFAULT_PIPE_TRANSFER;
    u->UrbControlTransfer.TransferBufferLength = 18;
    u->UrbControlTransfer.TransferBufferMDL = &Device;
    memcpy(u->UrbControlTransfer.SetupPacket, "\x80\6\0\1\0\0\x12\0", 8);
    Endpoint.EndpointProperties.TransferType = USBPORT_TRANSFER_TYPE_CONTROL;
    Handle.DeviceHandleLock = 0; HoldsDevice = 1;
    USBPORT_QueueTransferUrb(u);
    HoldsDevice = 0;
    if (Handle.DeviceHandleLock != -1) Fail("does not release the device once");
}
static void QueueUrb(int n) { Prepare(n); Submit(n); }
static void Flush(void) { USBPORT_FlushPendingTransfers(&Endpoint); }
/* The two halves of IoCancelIrp for the first request */
static CANCEL Routine;
static void CallRoutine(void) { Lock(&CancelLock); Routine(CancelDevice, &Log[0].Irp); }
static void SetFlag(void) { Log[0].Irp.Cancel = TRUE; }
static void TakeRoutine(void) { Routine = Log[0].Irp.CancelRoutine; Log[0].Irp.CancelRoutine = NULL; if (Routine) WithPendingLock(CallRoutine); }
static void Cancel(void) { SetFlag(); TakeRoutine(); }
static void At(int s, void (*Run)(void)) { Step = s; Other = Run; }

static int Pending(int n) { return !Log[n].Done && Log[n].Irp.CancelRoutine == USBPORT_CancelPendingTransferIrp && Has(&PendingTable, &Log[n].Irp) == 1 && On(&Endpoint.PendingTransferList, &Log[n].Transfer->TransferLink); }
static int Started(int n) { return !Log[n].Done && Log[n].Irp.CancelRoutine == USBPORT_CancelActiveTransferIrp && Has(&ActiveTable, &Log[n].Irp) == 1 && !Has(&PendingTable, &Log[n].Irp) && On(&Endpoint.TransferList, &Log[n].Transfer->TransferLink); }
static int Cancelled(int n) { if (!Log[n].Done) printf("  the request is never completed\n"); return Log[n].Done == 1 && Log[n].Status == USBD_STATUS_CANCELED; }
static int Idle(void) { return !Step && !Waiting && !Fdo.FlushPendingTransferSpinLock && !Fdo.FlushTransferSpinLock && !Endpoint.EndpointSpinLock && !CancelLock && !Endpoint.FlushPendingLock; }
/* The first request is gone, and the next one is started as usual */
static int GoesOn(void)
{
    Flush();
    if (!Cancelled(0)) return 0;
    Queue(1); Flush();
    if (!Started(1)) { printf("  the next request is not started\n"); return 0; }
    return IsListEmpty(&Endpoint.PendingTransferList) && Idle();
}

static int NotCancelled(void) { Queue(0); if (!Pending(0) || Log[0].Transfer->Time.QuadPart != 51000 || Log[0].Urb->UrbHeader.Status != USBD_STATUS_PENDING) return 0; Flush(); return Started(0) && Idle(); }
static int InOrder(void) { Queue(0); Queue(1); Queue(2); if (!Pending(0) || !Pending(1) || !Pending(2)) return 0; Flush(); return Started(0) && Endpoint.TransferList.Flink == &Log[0].Transfer->TransferLink && Idle(); }
/* Nobody has to flush the endpoint for this, which does not happen while the controller is suspended */
static int Before(void) { SetFlag(); Queue(0); return Cancelled(0) && GoesOn(); }
static int AfterRoutine(void) { At(RoutineSet, Cancel); Queue(0); return GoesOn(); }
static int AfterTable(void) { At(InTable, Cancel); Queue(0); return GoesOn(); }
static int AfterList(void) { At(OnList, Cancel); Queue(0); return GoesOn(); }
static int AfterAll(void) { Queue(0); Cancel(); return GoesOn(); }
static int OfTheController(void) { CancelDevice = &Device; Queue(0); Cancel(); return GoesOn(); }
/* IoCancelIrp has set the flag, but has not looked for the routine yet */
static int OnlyFlag(void) { At(RoutineSet, SetFlag); Queue(0); TakeRoutine(); return GoesOn(); }
static int FlagAfterTable(void) { At(InTable, SetFlag); Queue(0); TakeRoutine(); return GoesOn(); }
/* The others do not depend on the one that is cancelled */
static int BetweenOthers(void) { Queue(1); At(RoutineSet, Cancel); Queue(0); Queue(2); Flush(); Flush(); return Cancelled(0) && Started(1) && Started(2) && Idle(); }
/* Another processor flushes the endpoint while the request is queued */
static void FlushWithLock(void) { WithPendingLock(Flush); }
static int FlushAfterRoutine(void) { At(RoutineSet, FlushWithLock); Queue(0); Flush(); return Started(0) && Idle(); }
static int FlushAfterTable(void) { At(InTable, FlushWithLock); Queue(0); Flush(); return Started(0) && Idle(); }
static int FlushAfterList(void) { At(OnList, FlushWithLock); Queue(0); Flush(); return Started(0) && Idle(); }
/* The flush takes the routine first, so it completes the request itself */
static int WhileStarted(void) { Queue(0); At(RoutineTaken, Cancel); Flush(); return GoesOn(); }
/* The cancel routine was taken, but has not run yet: the flush leaves the request to it */
static int WhileRoutineWaits(void) { Queue(0); SetFlag(); Routine = Log[0].Irp.CancelRoutine; Log[0].Irp.CancelRoutine = NULL; Flush(); if (Log[0].Done || !IsListEmpty(&Endpoint.TransferList)) return 0; CallRoutine(); return GoesOn(); }
/* Nothing is started while the controller is being suspended, but it can still be cancelled */
static int WhileStopped(void) { Fdo.PendingTransfersStopped = TRUE; Queue(0); Queue(2); Flush(); if (!Pending(0) || !Pending(2)) return 0; Cancel(); Flush(); if (!Cancelled(0) || !Pending(2)) return 0; Fdo.PendingTransfersStopped = FALSE; Flush(); return Started(2) && Idle(); }
static int TableLocked(void) { TableNeedsLock = 1; Queue(0); Flush(); return Started(0) && Idle(); }

static int UrbStarted(void)
{
    PUSBPORT_TRANSFER t;
    QueueUrb(0); t = Log[0].Transfer;
    if (t->TransferParameters.TransferBufferLength != 18 || t->Direction != USBPORT_DMA_DIRECTION_FROM_DEVICE || t->TransferBufferMDL != &Device || Flushed != 1) return 0;
    if (memcmp(&t->TransferParameters.SetupPacket, "\x80\6\0\1\0\0\x12\0", 8) || Log[0].Urb->UrbHeader.Function != URB_FUNCTION_CONTROL_TRANSFER) return 0;
    return Started(0) && Idle();
}
static int UrbBefore(void) { SetFlag(); QueueUrb(0); return GoesOn(); }
static int UrbAfterRoutine(void) { At(RoutineSet, Cancel); QueueUrb(0); return GoesOn(); }
static int UrbAfterTable(void) { At(InTable, Cancel); QueueUrb(0); return GoesOn(); }
static int UrbAfterList(void) { At(OnList, Cancel); QueueUrb(0); return GoesOn(); }
/* Another processor starts the request and the device answers at once */
static void Answer(void)
{
    PUSBPORT_TRANSFER t = Log[0].Transfer;
    Flush();
    if (!On(&Endpoint.TransferList, &t->TransferLink)) Fail("the request was not started");
    InitializeListHead(&Endpoint.TransferList);
    Log[0].Irp.CancelRoutine = NULL;
    if (t->Irp) USBPORT_RemoveIrpFromTable(&ActiveTable, &Log[0].Irp);
    USBPORT_CompleteTransferSafe(t, USBD_STATUS_SUCCESS);
}
static void AnswerWithLock(void) { WithPendingLock(Answer); }
static int Answered(void) { if (Log[0].Done != 1 || Log[0].Status != USBD_STATUS_SUCCESS) return 0; QueueUrb(1); return Started(1) && Idle(); }
static int UrbAnswered(void) { At(OnList, AnswerWithLock); QueueUrb(0); return Answered(); }
static int WithoutIrp(void) { Prepare(0); Log[0].Transfer->Irp = NULL; Submit(0); return !Log[0].Done && On(&Endpoint.TransferList, &Log[0].Transfer->TransferLink) && !Log[0].Irp.Marked && Idle(); }
static int WithoutIrpAnswered(void) { At(OnList, AnswerWithLock); Prepare(0); Log[0].Transfer->Irp = NULL; Submit(0); return Answered(); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child)
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
static void Case(const char *What, int (*Test)(void))
{
    int Result;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        alarm(10);
        InitializeListHead(&Endpoint.PendingTransferList); InitializeListHead(&Endpoint.TransferList);
        Endpoint.FdoDevice = &Device;
        Result = Test() ? 0 : 1;
        fflush(stdout);
        _exit(Result);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) && WTERMSIG(Result) == SIGALRM ? " (never ends)" : WIFSIGNALED(Result) || WEXITSTATUS(Result) > 1 ? " (uses memory that is not its own)" : "");
}
int main(void)
{
    Case("queued and started", NotCancelled);
    Case("three are queued and started in order", InOrder);
    Case("cancelled before it is queued", Before);
    Case("cancelled once it has a cancel routine", AfterRoutine);
    Case("cancelled once it is in the table", AfterTable);
    Case("cancelled once it is on the list", AfterList);
    Case("cancelled after it was queued", AfterAll);
    Case("cancelled with the device object of the controller", OfTheController);
    Case("the cancel flag is set once it has a cancel routine", OnlyFlag);
    Case("the cancel flag is set once it is in the table", FlagAfterTable);
    Case("cancelled between two others", BetweenOthers);
    Case("another processor flushes once it has a cancel routine", FlushAfterRoutine);
    Case("another processor flushes once it is in the table", FlushAfterTable);
    Case("another processor flushes once it is on the list", FlushAfterList);
    Case("cancelled while it is started", WhileStarted);
    Case("flushed before the cancel routine runs", WhileRoutineWaits);
    Case("queued and cancelled while the controller is being suspended", WhileStopped);
    Case("the table is only changed with its lock", TableLocked);
    Case("an URB is queued and started", UrbStarted);
    Case("an URB is cancelled before it is queued", UrbBefore);
    Case("an URB is cancelled once it has a cancel routine", UrbAfterRoutine);
    Case("an URB is cancelled once it is in the table", UrbAfterTable);
    Case("an URB is cancelled once it is on the list", UrbAfterList);
    Case("an URB is answered before the routine that queues it returns", UrbAnswered);
    Case("an URB without an IRP is queued and started", WithoutIrp);
    Case("an URB without an IRP is answered before the routine that queues it returns", WithoutIrpAnswered);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/usb/usbport'
header, queue = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('usbport.h', 'queue.c'))


def function(name):
    found = re.search(r'(?m)^(VOID|PIRP)\nNTAPI\n(USBPORT_' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', queue, re.S)
    return 'static ' + found.group(1) + ' ' + found.group(2)


code = re.findall(r'(?m)^#define (?:TRANSFER_FLAG_|ENDPOINT_FLAG_|USBPORT_FLAG_HC_SUSPEND).*$', header) + [PREFIX]
code += [function(n) for n in ('InsertIrpInTable', 'RemoveIrpFromTable')] + [TABLE]
code += [function(n) for n in ('RemovePendingTransferIrp', 'CancelPendingTransferIrp', 'FlushPendingTransfers', 'QueuePendingUrbToEndpoint', 'QueuePendingTransferIrp', 'QueueTransferUrb')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
