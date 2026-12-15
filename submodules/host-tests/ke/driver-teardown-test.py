# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that drivers stop what they started, keep to their locks and refuse unknown scopes
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

PREFIX = r'''
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define OUT
#define NTAPI
#define CODE_SEG(x)
#define TRUE 1
#define FALSE 0
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define DbgPrint(...) ((void)0)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016)
#define UNICODE_NULL ((WCHAR)0)
#define RtlCopyMemory memcpy
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define _In_
#define _Inout_
#define _In_reads_opt_(x)
#define _Inexpressible_(x)
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN, KIRQL;
typedef unsigned short USHORT, WCHAR, *PWSTR;
typedef unsigned int ULONG, *PULONG;
typedef int NTSTATUS, LONG;
typedef size_t SIZE_T;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
static void InitializeListHead(PLIST_ENTRY h) { h->Flink = h->Blink = h; }
static void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e) { e->Flink = h; e->Blink = h->Blink; h->Blink->Flink = e; h->Blink = e; }
#define InsertHeadList(h, e) InsertTailList((h)->Flink, (e))
#define RtlCopyUnicodeString(d, s) memcpy((d)->Buffer, (s)->Buffer, (s)->Length)
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
static LONG InterlockedExchange(LONG *p, LONG n) { LONG o = *p; *p = n; return o; }
static int Checks, Failures;
static void Check(int Good, const char *What)
{
    Checks++;
    if (!Good) { printf("FAIL %s\n", What); Failures++; }
}
static int Done(void)
{
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
'''


def function(source, name, end=None, tail=''):
    match = re.search(r'(?m)^' + re.escape(name) + r'\([^;{]*?\)\s*\{', source, re.S)
    if not match:
        raise SystemExit(f'{name} not found')
    start = match.start()
    while re.fullmatch(r'[A-Za-z_][\w *]*', source[source.rfind('\n', 0, start - 1) + 1:start].strip()):
        start = source.rfind('\n', 0, start - 1) + 1
    if end:
        return source[start:source.index(end, match.end())] + tail
    return source[start:source.index('\n}', match.end()) + 2] + '\n\n'


def macro(source, name):
    return re.search(r'(?m)^#define ' + name + r'\b(?:.*\\\n)*.*\n', source).group(0)


ROUTE = r'''
typedef unsigned char u8_t;
typedef struct { ULONG addr[4]; u8_t zone; } ip6_addr_t;
typedef ip6_addr_t ip_addr_t;
struct netif { struct netif *next; u8_t num; void *state; ip6_addr_t Address; };
typedef struct { ULONG Index; } IP_INTERFACE, *PIP_INTERFACE;
typedef struct { UCHAR Destination[16], Source[16]; ULONG ScopeId, InterfaceIndex; } IP6_BEST_ROUTE, *PIP6_BEST_ROUTE;
struct lib_ip6_set_msg { PIP6_BEST_ROUTE BestRoute; NTSTATUS Status; };
typedef void *PLIB_IP6_ROUTE;
enum lwip_ipv6_scope_type { IP6_UNKNOWN, IP6_UNICAST, IP6_MULTICAST };
static struct netif *netif_list;
static int NullNetif;
#define NETIF_FOREACH(n) for ((n) = netif_list; (n); (n) = (n)->next)
#define ip6_addr_islinklocal(a) (((const UCHAR *)(a)->addr)[0] == 0xfe && (((const UCHAR *)(a)->addr)[1] & 0xc0) == 0x80)
#define ip6_addr_ismulticast_iflocal(a) 0
#define ip6_addr_ismulticast_linklocal(a) 0
#define ip6_addr_clear_zone(a) ((a)->zone = 0)
#define ip6_addr_set_zone(a, z) ((a)->zone = (z))
#define ip6_addr_set_zero(a) memset((a), 0, sizeof(*(a)))
#define ip6_addr_isany(a) (!((a)->addr[0] | (a)->addr[1] | (a)->addr[2] | (a)->addr[3]))
static u8_t netif_get_index(const struct netif *n)
{
    if (!n) { NullNetif++; return 0; }
    return n->num + 1;
}
static int netif_get_ip6_addr_match(struct netif *n, const ip6_addr_t *a)
{
    return !memcmp(n->Address.addr, a->addr, 16) && (!a->zone || a->zone == n->num + 1) ? 0 : -1;
}
'''
ROUTE_MAIN = r'''
static NTSTATUS Query(const UCHAR *Source, ULONG Interface, ULONG Scope)
{
    IP6_BEST_ROUTE Request = { { 0x20, 1 }, { 0 }, Scope, Interface };
    struct lib_ip6_set_msg Msg = { &Request, STATUS_UNSUCCESSFUL };
    if (Source) memcpy(Request.Source, Source, 16);
    LibIP6GetBestRouteCallback(&Msg);
    return Msg.Status;
}
int main(void)
{
    static const UCHAR Local[16] = { 0xfe, 0x80, [15] = 1 }, Other[16] = { 0xfe, 0x80, [15] = 2 };
    IP_INTERFACE If = { 7 };
    struct netif Netif = { NULL, 3, &If };
    memcpy(Netif.Address.addr, Local, 16);
    netif_list = &Netif;
    Check(Query(Local, 0, 99) == STATUS_NOT_FOUND, "a source in an unknown scope is refused");
    Check(Query(Local, 99, 99) == STATUS_NOT_FOUND, "a source on an unknown interface is refused");
    Check(!NullNetif, "no interface is read when none was found");
    Check(Query(Local, 0, 7) == STATUS_SUCCESS, "a source in its own scope is taken");
    Check(Query(Local, 7, 0) == STATUS_SUCCESS, "a source on its own interface is taken");
    Check(Query(Local, 0, 0) == STATUS_SUCCESS, "a source without a scope is taken");
    Check(Query(Other, 0, 7) == STATUS_NOT_FOUND, "an address the interface does not have is refused");
    Check(Query(NULL, 0, 99) == STATUS_SUCCESS, "no source needs no scope");
    return Done();
}
'''

BROADCAST = r'''
#define IP_ADDRESS_V4 4
#define IP_ADDRESS_V6 6
#define TI_DbgPrint(l, x) ((void)0)
#define TcpipAcquireSpinLock(l, i) ((void)(*(i) = 0))
#define TcpipReleaseSpinLock(l, i) ((void)(i))
typedef struct { UCHAR Type; ULONG Address; } IP_ADDRESS, *PIP_ADDRESS;
typedef struct { LIST_ENTRY ListEntry; IP_ADDRESS Unicast, Broadcast; } IP_INTERFACE, *PIP_INTERFACE, IP_NTE, *PIP_NTE;
static LIST_ENTRY InterfaceListHead, NetTableListHead;
static int Steps;
#define ASSERT(x) do { if (++Steps > 100) { Check(0, "the walk over the interfaces ends"); exit(Done()); } } while (0)
#define AddrIsUnspecified(a) ((a)->Address == 0)
#define AddrIsEqual(a, b) ((a)->Type == (b)->Type && (a)->Address == (b)->Address)
'''
BROADCAST_MAIN = r'''
int main(void)
{
    IP_INTERFACE Six = { .Unicast = { IP_ADDRESS_V6, 1 }, .Broadcast = { IP_ADDRESS_V6, 1 } };
    IP_INTERFACE Four = { .Unicast = { IP_ADDRESS_V4, 5 }, .Broadcast = { IP_ADDRESS_V4, 9 } };
    IP_ADDRESS Any = { IP_ADDRESS_V4, 0 }, Mine = { IP_ADDRESS_V4, 5 }, Cast = { IP_ADDRESS_V4, 9 }, Wrong = { IP_ADDRESS_V4, 8 };
    InitializeListHead(&NetTableListHead);
    InitializeListHead(&InterfaceListHead);
    InsertTailList(&InterfaceListHead, &Four.ListEntry);
    Check(AddrIsBroadcastMatch(&Mine, &Cast), "the broadcast address of an interface matches");
    Check(AddrIsBroadcastMatch(&Any, &Cast), "it matches for any local address");
    Check(!AddrIsBroadcastMatch(&Mine, &Wrong), "another address does not match");
    InitializeListHead(&InterfaceListHead);
    InsertTailList(&InterfaceListHead, &Six.ListEntry);
    InsertTailList(&InterfaceListHead, &Four.ListEntry);
    Check(AddrIsBroadcastMatch(&Mine, &Cast), "an interface without an IPv4 address is stepped over");
    Check(1, "the walk over the interfaces ends");
    return Done();
}
'''

USBPORT = r'''
#define USBPORT_TMFLAG_HC_SUSPENDED 2
#define USBPORT_TMFLAG_RH_SUSPENDED 8
#define USBPORT_TMFLAG_WAKE 32
#define USBPORT_FLAG_HC_SUSPEND 0x100
#define USBPORT_MPFLAG_INTERRUPTS_ENABLED 1
#define USBPORT_MPFLAG_SUSPENDED 2
enum { PowerDeviceD0 = 1, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 };
enum { PowerSystemWorking = 1, PowerSystemSleeping3 = 4 };
typedef struct { void (*SuspendController)(void *); } USBPORT_REGISTRATION_PACKET, *PUSBPORT_REGISTRATION_PACKET;
typedef struct { USBPORT_REGISTRATION_PACKET Packet; } USBPORT_MINIPORT_INTERFACE;
typedef struct { ULONG DeviceState, SystemState; } POWER_STATE;
typedef struct { struct { struct { POWER_STATE State; } Power; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { ULONG TimerFlagsStore[1], TimerFlagsSpinLock, FlushPendingTransferSpinLock, Flags, MiniPortFlags; BOOLEAN PendingTransfersStopped; USBPORT_MINIPORT_INTERFACE *MiniPortInterface;
                 void *MiniPortExt; } USBPORT_DEVICE_EXTENSION, *PUSBPORT_DEVICE_EXTENSION;
typedef struct { struct { ULONG DevicePowerState; } CommonExtension; } USBPORT_RHDEVICE_EXTENSION, *PUSBPORT_RHDEVICE_EXTENSION;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
static int Held, Unlocked, WaitedLocked;
static int Access(void) { Unlocked += !Held; return 0; }
#define TimerFlags TimerFlagsStore[Access()]
#define KeAcquireSpinLock(l, i) (Held += 1 + 0 * (*(l) + (*(i) = 0)))
#define KeReleaseSpinLock(l, i) (Held -= 1 + 0 * (*(l) + (i)))
static void USBPORT_Wait(PDEVICE_OBJECT d, ULONG ms) { WaitedLocked += Held; }
static void USBPORT_FlushController(PDEVICE_OBJECT d) { WaitedLocked += Held; }
static int SuspendedRunning;
static void Suspend(void *Ext) { WaitedLocked += Held; SuspendedRunning += !((USBPORT_DEVICE_EXTENSION *)Ext)->PendingTransfersStopped; }
'''
USBPORT_MAIN = r'''
int main(void)
{
    USBPORT_MINIPORT_INTERFACE Interface = { { Suspend } };
    USBPORT_DEVICE_EXTENSION Fdo = { .MiniPortFlags = USBPORT_MPFLAG_INTERRUPTS_ENABLED, .MiniPortInterface = &Interface };
    USBPORT_RHDEVICE_EXTENSION Pdo = { { PowerDeviceD0 } };
    IO_STACK_LOCATION Stack = { { { { PowerDeviceD3, PowerSystemWorking } } } };
    DEVICE_OBJECT Device = { &Fdo };
    Fdo.MiniPortExt = &Fdo;
    USBPORT_SuspendController(&Device);
    Check(!SuspendedRunning && !Fdo.PendingTransfersStopped, "no transfer starts while the controller is suspended");
    Check(!Unlocked, "suspending the controller changes the timer flags under their lock");
    Check((Fdo.TimerFlagsStore[0] & 10) == 10, "suspending sets both flags");
    Check(!WaitedLocked, "the lock is not held while the controller is flushed and stopped");
    Unlocked = 0;
    RootHubSleeps(&Device, &Pdo, &Fdo, Stack.Parameters.Power.State);
    Check(!Unlocked, "a sleeping root hub sets the wake flag under the lock");
    Unlocked = 0;
    RootHubSystemState(&Fdo, &Stack);
    Check(!Unlocked, "a system that wakes sets the wake flag under the lock");
    Check((Fdo.TimerFlagsStore[0] & USBPORT_TMFLAG_WAKE) != 0, "the wake flag is set");
    Unlocked = 0;
    Stack.Parameters.Power.State.SystemState = PowerSystemSleeping3;
    RootHubSystemState(&Fdo, &Stack);
    Check(!Unlocked, "a system that goes to sleep clears the wake flag under the lock");
    Check(!(Fdo.TimerFlagsStore[0] & USBPORT_TMFLAG_WAKE), "the wake flag is cleared");
    Check(!Held, "the lock is given back");
    return Done();
}
'''

USBASIX = r'''
#define IO_NO_INCREMENT 0
#define ASIX_CMD_WRITE_RX_CTL 0
#define ASIX_INTERRUPT_LENGTH 8
#define ASSERT(x) ((void)0)
enum { MediaConnectStateConnected = 1, MediaConnectStateDisconnected };
enum { Executive, KernelMode };
typedef int NDIS_HALT_ACTION, NDIS_MEDIA_CONNECT_STATE, KEVENT, NDIS_SPIN_LOCK;
typedef void *NDIS_HANDLE, *PDEVICE_OBJECT;
typedef struct _KDPC { void (*Routine)(struct _KDPC *, PVOID, PVOID, PVOID); int Queued, Running; } KDPC, *PKDPC;
typedef struct { struct { NTSTATUS Status; } IoStatus; int Cancelled; } IRP, *PIRP;
typedef struct { struct { ULONG TransferBufferLength; } UrbBulkOrInterruptTransfer; } URB;
typedef struct
{
    BOOLEAN Halting, Paused;
    PIRP RxIrp, TxIrp, InterruptIrp;
    LONG RxSubmitted, InterruptSubmitted, PendingIoCount;
    URB RxUrb, InterruptUrb;
    KDPC RxResubmitDpc, InterruptResubmitDpc;
    KEVENT RemoveEvent;
    NDIS_SPIN_LOCK TxLock;
    ULONG RcvError, MediaState;
    void *LowerDeviceObject, *RxNblPool;
    UCHAR *InterruptBuffer, *TxBuffer, *RxBuffer;
    void *ConfigurationDescriptor, *DeviceDescriptor;
} ASIX_ADAPTER, *PASIX_ADAPTER;
static ASIX_ADAPTER Adapter;
static IRP Irp;
static int LetGo, UsedLater, Freed, FreedInUse, Submitted, Hung;
#define KeClearEvent(e) (*(e) = 0)
#define KeSetEvent(e, i, w) (LetGo = *(e) = 1)
#define NdisFreeNetBufferListPool(p) ((void)(p))
#define NdisFreeSpinLock(l) ((void)(l))
#define AsixWriteCommand(a, b, c, d) 0
#define AsixProcessReceiveBuffer(a, b, n) ((void)0)
#define AsixUpdateLinkFromPhy(a) ((void)0)
#define AsixIndicateLinkState(a) ((void)0)
#define IoFreeIrp(i) ((void)(i))
static BOOLEAN KeInsertQueueDpc(PKDPC Dpc, PVOID a, PVOID b) { UsedLater += LetGo; return Dpc->Queued = 1; }
static BOOLEAN KeRemoveQueueDpc(PKDPC Dpc) { int Was = Dpc->Queued; Dpc->Queued = 0; return Was; }
static NTSTATUS AsixRxComplete(PDEVICE_OBJECT, PIRP, PVOID);
static void Submit(void);
static void IoCancelIrp(PIRP i) { i->Cancelled = 1; AsixRxComplete(NULL, i, &Adapter); }
static void RunDpc(PKDPC Dpc)
{
    int Running = Dpc->Running, Queued = Dpc->Queued;
    Dpc->Queued = 0;
    if (Running == 2) Submit();
    if (Queued) Dpc->Routine(Dpc, &Adapter, NULL, NULL);
    Dpc->Running = 0;
}
static void KeFlushQueuedDpcs(void) { RunDpc(&Adapter.RxResubmitDpc); RunDpc(&Adapter.InterruptResubmitDpc); }
static void KeWaitForSingleObject(KEVENT *e, int a, int b, int c, void *d) { if (!*e) Hung++; }
static void AsixFree(void *p)
{
    if (p != &Adapter) return;
    Freed++;
    FreedInUse += Adapter.RxResubmitDpc.Queued || Adapter.RxResubmitDpc.Running ||
                  Adapter.InterruptResubmitDpc.Queued || Adapter.InterruptResubmitDpc.Running || Adapter.PendingIoCount;
}
static NTSTATUS AsixStartBulkRead(PASIX_ADAPTER a) { if (!a->Halting) Submit(); return 0; }
static NTSTATUS AsixStartInterruptRead(PASIX_ADAPTER a) { return 0; }
'''
USBASIX_MAIN = r'''
static void Submit(void)
{
    Submitted++;
    AsixIncrementPendingIo(&Adapter);
    Adapter.RxIrp = &Irp;
}
static void Start(void)
{
    memset(&Adapter, 0, sizeof(Adapter));
    memset(&Irp, 0, sizeof(Irp));
    Adapter.RemoveEvent = 1;
    Adapter.RxResubmitDpc.Routine = AsixRxResubmitDpc;
    Adapter.InterruptResubmitDpc.Routine = AsixInterruptResubmitDpc;
    LetGo = UsedLater = Freed = FreedInUse = Submitted = Hung = 0;
}
int main(void)
{
    Start();
    AsixMiniportHaltEx(&Adapter, 0);
    Check(Freed == 1 && !FreedInUse, "an idle adapter is freed");

    Start();
    Submit();
    AsixMiniportHaltEx(&Adapter, 0);
    Check(Irp.Cancelled && Freed == 1 && !FreedInUse, "a pending read is cancelled before the adapter is freed");

    Start();
    Adapter.RxResubmitDpc.Queued = 1;
    AsixMiniportHaltEx(&Adapter, 0);
    Check(Freed == 1 && !FreedInUse && !Submitted, "a queued DPC starts no read while the adapter halts");

    Start();
    Adapter.RxResubmitDpc.Running = 1;
    AsixMiniportHaltEx(&Adapter, 0);
    Check(Freed == 1 && !FreedInUse, "the adapter outlives a receive DPC that is running");

    Start();
    Adapter.InterruptResubmitDpc.Running = 1;
    AsixMiniportHaltEx(&Adapter, 0);
    Check(Freed == 1 && !FreedInUse, "the adapter outlives an interrupt DPC that is running");

    Start();
    Adapter.RxResubmitDpc.Running = 2;
    AsixMiniportHaltEx(&Adapter, 0);
    Check(Submitted == 1 && Irp.Cancelled && !Hung && !FreedInUse, "a read a running DPC still starts is cancelled too");

    Start();
    Submit();
    AsixRxComplete(NULL, &Irp, &Adapter);
    Check(LetGo && !UsedLater, "a finished read lets go of the adapter last");
    Check(Adapter.RxResubmitDpc.Queued, "a finished read is started again");

    Start();
    AsixIncrementPendingIo(&Adapter);
    AsixInterruptComplete(NULL, &Irp, &Adapter);
    Check(LetGo && !UsedLater, "a finished interrupt read lets go of the adapter last");
    return Done();
}
'''

MOUNTMGR = r'''
#define FILE_READ_ATTRIBUTES 0
typedef struct { int Dummy; } MOUNTDEV_UNIQUE_ID, *PMOUNTDEV_UNIQUE_ID, MOUNTDEV_UNIQUE_ID_CHANGE_NOTIFY_OUTPUT;
typedef struct { char StackSize; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT DeviceObject; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { int Dummy; } IRP, *PIRP, IO_WORKITEM, *PIO_WORKITEM;
typedef struct { PDEVICE_OBJECT DeviceObject; LIST_ENTRY UniqueIdWorkerItemListHead; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { LIST_ENTRY UniqueIdWorkerItemListEntry; PDEVICE_EXTENSION DeviceExtension; PIO_WORKITEM WorkItem; PIRP Irp; PVOID Event;
                 ULONG StackSize; PVOID IrpBuffer; ULONG IrpBufferLength; UNICODE_STRING DeviceName; } UNIQUE_ID_WORK_ITEM, *PUNIQUE_ID_WORK_ITEM;
static DEVICE_OBJECT Device = { 1 };
static FILE_OBJECT File = { &Device };
static void *Live[16];
static int Calls, FailAt, BadFree, Worked;
static void *Allocate(size_t Size)
{
    int i;
    if (++Calls == FailAt) return NULL;
    for (i = 0; Live[i]; i++);
    return memset(Live[i] = malloc(Size), 0xcc, Size);
}
static void Release(void *p)
{
    int i;
    for (i = 0; i < 16; i++)
        if (p && Live[i] == p) { Live[i] = NULL; free(p); return; }
    BadFree++;
}
static int Outstanding(void) { int i, n = 0; for (i = 0; i < 16; i++) n += Live[i] != NULL; return n; }
#define AllocatePool Allocate
#define FreePool Release
#define IoAllocateWorkItem(d) ((PIO_WORKITEM)Allocate(sizeof(IO_WORKITEM)))
#define IoAllocateIrp(s, c) ((PIRP)Allocate(sizeof(IRP)))
#define IoFreeWorkItem Release
#define IoFreeIrp Release
#define ObDereferenceObject(o) ((void)(o))
#define IoGetAttachedDeviceReference(d) (d)
#define MmpAcquireDeviceLock(e) ((void)0)
#define MmpReleaseDeviceLock(e) ((void)0)
static NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING n, ULONG a, PFILE_OBJECT *f, PDEVICE_OBJECT *d) { *f = &File; *d = &Device; return 0; }
static void IssueUniqueIdChangeNotifyWorker(PUNIQUE_ID_WORK_ITEM w, PMOUNTDEV_UNIQUE_ID u) { Worked++; }
'''
MOUNTMGR_MAIN = r'''
int main(void)
{
    static const char *const What[] = { "", "the work item structure", "the I/O work item", "the IRP", "the IRP buffer", "the device name" };
    WCHAR Text[] = { 'a', 'b' };
    UNICODE_STRING Name = { 4, 4, Text };
    MOUNTDEV_UNIQUE_ID Id;
    DEVICE_EXTENSION Extension;
    char Message[100];
    InitializeListHead(&Extension.UniqueIdWorkerItemListHead);
    for (FailAt = 1; FailAt <= 5; FailAt++)
    {
        Calls = BadFree = 0;
        IssueUniqueIdChangeNotify(&Extension, &Name, &Id);
        snprintf(Message, sizeof(Message), "only what was allocated is freed when there is no memory for %s", What[FailAt]);
        Check(!BadFree, Message);
        snprintf(Message, sizeof(Message), "nothing is kept when there is no memory for %s", What[FailAt]);
        Check(!Outstanding() && !Worked, Message);
    }
    FailAt = 0;
    IssueUniqueIdChangeNotify(&Extension, &Name, &Id);
    Check(Worked == 1 && !BadFree, "with memory the work item is handed on");
    return Done();
}
'''

MOUNTMGR_START = r'''
#define RTL_REGISTRY_ABSOLUTE 0
#define FILE_DEVICE_NETWORK 0
#define FILE_DEVICE_SECURE_OPEN 0
#define MAXLONG 0x7fffffff
#define PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES 1
enum { EventCategoryDeviceInterfaceChange };
enum { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_DEVICE_CONTROL, IRP_MJ_CLEANUP, IRP_MJ_SHUTDOWN };
typedef struct { void *DriverUnload, *MajorFunction[8]; } DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT DeviceObject; PDRIVER_OBJECT DriverObject; UNICODE_STRING RegistryPath; void *NotificationEntry;
                 LIST_ENTRY DeviceListHead, OfflineDeviceListHead, IrpListHead, SavedLinksListHead, WorkerQueueListHead, UniqueIdWorkerItemListHead,
                 OnlineNotificationListHead; LONG DeviceLock, RemoteDatabaseLock, WorkerSemaphore, WorkerLock, EpicNumber, WorkerReferences,
                 OnlineNotificationCount, NoAutoMount; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
static PDEVICE_OBJECT gdeviceObject;
static int DeviceMount, DosDevicesMount, MountedDevicesGuid;
static void MountMgrUnload(void) {}
static void MountMgrMountedDeviceNotification(void) {}
static void MountMgrCreateClose(void) {}
static void MountMgrDeviceControl(void) {}
static void MountMgrCleanup(void) {}
static void MountMgrShutdown(void) {}
static WCHAR DatabasePath[1];
static DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Device;
static int Devices, Links, Paths, Notifications, Shutdowns, FailNotification, FailShutdown, LeftRegistered;
#define RtlCreateRegistryKey(a, b) ((void)(b))
#define KeInitializeMutex(a, b) ((void)(a))
#define KeInitializeSemaphore(a, b, c) ((void)(a))
#define KeInitializeSpinLock(a) ((void)(a))
#define MountmgrReadNoAutoMount(p) 0
#define MountMgrLoadBootRamdiskInformation(e) ((void)(e))
#define GlobalCreateSymbolicLink(a, b) (Links++)
#define GlobalDeleteSymbolicLink(a) (Links--)
static void *AllocatePool(size_t n) { Paths++; return malloc(n); }
static void FreePool(void *p) { Paths--; free(p); }
static NTSTATUS IoCreateDevice(PDRIVER_OBJECT a, size_t n, void *c, int d, int e, int f, PDEVICE_OBJECT *o)
{ Devices++; Device.DeviceExtension = &Extension; *o = &Device; return 0; }
static void IoDeleteDevice(PDEVICE_OBJECT d) { Devices--; LeftRegistered += Notifications + Shutdowns; }
static NTSTATUS IoRegisterShutdownNotification(PDEVICE_OBJECT d) { if (FailShutdown) return STATUS_INSUFFICIENT_RESOURCES; Shutdowns++; return 0; }
static void IoUnregisterShutdownNotification(PDEVICE_OBJECT d) { Shutdowns--; }
static NTSTATUS IoRegisterPlugPlayNotification(int a, int b, void *c, void *d, void *e, void *f, void **g)
{ if (FailNotification) return STATUS_INSUFFICIENT_RESOURCES; Notifications++; *g = &Notifications; return 0; }
static void IoUnregisterPlugPlayNotification(void *e) { Notifications--; }
'''
MOUNTMGR_START_MAIN = r'''
int main(void)
{
    static DRIVER_OBJECT Driver;
    WCHAR Text[] = { 'a', 'b' };
    UNICODE_STRING Path = { 4, 4, Text };
    int i;
    for (i = 0; i < 2; i++)
    {
        FailShutdown = i == 0;
        FailNotification = i == 1;
        Devices = Links = Paths = Notifications = Shutdowns = LeftRegistered = 0;
        Check(!NT_SUCCESS(DriverEntry(&Driver, &Path)), "a start that cannot register fails");
        Check(!LeftRegistered, i ? "no shutdown request can reach the deleted device" : "no device notification can reach the deleted device");
        Check(!Devices && !Links && !Paths, i ? "a start without device notifications leaves nothing behind"
                                             : "a start without shutdown requests leaves nothing behind");
    }
    FailNotification = 0;
    Devices = Links = Paths = Notifications = Shutdowns = 0;
    Check(DriverEntry(&Driver, &Path) == STATUS_SUCCESS, "a start that can register succeeds");
    Check(Devices == 1 && Links == 1 && Notifications == 1 && Shutdowns == 1 && gdeviceObject == &Device && Driver.MajorFunction[IRP_MJ_SHUTDOWN],
          "a started driver has all it needs");
    return Done();
}
'''

TIMER = r'''
typedef struct { int Set; } KTIMER;
typedef struct { int Running; } KDPC, *PKDPC;
static int Cancels;
static BOOLEAN KeCancelTimer(KTIMER *t) { int Was = t->Set; Cancels++; t->Set = 0; return Was; }
'''
BEEP = r'''
typedef struct { KTIMER Timer; LONG TimerActive; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
typedef struct { void *DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT DeviceObject; } DRIVER_OBJECT, *PDRIVER_OBJECT;
#define HalMakeBeep(x) ((void)0)
static DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Device = { &Extension };
static DRIVER_OBJECT Driver = { &Device };
static KDPC Dpc;
static int Deleted, DeletedInUse;
static void IoDeleteDevice(PDEVICE_OBJECT d) { Deleted++; DeletedInUse += Dpc.Running || Extension.Timer.Set; }
static void KeFlushQueuedDpcs(void);
'''
BEEP_MAIN = r'''
static void KeFlushQueuedDpcs(void)
{
    if (Dpc.Running == 1) BeepDPC(&Dpc, &Device, NULL, NULL);
    Dpc.Running = 0;
}
int main(void)
{
    static const char *const What[] = { "an idle device is deleted", "a pending timer is cancelled before the device is deleted",
                                        "the device outlives a timer DPC that is running", "the driver outlives a timer DPC that is about to return" };
    int i;
    for (i = 0; i < 4; i++)
    {
        Extension.Timer.Set = i == 1;
        Extension.TimerActive = i == 1 || i == 2;
        Dpc.Running = i < 2 ? 0 : i - 1;
        Deleted = DeletedInUse = 0;
        BeepUnload(&Driver);
        Check(Deleted == 1 && !DeletedInUse && !Extension.TimerActive, What[i]);
    }
    return Done();
}
'''
CMBATT = r'''
#define CMBATT_GENERIC_WARNING 0
#define CMBATT_GENERIC_INFO 0
#define OBJ_KERNEL_HANDLE 0
#define PagedPool 0
enum { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_DEVICE_CONTROL, IRP_MJ_POWER, IRP_MJ_PNP, IRP_MJ_SYSTEM_CONTROL };
typedef struct { void *AddDevice; } DRIVER_EXTENSION, *PDRIVER_EXTENSION;
typedef struct { void *DeviceObject, *DriverUnload, *MajorFunction[8]; PDRIVER_EXTENSION DriverExtension; } DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct { int References; } CALLBACK_OBJECT, *PCALLBACK_OBJECT;
typedef struct { int Dummy; } OBJECT_ATTRIBUTES;
static ULONG CmBattDebug;
static PCALLBACK_OBJECT CmBattPowerCallBackObject;
static PVOID CmBattPowerCallBackRegistration;
static UNICODE_STRING GlobalRegistryPath;
static KTIMER CmBattWakeDpcTimerObject;
static KDPC CmBattWakeDpcObject;
static CALLBACK_OBJECT Callback;
static int FailRegister, Registered, BadUnregister;
static void CmBattOpenClose(void) {}
static void CmBattIoctl(void) {}
static void CmBattPowerDispatch(void) {}
static void CmBattPnpDispatch(void) {}
static void CmBattSystemControl(void) {}
static void CmBattAddDevice(void) {}
static void CmBattPowerCallBack(void) {}
static void CmBattWakeDpc(void) {}
#define RtlInitUnicodeString(a, b) ((void)(a))
#define InitializeObjectAttributes(...) ((void)0)
#define KeInitializeDpc(a, b, c) ((void)(a))
#define KeInitializeTimer(a) ((a)->Set = 0)
#define KeFlushQueuedDpcs() ((void)(CmBattWakeDpcObject.Running = 0))
#define ExAllocatePoolWithTag(a, n, t) malloc(n)
#define ExFreePool free
#define ObDereferenceObject(o) ((o)->References--)
static VOID CmBattUnload(PDRIVER_OBJECT);
static NTSTATUS ExCreateCallback(PCALLBACK_OBJECT *c, OBJECT_ATTRIBUTES *a, int b, int d) { Callback.References = 1; *c = &Callback; return 0; }
static PVOID ExRegisterCallback(PCALLBACK_OBJECT c, PVOID f, PVOID x) { if (FailRegister) return NULL; Registered = 1; return &Registered; }
static void ExUnregisterCallback(PVOID r) { if (r) Registered = 0; else BadUnregister++; }
'''
CMBATT_MAIN = r'''
int main(void)
{
    static DRIVER_EXTENSION Extension;
    static DRIVER_OBJECT Driver = { .DriverExtension = &Extension };
    WCHAR Text[] = { 'a', 'b' };
    UNICODE_STRING Path = { 4, 4, Text };
    int i;
    for (i = 0; i < 3; i++)
    {
        Check(DriverEntry(&Driver, &Path) == STATUS_SUCCESS, "the driver starts");
        CmBattWakeDpcTimerObject.Set = i == 1;
        CmBattWakeDpcObject.Running = i == 2;
        CmBattUnload(&Driver);
        Check(!Registered && !Callback.References, "the power callback is given back");
        Check(!CmBattWakeDpcTimerObject.Set, "no wake timer is left behind");
        Check(!CmBattWakeDpcObject.Running, "the driver outlives a wake DPC that is running");
    }
    FailRegister = 1;
    CmBattPowerCallBackRegistration = NULL;
    Check(DriverEntry(&Driver, &Path) == STATUS_SUCCESS, "the driver starts without a power callback");
    CmBattUnload(&Driver);
    Check(!BadUnregister, "a callback that was never registered is not unregistered");
    Check(!Callback.References, "the callback object is given back once");
    return Done();
}
'''

parser = argparse.ArgumentParser()
parser.add_argument('--root', type=Path, required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()


def read(path):
    return (args.root / path).read_text(encoding='utf-8', errors='replace').replace('\r\n', '\n')


def between(source, start, end):
    start = source.index(start)
    return source[start:source.index(end, start)]


def tcpip_route():
    source = read('drivers/network/tcpip/ip/lwip_glue/ip6cfg.c')
    zones = read('drivers/network/tcpip/lwip/src/include/lwip/ip6_zone.h')
    return (ROUTE + macro(zones, 'ip6_addr_has_scope') + macro(zones, 'ip6_addr_assign_zone') + function(source, 'LibIP6FindNetif') +
            function(source, 'LibIP6SourceNetif') +
            function(source, 'LibIP6GetBestRouteCallback', '    if (Netif && ip6_addr_has_scope(&Destination, IP6_UNKNOWN))',
                     '    Msg->Status = STATUS_SUCCESS;\n}\n') + ROUTE_MAIN)


def tcpip_broadcast():
    lists = read('drivers/network/tcpip/include/tilists.h').replace('#pragma once', '')
    source = read('drivers/network/tcpip/tcpip/fileobjs.c')
    start = source.index('BOOLEAN AddrIsBroadcastMatch(')
    return BROADCAST + lists + source[start:source.index('\n}', start) + 2] + BROADCAST_MAIN


def usbport_timer_flags():
    source = read('drivers/usb/usbport/power.c')
    branch = 'State.DeviceState  == PowerDeviceD3)\n    {\n'
    sleeps = between(function(source, 'USBPORT_PdoDevicePowerState'), branch, '    }\n\n    return Status;')[len(branch):]
    system = between(source, '          DPRINT("USBPORT_PdoPower: IRP_MN_SET_POWER/SystemPowerState', '          Status = STATUS_SUCCESS;')
    return (USBPORT + function(source, 'USBPORT_SuspendController') +
            'static void RootHubSleeps(PDEVICE_OBJECT FdoDevice, PUSBPORT_RHDEVICE_EXTENSION PdoExtension,\n'
            '                          PUSBPORT_DEVICE_EXTENSION FdoExtension, POWER_STATE State)\n{\n    KIRQL OldIrql;\n' + sleeps + '}\n' +
            'static void RootHubSystemState(PUSBPORT_DEVICE_EXTENSION FdoExtension, PIO_STACK_LOCATION IoStack)\n'
            '{\n    KIRQL OldIrql;\n' + system + '}\n' + USBPORT_MAIN)


def usbasix_halt():
    source = read('drivers/usb/usbasix/usbasix.c')
    names = ('AsixIncrementPendingIo', 'AsixDecrementPendingIo', 'AsixCancelPendingIo', 'AsixRxComplete', 'AsixInterruptComplete',
             'AsixRxResubmitDpc', 'AsixInterruptResubmitDpc', 'AsixMiniportHaltEx')
    return USBASIX + ''.join(function(source, name) for name in names) + USBASIX_MAIN


def mountmgr_work_item():
    return MOUNTMGR + function(read('drivers/storage/mountmgr/notify.c'), 'IssueUniqueIdChangeNotify') + MOUNTMGR_MAIN


def mountmgr_start():
    return MOUNTMGR_START + function(read('drivers/storage/mountmgr/mountmgr.c'), 'DriverEntry') + MOUNTMGR_START_MAIN


def beep_unload():
    source = read('drivers/base/beep/beep.c')
    return TIMER + BEEP + function(source, 'BeepDPC') + function(source, 'BeepUnload') + BEEP_MAIN


def cmbatt_unload():
    source = read('drivers/acpi/cmbatt/cmbatt.c')
    return TIMER + CMBATT + 'static ' + function(source, 'CmBattUnload') + function(source, 'DriverEntry') + CMBATT_MAIN


failed = 0
with tempfile.TemporaryDirectory() as temp:
    for case in (tcpip_route, tcpip_broadcast, usbport_timer_flags, usbasix_halt, mountmgr_work_item,
                 mountmgr_start, beep_unload, cmbatt_unload):
        exe = Path(temp) / case.__name__
        subprocess.run([args.cc, '-std=gnu11', '-w', '-Werror=incompatible-pointer-types',
                        '-Werror=implicit-function-declaration', '-fshort-wchar', '-x', 'c', '-', '-o', str(exe)],
                       input=PREFIX + case(), text=True, check=True)
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        failed += result.returncode != 0
        print(f'{case.__name__}: exit {result.returncode}')
        print(''.join(f'  {line}\n' for line in result.stdout.splitlines()), end='')
raise SystemExit(failed != 0)
