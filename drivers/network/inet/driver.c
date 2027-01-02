/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Network devices, protocol registration and ordered shutdown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ntifs.h>
#include <ndk/exfuncs.h>
#include <wdmsec.h>

DRIVER_INITIALIZE DriverEntry;
DRIVER_DISPATCH InetFile;
DRIVER_DISPATCH InetInternal;
DRIVER_DISPATCH InetControl;
VOID InetInitializeControl(VOID);

PDEVICE_OBJECT TCPDeviceObject;
PDEVICE_OBJECT UDPDeviceObject;
PDEVICE_OBJECT IPDeviceObject;
PDEVICE_OBJECT IP6DeviceObject;
PDEVICE_OBJECT RawIPDeviceObject;
NDIS_HANDLE GlobalPacketPool;
NDIS_HANDLE GlobalBufferPool;
KSPIN_LOCK EntityListLock;
TDIEntityInfo *EntityList;
ULONG EntityCount;
ULONG EntityMax;
UDP_STATISTICS UDPStats;

static struct
{
    PCWSTR Name;
    PDEVICE_OBJECT *Device;
    PCWSTR Security;
} Devices[] =
{
    {DD_TCP_DEVICE_NAME, &TCPDeviceObject, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GX;;;WD)(A;;GX;;;RC)"},
    {DD_UDP_DEVICE_NAME, &UDPDeviceObject, NULL},
    {DD_RAWIP_DEVICE_NAME, &RawIPDeviceObject, NULL},
    {DD_IP_DEVICE_NAME, &IPDeviceObject, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGWGX;;;WD)(A;;GRGX;;;RC)"},
    {DD_IPV6_DEVICE_NAME, &IP6DeviceObject, NULL}
};

static const struct
{
    PCWSTR Name;
    PCWSTR Target;
} Aliases[] =
{
    {L"\\DosDevices\\Tcp", DD_TCP_DEVICE_NAME},
    {DD_TCPV6_DEVICE_NAME, DD_TCP_DEVICE_NAME},
    {DD_UDPV6_DEVICE_NAME, DD_UDP_DEVICE_NAME},
    {DD_RAWIPV6_DEVICE_NAME, DD_RAWIP_DEVICE_NAME}
};

typedef NTSTATUS (*INET_PROTOCOL_ROUTINE)(VOID);

static const struct
{
    INET_PROTOCOL_ROUTINE Start;
    INET_PROTOCOL_ROUTINE Stop;
} Transports[] =
{
    {RawIPStartup, RawIPShutdown},
    {TCPStartup, TCPShutdown},
    {UDPStartup, UDPShutdown},
    {ICMPStartup, ICMPShutdown},
    {IGMPStartup, IGMPShutdown}
};

static struct
{
    KTIMER Timer;
    KDPC Dpc;
    PKDEFERRED_ROUTINE Routine;
    LONG Interval;
} Timers[] =
{
    {.Routine = IPTimeoutDpcFn, .Interval = IP_TIMEOUT},
    {.Routine = NeighborTimeoutDpcFn, .Interval = NB_FAST_TIMEOUT}
};

static ULONG DeviceCount, AliasCount, TransportCount;
static BOOLEAN Workers, IpStarted, Local, Bound, TimersArmed;

ULONGLONG
TiPhysicalMemorySize(VOID)
{
    SYSTEM_BASIC_INFORMATION Basic;
    NTSTATUS Status;

    PAGED_CODE();
    Status = ZwQuerySystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), NULL);
    if (!NT_SUCCESS(Status))
        return 0;
    return (ULONGLONG)Basic.PageSize * Basic.NumberOfPhysicalPages;
}

static VOID NTAPI
InetUnload(PDRIVER_OBJECT Driver)
{
    UNICODE_STRING Name;
    ULONG i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    UNREFERENCED_PARAMETER(Driver);
    while (AliasCount)
    {
        AliasCount--;
        RtlInitUnicodeString(&Name, Aliases[AliasCount].Name);
        IoDeleteSymbolicLink(&Name);
    }
    if (TimersArmed)
    {
        for (i = 0; i < RTL_NUMBER_OF(Timers); i++)
            KeCancelTimer(&Timers[i].Timer);
        KeFlushQueuedDpcs();
        TimersArmed = FALSE;
    }
    if (Bound)
    {
        LANUnregisterProtocol();
        Bound = FALSE;
    }
    if (Local)
    {
        LoopUnregisterAdapter(NULL);
        Local = FALSE;
    }
    if (Workers)
    {
        ChewShutdown();
        Workers = FALSE;
    }
    while (TransportCount)
    {
        TransportCount--;
        Transports[TransportCount].Stop();
    }
    TcpipRandomShutdown();
    if (IpStarted)
    {
        IPShutdown();
        PacketDataShutdown();
        IpStarted = FALSE;
    }
    if (GlobalBufferPool)
    {
        NdisFreeBufferPool(GlobalBufferPool);
        GlobalBufferPool = NULL;
    }
    if (GlobalPacketPool)
    {
        NdisFreePacketPool(GlobalPacketPool);
        GlobalPacketPool = NULL;
    }
    if (EntityList)
    {
        ExFreePoolWithTag(EntityList, TDI_ENTITY_TAG);
        EntityList = NULL;
    }
    while (DeviceCount)
    {
        DeviceCount--;
        IoDeleteDevice(*Devices[DeviceCount].Device);
        *Devices[DeviceCount].Device = NULL;
    }
}

static NTSTATUS
CreateDevices(PDRIVER_OBJECT Driver)
{
    UNICODE_STRING Name, Security;
    NTSTATUS Status;

    for (; DeviceCount < RTL_NUMBER_OF(Devices); DeviceCount++)
    {
        PDEVICE_OBJECT *Object = Devices[DeviceCount].Device;

        RtlInitUnicodeString(&Name, Devices[DeviceCount].Name);
        if (Devices[DeviceCount].Security)
        {
            RtlInitUnicodeString(&Security, Devices[DeviceCount].Security);
            Status = IoCreateDeviceSecure(Driver, 0, &Name, FILE_DEVICE_NETWORK, FILE_DEVICE_SECURE_OPEN, FALSE, &Security, NULL, Object);
        }
        else
            Status = IoCreateDevice(Driver, 0, &Name, FILE_DEVICE_NETWORK, FILE_DEVICE_SECURE_OPEN, FALSE, Object);
        if (!NT_SUCCESS(Status))
            return Status;
        (*Object)->Flags |= DO_DIRECT_IO;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING Protocol = RTL_CONSTANT_STRING(TCPIP_PROTOCOL_NAME);
    UNICODE_STRING Name, Target;
    NDIS_STATUS PoolStatus;
    NTSTATUS Status;
    ULONG i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InetInitializeControl();
    InitializeListHead(&AddressFileListHead);
    InitializeListHead(&ConnectionEndpointListHead);
    InitializeListHead(&InterfaceListHead);
    KeInitializeSpinLock(&AddressFileListLock);
    KeInitializeSpinLock(&ConnectionEndpointListLock);
    KeInitializeSpinLock(&InterfaceListLock);
    KeInitializeSpinLock(&EntityListLock);
    Driver->MajorFunction[IRP_MJ_CREATE] = InetFile;
    Driver->MajorFunction[IRP_MJ_CLEANUP] = InetFile;
    Driver->MajorFunction[IRP_MJ_CLOSE] = InetFile;
    Driver->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = InetInternal;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = InetControl;
    Driver->DriverUnload = InetUnload;

    EntityMax = MAX_TDI_ENTITIES;
    EntityList = ExAllocatePoolZero(NonPagedPool, sizeof(*EntityList) * EntityMax, TDI_ENTITY_TAG);
    if (!EntityList)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = CreateDevices(Driver);
    if (!NT_SUCCESS(Status))
        goto Failed;
    NdisAllocatePacketPool(&PoolStatus, &GlobalPacketPool, 2000, sizeof(PACKET_CONTEXT));
    Status = (NTSTATUS)PoolStatus;
    if (!NT_SUCCESS(Status))
        goto Failed;
    NdisAllocateBufferPool(&PoolStatus, &GlobalBufferPool, 2000);
    Status = (NTSTATUS)PoolStatus;
    if (!NT_SUCCESS(Status))
        goto Failed;
    Status = ChewInit(TCPDeviceObject);
    if (!NT_SUCCESS(Status))
        goto Failed;
    Workers = TRUE;
    Status = TcpipRandomInitialize();
    if (!NT_SUCCESS(Status))
        goto Failed;
    Status = IPStartup(RegistryPath);
    if (!NT_SUCCESS(Status))
        goto Failed;
    PacketDataInitialize();
    IpStarted = TRUE;

    for (; TransportCount < RTL_NUMBER_OF(Transports); TransportCount++)
    {
        Status = Transports[TransportCount].Start();
        if (!NT_SUCCESS(Status))
            goto Failed;
    }
    Status = LoopRegisterAdapter(NULL, NULL);
    if (!NT_SUCCESS(Status))
        goto Failed;
    Local = TRUE;
    Status = LANRegisterProtocol(&Protocol);
    if (!NT_SUCCESS(Status))
        goto Failed;
    Bound = TRUE;
    for (; AliasCount < RTL_NUMBER_OF(Aliases); AliasCount++)
    {
        RtlInitUnicodeString(&Name, Aliases[AliasCount].Name);
        RtlInitUnicodeString(&Target, Aliases[AliasCount].Target);
        Status = IoCreateSymbolicLink(&Name, &Target);
        if (!NT_SUCCESS(Status))
            goto Failed;
    }
    for (i = 0; i < RTL_NUMBER_OF(Timers); i++)
    {
        LARGE_INTEGER Due;

        Due.QuadPart = -(LONGLONG)Timers[i].Interval * 10000;
        KeInitializeTimer(&Timers[i].Timer);
        KeInitializeDpc(&Timers[i].Dpc, Timers[i].Routine, NULL);
        KeSetTimerEx(&Timers[i].Timer, Due, Timers[i].Interval, &Timers[i].Dpc);
    }
    TimersArmed = TRUE;
    for (i = 0; i < DeviceCount; i++)
        (*Devices[i].Device)->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;

Failed:
    InetUnload(Driver);
    return Status;
}
