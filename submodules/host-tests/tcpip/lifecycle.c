/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise driver publication and rollback at every fallible startup step
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/inet/driver.c"
#include <hostrt.h>

LIST_ENTRY AddressFileListHead, ConnectionEndpointListHead, InterfaceListHead;
KSPIN_LOCK AddressFileListLock, ConnectionEndpointListLock, InterfaceListLock;

static unsigned Step, Fail, Active, Links, Armed, Protocols;
static BOOLEAN HasWorkers, HasIp, HasPackets, HasLoop, HasLan, NeedsFlush;
static DEVICE_OBJECT Objects[RTL_NUMBER_OF(Devices)];
static PCWSTR Names[RTL_NUMBER_OF(Aliases)];
static int PacketPool, BufferPool;
static PVOID Table;

static NTSTATUS Start(void) { return ++Step == Fail ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS; }

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    HOST_CHECK(!Table && Tag == TDI_ENTITY_TAG);
    return Start() ? NULL : (Table = calloc(1, Size));
}

VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    HOST_CHECK(Block == Table && Tag == TDI_ENTITY_TAG);
    free(Block);
    Table = NULL;
}

NTSTATUS NTAPI ZwQuerySystemInformation(SYSTEM_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG Returned)
{
    PSYSTEM_BASIC_INFORMATION Basic = Buffer;

    HOST_CHECK(Class == SystemBasicInformation && Length == sizeof(*Basic));
    RtlZeroMemory(Basic, Length);
    Basic->PageSize = 4096;
    Basic->NumberOfPhysicalPages = 1U << 21;
    return STATUS_SUCCESS;
}

static VOID AllocatePool(PNDIS_STATUS Status, PNDIS_HANDLE Handle, int *Pool)
{
    HOST_CHECK(!*Pool);
    *Status = Start();
    if (*Status)
        return;
    *Pool = 1;
    *Handle = Pool;
}

static VOID FreePool(NDIS_HANDLE Handle, int *Pool)
{
    HOST_CHECK(Handle == Pool && *Pool && !HasWorkers && !HasIp && !HasPackets);
    *Pool = 0;
}

VOID NTAPI NdisAllocatePacketPool(PNDIS_STATUS Status, PNDIS_HANDLE Handle, UINT Count, UINT Length)
{
    HOST_CHECK(Length == sizeof(PACKET_CONTEXT));
    AllocatePool(Status, Handle, &PacketPool);
}

VOID NTAPI NdisAllocateBufferPool(PNDIS_STATUS Status, PNDIS_HANDLE Handle, UINT Count) { AllocatePool(Status, Handle, &BufferPool); }
VOID NTAPI NdisFreePacketPool(NDIS_HANDLE Handle) { FreePool(Handle, &PacketPool); }
VOID NTAPI NdisFreeBufferPool(NDIS_HANDLE Handle) { FreePool(Handle, &BufferPool); }

NTSTATUS NTAPI
IoCreateDevice(PDRIVER_OBJECT Driver, ULONG Extension, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics,
               BOOLEAN Exclusive, PDEVICE_OBJECT *Device)
{
    HOST_CHECK(Name->Length && Table && Active < RTL_NUMBER_OF(Objects));
    HOST_CHECK(Type == FILE_DEVICE_NETWORK && Characteristics == FILE_DEVICE_SECURE_OPEN && !Exclusive);
    if (Start())
        return STATUS_INSUFFICIENT_RESOURCES;
    *Device = &Objects[Active++];
    (*Device)->Flags = DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoCreateDeviceSecure(PDRIVER_OBJECT Driver, ULONG Extension, PUNICODE_STRING Name, DEVICE_TYPE Type, ULONG Characteristics,
                     BOOLEAN Exclusive, PCUNICODE_STRING Security, LPCGUID Class, PDEVICE_OBJECT *Device)
{
    HOST_CHECK(Security->Length);
    return IoCreateDevice(Driver, Extension, Name, Type, Characteristics, Exclusive, Device);
}

VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT Device)
{
    HOST_CHECK(!HasWorkers && !HasLan && !HasLoop && !Links && !Armed && !NeedsFlush);
    HOST_CHECK(Active && Device == &Objects[Active - 1]);
    Active--;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Target)
{
    HOST_CHECK(HasLan && Target->Length && Links < RTL_NUMBER_OF(Names));
    for (unsigned i = 0; i < Active; i++)
        HOST_CHECK(Objects[i].Flags == (DO_DIRECT_IO | DO_DEVICE_INITIALIZING));
    if (Start())
        return STATUS_INSUFFICIENT_RESOURCES;
    Names[Links++] = Name->Buffer;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING Name)
{
    HOST_CHECK(Links && Name->Buffer == Names[Links - 1]);
    Links--;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI KeSetTimerEx(PKTIMER Timer, LARGE_INTEGER Due, LONG Period, PKDPC Dpc)
{
    HOST_CHECK(Dpc->DeferredRoutine && Due.QuadPart == -10000LL * Period && Period > 0);
    HOST_CHECK(!Timer->Header.Inserted && HasLan && HasLoop && HasIp && HasWorkers && Links == RTL_NUMBER_OF(Aliases));
    Timer->Header.Inserted = TRUE;
    Armed++;
    return FALSE;
}

BOOLEAN NTAPI KeCancelTimer(PKTIMER Timer)
{
    HOST_CHECK(Timer->Header.Inserted && Armed);
    Timer->Header.Inserted = FALSE;
    Armed--;
    return NeedsFlush = TRUE;
}

VOID NTAPI KeFlushQueuedDpcs(VOID) { HOST_CHECK(NeedsFlush && !Armed); NeedsFlush = FALSE; }
VOID NTAPI IPTimeoutDpcFn(PKDPC Dpc, PVOID Context, PVOID First, PVOID Second) { }
VOID NTAPI NeighborTimeoutDpcFn(PKDPC Dpc, PVOID Context, PVOID First, PVOID Second) { }

NTSTATUS ChewInit(PDEVICE_OBJECT Device)
{
    HOST_CHECK(Device == Objects && PacketPool && BufferPool);
    if (Start())
        return STATUS_INSUFFICIENT_RESOURCES;
    HasWorkers = TRUE;
    return STATUS_SUCCESS;
}

VOID ChewShutdown(VOID) { HOST_CHECK(!HasLoop && !HasLan && HasWorkers); HasWorkers = FALSE; }
NTSTATUS IPStartup(PUNICODE_STRING Path) { return Start() ? STATUS_INSUFFICIENT_RESOURCES : (HasIp = TRUE, STATUS_SUCCESS); }
NTSTATUS IPShutdown(VOID) { HOST_CHECK(!Protocols && HasIp); HasIp = FALSE; return STATUS_SUCCESS; }
VOID PacketDataInitialize(VOID) { HOST_CHECK(HasIp); HasPackets = TRUE; }
VOID PacketDataShutdown(VOID) { HOST_CHECK(HasPackets); HasPackets = FALSE; }

NDIS_STATUS LoopRegisterAdapter(PNDIS_STRING Name, PLAN_ADAPTER *Adapter)
{
    HOST_CHECK(Protocols == RTL_NUMBER_OF(Transports));
    return Start() ? STATUS_INSUFFICIENT_RESOURCES : (HasLoop = TRUE, STATUS_SUCCESS);
}

NDIS_STATUS LoopUnregisterAdapter(PLAN_ADAPTER Adapter)
{
    HOST_CHECK(!HasLan && HasLoop && !Armed && !NeedsFlush);
    HasLoop = FALSE;
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS LANRegisterProtocol(PNDIS_STRING Name)
{
    HOST_CHECK(HasLoop && Name->Length);
    return Start() ? STATUS_INSUFFICIENT_RESOURCES : (HasLan = TRUE, STATUS_SUCCESS);
}

VOID NTAPI LANUnregisterProtocol(VOID) { HOST_CHECK(HasLan && !Armed && !NeedsFlush); HasLan = FALSE; }

#define TRANSPORT(Name, Id) \
NTSTATUS Name##Startup(VOID) { HOST_CHECK(HasPackets && Protocols == Id); if (Start()) return STATUS_INSUFFICIENT_RESOURCES; Protocols++; return STATUS_SUCCESS; } \
NTSTATUS Name##Shutdown(VOID) { HOST_CHECK(!HasLoop && HasIp && Protocols == Id + 1); Protocols--; return STATUS_SUCCESS; }

TRANSPORT(RawIP, 0)
TRANSPORT(TCP, 1)
TRANSPORT(UDP, 2)
TRANSPORT(ICMP, 3)
TRANSPORT(IGMP, 4)

VOID InetInitializeControl(VOID) { }
NTSTATUS NTAPI InetFile(PDEVICE_OBJECT Device, PIRP Irp) { return STATUS_SUCCESS; }
NTSTATUS NTAPI InetInternal(PDEVICE_OBJECT Device, PIRP Irp) { return STATUS_SUCCESS; }
NTSTATUS NTAPI InetControl(PDEVICE_OBJECT Device, PIRP Irp) { return STATUS_SUCCESS; }

static void Check(unsigned Failure)
{
    static const UCHAR Majors[] = { IRP_MJ_CREATE, IRP_MJ_CLOSE, IRP_MJ_CLEANUP, IRP_MJ_DEVICE_CONTROL, IRP_MJ_INTERNAL_DEVICE_CONTROL };
    DRIVER_OBJECT Driver = {0};
    NTSTATUS Status;

    Step = 0;
    Fail = Failure;
    Status = DriverEntry(&Driver, NULL);
    if (!Failure)
    {
        HOST_CHECK(!Status && Armed == RTL_NUMBER_OF(Timers) && Links == RTL_NUMBER_OF(Aliases) && Active == RTL_NUMBER_OF(Objects));
        HOST_CHECK(TiPhysicalMemorySize() == 1ULL << 33);
        for (unsigned i = 0; i < Active; i++)
            HOST_CHECK(Objects[i].Flags == DO_DIRECT_IO);
        for (unsigned i = 0; i < RTL_NUMBER_OF(Majors); i++)
            HOST_CHECK(Driver.MajorFunction[Majors[i]]);
        Driver.DriverUnload(&Driver);
    }
    else
        HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && Step == Failure, "step %u: %08x after %u", Failure, Status, Step);
    HOST_CHECK(!Table && !PacketPool && !BufferPool && !Active && !Links && !Armed && !NeedsFlush);
    HOST_CHECK(!HasWorkers && !HasIp && !HasPackets && !Protocols && !HasLoop && !HasLan);
    HOST_CHECK(!GlobalPacketPool && !GlobalBufferPool && !EntityList);
    for (unsigned i = 0; i < RTL_NUMBER_OF(Devices); i++)
        HOST_CHECK(!*Devices[i].Device);
}

int main(void)
{
    unsigned Steps;

    Check(0);
    Steps = Step;
    for (unsigned i = 1; i <= Steps; i++)
        Check(i);
    Check(0);
    return HOST_CHECK_DONE();
}
