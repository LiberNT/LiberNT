# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Remove a USB device or close its pipe at each step of a request for it
# COPYRIGHT:   Copyright 2026 LiberNT
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <errno.h>
#include <pthread.h>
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
#define DBG 0
#define ASSERT(x) ((void)0)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DPRINT_CORE(...) ((void)0)
#define DPRINT_URB(...) ((void)0)
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof(*(a)))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define STATUS_NOT_IMPLEMENTED ((NTSTATUS)0xC0000002)
#define STATUS_DEVICE_NOT_CONNECTED ((NTSTATUS)0xC000009D)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define PAGE_SIZE 4096
#define BUGCODE_USB_DRIVER 0xFE
#define USB_PORT_TAG 0
#define NonPagedPool 0
#define DISPATCH_LEVEL 2
#define EVENT_INCREMENT 0
#define IO_NO_INCREMENT 0
#define LOW_REALTIME_PRIORITY 0
#define MAXULONG 0xffffffffu
#define USBPORT_ENDPOINT_UNKNOWN 0
#define USBPORT_ENDPOINT_PAUSED 2
#define USBPORT_ENDPOINT_ACTIVE 3
#define USBPORT_ENDPOINT_REMOVE 4
#define USBPORT_ENDPOINT_CLOSED 5
#define USBPORT_ENDPOINT_RUN 0
#define USBPORT_ENDPOINT_TT_BUFFER_DIRTY 2
#define USB_MINIPORT_FLAGS_USB2 0x10
#define USB_MINIPORT_FLAGS_USB3 0x400
#define USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE 0x4000
#define FORCEINLINE static
#define USB2_TT_EXTENSION_FLAG_DELETED 1
#define USB2_FRAMES 1
#define USBD_KEEP_DEVICE_DATA 1
#define USBD_MARK_DEVICE_BUSY 2
#define USBD_TRANSFER_DIRECTION_IN 1
#define USBD_DEFAULT_PIPE_TRANSFER 8
#define USBPORT_DMA_DIRECTION_FROM_DEVICE 1
#define USBPORT_DMA_DIRECTION_TO_DEVICE 2
#define ADDRESS_AND_SIZE_TO_SPAN_PAGES(a, l) (((l) + PAGE_SIZE - 1) / PAGE_SIZE)
#define RtlZeroMemory(p, n) memset(p, 0, n)
#define RtlCopyMemory memcpy
#define KeBugCheckEx(...) Fail("stops the system")
#define KeFlushIoBuffers(m, r, d) ((void)0)
#define KeQueryInterruptTime() 1000
#define KeGetCurrentIrql() DISPATCH_LEVEL
#define KeWaitForSingleObject(...) ((void)0)
#define KeReleaseSemaphore(...) ((void)0)
enum { Executive, KernelMode, NormalPagePriority };
enum { USBD_STATUS_SUCCESS, USBD_STATUS_PENDING, USBD_STATUS_CANCELED, USBD_STATUS_TIMEOUT, USBD_STATUS_DEVICE_GONE, USBD_STATUS_INTERNAL_HC_ERROR, USBD_STATUS_INSUFFICIENT_RESOURCES, USBD_STATUS_INVALID_PIPE_HANDLE, USBD_STATUS_INVALID_URB_FUNCTION, USBD_STATUS_NOT_SUPPORTED };
enum { USBPORT_TRANSFER_TYPE_ISOCHRONOUS, USBPORT_TRANSFER_TYPE_CONTROL, USBPORT_TRANSFER_TYPE_BULK, USBPORT_TRANSFER_TYPE_INTERRUPT };
enum { INVALIDATE_ENDPOINT_ONLY, INVALIDATE_ENDPOINT_WORKER_THREAD, INVALIDATE_ENDPOINT_WORKER_DPC, INVALIDATE_ENDPOINT_INT_NEXT_SOF };
enum { UsbFullSpeed, UsbHighSpeed, UsbSuperSpeed };
typedef enum { DeallocateObjectKeepRegisters } IO_ALLOCATION_ACTION;
typedef void *PVOID, *PMDL;
typedef uint8_t BOOLEAN, KIRQL;
typedef uint16_t USHORT;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG;
typedef int32_t NTSTATUS, LONG, *PLONG, USBD_STATUS;
typedef uintptr_t ULONG_PTR, SIZE_T;
typedef union { struct { ULONG LowPart; LONG HighPart; }; int64_t QuadPart; } PHYSICAL_ADDRESS;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef int KSPIN_LOCK, KDPC;
typedef struct { PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef uint64_t USB_DEFAULT_PIPE_SETUP_PACKET;
typedef struct { ULONG TransferFlags, TransferBufferLength; USB_DEFAULT_PIPE_SETUP_PACKET SetupPacket; } USBPORT_TRANSFER_PARAMETERS, *PUSBPORT_TRANSFER_PARAMETERS;
typedef struct { struct { USHORT Function; USBD_STATUS Status; PVOID UsbdDeviceHandle; ULONG UsbdFlags; } UrbHeader; struct { PVOID PipeHandle; } UrbPipeRequest; struct { ULONG TransferFlags, TransferBufferLength; PVOID TransferBuffer, TransferBufferMDL; struct { PVOID Reserved8[8]; } hca; uint8_t SetupPacket[8]; } UrbControlTransfer; int UrbIsochronousTransfer; } URB, *PURB;
typedef struct _IRP { BOOLEAN Cancel; PURB Urb; void (*CancelRoutine)(PDEVICE_OBJECT, struct _IRP *); struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus; struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail; } IRP, *PIRP;
#define URB_FROM_IRP(i) ((i)->Urb)
typedef struct _USBPORT_IRP_TABLE { struct _USBPORT_IRP_TABLE *LinkNextTable; PIRP irp[0x200]; } USBPORT_IRP_TABLE, *PUSBPORT_IRP_TABLE;
typedef struct { ULONG MiniPortFlags; void (*PollEndpoint)(PVOID, PVOID); ULONG (*GetEndpointStatus)(PVOID, PVOID); void (*SetEndpointStatus)(PVOID, PVOID, ULONG); void (*SetEndpointState)(PVOID, PVOID, ULONG); ULONG (*GetEndpointState)(PVOID, PVOID); ULONG (*Get32BitFrameNumber)(PVOID); void (*InterruptNextSOF)(PVOID); void (*CheckController)(PVOID); } USBPORT_REGISTRATION_PACKET, *PUSBPORT_REGISTRATION_PACKET;
typedef struct { USBPORT_REGISTRATION_PACKET Packet; } USBPORT_MINIPORT_INTERFACE;
typedef NTSTATUS DRIVER_CONTROL(PDEVICE_OBJECT, PIRP, PVOID, PVOID);
typedef struct _DMA_OPERATIONS { NTSTATUS (*AllocateAdapterChannel)(PVOID, PDEVICE_OBJECT, ULONG, PVOID, PVOID); PHYSICAL_ADDRESS (*MapTransfer)(PVOID, PMDL, PVOID, PVOID, PULONG, BOOLEAN); } DMA_OPERATIONS, *PDMA_OPERATIONS;
typedef struct { PDMA_OPERATIONS DmaOperations; } DMA_ADAPTER, *PDMA_ADAPTER;
typedef struct { LIST_ENTRY Link, EndpointList; ULONG Flags, MaxBandwidth; } USB2_TT_EXTENSION, *PUSB2_TT_EXTENSION;
typedef struct {
    ULONG Flags, TimerFlags; int BadRequestIoCsq; KSPIN_LOCK FlushPendingTransferSpinLock, FlushTransferSpinLock, MapTransferSpinLock, MiniportSpinLock, EndpointListSpinLock, EndpointClosedSpinLock, DoneTransferSpinLock, WorkerThreadEventSpinLock, TtSpinLock, EpStateChangeSpinLock, DeviceHandleSpinLock;
    PUSBPORT_IRP_TABLE PendingIrpTable, ActiveIrpTable; LIST_ENTRY MapTransferList, EndpointList, WorkerList, EndpointClosedList, DoneTransferList, EpStateChangeList, DeviceHandleList;
    LONG IsrDpcHandlerCounter, MapTransferBusy, MapTransferCallbackState; BOOLEAN DoneTransferFlushActive, PendingTransfersStopped; KDPC IsrDpc, MapTransferDpc, TransferFlushDpc, WorkerRequestDpc, WorkerThreadEvent;
    USBPORT_MINIPORT_INTERFACE *MiniPortInterface; PVOID MiniPortExt; PDMA_ADAPTER DmaAdapter; int DeviceSemaphore; struct { PVOID DumpContext, KeyboardContext; } Aux; ULONG Bandwidth[1];
} USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct _USBPORT_PIPE_HANDLE { ULONG Flags; struct _USBPORT_ENDPOINT *Endpoint; struct _USBPORT_PIPE_HANDLE *BasePipe; ULONG StreamCount; LIST_ENTRY PipeLink, StreamList, StreamLink; } USBPORT_PIPE_HANDLE, *PUSBPORT_PIPE_HANDLE;
typedef struct _USBPORT_DEVICE_HANDLE { LIST_ENTRY DeviceHandleLink; ULONG Flags; USHORT DeviceAddress, PortNumber; USBPORT_PIPE_HANDLE PipeHandle; LIST_ENTRY PipeHandleList, TtList; PVOID ConfigHandle; LONG DeviceHandleLock; } USBPORT_DEVICE_HANDLE, *PUSBPORT_DEVICE_HANDLE;
typedef struct { struct _USBPORT_ENDPOINT *Endpoint; PDEVICE_OBJECT FdoDevice; USBPORT_DEVICE_HANDLE DeviceHandle; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef struct _USBPORT_ENDPOINT {
    ULONG Flags; PDEVICE_OBJECT FdoDevice; PVOID HeaderBuffer; PUSBPORT_DEVICE_HANDLE DeviceHandle; PUSB2_TT_EXTENSION TtExtension; struct { ULONG TransferType, Direction, DeviceSpeed, EndpointAddress, DeviceAddress, PortNumber; } EndpointProperties; ULONG EndpointWorker, FrameNumber;
    KSPIN_LOCK EndpointSpinLock, StateChangeSpinLock; KIRQL EndpointOldIrql, EndpointStateOldIrql; LONG LockCounter, FlushPendingLock, TimeoutPin; ULONG StateLast, StateNext;
    LIST_ENTRY PendingTransferList, MappingTransferList, TransferList, CancelList, AbortList, EndpointLink, StateChangeLink, WorkerLink, CloseLink, FlushLink, FlushAbortLink, TtLink;
} USBPORT_ENDPOINT, *PUSBPORT_ENDPOINT;
typedef struct { ULONG Flags, SgElementCount; ULONG_PTR CurrentVa; PVOID MappedSystemVa; struct { PHYSICAL_ADDRESS SgPhysicalAddress; SIZE_T SgTransferLength, SgOffset; } SgElement[4]; } USBPORT_SCATTER_GATHER_LIST, *PUSBPORT_SCATTER_GATHER_LIST;
typedef struct { ULONG Flags, TimeOut, Direction, NumberOfMapRegisters, CompletedTransferLen; USBD_STATUS USBDStatus; struct { ULONGLONG QuadPart; } Time; PIRP Irp; PURB Urb; PUSBPORT_ENDPOINT Endpoint; PDEVICE_OBJECT FdoDevice; USBPORT_TRANSFER_PARAMETERS TransferParameters; PVOID TransferBufferMDL, MapRegisterBase; struct { int64_t PhysicalAddress; } *BounceBuffer; LIST_ENTRY TransferLink, MappingLink, DoneLink; USBPORT_SCATTER_GATHER_LIST SgList; } USBPORT_TRANSFER, *PUSBPORT_TRANSFER;

static void Fail(const char *Why) { printf("  %s\n", Why); fflush(stdout); _exit(1); }

/* Every object has pages of its own, which nobody can touch any more once it is freed */
enum { TheEndpoint, TheDevice, TheRequest, TheNext = TheRequest + 3, Objects = TheNext + 3 };
static const char *const Name[Objects] = {"endpoint", "device handle", "transfer", "URB", "IRP", "next transfer", "next URB", "next IRP"};
static char *Object[Objects];
static int Freed[Objects];
static PVOID New(int n) { return Object[n] = mmap(NULL, getpagesize(), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); }
static void Free(int n) { if (Freed[n]++) Fail("frees something twice"); mprotect(Object[n], getpagesize(), PROT_NONE); }
static const char *volatile Routine = "";
static void Fault(int s, siginfo_t *i, PVOID c)
{
    int n;
    for (n = 0; n < Objects; n++) if (Object[n] && Freed[n] && (char *)i->si_addr >= Object[n] && (char *)i->si_addr < Object[n] + getpagesize()) { printf("  %s uses the %s after it was freed\n", Routine, Name[n]); fflush(stdout); _exit(1); }
    Fail("crashes");
}

/* The second processor removes the device. It starts at one step of the first one, and goes on at each later step. */
enum { First = 1, Second };
static pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static int Turn = First, Armed, Steps, StartAt, Started, Finished;
static void Give(int To)
{
    int Me = Turn;
    if (To == Second && Finished) return;
    pthread_mutex_lock(&Mutex); Turn = To; pthread_cond_broadcast(&Changed);
    while (Turn != Me) pthread_cond_wait(&Changed, &Mutex);
    pthread_mutex_unlock(&Mutex);
}
static void RemoveTheDevice(void), CloseThePipe(void);
static int ClosesPipe, Late, Busy, Interrupts, Hasty;
static void Interrupt(void);
static int OutsideFlush(void);
static PVOID SecondProcessor(PVOID c)
{
    pthread_mutex_lock(&Mutex); while (Turn != Second) pthread_cond_wait(&Changed, &Mutex); pthread_mutex_unlock(&Mutex);
    if (ClosesPipe) CloseThePipe(); else RemoveTheDevice();
    pthread_mutex_lock(&Mutex); Finished = 1; Turn = First; pthread_cond_broadcast(&Changed); pthread_mutex_unlock(&Mutex);
    return NULL;
}
static void Start(void) { pthread_t t; Started = 1; if (pthread_create(&t, NULL, SecondProcessor, NULL)) _exit(4); }
static void Released(void)
{
    if (Turn != First || !Armed || (Busy && OutsideFlush())) return;
    if (!Started) { if (++Steps != StartAt) return; if (Interrupts) Interrupt(); Start(); }
    Give(Second);
}

static KIRQL Irql[Second + 1];
/* The worker thread tries again and again while the first processor works on the endpoint, so that one goes on */
static void Preempted(void);
static void Idle(void) { static int Rounds; if (Turn == Second && !(++Rounds % 64)) { Preempted(); Give(First); } }
static void Lock(KSPIN_LOCK *l) { if (*l == Turn) Fail("waits for a lock it holds"); while (*l) Give(First + Second - Turn); *l = Turn; }
static void Unlock(KSPIN_LOCK *l) { if (*l != Turn) Fail("releases a lock it does not hold"); *l = 0; Released(); Idle(); }
static KSPIN_LOCK CancelLock;
#define KeAcquireSpinLock(l, i) (*(i) = Irql[Turn], Irql[Turn] = DISPATCH_LEVEL, Lock(l))
#define KeReleaseSpinLock(l, i) (Irql[Turn] = (i), Unlock(l))
#define KeAcquireSpinLockAtDpcLevel(l) Lock(l)
#define KeReleaseSpinLockFromDpcLevel(l) Unlock(l)
#define IoAcquireCancelSpinLock(i) KeAcquireSpinLock(&CancelLock, i)
#define IoReleaseCancelSpinLock(i) KeReleaseSpinLock(&CancelLock, i)
#define KeRaiseIrql(n, o) (*(o) = Irql[Turn], Irql[Turn] = (n))
#define KeLowerIrql(o) (Irql[Turn] = (o), Released(), Idle())
#define KeInsertQueueDpc(d, a, b) (*(d) = 1)
#define KeSetEvent(e, i, w) (*(e) = 1)
#define IoMarkIrpPending(i) ((void)0)
static LONG InterlockedIncrement(volatile LONG *p) { return __sync_add_and_fetch(p, 1); }
static LONG InterlockedDecrement(volatile LONG *p) { LONG r = __sync_sub_and_fetch(p, 1); Released(); return r; }
static LONG InterlockedExchange(volatile LONG *p, LONG v) { LONG r = __sync_lock_test_and_set(p, v); Released(); return r; }
static LONG InterlockedCompareExchange(volatile LONG *p, LONG v, LONG c) { return __sync_val_compare_and_swap(p, c, v); }
static LONG InterlockedOr(volatile LONG *p, LONG v) { return __sync_fetch_and_or(p, v); }
static LONG InterlockedAnd(volatile LONG *p, LONG v) { return __sync_fetch_and_and(p, v); }
typedef void (*CANCEL)(PDEVICE_OBJECT, PIRP);
static void USBPORT_CancelPendingTransferIrp(PDEVICE_OBJECT d, PIRP i) { }
static void USBPORT_CancelActiveTransferIrp(PDEVICE_OBJECT d, PIRP i) { }
static CANCEL IoSetCancelRoutine(PIRP i, CANCEL r) { CANCEL Old = i->CancelRoutine; i->CancelRoutine = r; return Old; }
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static int IsListEmpty(PLIST_ENTRY h) { return h->Flink == h; }
static void RemoveEntryList(PLIST_ENTRY e) { e->Blink->Flink = e->Flink; e->Flink->Blink = e->Blink; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
static void InsertHeadList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h->Flink; e->Blink = h; h->Flink->Blink = e; h->Flink = e; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
static void ExInterlockedInsertTailList(PLIST_ENTRY h, PLIST_ENTRY e, KSPIN_LOCK *l) { Lock(l); InsertTailList(h, e); Unlock(l); }
static PLIST_ENTRY ExInterlockedRemoveHeadList(PLIST_ENTRY h, KSPIN_LOCK *l) { PLIST_ENTRY e = NULL; Lock(l); if (!IsListEmpty(h)) e = RemoveHeadList(h); Unlock(l); return e; }
static PVOID ExAllocatePoolWithTag(int p, size_t n, int t) { return NULL; }
static void ExFreePoolWithTag(PVOID p, int t) { if (p == Object[TheEndpoint]) Free(TheEndpoint); else if (p == Object[TheDevice]) Free(TheDevice); else Fail("frees something unknown"); }

static USBPORT_IRP_TABLE PendingTable, ActiveTable;
static USBPORT_DEVICE_EXTENSION Fdo;
static DEVICE_OBJECT Device = {&Fdo};
static void Nothing(PVOID a) { }
static void Poll(PVOID a, PVOID b) { }
/* The controller takes the new state of the endpoint at once, and its next frame interrupts */
static ULONG State, Frames;
static void SetState(PVOID a, PVOID b, ULONG s) { State = s; }
static ULONG GetState(PVOID a, PVOID b) { return State; }
static ULONG Frame(PVOID a) { return ++Frames; }
static void NextFrame(PVOID a) { Fdo.IsrDpc = 1; }
#define USBPORT_QueueIsrDpc(e, a, b) ((void)(Fdo.IsrDpc = 1))
#define USBPORT_DpcHandler(d) ((void)0)
static USBPORT_MINIPORT_INTERFACE Interface = {{0, Poll, NULL, NULL, SetState, GetState, Frame, NextFrame, Nothing}};
/* The buffer is mapped at once, if that is possible */
enum { Maps, NoRegisters, NoProgress };
static int Mapping;
static IO_ALLOCATION_ACTION USBPORT_MapTransfer(PDEVICE_OBJECT, PIRP, PVOID, PVOID);
static NTSTATUS Channel(PVOID a, PDEVICE_OBJECT d, ULONG n, PVOID r, PVOID c) { if (Mapping == NoRegisters) return STATUS_INSUFFICIENT_RESOURCES; USBPORT_MapTransfer(d, NULL, NULL, c); return STATUS_SUCCESS; }
static PHYSICAL_ADDRESS Map(PVOID a, PMDL m, PVOID b, PVOID v, PULONG l, BOOLEAN w) { PHYSICAL_ADDRESS p; p.QuadPart = 0x10000; if (Mapping == NoProgress) *l = 0; return p; }
static DMA_OPERATIONS Operations = {Channel, Map};
static DMA_ADAPTER Adapter = {&Operations};
#define MmGetMdlVirtualAddress(m) ((ULONG_PTR)0)
#define MmGetSystemAddressForMdlSafe(m, p) NULL

/* The driver gets its request back and frees it */
static void USBPORT_CompleteTransfer(PURB u, USBD_STATUS s) { int n = (char *)u == Object[TheNext + 1] ? TheNext : TheRequest, End = n + 3; if ((char *)u != Object[n + 1]) Fail("completes an unknown request"); for (; n < End; n++) if (Object[n]) Free(n); Released(); }
static void IoCompleteRequest(PIRP i, int b) { USBPORT_CompleteTransfer(i->Urb, 0); }
static void USBPORT_CompleteTransferSafe(PUSBPORT_TRANSFER t, USBD_STATUS s) { USBPORT_CompleteTransfer(t->Urb, s); }
static NTSTATUS USBPORT_USBDStatusToNtStatus(PURB u, USBD_STATUS s) { if (u) u->UrbHeader.Status = s; return s ? -1 : 0; }
#define USBPORT_CleanupTransferOnBadUrb(t, s) Fail("the transfer has no URB")
#define USBPORT_DoneSplitTransfer(t) Fail("the transfer is not split")
static void USBPORT_SplitTransfer(PDEVICE_OBJECT d, PUSBPORT_ENDPOINT e, PUSBPORT_TRANSFER t, PLIST_ENTRY l) { InitializeListHead(l); InsertTailList(l, &t->TransferLink); }
#define USBPORT_InitializeIsoTransfer(d, u, t) USBD_STATUS_SUCCESS
#define USBPORT_FlushIsoTransfer(t) ((void)0)
#define USBPORT_ResetEndpointIdle(e) ((void)0)
#define USBPORT_FreeReusableTransfer(e) (Lock(&(e)->EndpointSpinLock), Unlock(&(e)->EndpointSpinLock))
#define USBPORT_QueueTtClear(e) FALSE
#define USBPORT_RootHubEndpointWorker(e) ((void)0)
#define USBPORT_FindUrbInIrpTable(t, u, i) ((void)0)
#define USBPORT_FreeCommonBuffer(d, b) ((void)0)
#define USBPORT_FreeBandwidth(d, e) ((void)0)
#define USBPORT_FreeBandwidthUSB2(d, e) ((void)0)
#define USBPORT_UpdateAllocatedBwTt(t) ((void)0)
#define USBPORT_GetRootHubExtension(f) ((PUSBPORT_RHDEVICE_EXTENSION)NULL)
#define USBPORT_DetachDumpEndpoint(c, e) ((void)0)
#define USBPORT_RetargetDumpContext(c, d, n) ((void)0)
#define USBPORT_CloseConfiguration(d, f) ((void)0)
#define USBPORT_NotifyMiniportRemoveDevice(f, d) ((void)0)
#define USBPORT_FreeUsbAddress(f, a) ((void)0)
#define USBPORT_DetachChildDeviceHandles(f, d, h) ((void)0)
#define MiniportCloseEndpoint(f, e) ((void)0)
static void USBPORT_Wait(PVOID d, ULONG Milliseconds);
/* A request for a device that is gone is given back later */
static void IoCsqInsertIrp(int *q, PIRP i, PVOID c) { IoCompleteRequest(i, 0); }
#define USBPORT_ValidateURB(f, i, u, c, n) STATUS_SUCCESS
#define USBPORT_HandleDataTransfers(u) (USBPORT_QueueTransferUrb(u), STATUS_PENDING)
#define OTHER_FUNCTION (Fail("gets another function"), STATUS_NOT_IMPLEMENTED)
#define USBPORT_HandleVendorOrClass(i, u) OTHER_FUNCTION
#define USBPORT_HandleGetSetDescriptor(i, u) OTHER_FUNCTION
#define USBPORT_HandleGetStatus(i, u) OTHER_FUNCTION
#define USBPORT_HandleSelectConfiguration(f, i, u) OTHER_FUNCTION
#define USBPORT_HandleSelectInterface(f, i, u) OTHER_FUNCTION
#define USBPORT_HandleGetConfiguration(u) OTHER_FUNCTION
#define USBPORT_HandleGetInterface(u) OTHER_FUNCTION
#define USBPORT_HandleOpenStaticStreams(f, u) OTHER_FUNCTION
#define USBPORT_HandleCloseStaticStreams(f, u) OTHER_FUNCTION
#define USBPORT_SyncResetPipeAndClearStall(f, i, u) OTHER_FUNCTION
#define USBPORT_ResetPipe(f, i, u) OTHER_FUNCTION
#define USBPORT_ClearStall(f, i, u) OTHER_FUNCTION
#define USBPORT_HandleSetOrClearFeature(u) OTHER_FUNCTION
#define USBPORT_HandleGetCurrentFrame(f, i, u) OTHER_FUNCTION
#define USBPORT_HandleGetIsochPipeDelays(u) OTHER_FUNCTION
static BOOLEAN USBPORT_QueueDoneTransfer(PUSBPORT_TRANSFER t, USBD_STATUS s, BOOLEAN l)
{
    if (InterlockedOr(&t->Flags, TRANSFER_FLAG_COMPLETED) & TRANSFER_FLAG_COMPLETED) return FALSE;
    t->USBDStatus = s;
    ExInterlockedInsertTailList(&Fdo.DoneTransferList, &t->DoneLink, &Fdo.DoneTransferSpinLock);
    return KeInsertQueueDpc(&Fdo.TransferFlushDpc, NULL, NULL);
}
/* The controller gets every transfer that waits for it, and the device answers at once, or only an abort ends the transfer */
static void USBPORT_FlushCancelList(PUSBPORT_ENDPOINT);
static int Silent;
static void USBPORT_DmaEndpointWorker(PUSBPORT_ENDPOINT e)
{
    PLIST_ENTRY i;
    Lock(&e->EndpointSpinLock);
    for (i = e->TransferList.Flink; i != &e->TransferList; i = i->Flink) { PUSBPORT_TRANSFER t = CONTAINING_RECORD(i, USBPORT_TRANSFER, TransferLink); InterlockedOr(&t->Flags, TRANSFER_FLAG_SUBMITED); if (!Silent || t->Flags & TRANSFER_FLAG_ABORTED) USBPORT_QueueDoneTransfer(t, t->Flags & TRANSFER_FLAG_ABORTED ? USBD_STATUS_CANCELED : USBD_STATUS_SUCCESS, TRUE); }
    Unlock(&e->EndpointSpinLock);
    USBPORT_FlushCancelList(e);
}
'''

MAIN = r'''
/* The DPCs and the worker thread of the driver run on the second processor */
static void RunOthers(void)
{
    while (Fdo.IsrDpc || Fdo.TransferFlushDpc || Fdo.MapTransferDpc || Fdo.WorkerRequestDpc || Fdo.WorkerThreadEvent)
    {
        if (Fdo.IsrDpc) { Fdo.IsrDpc = 0; USBPORT_IsrDpcHandler(&Device, FALSE); }
        if (Fdo.TransferFlushDpc) { Fdo.TransferFlushDpc = 0; USBPORT_FlushDoneTransfers(&Device); }
        if (Fdo.MapTransferDpc) { Fdo.MapTransferDpc = 0; USBPORT_MapTransferDpc(NULL, &Device, NULL, NULL); }
        if (Fdo.WorkerRequestDpc || Fdo.WorkerThreadEvent) { Fdo.WorkerRequestDpc = Fdo.WorkerThreadEvent = 0; USBPORT_WorkerThreadHandler(&Device); }
    }
}
static int OutsideFlush(void) { return !Freed[TheEndpoint] && ((PUSBPORT_ENDPOINT)Object[TheEndpoint])->StateNext == USBPORT_ENDPOINT_ACTIVE && !((PUSBPORT_ENDPOINT)Object[TheEndpoint])->FlushPendingLock; }
static PURB AddRequest(int n);
static void USBPORT_Wait(PVOID d, ULONG Milliseconds) { static int Waits; if (Late && Turn == Second) { Late = 0; USBPORT_QueueTransferUrb(AddRequest(TheNext)); } if (++Waits > 2000) Fail("the device can never be removed"); RunOthers(); Give(First); }
/* A driver aborts what still waits and selects another interface once it has its requests back. That closes the pipe and leaves the device. */
static void CloseThePipe(void)
{
    PUSBPORT_DEVICE_HANDLE d = (PVOID)Object[TheDevice];
    if (Hasty) goto Close;
    if (Object[TheNext] && !Freed[TheNext]) USBPORT_AbortEndpoint(&Device, d->PipeHandle.Endpoint, NULL);
    while (!Freed[TheRequest + 2] || (Object[TheNext] && !Freed[TheNext])) USBPORT_Wait(&Device, 1);
Close:
    USBPORT_ClosePipe(d, &Device, &d->PipeHandle);
    RunOthers();
}
/* The worker thread does not sleep while an endpoint is pinned, so it can keep a thread that it preempted from going on */
static void Preempted(void) { if (!Freed[TheEndpoint] && ((PUSBPORT_ENDPOINT)Object[TheEndpoint])->TimeoutPin && Irql[First] < DISPATCH_LEVEL) Fail("a thread that can be preempted pins the endpoint"); }
/* A DPC can interrupt the first processor below DISPATCH_LEVEL, and flushes the same endpoint there */
static void Interrupt(void)
{
    PUSBPORT_ENDPOINT e = (PVOID)Object[TheEndpoint];
    KIRQL Old = Irql[First];
    if (Old >= DISPATCH_LEVEL) return;
    Armed = 0; Irql[First] = DISPATCH_LEVEL; InterlockedIncrement(&e->TimeoutPin);
    USBPORT_FlushPendingTransfers(e); RunOthers();
    InterlockedDecrement(&e->TimeoutPin); Irql[First] = Old; Armed = 1;
}
static void RemoveTheDevice(void) { USBPORT_RemoveDevice(&Device, (PVOID)Object[TheDevice], 0); RunOthers(); }

static int Another;
static USBPORT_DEVICE_HANDLE OtherDevice;
static PURB AddRequest(int n)
{
    PUSBPORT_TRANSFER t = New(n);
    PURB u = New(n + 1);
    PIRP i = New(n + 2);
    u->UrbHeader.UsbdDeviceHandle = Object[TheDevice]; u->UrbHeader.Function = URB_FUNCTION_CONTROL_TRANSFER; u->UrbControlTransfer.TransferFlags = USBD_TRANSFER_DIRECTION_IN; u->UrbControlTransfer.TransferBufferLength = 18; u->UrbControlTransfer.TransferBufferMDL = &Device; u->UrbControlTransfer.hca.Reserved8[0] = t;
    t->Urb = u; t->Irp = i; t->Endpoint = (PVOID)Object[TheEndpoint]; t->FdoDevice = &Device; i->Urb = u;
    return u;
}
static PURB Prepare(int Type, ULONG Flags)
{
    PUSBPORT_ENDPOINT e = New(TheEndpoint);
    PUSBPORT_DEVICE_HANDLE d = New(TheDevice);
    struct sigaction a = {0};
    a.sa_sigaction = Fault; a.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &a, NULL); sigaction(SIGBUS, &a, NULL);
    Fdo.Flags = USBPORT_FLAG_HC_STARTED; Fdo.PendingIrpTable = &PendingTable; Fdo.ActiveIrpTable = &ActiveTable; Fdo.MiniPortInterface = &Interface; Fdo.DmaAdapter = &Adapter;
    InitializeListHead(&Fdo.MapTransferList); InitializeListHead(&Fdo.EndpointList); InitializeListHead(&Fdo.WorkerList); InitializeListHead(&Fdo.EndpointClosedList); InitializeListHead(&Fdo.DoneTransferList); InitializeListHead(&Fdo.EpStateChangeList); InitializeListHead(&Fdo.DeviceHandleList); InsertTailList(&Fdo.DeviceHandleList, &d->DeviceHandleLink); InsertTailList(&Fdo.DeviceHandleList, &OtherDevice.DeviceHandleLink); Fdo.IsrDpcHandlerCounter = -1;
    InitializeListHead(&e->PendingTransferList); InitializeListHead(&e->MappingTransferList); InitializeListHead(&e->TransferList); InitializeListHead(&e->CancelList); InitializeListHead(&e->AbortList);
    InsertTailList(&Fdo.EndpointList, &e->EndpointLink);
    e->Flags = Flags; e->FdoDevice = &Device; e->DeviceHandle = d; e->LockCounter = -1; e->EndpointWorker = 1; e->StateLast = e->StateNext = USBPORT_ENDPOINT_ACTIVE; e->EndpointProperties.TransferType = Type;
    InitializeListHead(&d->PipeHandleList); InitializeListHead(&d->TtList); d->PipeHandle.Endpoint = e; InsertTailList(&d->PipeHandleList, &d->PipeHandle.PipeLink);
    return AddRequest(TheRequest);
}
static void Submit(PURB u) { ((PUSBPORT_DEVICE_HANDLE)Object[TheDevice])->DeviceHandleLock = 1; Routine = "USBPORT_QueueTransferUrb"; USBPORT_QueueTransferUrb(u); }
/* Whatever the order was, in the end the request is completed and the device and its endpoint are gone */
static int AllGone(void)
{
    int n;
    Armed = 0; Routine = "the second processor";
    if (!Started) { if (StartAt) _exit(5); RunOthers(); if (!Freed[TheRequest + 2]) Fail("the request is not completed while the device is there"); if (((PUSBPORT_ENDPOINT)Object[TheEndpoint])->FlushPendingLock) Fail("the endpoint can never be flushed again"); Start(); }
    while (!Finished) Give(Second);
    for (n = 0; n < Objects; n++) if (Object[n] && !(n == TheDevice && ClosesPipe) && Freed[n] != 1) { printf("  the %s is never freed\n", Name[n]); return 0; }
    return 1;
}
static int Queue(int Type, ULONG Flags) { PURB u = Prepare(Type, Flags); Armed = 1; Submit(u); return AllGone(); }
static int Control(void) { return Queue(USBPORT_TRANSFER_TYPE_CONTROL, 0); }
static int Bulk(void) { return Queue(USBPORT_TRANSFER_TYPE_BULK, ENDPOINT_FLAG_DMA_TYPE); }
static int Interrupted(void) { Interrupts = 1; return Control(); }
/* The transfer is mapped later, by a processor that does not hold the device itself */
static int Changing;
static int MapLater(void)
{
    PURB u = Prepare(USBPORT_TRANSFER_TYPE_BULK, ENDPOINT_FLAG_DMA_TYPE);
    Fdo.MapTransferBusy = 1; Submit(u);
    if (IsListEmpty(&Fdo.MapTransferList)) Fail("the transfer does not wait for its mapping");
    if (Changing) { PUSBPORT_ENDPOINT e = (PVOID)Object[TheEndpoint]; e->StateLast = USBPORT_ENDPOINT_PAUSED; State = USBPORT_ENDPOINT_ACTIVE; InsertTailList(&Fdo.EpStateChangeList, &e->StateChangeLink); Fdo.IsrDpc = 1; }
    Armed = 1; Routine = "USBPORT_MapTransfer";
    USBPORT_MapTransferDpc(NULL, &Device, NULL, NULL);
    return AllGone();
}
/* The endpoint is becoming active, so its worker wants to be called again */
static int MapWhileChanging(void) { Changing = 1; return MapLater(); }
static int MapFails(void) { Mapping = NoProgress; return MapLater(); }
static int NoMapRegisters(void) { Mapping = NoRegisters; return MapLater(); }

static int Cancelled, Unplugged;
/* The request is done, and the DPC takes it off the endpoint. Its driver may have sent the next one already. */
static int Done(void)
{
    PURB u = Prepare(USBPORT_TRANSFER_TYPE_CONTROL, 0);
    Submit(u);
    if (Freed[TheRequest] || !Fdo.TransferFlushDpc) Fail("the transfer is not done");
    if (Another) { AddRequest(TheNext); USBPORT_QueuePendingTransferIrp((PVOID)Object[TheNext + 2]); ((PIRP)Object[TheNext + 2])->Cancel = Cancelled; }
    Silent = Unplugged; Fdo.TransferFlushDpc = 0; Armed = 1; Routine = "USBPORT_FlushDoneTransfers";
    USBPORT_FlushDoneTransfers(&Device);
    return AllGone();
}
static int DoneAndNext(void) { Another = 1; return Done(); }
/* The driver selects another interface without waiting for its request, so closing the pipe has to wait */
static int DoneAndHasty(void) { Hasty = 1; return DoneAndNext(); }
/* The device was pulled out and does not answer any more */
static int DoneAndUnplugged(void) { Unplugged = 1; return DoneAndNext(); }
/* The driver has just asked to cancel the next one, and the flush takes it first */
static int DoneAndCancelled(void) { Cancelled = TRUE; return DoneAndNext(); }
/* The DPC flushes each active endpoint on every interrupt, and pins it meanwhile */
static int FlushEndpoint(int Again)
{
    PUSBPORT_ENDPOINT e;
    Submit(Prepare(USBPORT_TRANSFER_TYPE_CONTROL, 0)); RunOthers();
    e = (PVOID)Object[TheEndpoint];
    if (Late) InterlockedIncrement(&e->DeviceHandle->DeviceHandleLock);
    InterlockedIncrement(&e->TimeoutPin); Irql[First] = DISPATCH_LEVEL; Armed = 1; Routine = "USBPORT_FlushPendingTransfers";
    do USBPORT_FlushPendingTransfers(e); while (Again && e->StateNext == USBPORT_ENDPOINT_ACTIVE && (Started || (Steps < StartAt && StartAt < 60)));
    InterlockedDecrement(&e->TimeoutPin); Irql[First] = 0;
    return AllGone();
}
/* A request that holds the device already is queued when the removal waits for it */
static int FlushLate(void) { Late = 1; return FlushEndpoint(FALSE); }
/* The removal only gets to look at the endpoint while it is being flushed */
static int FlushAgain(void) { Busy = 1; return FlushEndpoint(TRUE); }
/* The driver aborts the pipe, and its request holds the device */
static PURB AbortRequest(void)
{
    PURB u = Prepare(USBPORT_TRANSFER_TYPE_CONTROL, 0);
    Object[TheRequest] = NULL;
    u->UrbHeader.Function = URB_FUNCTION_ABORT_PIPE; u->UrbPipeRequest.PipeHandle = &((PUSBPORT_DEVICE_HANDLE)Object[TheDevice])->PipeHandle;
    if (Another) { AddRequest(TheNext); USBPORT_QueuePendingTransferIrp((PVOID)Object[TheNext + 2]); }
    return u;
}
static int Abort(void)
{
    PURB u = AbortRequest();
    ((PUSBPORT_DEVICE_HANDLE)Object[TheDevice])->DeviceHandleLock = 1; Armed = 1; Routine = "USBPORT_AbortEndpoint";
    USBPORT_AbortPipe(&Device, (PVOID)Object[TheRequest + 2], u);
    return AllGone();
}
static int AbortNext(void) { Another = 1; return Abort(); }
/* The root hub gets the request of a driver that does not know that its device is gone */
static int Send(PURB u)
{
    static USBPORT_RHDEVICE_EXTENSION RootHub = {NULL, &Device};
    static DEVICE_OBJECT RootHubDevice = {&RootHub};
    Armed = 1; Routine = "USBPORT_HandleSubmitURB";
    Released();
    USBPORT_HandleSubmitURB(&RootHubDevice, (PVOID)Object[TheRequest + 2], u);
    return AllGone();
}
static int SendTransfer(void) { return Send(Prepare(USBPORT_TRANSFER_TYPE_CONTROL, 0)); }
static int SendAbort(void) { return Send(AbortRequest()); }

static int Cases, Failures;
/* A case that could not run must not count as one that passed */
static int WaitForCase(pid_t Child)
{
    int Result = 0;
    pid_t Ended = -1;
    if (Child > 0) while ((Ended = waitpid(Child, &Result, 0)) < 0 && errno == EINTR) ;
    if (Child <= 0 || Ended != Child || (WIFEXITED(Result) && WEXITSTATUS(Result) == 4))
    {
        printf("a case could not run\n");
        exit(2);
    }
    return Result;
}
/* The removal starts at step 1, 2, 3 and so on, until the routine has no such step. At step 0 it starts after the routine. */
static void Case(const char *What, int (*Test)(void), const char *Controller, ULONG Flags, int Closes)
{
    int Bad = 0, Result;
    ClosesPipe = Closes;
    Interface.Packet.MiniPortFlags = Flags;
    for (StartAt = 0; StartAt < 200; StartAt++)
    {
        pid_t Child;
        fflush(stdout);
        Child = fork();
        if (!Child) { if (Bad) fclose(stdout); alarm(20); Result = Test() ? 0 : 1; fflush(stdout); _exit(Result); }
        Result = WaitForCase(Child);
        if (WIFEXITED(Result) && WEXITSTATUS(Result) == 5) break;
        if (Result && !Bad++) printf("  first at step %d%s\n", StartAt, WIFSIGNALED(Result) ? ", never ends or crashes" : "");
        if (WIFSIGNALED(Result)) break;
    }
    Cases++;
    if (!Bad && (StartAt < 5 || StartAt == 200)) { printf("  the steps of the routine cannot be counted\n"); Bad = 1; }
    if (Bad) Failures++;
    printf("%s %s, %s, %s: %d of %d orders fail\n", Bad ? "FAIL" : "ok  ", What, Closes ? "the pipe is closed" : "the device is removed", Controller, Bad, StartAt);
}
static void EachController(const char *What, int (*Test)(void), int Closes)
{
    Case(What, Test, "xHCI", USB_MINIPORT_FLAGS_USB3, Closes);
    Case(What, Test, "EHCI", USB_MINIPORT_FLAGS_USB2 | USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE, Closes);
    Case(What, Test, "OHCI or UHCI", 0, Closes);
}
int main(void)
{
    int Closes;
    EachController("a control transfer is queued", Control, FALSE);
    EachController("a bulk transfer is queued and mapped", Bulk, FALSE);
    EachController("a transfer is mapped later", MapLater, FALSE);
    EachController("a transfer is mapped while its endpoint changes its state", MapWhileChanging, FALSE);
    EachController("a transfer cannot be mapped", MapFails, FALSE);
    EachController("there are no map registers for a transfer", NoMapRegisters, FALSE);
    for (Closes = 0; Closes < 2; Closes++)
    {
        EachController("a transfer is done", Done, Closes);
        EachController("a transfer is done and another one waits", DoneAndNext, Closes);
        EachController("a transfer is done and another one is cancelled", DoneAndCancelled, Closes);
        EachController("a pipe without transfers is aborted", Abort, Closes);
        EachController("a pipe with a transfer is aborted", AbortNext, Closes);
    }
    EachController("a transfer is done and the driver does not wait for another one", DoneAndHasty, TRUE);
    EachController("a transfer is done and another one is never answered", DoneAndUnplugged, FALSE);
    EachController("a DPC flushes the endpoint while a transfer is queued", Interrupted, FALSE);
    EachController("a late transfer is queued during a flush", FlushLate, FALSE);
    EachController("an endpoint is flushed again and again", FlushAgain, FALSE);
    EachController("a driver sends a transfer", SendTransfer, FALSE);
    EachController("a driver aborts a pipe", SendAbort, FALSE);
    printf("%d cases, %d failures\n", Cases, Failures);
    return Failures != 0;
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
options = parser.parse_args()
folder = options.root / 'drivers/usb/usbport'
source = {n: (folder / n).read_text(errors='replace').replace('\r\n', '\n') for n in ('usbport.h', 'queue.c', 'usbport.c', 'endpoint.c', 'device.c', 'urb.c')}


def functions(name, names):
    for n in names.split():
        found = re.search(r'(?m)^(?:static\n)?(\w+)\n(?:NTAPI\n)?(USBPORT_' + n + r'\([^;{]*?\))\s*\n\{.*?^\}\n', source[name], re.S)
        kind, head = found.group(1), found.group(2)
        bodies.append('static ' + kind + ' ' + found.group(0).split('NTAPI\n')[-1].split('static\n' + kind + '\n')[-1])
        heads.append('static ' + kind + ' ' + head + ';')


heads, bodies = [], []
functions('queue.c', 'InsertIrpInTable RemoveIrpFromTable RemovePendingTransferIrp RemoveActiveTransferIrp FlushAbortList FlushCancelList FlushPendingTransfers QueuePendingUrbToEndpoint QueueActiveUrbToEndpoint QueuePendingTransferIrp QueueTransferUrb FlushAllEndpoints AbortEndpoint')
functions('endpoint.c', 'GetEndpointState PurgeEndpointStateChange QueueEndpointStateChange SetEndpointState RemovePipeHandle DeleteEndpoint ClosePipe FlushClosedEndpointList InvalidateEndpointHandler EndpointWorker')
functions('usbport.c', 'DoneTransfer FlushDoneTransfers SignalWorkerThread WorkerThreadHandler IsrDpcHandler MapTransfer SubmitMapTransfer FlushMapTransfers MapTransferDpc')
functions('urb.c', 'AbortPipe HandleSubmitURB')
functions('endpoint.c', 'ValidatePipeHandle')
functions('device.c', 'ValidateDeviceHandle RemoveDeviceHandle DeviceHasTransfers AbortTransfers RemoveDevice')
if 'USBPORT_HoldDeviceHandle' in source['urb.c']:
    functions('device.c', 'HoldDeviceHandle')
name = next(n for n in ('usbport.c', 'endpoint.c', 'queue.c', 'device.c') if re.search(r'(?m)^USBPORT_EndpointHasQueuedTransfers\(', source[n]))
functions(name, 'EndpointHasQueuedTransfers')
inline = re.search(r'(?m)^FORCEINLINE\nBOOLEAN\nUSBPORT_EndpointHasAsyncState\(.*?^\}\n', source['usbport.h'], re.S).group(0)
usb = (options.root / 'sdk/include/psdk/usb.h').read_text(errors='replace').replace('\r\n', '\n')
code = re.findall(r'(?m)^#define URB_FUNCTION_.*$', usb)
code += re.findall(r'(?m)^#define (?:TRANSFER_FLAG_|ENDPOINT_FLAG_|PIPE_HANDLE_FLAG_|DEVICE_HANDLE_FLAG_|USBPORT_FLAG_|USBPORT_TMFLAG_|URB_FUNCTION_MAX|USBD_FLAG_ALLOCATED_TRANSFER|USBPORT_MAP_CALLBACK_).*$', source['usbport.h'])
code += re.findall(r'(?m)^#define (?:USBPORT_MAX_DONE_TRANSFERS_PER_DPC|USBPORT_MAP_CALLBACK_).*$', source['usbport.c']) + [PREFIX, 'typedef int *PRKDPC;', inline] + heads + bodies + [MAIN]
with tempfile.TemporaryDirectory() as temp:
    path, binary = Path(temp) / 'test.c', Path(temp) / 'test'
    path.write_text('\n'.join(code))
    subprocess.run([options.cc, '-std=gnu11', '-w', '-Werror=implicit-function-declaration', '-fno-strict-aliasing', '-pthread', '-o', str(binary), str(path)], check=True)
    raise SystemExit(subprocess.run([str(binary)]).returncode)
