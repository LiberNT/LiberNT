# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Cancel a transfer of the USB port driver before, while and after its buffer is mapped
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# A transfer and its URB cannot be touched any more once they are completed
PREFIX = r'''
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#define IN
#define OUT
#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DPRINT_CORE(...) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PAGE_SIZE 4096
#define ADDRESS_AND_SIZE_TO_SPAN_PAGES(a, l) (((l) + PAGE_SIZE - 1) / PAGE_SIZE)
enum { USBD_STATUS_SUCCESS, USBD_STATUS_CANCELED, USBD_STATUS_TIMEOUT, USBD_STATUS_DEVICE_GONE, USBD_STATUS_INTERNAL_HC_ERROR, USBD_STATUS_INSUFFICIENT_RESOURCES, USBD_STATUS_REQUEST_FAILED };
enum { USBPORT_TRANSFER_TYPE_BULK = 2, USBPORT_DMA_DIRECTION_TO_DEVICE = 1, UsbFullSpeed = 1, UsbHighSpeed, UsbSuperSpeed, INVALIDATE_ENDPOINT_WORKER_THREAD, NormalPagePriority, DeallocateObjectKeepRegisters };
typedef int IO_ALLOCATION_ACTION;
typedef void *PVOID;
typedef uint8_t BOOLEAN, KIRQL;
typedef uint32_t ULONG;
typedef int32_t NTSTATUS, LONG, *PLONG, USBD_STATUS;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef struct { uint64_t QuadPart; } PHYSICAL_ADDRESS;
#define LowPart QuadPart
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef int KSPIN_LOCK, KDPC, MDL, *PMDL;
typedef struct { LONG DeviceHandleLock; ULONG DeviceAddress, PortNumber; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct { struct { PUSBPORT_DEVICE_HANDLE UsbdDeviceHandle; USBD_STATUS Status; } UrbHeader; struct { struct { PVOID Reserved8[8]; } hca; PMDL TransferBufferMDL; } UrbControlTransfer; int UrbIsochronousTransfer; } URB, *PURB;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { KIRQL CancelIrql; PURB Urb; int Active; PVOID CancelRoutine; } IRP, *PIRP;
#define URB_FROM_IRP(i) ((i)->Urb)
struct _DMA_ADAPTER;
typedef IO_ALLOCATION_ACTION (*CALLBACK)(PDEVICE_OBJECT, PIRP, PVOID, PVOID);
typedef struct { PHYSICAL_ADDRESS (*MapTransfer)(struct _DMA_ADAPTER *, PMDL, PVOID, PVOID, ULONG *, BOOLEAN); NTSTATUS (*AllocateAdapterChannel)(struct _DMA_ADAPTER *, PDEVICE_OBJECT, ULONG, CALLBACK, PVOID); } DMA_OPERATIONS, *PDMA_OPERATIONS;
typedef struct _DMA_ADAPTER { PDMA_OPERATIONS DmaOperations; } DMA_ADAPTER, *PDMA_ADAPTER;
typedef struct { KSPIN_LOCK FlushTransferSpinLock, MapTransferSpinLock, DoneTransferSpinLock; LIST_ENTRY MapTransferList, DoneTransferList; volatile LONG MapTransferBusy, MapTransferCallbackState; KDPC MapTransferDpc, TransferFlushDpc; PDMA_ADAPTER DmaAdapter; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { int IsPDO; PDEVICE_OBJECT FdoDevice; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef struct { PDEVICE_OBJECT FdoDevice; ULONG Flags; KSPIN_LOCK EndpointSpinLock; KIRQL EndpointOldIrql; LIST_ENTRY TransferList, CancelList; PUSBPORT_DEVICE_HANDLE DeviceHandle; LONG LockCounter; ULONG StateLast, StateNext; struct { ULONG TransferType, DeviceSpeed, EndpointAddress, DeviceAddress, PortNumber; } EndpointProperties; } USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct { PHYSICAL_ADDRESS SgPhysicalAddress; SIZE_T SgTransferLength, SgOffset; } USBPORT_SCATTER_GATHER_ELEMENT;
typedef struct { ULONG Flags; ULONG_PTR CurrentVa; PVOID MappedSystemVa; ULONG SgElementCount; USBPORT_SCATTER_GATHER_ELEMENT SgElement[4]; } USBPORT_SCATTER_GATHER_LIST, *PUSBPORT_SCATTER_GATHER_LIST;
typedef struct _USBPORT_TRANSFER { ULONG Flags; PIRP Irp; PURB Urb; PUSBPORT_ENDPOINT Endpoint; PDEVICE_OBJECT FdoDevice; struct { SIZE_T TransferBufferLength; ULONG TransferFlags; } TransferParameters; PMDL TransferBufferMDL; struct { uint64_t PhysicalAddress; } *BounceBuffer; ULONG Direction; LIST_ENTRY TransferLink, SplitTransfersList, SplitLink, DoneLink; KSPIN_LOCK TransferSpinLock; USBD_STATUS USBDStatus; ULONG CompletedTransferLen, NumberOfMapRegisters; PVOID MapRegisterBase; int IsoBroken; USBPORT_SCATTER_GATHER_LIST SgList; } USBPORT_TRANSFER, *PUSBPORT_TRANSFER;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static USBPORT_DEVICE_EXTENSION Fdo;
static DEVICE_OBJECT Device = {&Fdo};
static USBPORT_RHDEVICE_EXTENSION RootHub = {1, &Device};
static DEVICE_OBJECT RootHubDevice = {&RootHub};
static USBPORT_DEVICE_HANDLE Handle;
static USBPORT_ENDPOINT Endpoint;
static MDL Mdl;

/* Another processor gets its turn once the lock it waits for is free */
static KSPIN_LOCK CancelLock, *OtherLock;
static void (*Other)(void);
static void Lock(KSPIN_LOCK *l) { if ((*l)++) Fail("waits for a lock it holds"); }
static void Unlock(KSPIN_LOCK *l)
{
    if (!*l) Fail("releases a lock it does not hold");
    *l = 0;
    if (Other && l == OtherLock) { void (*Run)(void) = Other; Other = NULL; Run(); }
}
#define KeAcquireSpinLock(l, i) (*(i) = 0, Lock(l))
#define KeReleaseSpinLock(l, i) Unlock(l)
#define KeAcquireSpinLockAtDpcLevel(l) Lock(l)
#define KeReleaseSpinLockFromDpcLevel(l) Unlock(l)
#define IoAcquireCancelSpinLock(i) (*(i) = 0, Lock(&CancelLock))
#define IoReleaseCancelSpinLock(i) Unlock(&CancelLock)
#define IoSetCancelRoutine(i, r) ((i)->CancelRoutine = (PVOID)(r))
#define KeGetCurrentIrql() 2
#define DISPATCH_LEVEL 2
static LONG InterlockedOr(volatile LONG *p, LONG v) { return __sync_fetch_and_or(p, v); }
static LONG InterlockedAnd(volatile LONG *p, LONG v) { return __sync_fetch_and_and(p, v); }
static LONG InterlockedIncrement(volatile LONG *p) { return __sync_add_and_fetch(p, 1); }
static LONG InterlockedDecrement(volatile LONG *p) { return __sync_sub_and_fetch(p, 1); }
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG o = *p; *p = v; return o; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { return __sync_val_compare_and_swap(p, c, v); }
static BOOLEAN InterlockedBitTestAndSet(volatile LONG *p, LONG b) { return (__sync_fetch_and_or(p, 1 << b) >> b) & 1; }

/* A shared list is only changed by the owner of its lock */
static int On(PLIST_ENTRY Head, PLIST_ENTRY e) { for (PLIST_ENTRY i = Head->Flink; i != Head; i = i->Flink) if (i == e) return 1; return 0; }
static void Owned(PLIST_ENTRY e)
{
    if ((e == &Fdo.MapTransferList || On(&Fdo.MapTransferList, e)) && !Fdo.MapTransferSpinLock) Fail("changes the mapping list without its lock");
    if ((e == &Endpoint.TransferList || On(&Endpoint.TransferList, e) || e == &Endpoint.CancelList || On(&Endpoint.CancelList, e)) && !Endpoint.EndpointSpinLock) Fail("changes a list of the endpoint without its lock");
}
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void RemoveEntryList(PLIST_ENTRY e)
{
    Owned(e);
    if (e->Flink->Blink != e || e->Blink->Flink != e) Fail("unlinks a transfer that is on no list");
    e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink;
}
static void RemoveHeadList(PLIST_ENTRY h) { RemoveEntryList(h->Flink); }
static void Link(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e)
{
    Owned(h);
#ifdef TRANSFER_FLAG_MAP_QUEUED
    if (!(CONTAINING_RECORD(e, USBPORT_TRANSFER, TransferLink)->Flags & TRANSFER_FLAG_MAP_QUEUED) != (h != &Fdo.MapTransferList)) Fail("the flags do not tell which list the transfer is on");
#endif
    Link(h, e);
}
static void ExInterlockedInsertTailList(PLIST_ENTRY h, PLIST_ENTRY e, KSPIN_LOCK *l) { Lock(l); Link(h, e); *l = 0; }
static BOOLEAN KeInsertQueueDpc(KDPC *d, PVOID a, PVOID b) { (*d)++; return TRUE; }

/* Transfer n of the test and what became of it */
static struct { PUSBPORT_TRANSFER Transfer; PURB Urb; IRP Irp; int Done; USBD_STATUS Status; } Log[3];
static PVOID NewPage(void) { return mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); }
static void USBPORT_CompleteTransfer(PURB Urb, USBD_STATUS Status)
{
    int n = 0;
    while (Log[n].Urb != Urb) n++;
    if (Log[n].Done++) Fail("a transfer is completed twice");
    if (Log[n].Irp.Active || Log[n].Irp.CancelRoutine) Fail("a completed request can still be cancelled");
    if (Fdo.FlushTransferSpinLock || Fdo.MapTransferSpinLock || Endpoint.EndpointSpinLock || CancelLock) Fail("completes a transfer with a lock held");
    if (On(&Fdo.MapTransferList, &Log[n].Transfer->TransferLink) || On(&Endpoint.TransferList, &Log[n].Transfer->TransferLink)) Fail("completes a transfer that is still on a list");
    if (On(&Fdo.DoneTransferList, &Log[n].Transfer->DoneLink)) Fail("frees a transfer that still waits for its completion");
    Log[n].Status = Status;
    mprotect(Log[n].Transfer, getpagesize(), PROT_NONE);
    mprotect(Urb, getpagesize(), PROT_NONE);
}
static void USBPORT_CompleteTransferSafe(PUSBPORT_TRANSFER t, USBD_STATUS s) { USBPORT_CompleteTransfer(t->Urb, s); }
static void USBPORT_CleanupTransferOnBadUrb(PUSBPORT_TRANSFER t, USBD_STATUS s) { Fail("the transfer lost its URB"); }
static void USBPORT_USBDStatusToNtStatus(PURB u, USBD_STATUS s) { u->UrbHeader.Status = s; }
static PIRP USBPORT_FindActiveTransferIrp(PDEVICE_OBJECT d, PIRP i) { return i->Active ? i : NULL; }
static void USBPORT_RemoveActiveTransferIrp(PDEVICE_OBJECT d, PIRP i) { i->Active = 0; }
static void USBPORT_FlushAbortList(PUSBPORT_ENDPOINT e) { }
static int Woken;
static void USBPORT_InvalidateEndpointHandler(PDEVICE_OBJECT d, PUSBPORT_ENDPOINT e, int t) { Woken++; }
static BOOLEAN USBPORT_EndpointWorker(PUSBPORT_ENDPOINT e, BOOLEAN l) { return FALSE; }
static PVOID MmGetSystemAddressForMdlSafe(PMDL m, int p) { return m; }
#define MmGetMdlVirtualAddress(m) ((PVOID)(m))
#define USBPORT_RETURN_ADDRESS() NULL
static volatile LONG USBPORT_DuplicateDoneTransferCount;
/* Nothing in here is large enough to be split */
static void USBPORT_SplitTransfer(PDEVICE_OBJECT d, PUSBPORT_ENDPOINT e, PUSBPORT_TRANSFER t, PLIST_ENTRY l) { InitializeListHead(l); InsertTailList(l, &t->TransferLink); }
static BOOLEAN USBPORT_QueueDoneTransfer(PUSBPORT_TRANSFER, USBD_STATUS, BOOLEAN);
static USBD_STATUS USBPORT_InitializeIsoTransfer(PDEVICE_OBJECT d, int *u, PUSBPORT_TRANSFER t) { return t->IsoBroken ? USBD_STATUS_REQUEST_FAILED : USBD_STATUS_SUCCESS; }
static void USBPORT_FlushIsoTransfer(PUSBPORT_TRANSFER t) { USBPORT_QueueDoneTransfer(t, USBD_STATUS_CANCELED, TRUE); }

/* The adapter: it can be out of map registers, or have none for now */
static int Maps, NoMapping, NoRegisters;
static void (*Meanwhile)(void);
static struct { CALLBACK Routine; PVOID Context; } Waiting;
static PHYSICAL_ADDRESS MapTransfer(PDMA_ADAPTER a, PMDL m, PVOID r, PVOID v, ULONG *l, BOOLEAN w) { PHYSICAL_ADDRESS p = {0x1000}; if (NoMapping) *l = 0; return p; }
static void RunMapping(void)
{
    if (Meanwhile) { void (*Run)(void) = Meanwhile; Meanwhile = NULL; Run(); }
    Maps++;
    Waiting.Routine(&Device, NULL, NULL, Waiting.Context);
}
static NTSTATUS AllocateAdapterChannel(PDMA_ADAPTER a, PDEVICE_OBJECT d, ULONG n, CALLBACK c, PVOID x)
{
    if (NoRegisters == 2) return STATUS_INSUFFICIENT_RESOURCES;
    Waiting.Routine = c; Waiting.Context = x;
    if (!NoRegisters) RunMapping();
    return STATUS_SUCCESS;
}
static DMA_OPERATIONS Operations = {MapTransfer, AllocateAdapterChannel};
static DMA_ADAPTER Adapter = {&Operations};
'''

MAIN = r'''
/* What USBPORT_FlushPendingTransfers does with a request */
static void Queue(int n, size_t Length, ULONG Flags)
{
    PUSBPORT_TRANSFER t = Log[n].Transfer = NewPage();
    PURB u = Log[n].Urb = NewPage();
    u->UrbHeader.UsbdDeviceHandle = &Handle;
    u->UrbControlTransfer.hca.Reserved8[0] = t;
    u->UrbControlTransfer.TransferBufferMDL = &Mdl;
    t->Flags = Flags; t->Urb = u; t->Irp = &Log[n].Irp; t->Endpoint = &Endpoint; t->FdoDevice = &Device;
    t->TransferParameters.TransferBufferLength = Length; t->Direction = USBPORT_DMA_DIRECTION_TO_DEVICE;
    Log[n].Irp.Urb = u; Log[n].Irp.Active = 1; Log[n].Irp.CancelRoutine = (PVOID)USBPORT_CancelActiveTransferIrp;
    Lock(&Fdo.FlushTransferSpinLock);
    if (USBPORT_QueueActiveUrbToEndpoint(&Endpoint, u) != (Length != 0)) Fail("only a transfer with data is mapped");
    Unlock(&Fdo.FlushTransferSpinLock);
}
static void Map(void) { if (!InterlockedCompareExchange(&Fdo.MapTransferBusy, 1, 0)) USBPORT_SubmitMapTransfer(&Device); }
static void Cancel(int n)
{
    if (!Log[n].Irp.CancelRoutine) return;
    Log[n].Irp.CancelRoutine = NULL;
    Lock(&CancelLock);
    USBPORT_CancelActiveTransferIrp(&RootHubDevice, &Log[n].Irp);
}
static void CancelFirst(void) { Cancel(0); }
/* The part of USBPORT_FlushDoneTransfers that takes a transfer off its list */
static void RunDpc(void)
{
    while (!IsListEmpty(&Fdo.DoneTransferList))
    {
        PUSBPORT_TRANSFER t = CONTAINING_RECORD(Fdo.DoneTransferList.Flink, USBPORT_TRANSFER, DoneLink);
        t->DoneLink.Flink->Blink = t->DoneLink.Blink; t->DoneLink.Blink->Flink = t->DoneLink.Flink;
        Lock(&Endpoint.EndpointSpinLock);
        if (t->TransferLink.Flink) RemoveEntryList(&t->TransferLink);
        Unlock(&Endpoint.EndpointSpinLock);
        USBPORT_DoneTransfer(t);
    }
}
static int Ended(int n, USBD_STATUS s) { return Log[n].Done == 1 && Log[n].Status == s; }
/* The transfer waits for the controller, and nothing else holds the device */
static int Ready(int n) { return !Log[n].Done && On(&Endpoint.TransferList, &Log[n].Transfer->TransferLink) && Log[n].Transfer->Flags & TRANSFER_FLAG_DMA_MAPPED && Log[n].Transfer->SgList.SgElementCount == 1; }
static int Free(void) { if (Handle.DeviceHandleLock) printf("  the device is still held %d times\n", Handle.DeviceHandleLock); return !Handle.DeviceHandleLock; }
static void Finish(int n, USBD_STATUS s) { Lock(&Endpoint.EndpointSpinLock); USBPORT_QueueDoneTransfer(Log[n].Transfer, s, TRUE); Unlock(&Endpoint.EndpointSpinLock); }

static int Mapped(void) { Queue(0, 64, 0); Queue(1, 64, TRANSFER_FLAG_ISO); if (Handle.DeviceHandleLock != 2) return 0; Map(); return Ready(0) && Ready(1) && Maps == 2 && Free() && !Fdo.MapTransferBusy; }
static int Queued(void) { Queue(0, 64, 0); Cancel(0); Map(); return Ended(0, USBD_STATUS_CANCELED) && !Maps && Woken && Free(); }
static int QueuedIso(void) { Queue(0, 64, TRANSFER_FLAG_ISO); Cancel(0); Map(); return Ended(0, USBD_STATUS_CANCELED) && !Maps && Free(); }
static int Between(void) { Queue(0, 64, 0); Queue(1, 64, 0); Queue(2, 64, 0); Cancel(1); Map(); return Ended(1, USBD_STATUS_CANCELED) && Ready(0) && Ready(2) && Maps == 2 && Free(); }
/* The first one waits for map registers, so the second one stays on the list */
static int BehindAnother(void) { NoRegisters = 1; Queue(0, 64, 0); Map(); Queue(1, 64, 0); Map(); Cancel(1); return Ended(1, USBD_STATUS_CANCELED) && !Log[0].Done && Handle.DeviceHandleLock == 1 && (RunMapping(), Ready(0)) && Free(); }
static int HeldMeanwhile;
static void DeviceIsHeld(void) { HeldMeanwhile = Handle.DeviceHandleLock; }
static int HeldUntilTheEnd(void) { Queue(0, 64, 0); OtherLock = &Endpoint.EndpointSpinLock; Other = DeviceIsHeld; Cancel(0); return HeldMeanwhile == 1 && Ended(0, USBD_STATUS_CANCELED) && Free(); }
static int CancelMapped(ULONG Flags) { Queue(0, 64, Flags); Meanwhile = CancelFirst; Map(); if (!IsListEmpty(&Endpoint.TransferList)) Fail("a cancelled transfer is queued for the controller"); RunDpc(); return Ended(0, USBD_STATUS_CANCELED) && Maps == 1 && Free(); }
static int WhileMapped(void) { return CancelMapped(0); }
static int WhileMappedIso(void) { return CancelMapped(TRANSFER_FLAG_ISO); }
static int WaitingForRegisters(void) { NoRegisters = 1; Queue(0, 64, 0); Map(); Cancel(0); RunMapping(); RunDpc(); return Ended(0, USBD_STATUS_CANCELED) && Free(); }
static int AfterMapping(void) { Queue(0, 64, 0); Map(); Cancel(0); return Ended(0, USBD_STATUS_CANCELED) && IsListEmpty(&Endpoint.TransferList) && Free(); }
static int WithoutData(void) { Queue(0, 0, 0); Cancel(0); return Ended(0, USBD_STATUS_CANCELED) && Free(); }
static int Submitted(void) { Queue(0, 64, 0); Map(); Log[0].Transfer->Flags |= TRANSFER_FLAG_SUBMITED; Cancel(0); return Ready(0) && Log[0].Transfer->Flags & TRANSFER_FLAG_CANCELED && Woken; }
static int Split(void)
{
    static USBPORT_TRANSFER Part;
    Queue(0, 64, 0); Map();
    Lock(&Endpoint.EndpointSpinLock); RemoveEntryList(&Log[0].Transfer->TransferLink); Unlock(&Endpoint.EndpointSpinLock);
    Log[0].Transfer->Flags |= TRANSFER_FLAG_PARENT;
    InitializeListHead(&Log[0].Transfer->SplitTransfersList);
    Link(&Log[0].Transfer->SplitTransfersList, &Part.SplitLink);
    Cancel(0);
    return !Log[0].Done && Part.Flags == TRANSFER_FLAG_CANCELED;
}
/* The controller refused the transfer: it keeps its place until the DPC runs */
static int Refused(void) { Queue(0, 64, 0); Map(); Finish(0, USBD_STATUS_REQUEST_FAILED); Cancel(0); RunDpc(); return Ended(0, USBD_STATUS_REQUEST_FAILED) && Free(); }
static int NoChannel(void) { NoRegisters = 2; Queue(0, 64, 0); Map(); Cancel(0); RunDpc(); return Ended(0, USBD_STATUS_INSUFFICIENT_RESOURCES) && Free(); }
static int MappingFails(void) { NoMapping = 1; Queue(0, 64, 0); Map(); RunDpc(); return Ended(0, USBD_STATUS_INTERNAL_HC_ERROR) && Free(); }
static int IsoFails(void) { Queue(0, 64, TRANSFER_FLAG_ISO); Log[0].Transfer->IsoBroken = 1; Map(); RunDpc(); return Ended(0, USBD_STATUS_REQUEST_FAILED) && Free(); }
/* The mapping routine is not finished when another processor ends the transfer */
static void FinishFirst(void) { Finish(0, USBD_STATUS_SUCCESS); RunDpc(); }
static int EndsEarly(void) { Queue(0, 64, 0); OtherLock = &Endpoint.EndpointSpinLock; Other = FinishFirst; Map(); return Ended(0, USBD_STATUS_SUCCESS) && Free(); }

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
    int Result = 0;
    pid_t Child;
    fflush(stdout);
    Child = fork();
    if (!Child)
    {
        InitializeListHead(&Fdo.MapTransferList); InitializeListHead(&Fdo.DoneTransferList);
        InitializeListHead(&Endpoint.TransferList); InitializeListHead(&Endpoint.CancelList);
        Fdo.DmaAdapter = &Adapter; Endpoint.FdoDevice = &Device; Endpoint.Flags = ENDPOINT_FLAG_DMA_TYPE;
        Result = Test() ? 0 : 1;
        fflush(stdout);
        _exit(Result);
    }
    Result = WaitForCase(Child);
    Cases++;
    if (!Result) return;
    Failures++;
    printf("FAIL %s%s\n", What, WIFSIGNALED(Result) || WEXITSTATUS(Result) > 1 ? " (uses memory that is not its own)" : "");
}
int main(void)
{
    Case("mapped and not cancelled", Mapped);
    Case("cancelled while it waits to be mapped", Queued);
    Case("isochronous, cancelled while it waits to be mapped", QueuedIso);
    Case("cancelled between two others that wait to be mapped", Between);
    Case("cancelled behind one that waits for map registers", BehindAnother);
    Case("the device is held until the cancel routine is done", HeldUntilTheEnd);
    Case("cancelled while it is mapped", WhileMapped);
    Case("isochronous, cancelled while it is mapped", WhileMappedIso);
    Case("cancelled while it waits for map registers", WaitingForRegisters);
    Case("cancelled after it was mapped", AfterMapping);
    Case("cancelled without data", WithoutData);
    Case("cancelled after the controller got it", Submitted);
    Case("cancelled after it was split", Split);
    Case("cancelled after the controller refused it", Refused);
    Case("cancelled after it got no adapter channel", NoChannel);
    Case("cannot be mapped", MappingFails);
    Case("isochronous and cannot be set up", IsoFails);
    Case("ends before the mapping routine does", EndsEarly);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/usb/usbport'
header, queue, usbport = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('usbport.h', 'queue.c', 'usbport.c'))


def function(source, name):
    found = re.search(r'(?m)^(NTSTATUS|VOID|BOOLEAN|IO_ALLOCATION_ACTION)\n(?:NTAPI\n)?(' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', source, re.S)
    return 'static ' + found.group(1) + ' ' + found.group(2)


code = re.findall(r'(?m)^#define (?:TRANSFER|ENDPOINT)_FLAG_.*$', header) + re.findall(r'(?m)^#define USBPORT_MAP_CALLBACK_.*$', usbport) + [PREFIX]
code += [function(queue, 'USBPORT_' + n) for n in ('FlushCancelList', 'CancelActiveTransferIrp', 'QueueActiveUrbToEndpoint')]
code += [function(usbport, 'USBPORT_' + n) for n in ('QueueDoneTransfer', 'DoneTransfer', 'MapTransfer', 'SubmitMapTransfer')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
