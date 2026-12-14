# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Cancel, abort, split or flush a transfer of the USB port driver before, while and after its buffer is mapped
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

# A transfer and its URB cannot be touched any more once they are completed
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
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PAGE_SIZE 4096
#define USBPORT_ENDPOINT_ACTIVE 3
#define USBPORT_ENDPOINT_REMOVE 4
#define USBPORT_ENDPOINT_CLOSED 5
#define USB_MINIPORT_FLAGS_USB2 0x10
#define BUGCODE_USB_DRIVER 0xFE
#define IO_NO_INCREMENT 0
#define USB_PORT_TAG 0
#define NonPagedPool 0
#define RtlCopyMemory memcpy
#define ADDRESS_AND_SIZE_TO_SPAN_PAGES(a, l) (((l) + PAGE_SIZE - 1) / PAGE_SIZE)
enum { USBD_STATUS_SUCCESS, USBD_STATUS_CANCELED, USBD_STATUS_TIMEOUT, USBD_STATUS_DEVICE_GONE, USBD_STATUS_INTERNAL_HC_ERROR, USBD_STATUS_INSUFFICIENT_RESOURCES, USBD_STATUS_REQUEST_FAILED };
enum { USBPORT_TRANSFER_TYPE_CONTROL, USBPORT_TRANSFER_TYPE_ISOCHRONOUS, USBPORT_TRANSFER_TYPE_BULK, USBPORT_TRANSFER_TYPE_INTERRUPT };
enum { USBPORT_DMA_DIRECTION_TO_DEVICE = 1, UsbFullSpeed = 1, UsbHighSpeed, UsbSuperSpeed, INVALIDATE_ENDPOINT_WORKER_THREAD, INVALIDATE_ENDPOINT_INT_NEXT_SOF, NormalPagePriority, DeallocateObjectKeepRegisters };
typedef int IO_ALLOCATION_ACTION;
typedef void *PVOID;
typedef uint8_t BOOLEAN, KIRQL;
typedef uint32_t ULONG, *PULONG;
typedef int32_t NTSTATUS, LONG, *PLONG, USBD_STATUS;
typedef uintptr_t ULONG_PTR;
typedef size_t SIZE_T;
typedef struct { uint64_t QuadPart; } PHYSICAL_ADDRESS;
#define LowPart QuadPart
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef int KSPIN_LOCK, KDPC, MDL, *PMDL;
typedef struct { LONG DeviceHandleLock; ULONG DeviceAddress, PortNumber; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct { struct { PUSBPORT_DEVICE_HANDLE UsbdDeviceHandle; USBD_STATUS Status; } UrbHeader; struct { struct { PVOID Reserved8[8]; } hca; PMDL TransferBufferMDL; } UrbControlTransfer; struct { ULONG StartFrame, NumberOfPackets; } UrbIsochronousTransfer; } URB, *PURB;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { KIRQL CancelIrql; PURB Urb; BOOLEAN Cancel; int Pending, Active; PVOID CancelRoutine; struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail; struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; } IRP, *PIRP;
#define URB_FROM_IRP(i) ((i)->Urb)
struct _DMA_ADAPTER;
typedef IO_ALLOCATION_ACTION (*CALLBACK)(PDEVICE_OBJECT, PIRP, PVOID, PVOID);
typedef struct { PHYSICAL_ADDRESS (*MapTransfer)(struct _DMA_ADAPTER *, PMDL, PVOID, PVOID, ULONG *, BOOLEAN); NTSTATUS (*AllocateAdapterChannel)(struct _DMA_ADAPTER *, PDEVICE_OBJECT, ULONG, CALLBACK, PVOID); } DMA_OPERATIONS, *PDMA_OPERATIONS;
typedef struct _DMA_ADAPTER { PDMA_OPERATIONS DmaOperations; } DMA_ADAPTER, *PDMA_ADAPTER;
typedef int MPSTATUS;
typedef struct { ULONG MiniPortFlags; ULONG (*Get32BitFrameNumber)(PVOID); void (*AbortTransfer)(PVOID, PVOID, PVOID, PULONG); void (*SuspendController)(PVOID); MPSTATUS (*ResumeController)(PVOID); void (*StopController)(PVOID, BOOLEAN); MPSTATUS (*StartController)(PVOID, PVOID); ULONG MiniPortExtensionSize, MiniPortResourcesSize; } USBPORT_REGISTRATION_PACKET, *PUSBPORT_REGISTRATION_PACKET;
typedef struct { USBPORT_REGISTRATION_PACKET Packet; } USBPORT_MINIPORT_INTERFACE;
typedef struct { struct { PVOID DumpContext, KeyboardContext; } Aux; USBPORT_MINIPORT_INTERFACE *MiniPortInterface; PVOID MiniPortExt; ULONG Flags, TimerFlags, MiniPortFlags, Bandwidth[32]; PVOID ActiveIrpTable; KSPIN_LOCK FlushPendingTransferSpinLock, MiniportSpinLock, EndpointListSpinLock, TtSpinLock, TimerFlagsSpinLock; BOOLEAN PendingTransfersStopped; struct { PVOID StartVA; BOOLEAN IsChirpHandled; } UsbPortResources; KSPIN_LOCK FlushTransferSpinLock, MapTransferSpinLock, DoneTransferSpinLock; LIST_ENTRY MapTransferList, DoneTransferList, EndpointList; volatile LONG MapTransferBusy, MapTransferCallbackState; KDPC MapTransferDpc, TransferFlushDpc; PDMA_ADAPTER DmaAdapter; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { int IsPDO; PDEVICE_OBJECT FdoDevice; PVOID Endpoint; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef struct { ULONG Flags, MaxBandwidth; LIST_ENTRY EndpointList; } USB2_TT_EXTENSION, *PUSB2_TT_EXTENSION;
typedef struct { PDEVICE_OBJECT FdoDevice; ULONG Flags; KSPIN_LOCK EndpointSpinLock, StateChangeSpinLock; KIRQL EndpointOldIrql; PUSB2_TT_EXTENSION TtExtension; LIST_ENTRY PendingTransferList, MappingTransferList, TransferList, CancelList, AbortList, TtLink, EndpointLink, FlushControllerLink; PUSBPORT_DEVICE_HANDLE DeviceHandle; LONG LockCounter, FlushPendingLock, TimeoutPin; ULONG StateLast, StateNext; struct { ULONG TransferType, MaxTransferSize, TotalMaxPacketSize, DeviceSpeed, EndpointAddress, DeviceAddress, PortNumber; } EndpointProperties; } USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct _USBPORT_PIPE_HANDLE { ULONG Flags, StreamCount; PUSBPORT_ENDPOINT Endpoint; struct _USBPORT_PIPE_HANDLE *BasePipe; LIST_ENTRY StreamList, StreamLink; } USBPORT_PIPE_HANDLE, *PUSBPORT_PIPE_HANDLE;
typedef struct { PHYSICAL_ADDRESS SgPhysicalAddress; SIZE_T SgTransferLength, SgOffset; } USBPORT_SCATTER_GATHER_ELEMENT, *PUSBPORT_SCATTER_GATHER_ELEMENT;
typedef struct { ULONG Flags; ULONG_PTR CurrentVa; PVOID MappedSystemVa; ULONG SgElementCount; USBPORT_SCATTER_GATHER_ELEMENT SgElement[4]; } USBPORT_SCATTER_GATHER_LIST, *PUSBPORT_SCATTER_GATHER_LIST;
typedef struct _USBPORT_TRANSFER { ULONG Flags; PIRP Irp; PURB Urb; PUSBPORT_ENDPOINT Endpoint; PDEVICE_OBJECT FdoDevice; struct { SIZE_T TransferBufferLength; ULONG TransferFlags; BOOLEAN IsTransferSplited; } TransferParameters; SIZE_T FullTransferLength; struct _USBPORT_TRANSFER *ParentTransfer; PVOID MiniportTransfer; PMDL TransferBufferMDL; struct { uint64_t PhysicalAddress; } *BounceBuffer; ULONG Direction; LIST_ENTRY TransferLink, MappingLink, SplitTransfersList, SplitLink, DoneLink; KSPIN_LOCK TransferSpinLock; USBD_STATUS USBDStatus; ULONG CompletedTransferLen, NumberOfMapRegisters; PVOID MapRegisterBase; int IsoBroken; USBPORT_SCATTER_GATHER_LIST SgList; } USBPORT_TRANSFER, *PUSBPORT_TRANSFER;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }
static USBPORT_DEVICE_EXTENSION Fdo;
static DEVICE_OBJECT Device = {&Fdo};
static USBPORT_RHDEVICE_EXTENSION RootHub = {1, &Device};
static DEVICE_OBJECT RootHubDevice = {&RootHub};
static USBPORT_DEVICE_HANDLE Handle;
static USBPORT_ENDPOINT Endpoint;
static MDL Mdl;
static ULONG Frame(PVOID x) { return 0; }
static int Submits; /* the endpoint worker gives mapped transfers to the controller */
static void NotSubmitted(PVOID x, PVOID e, PVOID t, PULONG l) { if (!Submits) Fail("aborts a transfer that the controller never got"); }
static void Suspend(PVOID);
static MPSTATUS Resume(PVOID), Start(PVOID, PVOID);
static void Stop(PVOID, BOOLEAN);
static USBPORT_MINIPORT_INTERFACE Interface = {{0, Frame, NotSubmitted, Suspend, Resume, Stop, Start}};

/* Another processor gets its turn once the lock it waits for is free */
static KSPIN_LOCK CancelLock, *OtherLock;
static void (*Other)(void);
static void Step(void);
static void Lock(KSPIN_LOCK *l) { if ((*l)++) Fail("waits for a lock it holds"); }
static void Unlock(KSPIN_LOCK *l)
{
    if (!*l) Fail("releases a lock it does not hold");
    *l = 0;
    if (Other && l == OtherLock) { void (*Run)(void) = Other; Other = NULL; Run(); }
    Step();
}
#define KeAcquireSpinLock(l, i) (*(i) = 0, Lock(l))
#define KeReleaseSpinLock(l, i) Unlock(l)
#define KeAcquireSpinLockAtDpcLevel(l) Lock(l)
#define KeReleaseSpinLockFromDpcLevel(l) Unlock(l)
#define IoAcquireCancelSpinLock(i) (*(i) = 0, Lock(&CancelLock))
#define IoReleaseCancelSpinLock(i) Unlock(&CancelLock)
#define IoSetCancelRoutine(i, r) __sync_lock_test_and_set(&(i)->CancelRoutine, (PVOID)(r))
#define KeRaiseIrql(n, o) (*(o) = 0)
#define KeLowerIrql(o) ((void)0)
#define KeGetCurrentIrql() 2
#define DISPATCH_LEVEL 2
/* A DPC runs right after the first transfer is marked, or once the lock it needs is free */
static void (*Dpc)(void);
static void RunDpcNow(void) { void (*Run)(void) = Dpc; Dpc = NULL; if (!Run) return; if (Endpoint.EndpointSpinLock) { OtherLock = &Endpoint.EndpointSpinLock; Other = Run; } else Run(); }
static LONG InterlockedOr(volatile LONG *p, LONG v) { LONG Old = __sync_fetch_and_or(p, v); RunDpcNow(); return Old; }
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
    if ((e == &Endpoint.PendingTransferList || On(&Endpoint.PendingTransferList, e) || e == &Endpoint.TransferList || On(&Endpoint.TransferList, e) || e == &Endpoint.CancelList || On(&Endpoint.CancelList, e) || e == &Endpoint.MappingTransferList || On(&Endpoint.MappingTransferList, e) || e == &Endpoint.AbortList || On(&Endpoint.AbortList, e)) && !Endpoint.EndpointSpinLock) Fail("changes a list of the endpoint without its lock");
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
    if ((h == &Fdo.MapTransferList || h == &Endpoint.TransferList || h == &Endpoint.CancelList) && !(CONTAINING_RECORD(e, USBPORT_TRANSFER, TransferLink)->Flags & TRANSFER_FLAG_MAP_QUEUED) != (h != &Fdo.MapTransferList)) Fail("the flags do not tell which list the transfer is on");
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
    if (On(&Fdo.MapTransferList, &Log[n].Transfer->TransferLink) || On(&Endpoint.TransferList, &Log[n].Transfer->TransferLink) || On(&Endpoint.MappingTransferList, &Log[n].Transfer->MappingLink)) Fail("completes a transfer that is still on a list");
    if (On(&Fdo.DoneTransferList, &Log[n].Transfer->DoneLink)) Fail("frees a transfer that still waits for its completion");
    Log[n].Status = Status;
    mprotect(Log[n].Transfer, getpagesize(), PROT_NONE);
    mprotect(Urb, getpagesize(), PROT_NONE);
}
static void USBPORT_CompleteTransferSafe(PUSBPORT_TRANSFER t, USBD_STATUS s) { USBPORT_CompleteTransfer(t->Urb, s); }
static void USBPORT_CleanupTransferOnBadUrb(PUSBPORT_TRANSFER t, USBD_STATUS s) { Fail("the transfer lost its URB"); }
static NTSTATUS USBPORT_USBDStatusToNtStatus(PURB u, USBD_STATUS s) { u->UrbHeader.Status = s; return STATUS_SUCCESS; }
static PIRP USBPORT_FindActiveTransferIrp(PDEVICE_OBJECT d, PIRP i) { return i->Active ? i : NULL; }
static void USBPORT_RemoveActiveTransferIrp(PDEVICE_OBJECT d, PIRP i) { i->Active = 0; }
static void USBPORT_FlushAbortList(PUSBPORT_ENDPOINT);
static URB AbortUrb = {{&Handle}};
static IRP AbortIrp = {0, &AbortUrb};
static int Aborted, Woken;
static void IoCompleteRequest(PIRP i, int b)
{
    if (i != &AbortIrp || Aborted++) Fail("completes an abort twice");
    if (Endpoint.EndpointSpinLock) Fail("completes an abort with a lock held");
}
static void USBPORT_FlushPendingTransfers(PUSBPORT_ENDPOINT);
static NTSTATUS USBPORT_FlushMapTransfers(PDEVICE_OBJECT);
static PIRP USBPORT_RemovePendingTransferIrp(PDEVICE_OBJECT d, PIRP i) { if (!i->Pending) return NULL; i->Pending = 0; return i; }
#define USBPORT_FindUrbInIrpTable(t, u, i) ((void)0)
#define USBPORT_InsertIrpInTable(t, i) ((i)->Active = 1)
static void USBPORT_FreeReusableTransfer(PUSBPORT_ENDPOINT e) { }
static void USBPORT_InvalidateEndpointHandler(PDEVICE_OBJECT d, PUSBPORT_ENDPOINT e, int t) { Woken++; }
static int Worked; /* it has seen an aborted transfer, so it asks the controller to pause the endpoint */
static BOOLEAN USBPORT_EndpointWorker(PUSBPORT_ENDPOINT e, BOOLEAN l)
{
    for (PLIST_ENTRY i = e->TransferList.Flink; i != &e->TransferList; i = i->Flink)
    {
        PUSBPORT_TRANSFER t = CONTAINING_RECORD(i, USBPORT_TRANSFER, TransferLink);
        if (t->Flags & TRANSFER_FLAG_ABORTED) Worked = 1;
        else if (Submits && t->Flags & TRANSFER_FLAG_DMA_MAPPED) t->Flags |= TRANSFER_FLAG_SUBMITED;
    }
    USBPORT_FlushAbortList(e);
    return FALSE;
}
static PVOID MmGetSystemAddressForMdlSafe(PMDL m, int p) { return m; }
#define MmGetMdlVirtualAddress(m) ((PVOID)(m))
#define USBPORT_RETURN_ADDRESS() NULL
static volatile LONG USBPORT_DuplicateDoneTransferCount;
/* The parts of a split transfer, of which only so many can be allocated */
static int Parts, MemoryFor = 100;
static PVOID ExAllocatePoolWithTag(int p, SIZE_T n, int t) { if (!MemoryFor) return NULL; MemoryFor--; Parts++; return malloc(n); }
static void ExFreePool(PVOID p) { Parts--; free(p); }
#define ExFreePoolWithTag(p, t) ExFreePool(p)
#define KeBugCheckEx(...) Fail("stops the system")
#define USBPORT_InitializeMiniportTransfer(t) ((void)0)
/* Closing a pipe */
static void (*WhileWaiting)(void);
static void (*EveryWait)(void);
static NTSTATUS USBPORT_Wait(PDEVICE_OBJECT d, ULONG ms) { void (*Run)(void) = WhileWaiting; if (EveryWait) { EveryWait(); return STATUS_SUCCESS; } if (Endpoint.EndpointSpinLock || Fdo.EndpointListSpinLock) Fail("waits with a lock held"); if (!Run) Fail("waits for ever"); WhileWaiting = NULL; Run(); return STATUS_SUCCESS; }
static int Closed;
static void USBPORT_SetEndpointState(PUSBPORT_ENDPOINT e, ULONG s) { if (s == USBPORT_ENDPOINT_REMOVE) Closed++; }
static ULONG USBPORT_GetEndpointState(PUSBPORT_ENDPOINT e) { return e->StateLast; }
#define USBPORT_GetRootHubExtension(f) (&RootHub)
#define USBPORT_RemovePipeHandle(d, p) ((void)0)
#define USBPORT_DetachDumpEndpoint(c, e) ((void)0)
#define USBPORT_FreeBandwidthUSB2(f, e) ((void)0)
#define USBPORT_FreeBandwidth(f, e) ((void)0)
#define USBPORT_UpdateAllocatedBwTt(t) ((void)0)
#define USBPORT_SignalWorkerThread(f) ((void)0)
#define USBPORT_MiniportInterrupts(d, e) ((void)0)
#define USBPORT_StopIsrDpcRundown(f) ((void)0)
#define USBPORT_StartIsrDpcRundown(f) ((void)0)
#define USBPORT_NukeAllEndpoints(d) ((void)0)
static BOOLEAN USBPORT_QueueDoneTransfer(PUSBPORT_TRANSFER, USBD_STATUS, BOOLEAN);
static USBD_STATUS USBPORT_InitializeIsoTransfer(PDEVICE_OBJECT d, PVOID u, PUSBPORT_TRANSFER t) { return t->IsoBroken ? USBD_STATUS_REQUEST_FAILED : USBD_STATUS_SUCCESS; }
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
static PURB New(int n, size_t Length, ULONG Flags)
{
    PUSBPORT_TRANSFER t = Log[n].Transfer = NewPage();
    PURB u = Log[n].Urb = NewPage();
    u->UrbHeader.UsbdDeviceHandle = &Handle;
    u->UrbControlTransfer.hca.Reserved8[0] = t;
    u->UrbControlTransfer.TransferBufferMDL = &Mdl;
    t->Flags = Flags; t->Urb = u; t->Irp = &Log[n].Irp; t->Endpoint = &Endpoint; t->FdoDevice = &Device; t->ParentTransfer = t; t->FullTransferLength = sizeof(*t);
    t->TransferParameters.TransferBufferLength = Length; t->Direction = USBPORT_DMA_DIRECTION_TO_DEVICE;
    Log[n].Irp.Urb = u;
    return u;
}
/* What USBPORT_FlushPendingTransfers does with a request */
static void Queue(int n, size_t Length, ULONG Flags)
{
    PURB u = New(n, Length, Flags);
    Log[n].Irp.Active = 1; Log[n].Irp.CancelRoutine = (PVOID)USBPORT_CancelActiveTransferIrp;
    Lock(&Fdo.FlushTransferSpinLock);
    if (USBPORT_QueueActiveUrbToEndpoint(&Endpoint, u) != (Length != 0)) Fail("only a transfer with data is mapped");
    Unlock(&Fdo.FlushTransferSpinLock);
}
/* A request that was queued, but that nobody has started yet */
static void Pend(int n)
{
    New(n, 64, 0);
    Log[n].Irp.Pending = 1; Log[n].Irp.CancelRoutine = &Log[n];
    ExInterlockedInsertTailList(&Endpoint.PendingTransferList, &Log[n].Transfer->TransferLink, &Endpoint.EndpointSpinLock);
}
static int IsPending(int n) { return !Log[n].Done && On(&Endpoint.PendingTransferList, &Log[n].Transfer->TransferLink); }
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

/* An abort of the pipe holds the device until it is complete */
static void Abort(void) { Handle.DeviceHandleLock++; USBPORT_AbortEndpoint(&Device, &Endpoint, &AbortIrp); Woken = 0; }
/* The part of the endpoint worker that runs once the controller has paused the endpoint */
static void Paused(void) { ULONG s; Lock(&Endpoint.EndpointSpinLock); s = USBPORT_DmaEndpointPaused(&Device, &Endpoint); Unlock(&Endpoint.EndpointSpinLock); if (s != USBPORT_ENDPOINT_ACTIVE) Fail("the endpoint does not go on"); USBPORT_FlushCancelList(&Endpoint); }
static int AbortQueued(ULONG Flags) { Queue(0, 64, Flags); Abort(); if (Aborted || Log[0].Done) return 0; Map(); if (Aborted) return 0; Paused(); return Ended(0, USBD_STATUS_CANCELED) && Aborted == 1 && Free(); }
static int AbortWaiting(void) { return AbortQueued(0); }
static int AbortWaitingIso(void) { return AbortQueued(TRANSFER_FLAG_ISO); }
static int AbortWithoutRegisters(void) { NoRegisters = 1; Queue(0, 64, 0); Map(); Abort(); if (Aborted) return 0; RunMapping(); Paused(); return Ended(0, USBD_STATUS_CANCELED) && Aborted == 1 && Free(); }
static int AbortNothing(void) { Abort(); return Aborted == 1 && Free(); }
static int AbortMapped(void) { Queue(0, 64, 0); Map(); Abort(); if (Aborted) return 0; Paused(); return Ended(0, USBD_STATUS_CANCELED) && Aborted == 1 && Free(); }
static int AbortRemoved(void) { InterlockedOr((PLONG)&Endpoint.Flags, ENDPOINT_FLAG_ABORTING); Queue(0, 64, 0); USBPORT_AbortEndpoint(&Device, &Endpoint, NULL); Map(); Paused(); return Ended(0, USBD_STATUS_DEVICE_GONE) && Free(); }
/* Only what was there at the time of the abort is aborted */
static int QueuedAfterAbort(void) { Queue(0, 64, 0); Abort(); Map(); Queue(1, 64, 0); Paused(); if (!Ended(0, USBD_STATUS_CANCELED) || Aborted != 1) return 0; Map(); Paused(); return Ready(1) && Free(); }
static int AbortThenCancel(void) { Queue(0, 64, 0); Abort(); Cancel(0); Map(); return Ended(0, USBD_STATUS_CANCELED) && Aborted == 1 && !Maps && Free(); }
static int AbortNoChannel(void) { NoRegisters = 2; Queue(0, 64, 0); Abort(); if (Aborted) return 0; Map(); RunDpc(); if (!Woken) return 0; Paused(); return Ended(0, USBD_STATUS_INSUFFICIENT_RESOURCES) && Aborted == 1 && Free(); }
static int AbortMappingFails(void) { NoMapping = 1; Queue(0, 64, 0); Abort(); if (Aborted) return 0; Map(); RunDpc(); return Ended(0, USBD_STATUS_INTERNAL_HC_ERROR) && Aborted == 1 && Free(); }
static int AbortIsoFails(void) { Queue(0, 64, TRANSFER_FLAG_ISO); Log[0].Transfer->IsoBroken = 1; Abort(); if (Aborted) return 0; Map(); RunDpc(); return Ended(0, USBD_STATUS_REQUEST_FAILED) && Aborted == 1 && Free(); }
static int AbortSplit(void) { Queue(0, 10000, 0); Abort(); if (Aborted) return 0; Map(); if (Parts != 3) return 0; Paused(); return Ended(0, USBD_STATUS_CANCELED) && !Parts && Aborted == 1 && Free(); }
/* Whoever removes the device or closes the pipe has to wait for the mapping */
static int HasTransfers(void)
{
    ULONG Count = 0;
    if (USBPORT_EndpointHasQueuedTransfers(&Device, &Endpoint, &Count)) return 0;
    NoRegisters = 1; Queue(0, 64, 0); Queue(1, 64, 0);
    if (!USBPORT_EndpointHasQueuedTransfers(&Device, &Endpoint, &Count) || Count) return 0;
    Map(); Cancel(1);
    if (!Log[1].Done || !USBPORT_EndpointHasQueuedTransfers(&Device, &Endpoint, &Count)) return 0;
    Cancel(0); RunMapping(); RunDpc();
    return Log[0].Done && !USBPORT_EndpointHasQueuedTransfers(&Device, &Endpoint, &Count);
}
static void EndOfMapping(void) { if (Closed) Fail("the pipe is closed already"); Cancel(0); RunMapping(); RunDpc(); }
static int CloseWhileMapped(void)
{
    USBPORT_PIPE_HANDLE Pipe = {0, 0, &Endpoint};
    NoRegisters = 1; Queue(0, 64, 0); Map();
    WhileWaiting = EndOfMapping;
    USBPORT_ClosePipe(&Handle, &Device, &Pipe);
    return Closed == 1 && Ended(0, USBD_STATUS_CANCELED) && Free();
}
/* The controller is about to be suspended: all that it has is aborted */
static int IsAborted(int n) { return !Log[n].Done && On(&Endpoint.TransferList, &Log[n].Transfer->TransferLink) && Log[n].Transfer->Flags & TRANSFER_FLAG_ABORTED; }
static void QueueThree(void) { Queue(0, 64, 0); Queue(1, 64, 0); Queue(2, 64, 0); Map(); }
static ULONG Kill(void) { return USBPORT_KillEndpointActiveTransfers(&Device, &Endpoint); }
static int FlushNothing(void) { return !Kill() && !Endpoint.EndpointSpinLock; }
static int FlushAll(void) { QueueThree(); return Kill() == 3 && IsAborted(0) && IsAborted(1) && IsAborted(2); }
static int FlushSkipsDone(void) { QueueThree(); Finish(1, USBD_STATUS_SUCCESS); if (Kill() != 2 || !IsAborted(0) || !IsAborted(2)) return 0; RunDpc(); return Ended(1, USBD_STATUS_SUCCESS); }
static int FlushWhileEnding(void) { QueueThree(); Dpc = FinishFirst; return Kill() == 3 && Ended(0, USBD_STATUS_SUCCESS) && IsAborted(1) && IsAborted(2) && Free(); }
static int FlushWhileCancelled(void) { QueueThree(); Dpc = CancelFirst; return Kill() == 3 && Ended(0, USBD_STATUS_CANCELED) && IsAborted(1) && IsAborted(2) && Free(); }
/* The timer moves the first one to the cancel list, and completes it later */
static void TimeOut(void) { Lock(&Endpoint.EndpointSpinLock); RemoveEntryList(&Log[0].Transfer->TransferLink); InsertTailList(&Endpoint.CancelList, &Log[0].Transfer->TransferLink); Unlock(&Endpoint.EndpointSpinLock); }
static int FlushWhileTimingOut(void) { QueueThree(); Dpc = TimeOut; return Kill() == 3 && Ended(0, USBD_STATUS_CANCELED) && IsAborted(1) && IsAborted(2) && Free(); }
static int FlushController(void)
{
    QueueThree();
    Endpoint.StateLast = USBPORT_ENDPOINT_ACTIVE;
    Dpc = FinishFirst; WhileWaiting = Paused;
    USBPORT_FlushController(&Device);
    return !WhileWaiting && Ended(0, USBD_STATUS_SUCCESS) && Ended(1, USBD_STATUS_CANCELED) && Ended(2, USBD_STATUS_CANCELED) && Endpoint.LockCounter == -1 && Free();
}
/* One that is being mapped belongs to the controller as well: it is aborted once it is mapped */
static int IsMapping(int n) { return !Log[n].Done && On(&Endpoint.MappingTransferList, &Log[n].Transfer->MappingLink) && Log[n].Transfer->Flags & TRANSFER_FLAG_ABORTED; }
static int FlushQueued(ULONG Flags) { Queue(0, 64, Flags); if (Kill() != 1 || !IsMapping(0)) return 0; Map(); if (Kill() != 1 || !IsAborted(0)) return 0; Paused(); return Ended(0, USBD_STATUS_CANCELED) && !Kill() && Free(); }
static int FlushWaiting(void) { return FlushQueued(0); }
static int FlushWaitingIso(void) { return FlushQueued(TRANSFER_FLAG_ISO); }
static int FlushEachKind(void) { Queue(0, 64, 0); Map(); NoRegisters = 1; Queue(1, 64, 0); Map(); Queue(2, 64, 0); return Kill() == 3 && IsAborted(0) && IsMapping(1) && IsMapping(2); }
static int FlushWhileMapped(void) { NoRegisters = 1; Queue(0, 64, 0); Queue(1, 64, 0); Map(); Dpc = RunMapping; return Kill() == 2 && IsAborted(0) && IsMapping(1); }
static void MapAndFinish(void) { RunMapping(); FinishFirst(); }
static int FlushWhileMappedAndEnding(void) { NoRegisters = 1; Queue(0, 64, 0); Queue(1, 64, 0); Map(); Dpc = MapAndFinish; return Kill() == 2 && Ended(0, USBD_STATUS_SUCCESS) && IsMapping(1); }
static int FlushThenCancel(void) { Queue(0, 64, 0); if (Kill() != 1) return 0; Cancel(0); Map(); return Ended(0, USBD_STATUS_CANCELED) && !Maps && !Kill() && Free(); }
static int FlushNoChannel(void) { NoRegisters = 2; Queue(0, 64, 0); if (Kill() != 1) return 0; Map(); RunDpc(); return Ended(0, USBD_STATUS_INSUFFICIENT_RESOURCES) && !Kill() && Free(); }
static int FlushBeforeSplit(void) { Queue(0, 10000, 0); if (Kill() != 1) return 0; Map(); if (Parts != 3 || Kill() != 3) return 0; Paused(); return Ended(0, USBD_STATUS_CANCELED) && !Parts && !Kill() && Free(); }
/* The adapter has no map registers when the flush begins, and gives them out during its second wait */
static int Waits;
static void Registers(void)
{
    Waits++;
    if (Log[0].Done || Maps) Fail("the transfer cannot be mapped yet");
    RunMapping();
    WhileWaiting = Paused;
}
static void NoRegistersYet(void) { Waits++; WhileWaiting = Registers; }
static int FlushUntilMapped(void)
{
    NoRegisters = 1; Queue(0, 64, 0); Map();
    Endpoint.StateLast = USBPORT_ENDPOINT_ACTIVE;
    WhileWaiting = NoRegistersYet;
    USBPORT_FlushController(&Device);
    return Waits == 2 && !WhileWaiting && Ended(0, USBD_STATUS_CANCELED) && IsListEmpty(&Endpoint.MappingTransferList) && IsListEmpty(&Endpoint.TransferList) && Endpoint.LockCounter == -1 && Free();
}
/* The flush itself can start one that was pending, and has to wait for it too */
static void FlushNow(void (*First)(void)) { Endpoint.StateLast = USBPORT_ENDPOINT_ACTIVE; WhileWaiting = First; USBPORT_FlushController(&Device); if (WhileWaiting) Fail("does not wait"); }
static void PauseAgain(void) { Paused(); if (!IsListEmpty(&Endpoint.PendingTransferList) || !IsListEmpty(&Endpoint.TransferList)) WhileWaiting = PauseAgain; }
static void PauseLater(void) { WhileWaiting = PauseAgain; }
static int Drained(int n) { return Ended(n, USBD_STATUS_CANCELED) && Endpoint.LockCounter == -1 && !Endpoint.FlushPendingLock && IsListEmpty(&Endpoint.PendingTransferList) && IsListEmpty(&Endpoint.TransferList) && IsListEmpty(&Endpoint.MappingTransferList) && Free(); }
static int FlushPending(void) { Pend(0); FlushNow(PauseLater); return Drained(0); }
static int FlushPendingWithoutRegisters(void) { NoRegisters = 1; Pend(0); FlushNow(NoRegistersYet); return Waits == 2 && Drained(0); }
static int FlushAllPending(void) { Pend(0); Pend(1); Pend(2); FlushNow(PauseLater); return Drained(0) && Drained(1) && Drained(2); }
/* The endpoint is paused, but its worker has not completed the aborted transfer yet */
static void HalfPaused(void) { Lock(&Endpoint.EndpointSpinLock); USBPORT_DmaEndpointPaused(&Device, &Endpoint); Unlock(&Endpoint.EndpointSpinLock); if (Log[0].Done) Fail("completed too early"); WhileWaiting = PauseLater; }
static int FlushWhilePausing(void) { Queue(0, 64, 0); Map(); Pend(1); FlushNow(HalfPaused); return Drained(0) && Drained(1); }
/* Another processor has just taken the transfer off the pending list */
static ULONG Left;
static void KillNow(void) { if (!IsListEmpty(&Endpoint.PendingTransferList) || !IsListEmpty(&Endpoint.MappingTransferList) || !IsListEmpty(&Endpoint.TransferList)) Fail("the transfer is on a list"); Left = Kill(); }
static int FlushInBetween(void) { Pend(0); OtherLock = &Fdo.FlushPendingTransferSpinLock; Other = KillNow; USBPORT_FlushPendingTransfers(&Endpoint); if (!Left || !Ready(0)) return 0; FlushNow(Paused); return Drained(0); }
/* Somebody cancels the first one, so none is started and there is nothing to wait for */
static int FlushBehindCancelled(void) { Pend(0); Pend(1); Log[0].Irp.CancelRoutine = NULL; FlushNow(NULL); return IsPending(0) && IsPending(1) && !Maps; }
/* Nothing is started while the controller is suspended either */
static int FlushSuspended(void) { Pend(0); Fdo.Flags = USBPORT_FLAG_HC_SUSPEND; FlushNow(NULL); return IsPending(0) && !Maps; }
/* Another processor that has already got past the checks for new requests
 * queues one and starts it. It does so at step n of the suspension: whenever a
 * lock was released and none is held, during each wait and in the miniport. */
static int StepOf, Steps, Suspends, Restarts, RefuseResume;
static void Step(void)
{
    if (!StepOf || Fdo.FlushPendingTransferSpinLock || Fdo.FlushTransferSpinLock || Fdo.MapTransferSpinLock || Fdo.EndpointListSpinLock || Fdo.DoneTransferSpinLock || Fdo.TimerFlagsSpinLock || Fdo.MiniportSpinLock || Endpoint.EndpointSpinLock || CancelLock) return;
    if (++Steps != StepOf) return;
    Pend(2);
    USBPORT_FlushPendingTransfers(&Endpoint);
}
static int AnyStarted(void) { return !IsListEmpty(&Endpoint.TransferList) || !IsListEmpty(&Endpoint.MappingTransferList) || !IsListEmpty(&Endpoint.CancelList) || !IsListEmpty(&Fdo.MapTransferList); }
static void Suspend(PVOID x) { Suspends++; Step(); if (AnyStarted()) Fail("the controller is suspended with a transfer"); }
static MPSTATUS Resume(PVOID x) { return RefuseResume; }
static void Stop(PVOID x, BOOLEAN b) { Restarts++; }
static MPSTATUS Start(PVOID x, PVOID r) { return 0; }
static void PauseWorked(void) { Step(); if (Worked) { Worked = 0; Paused(); } }
static void SuspendNow(void) { EveryWait = PauseWorked; Endpoint.StateLast = USBPORT_ENDPOINT_ACTIVE; Fdo.MiniPortFlags |= USBPORT_MPFLAG_INTERRUPTS_ENABLED; USBPORT_SuspendController(&Device); }
static int IsSuspended(void) { return Suspends == 1 && Fdo.Flags & USBPORT_FLAG_HC_SUSPEND && Fdo.MiniPortFlags & USBPORT_MPFLAG_SUSPENDED && Fdo.TimerFlags & USBPORT_TMFLAG_HC_SUSPENDED && Fdo.TimerFlags & USBPORT_TMFLAG_RH_SUSPENDED && !AnyStarted() && Endpoint.LockCounter == -1 && !Endpoint.FlushPendingLock && Free(); }
static int SuspendIdle(void) { SuspendNow(); return IsSuspended(); }
static int SuspendBusy(void) { Queue(0, 64, 0); Map(); Pend(1); SuspendNow(); return IsSuspended() && Ended(0, USBD_STATUS_CANCELED) && Ended(1, USBD_STATUS_CANCELED); }
/* The same for each step. Either the transfer is cancelled, or it waits for the resume. */
static int SuspendAtEachStep(int Busy, int Submitted)
{
    int n, Result, Wrong = 0;
    for (n = 1; n < 500; n++)
    {
        pid_t Child;
        fflush(stdout);
        Child = fork();
        if (!Child)
        {
            alarm(5);
            if (Busy) { Queue(0, 64, 0); Map(); Pend(1); }
            StepOf = n; Submits = Submitted;
            SuspendNow();
            if (Steps < n) _exit(3);
            StepOf = 0;
            if (!IsSuspended() || !(Ended(2, USBD_STATUS_CANCELED) || IsPending(2))) _exit(1);
            USBPORT_FlushPendingTransfers(&Endpoint);
            _exit(AnyStarted());
        }
        if (Child < 0 || waitpid(Child, &Result, 0) != Child) Fail("a step could not run");
        if (WIFEXITED(Result) && WEXITSTATUS(Result) == 3) break;
        Wrong += Result != 0;
    }
    if (Wrong || n < 5 || n == 500) printf("  wrong at %d of %d steps\n", Wrong, n - 1);
    return !Wrong && n > 5 && n < 500;
}
static int SuspendIdleSteps(void) { return SuspendAtEachStep(0, 0); }
static int SuspendBusySteps(void) { return SuspendAtEachStep(1, 0); }
static int SuspendSubmittedSteps(void) { return SuspendAtEachStep(0, 1); }
/* A transfer that waited for the resume is started by the next flush of its endpoint */
static int Resumed(NTSTATUS s) { USBPORT_FlushPendingTransfers(&Endpoint); if (!IsPending(0)) return 0; if (USBPORT_ResumeController(&Device) != s || Fdo.Flags & USBPORT_FLAG_HC_SUSPEND || Fdo.TimerFlags & (USBPORT_TMFLAG_HC_SUSPENDED | USBPORT_TMFLAG_RH_SUSPENDED)) return 0; USBPORT_FlushPendingTransfers(&Endpoint); return Ready(0) && Free(); }
static int ResumeStarts(void) { SuspendNow(); Pend(0); return Resumed(STATUS_SUCCESS) && !Restarts; }
static int RestartStarts(void) { RefuseResume = 1; SuspendNow(); Pend(0); return Resumed(STATUS_SUCCESS) && Restarts == 1; }
static int ResumeWithoutInterrupts(void) { EveryWait = PauseWorked; USBPORT_SuspendController(&Device); Pend(0); return !Suspends && Resumed(STATUS_UNSUCCESSFUL); }
static int SuspendTwice(void) { SuspendNow(); USBPORT_SuspendController(&Device); Pend(0); return IsSuspended() && Resumed(STATUS_SUCCESS); }
static int SplitInParts(void)
{
    SIZE_T Length = 0;
    PLIST_ENTRY e;
    Queue(0, 10000, 0); Map();
    for (e = Endpoint.TransferList.Flink; e != &Endpoint.TransferList; e = e->Flink) { PUSBPORT_TRANSFER t = CONTAINING_RECORD(e, USBPORT_TRANSFER, TransferLink); Length += t->TransferParameters.TransferBufferLength; if (t->ParentTransfer != Log[0].Transfer || !(t->Flags & TRANSFER_FLAG_SPLITED)) return 0; }
    return Parts == 3 && Length == 10000 && Log[0].Transfer->Flags & TRANSFER_FLAG_PARENT && IsListEmpty(&Fdo.DoneTransferList) && Free();
}
/* The transfer ends with an error, also when it is cancelled before the DPC runs */
static int NoMemory(int Available, int Cancelled) { MemoryFor = Available; Queue(0, 10000, 0); Map(); if (Cancelled) Cancel(0); if (!IsListEmpty(&Endpoint.TransferList)) return 0; RunDpc(); return Ended(0, USBD_STATUS_INSUFFICIENT_RESOURCES) && !Parts && Free(); }
static int NoPart(void) { return NoMemory(0, 0); }
static int LastPartMissing(void) { return NoMemory(2, 0); }
static int NoPartCancelled(void) { return NoMemory(0, 1); }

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
        alarm(10); /* a walk that leaves its list may never end */
        InitializeListHead(&Fdo.MapTransferList); InitializeListHead(&Fdo.DoneTransferList); InitializeListHead(&Fdo.EndpointList); Link(&Fdo.EndpointList, &Endpoint.EndpointLink);
        InitializeListHead(&Endpoint.TransferList); InitializeListHead(&Endpoint.CancelList);
        InitializeListHead(&Endpoint.PendingTransferList); InitializeListHead(&Endpoint.MappingTransferList); InitializeListHead(&Endpoint.AbortList);
        Endpoint.LockCounter = -1; Endpoint.EndpointProperties.TransferType = USBPORT_TRANSFER_TYPE_BULK;
        Endpoint.EndpointProperties.MaxTransferSize = 4096; Endpoint.EndpointProperties.TotalMaxPacketSize = 512;
        Fdo.MiniPortInterface = &Interface; Fdo.DmaAdapter = &Adapter; Endpoint.FdoDevice = &Device; Endpoint.Flags = ENDPOINT_FLAG_DMA_TYPE;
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
    Case("aborted while it waits to be mapped", AbortWaiting);
    Case("isochronous, aborted while it waits to be mapped", AbortWaitingIso);
    Case("aborted while it waits for map registers", AbortWithoutRegisters);
    Case("aborted after it was mapped", AbortMapped);
    Case("nothing to abort", AbortNothing);
    Case("aborted because the device is gone", AbortRemoved);
    Case("queued after the abort", QueuedAfterAbort);
    Case("aborted and cancelled while it waits to be mapped", AbortThenCancel);
    Case("aborted, then it gets no adapter channel", AbortNoChannel);
    Case("aborted, then it cannot be mapped", AbortMappingFails);
    Case("isochronous, aborted, then it cannot be set up", AbortIsoFails);
    Case("aborted before it is split", AbortSplit);
    Case("the endpoint has transfers while they are mapped", HasTransfers);
    Case("the pipe is closed while a transfer is mapped", CloseWhileMapped);
    Case("flushed without a transfer", FlushNothing);
    Case("all are flushed", FlushAll);
    Case("flushed, but one is done already", FlushSkipsDone);
    Case("one ends while the controller is flushed", FlushWhileEnding);
    Case("one is cancelled while the controller is flushed", FlushWhileCancelled);
    Case("one times out while the controller is flushed", FlushWhileTimingOut);
    Case("flushed until the controller has nothing left", FlushController);
    Case("flushed while it waits to be mapped", FlushWaiting);
    Case("isochronous, flushed while it waits to be mapped", FlushWaitingIso);
    Case("flushed with one mapped, one without map registers and one behind it", FlushEachKind);
    Case("one is mapped while the controller is flushed", FlushWhileMapped);
    Case("one is mapped and ends while the controller is flushed", FlushWhileMappedAndEnding);
    Case("flushed and cancelled while it waits to be mapped", FlushThenCancel);
    Case("flushed, then it gets no adapter channel", FlushNoChannel);
    Case("flushed before it is split", FlushBeforeSplit);
    Case("it gets map registers only after the flush has begun", FlushUntilMapped);
    Case("flushed while it is pending", FlushPending);
    Case("flushed while it is pending, then it gets map registers late", FlushPendingWithoutRegisters);
    Case("flushed while three are pending", FlushAllPending);
    Case("one is pending while the last aborted one is completed", FlushWhilePausing);
    Case("flushed while another processor starts it", FlushInBetween);
    Case("flushed while the one before it is cancelled", FlushBehindCancelled);
    Case("pending while the controller is suspended", FlushSuspended);
    Case("suspended without a transfer", SuspendIdle);
    Case("suspended with a started and a pending transfer", SuspendBusy);
    Case("one is started late while an idle controller is suspended", SuspendIdleSteps);
    Case("one is started late while a busy controller is suspended", SuspendBusySteps);
    Case("the controller gets one late while it is suspended", SuspendSubmittedSteps);
    Case("started after the resume", ResumeStarts);
    Case("started after a resume that restarts the controller", RestartStarts);
    Case("started after a resume without interrupts", ResumeWithoutInterrupts);
    Case("suspended twice, then started after the resume", SuspendTwice);
    Case("split into parts", SplitInParts);
    Case("no memory for any part", NoPart);
    Case("no memory for the last part", LastPartMissing);
    Case("no memory for any part, then cancelled", NoPartCancelled);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/usb/usbport'
header, queue, usbport, endpoint, split, power = ((folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('usbport.h', 'queue.c', 'usbport.c', 'endpoint.c', 'trfsplit.c', 'power.c'))


def function(source, name):
    found = re.search(r'(?m)^(NTSTATUS|VOID|BOOLEAN|ULONG|IO_ALLOCATION_ACTION)\n(?:NTAPI\n)?(' + name + r'\([^;{]*?\)\s*\{.*?^\}\n)', source, re.S)
    return 'static ' + found.group(1) + ' ' + found.group(2)


code = re.findall(r'(?m)^#define (?:(?:TRANSFER|ENDPOINT|PIPE_HANDLE|USB2_TT_EXTENSION)_FLAG_|USB2_FRAMES|USBPORT_FLAG_HC_SUSPEND|USBPORT_TMFLAG_|USBPORT_MPFLAG_).*$', header) + re.findall(r'(?m)^#define USBPORT_MAP_CALLBACK_.*$', usbport) + [PREFIX]
code += [function(queue, 'USBPORT_' + n) for n in ('FlushAbortList', 'FlushCancelList', 'CancelActiveTransferIrp', 'QueueActiveUrbToEndpoint', 'FlushPendingTransfers', 'AbortEndpoint', 'MarkStartedTransfers', 'KillEndpointActiveTransfers', 'FlushController') if n != 'MarkStartedTransfers' or 'USBPORT_' + n in queue]
code += [function(split, 'USBPORT_' + n) for n in ('MakeSplitTransfer', 'SplitBulkInterruptTransfer', 'SplitTransfer', 'CancelSplitTransfer')]
code += [function(endpoint, 'USBPORT_' + n) for n in ('EndpointHasQueuedTransfers', 'ClosePipe', 'DmaEndpointPaused')]
code += [function(usbport, 'USBPORT_' + n) for n in ('QueueDoneTransfer', 'DoneTransfer', 'MapTransfer', 'SubmitMapTransfer', 'FlushMapTransfers')]
code += [function(power, 'USBPORT_' + n) for n in ('SuspendController', 'ResumeController')] + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
