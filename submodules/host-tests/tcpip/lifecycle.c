/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise driver publication and rollback at every fallible startup step
 * COPYRIGHT:   Copyright 2026 LiberNT
 */


#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define ASSERT assert
#define NTAPI
#define VOID void
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((s) >= 0)
#define STATUS_SUCCESS 0
#define STATUS_INSUFFICIENT_RESOURCES (-1)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define RTL_CONSTANT_STRING(s) (s)
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define PAGED_CODE() ((void)0)
#define RtlInitUnicodeString(s,n) (*(s) = (n))
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define KeInitializeSpinLock(p) ((void)0)
#define InitializeListHead(p) ((void)0)
#define DD_TCP_DEVICE_NAME L"tcp"
#define DD_UDP_DEVICE_NAME L"udp"
#define DD_RAWIP_DEVICE_NAME L"raw"
#define DD_IP_DEVICE_NAME L"ip"
#define DD_IPV6_DEVICE_NAME L"ip6"
#define DD_TCPV6_DEVICE_NAME L"tcp6"
#define DD_UDPV6_DEVICE_NAME L"udp6"
#define DD_RAWIPV6_DEVICE_NAME L"raw6"
#define TCPIP_PROTOCOL_NAME L"tcpip"

typedef int NTSTATUS, NDIS_STATUS, BOOLEAN, KSPIN_LOCK, LONG;
typedef uint32_t ULONG, TDIEntityInfo, UDP_STATISTICS, PACKET_CONTEXT;
typedef uint64_t ULONGLONG;
typedef int64_t LONGLONG;
typedef void *NDIS_HANDLE;
typedef const wchar_t *PCWSTR, *UNICODE_STRING, **PUNICODE_STRING;
typedef struct { int Flags; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef void DRIVER_DISPATCH(void);
typedef struct _DRIVER_OBJECT
{
    DRIVER_DISPATCH *MajorFunction[5];
    void (*DriverUnload)(struct _DRIVER_OBJECT *);
} DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef NTSTATUS DRIVER_INITIALIZE(PDRIVER_OBJECT, PUNICODE_STRING);
typedef struct { int Armed; } KTIMER;
typedef void (*PKDEFERRED_ROUTINE)(void);
typedef struct { PKDEFERRED_ROUTINE Routine; } KDPC;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct { ULONG PageSize, NumberOfPhysicalPages; } SYSTEM_BASIC_INFORMATION;

enum { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_CLEANUP, IRP_MJ_DEVICE_CONTROL, IRP_MJ_INTERNAL_DEVICE_CONTROL };
enum { PASSIVE_LEVEL, DO_DIRECT_IO = 1, DO_DEVICE_INITIALIZING = 2, MAX_TDI_ENTITIES = 8,
       FILE_DEVICE_NETWORK, FILE_DEVICE_SECURE_OPEN, IP_TIMEOUT = 1000, NB_FAST_TIMEOUT = 100 };

static unsigned Step, Fail, Active, Links, Armed, Protocols;
static int HasWorkers, HasIp, HasPackets, HasLoop, HasLan, NeedsFlush;
static DEVICE_OBJECT Objects[5];
static PCWSTR Names[4];
static int PacketPool, BufferPool;
static void *Table;

static int Start(void) { return ++Step == Fail ? STATUS_INSUFFICIENT_RESOURCES : 0; }
static void *Allocate(size_t Size)
{
    assert(!Table);
    if (Start()) return NULL;
    return Table = calloc(1, Size);
}

#define ExAllocatePoolZero(type,size,tag) Allocate(size)
#define ExFreePoolWithTag(p,tag) do { assert((p) == Table); free(Table); Table = NULL; } while (0)
#define ZwQuerySystemInformation(type,p,len,out) ((p)->PageSize = 4096, (p)->NumberOfPhysicalPages = 1U << 21, 0)
#define NdisAllocatePacketPool(s,h,n,r) AllocatePool(s,h,&PacketPool)
#define NdisAllocateBufferPool(s,h,n) AllocatePool(s,h,&BufferPool)
#define NdisFreePacketPool(h) FreePool(h,&PacketPool)
#define NdisFreeBufferPool(h) FreePool(h,&BufferPool)
#define IoCreateDevice(d,e,n,t,c,b,p) AddDevice(*(n),p)
#define IoCreateDeviceSecure(d,e,n,t,c,b,s,g,p) AddDevice(*(n),p)
#define KeInitializeTimer(t) assert(!(t)->Armed)
#define KeInitializeDpc(d,r,c) ((d)->Routine = (r))

static void AllocatePool(NDIS_STATUS *Status, NDIS_HANDLE *Handle, int *Pool)
{
    assert(!*Pool);
    *Status = Start();
    if (*Status)
        return;
    *Pool = 1;
    *Handle = Pool;
}

static void FreePool(NDIS_HANDLE Handle, int *Pool)
{
    assert(Handle == Pool && *Pool && !HasWorkers && !HasIp && !HasPackets);
    *Pool = 0;
}

static int AddDevice(PCWSTR Name, PDEVICE_OBJECT *Device)
{
    assert(Name && Table && Active < RTL_NUMBER_OF(Objects));
    if (Start()) return -1;
    *Device = &Objects[Active++];
    (*Device)->Flags = DO_DEVICE_INITIALIZING;
    return 0;
}

static void IoDeleteDevice(PDEVICE_OBJECT Device)
{
    assert(!HasWorkers && !HasLan && !HasLoop && !Links && !Armed && !NeedsFlush);
    assert(Active && Device == &Objects[Active - 1]);
    Active--;
}

static int IoCreateSymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Destination)
{
    assert(HasLan && *Destination && Links < RTL_NUMBER_OF(Names));
    for (unsigned i = 0; i < Active; i++)
        assert(Objects[i].Flags == (DO_DIRECT_IO | DO_DEVICE_INITIALIZING));
    if (Start()) return -1;
    Names[Links++] = *Name;
    return 0;
}

static void IoDeleteSymbolicLink(PUNICODE_STRING Name)
{
    assert(Links && !wcscmp(*Name, Names[Links - 1]));
    Links--;
}

static void KeSetTimerEx(KTIMER *Timer, LARGE_INTEGER Due, LONG Period, KDPC *Dpc)
{
    assert(Dpc->Routine && Due.QuadPart == -10000LL * Period && Period > 0);
    assert(!Timer->Armed && HasLan && HasLoop && HasIp && HasWorkers && Links == 4);
    Timer->Armed = 1;
    Armed++;
}

static void KeCancelTimer(KTIMER *Timer)
{
    assert(Timer->Armed && Armed);
    Timer->Armed = 0;
    Armed--;
    NeedsFlush = 1;
}

static void KeFlushQueuedDpcs(void) { assert(NeedsFlush && !Armed); NeedsFlush = 0; }
static void IPTimeoutDpcFn(void) { }
static void NeighborTimeoutDpcFn(void) { }
static int ChewInit(PDEVICE_OBJECT Device)
{
    assert(Device == Objects && PacketPool && BufferPool);
    if (Start())
        return STATUS_INSUFFICIENT_RESOURCES;
    HasWorkers = 1;
    return STATUS_SUCCESS;
}
static void ChewShutdown(void) { assert(!HasLoop && !HasLan && HasWorkers); HasWorkers = 0; }
static int IPStartup(PUNICODE_STRING Path) { if (Start()) return -1; HasIp = 1; return 0; }
static void IPShutdown(void) { assert(!Protocols && HasIp); HasIp = 0; }
static void PacketDataInitialize(void) { assert(HasIp); HasPackets = 1; }
static void PacketDataShutdown(void) { assert(HasPackets); HasPackets = 0; }
static int LoopRegisterAdapter(void *Name, void *Interface) { assert(Protocols == 5); if (Start()) return -1; HasLoop = 1; return 0; }
static void LoopUnregisterAdapter(void *Interface) { assert(!HasLan && HasLoop && !Armed && !NeedsFlush); HasLoop = 0; }
static int LANRegisterProtocol(PUNICODE_STRING Name) { assert(HasLoop); if (Start()) return -1; HasLan = 1; return 0; }
static void LANUnregisterProtocol(void) { assert(HasLan && !Armed && !NeedsFlush); HasLan = 0; }

#define TRANSPORT(Name, Id) \
static int Name##Startup(void) { assert(HasPackets && Protocols == Id); if (Start()) return -1; Protocols++; return 0; } \
static int Name##Shutdown(void) { assert(!HasLoop && HasIp && Protocols == Id + 1); Protocols--; return 0; }

TRANSPORT(RawIP, 0)
TRANSPORT(TCP, 1)
TRANSPORT(UDP, 2)
TRANSPORT(ICMP, 3)
TRANSPORT(IGMP, 4)

void InetInitializeControl(void) { }
void InetFile(void) { }
void InetInternal(void) { }
void InetControl(void) { }

#include <driver.c>

static void Check(unsigned Failure)
{
    DRIVER_OBJECT Driver = {0};
    NTSTATUS Status;

    Step = 0;
    Fail = Failure;
    Status = DriverEntry(&Driver, NULL);
    if (!Failure)
    {
        assert(!Status && Armed == 2 && Links == 4 && Active == 5);
        ULONGLONG Physical = TiPhysicalMemorySize();
        assert(Physical == (1ULL << 33));
        for (unsigned i = 0; i < Active; i++)
            assert(Objects[i].Flags == DO_DIRECT_IO);
        for (unsigned i = 0; i < RTL_NUMBER_OF(Driver.MajorFunction); i++)
            assert(Driver.MajorFunction[i]);
        Driver.DriverUnload(&Driver);
    }
    else
        assert(Status == STATUS_INSUFFICIENT_RESOURCES && Step == Failure);
    assert(!Table && !PacketPool && !BufferPool && !Active && !Links && !Armed && !NeedsFlush);
    assert(!HasWorkers && !HasIp && !HasPackets && !Protocols && !HasLoop && !HasLan);
    assert(!GlobalPacketPool && !GlobalBufferPool && !EntityList);
    for (unsigned i = 0; i < RTL_NUMBER_OF(Devices); i++)
        assert(!*Devices[i].Device);
}

int main(void)
{
    Check(0);
    unsigned Steps = Step;
    for (unsigned i = 1; i <= Steps; i++)
        Check(i);
    Check(0);
    printf("Driver startup, %u rollbacks and shutdown passed\n", Steps);
    return 0;
}
