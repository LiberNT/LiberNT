/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check address object options and IPv4 interface query sizes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "precomp.h"
#include "../../../../drivers/network/inet/ethernet.h"
#include <tcpip_undoc.h>
#include <libernt/drivers/qosmark.h>
#include <libernt/drivers/udprecv.h>

NTSTATUS
LibIP6ChangeMembership(PVOID Owner, ULONG Index, const UCHAR *Group, BOOLEAN Join)
{
    return STATUS_NOT_SUPPORTED;
}

TDI_STATUS
InfoCopyOut(PCHAR Data, UINT Length, PNDIS_BUFFER Output, PUINT Available)
{
    UINT Size = *Available;

    *Available = Length;
    if (Size < Length)
        return STATUS_BUFFER_TOO_SMALL;
    if (Length)
        RtlCopyMemory(MmGetMdlVirtualAddress(Output), Data, Length);
    return STATUS_SUCCESS;
}

static NTSTATUS
Set(PADDRESS_FILE File, ULONG Option, ULONG Value)
{
    TDIObjectID Id = {0};

    Id.toi_id = Option;
    Id.toi_type = INFO_TYPE_ADDRESS_OBJECT;
    Id.toi_class = INFO_CLASS_PROTOCOL;
    return SetAddressFileInfo(&Id, File, &Value, sizeof(Value));
}

static VOID
CheckAddressOptions(PADDRESS_FILE File)
{
    static const struct
    {
        ULONG Option;
        ULONG Offset;
    } Toggles[] =
    {
        {AO_OPTION_IP_PKTINFO, FIELD_OFFSET(ADDRESS_FILE, RecvPktInfo)},
        {AO_OPTION_IP_RECVTTL, FIELD_OFFSET(ADDRESS_FILE, RecvTtl)},
        {AO_OPTION_IP_RECVTOS, FIELD_OFFSET(ADDRESS_FILE, RecvTos)},
        {AO_OPTION_IP_RECVECN, FIELD_OFFSET(ADDRESS_FILE, RecvEcn)},
        {AO_OPTION_IP_RECVDSTADDR, FIELD_OFFSET(ADDRESS_FILE, RecvDstAddr)},
        {AO_OPTION_IPV6_PKTINFO, FIELD_OFFSET(ADDRESS_FILE, RecvPktInfo6)},
        {AO_OPTION_IPV6_RECVHOPLIMIT, FIELD_OFFSET(ADDRESS_FILE, RecvHopLimit6)},
        {AO_OPTION_IPV6_RECVTCLASS, FIELD_OFFSET(ADDRESS_FILE, RecvTclass6)},
        {AO_OPTION_IPV6_RECVECN, FIELD_OFFSET(ADDRESS_FILE, RecvEcn6)}
    };
    NTSTATUS Status;
    TDIObjectID Id = {0};
    ULONG Value = 32;

    File->Protocol = IPPROTO_UDP;
    File->Family = TDI_ADDRESS_TYPE_IP;
    AddrInitIPv4(&File->Address, 0);
    Status = Set(File, AO_OPTION_TTL, 32);
    ok(NT_SUCCESS(Status) && File->TTL == 32, "TTL status %08lx, value %u\n", Status, File->TTL);
    Status = Set(File, AO_OPTION_TTL, 256);
    ok(!NT_SUCCESS(Status) && File->TTL == 32, "Oversized TTL status %08lx, value %u\n", Status, File->TTL);
    Status = Set(File, AO_OPTION_MCASTTTL, 0);
    ok(NT_SUCCESS(Status) && !File->MulticastTTL && File->TTL == 32, "Local multicast TTL status %08lx\n", Status);
    Status = Set(File, AO_OPTION_MCASTTTL, 255);
    ok(NT_SUCCESS(Status) && File->MulticastTTL == 255, "Max multicast TTL status %08lx\n", Status);
    Status = Set(File, AO_OPTION_MCASTTTL, 256);
    ok(!NT_SUCCESS(Status) && File->MulticastTTL == 255, "Oversized multicast TTL status %08lx\n", Status);
    Status = Set(File, AO_OPTION_MCASTLOOP, 1);
    ok(NT_SUCCESS(Status) && File->MulticastLoop, "Multicast loop status %08lx\n", Status);
    Status = Set(File, AO_OPTION_IP_DONTFRAGMENT, 1);
    ok(NT_SUCCESS(Status) && File->DF == 1, "DF status %08lx\n", Status);
    Status = Set(File, AO_OPTION_BROADCAST, 1);
    ok(NT_SUCCESS(Status) && File->BCast == 1, "Broadcast status %08lx\n", Status);
    Status = Set(File, AO_OPTION_XSUM, 0);
    ok(NT_SUCCESS(Status) && File->NoChecksum, "Omit checksum status %08lx\n", Status);
    Status = Set(File, AO_OPTION_XSUM, 1);
    ok(NT_SUCCESS(Status) && !File->NoChecksum, "Enable checksum status %08lx\n", Status);
    Status = Set(File, AO_OPTION_UDP_CONNRESET, 0);
    ok(NT_SUCCESS(Status) && File->NoPortUnreachable, "Disable UDP reset status %08lx\n", Status);
    Status = Set(File, AO_OPTION_UDP_SEND_MSG_SIZE, 65507);
    ok(NT_SUCCESS(Status) && File->SendMsgSize == 65507, "Max segment status %08lx\n", Status);
    Status = Set(File, AO_OPTION_UDP_SEND_MSG_SIZE, 65508);
    ok(!NT_SUCCESS(Status) && File->SendMsgSize == 65507, "Oversized segment status %08lx\n", Status);
    Status = Set(File, AO_OPTION_UDP_RECEIVE_WINDOW, 8192);
    ok(NT_SUCCESS(Status) && File->ReceiveWindow == 8192, "Window status %08lx\n", Status);
    Id.toi_id = AO_OPTION_UDP_RECEIVE_WINDOW;
    Status = SetAddressFileInfo(&Id, File, &Value, sizeof(Value) - 1);
    ok(!NT_SUCCESS(Status) && File->ReceiveWindow == 8192, "Partial window status %08lx\n", Status);
    Status = Set(File, AO_OPTION_QOS_DSCP, 63);
    ok(NT_SUCCESS(Status) && File->QosTos == 252, "DSCP status %08lx\n", Status);
    Status = Set(File, AO_OPTION_QOS_DSCP, 64);
    ok(!NT_SUCCESS(Status) && File->QosTos == 252, "Invalid DSCP status %08lx\n", Status);
    Status = Set(File, AO_OPTION_QOS_DSCP, QOS_MARK_UNMARKED);
    ok(NT_SUCCESS(Status) && !File->QosTos, "Clear DSCP status %08lx\n", Status);
    for (UINT i = 0; i < RTL_NUMBER_OF(Toggles); ++i)
    {
        PBOOLEAN Field = (PBOOLEAN)((PUCHAR)File + Toggles[i].Offset);

        if (Toggles[i].Option == AO_OPTION_IPV6_PKTINFO)
            File->Family = TDI_ADDRESS_TYPE_IP6;
        Status = Set(File, Toggles[i].Option, 1);
        ok(NT_SUCCESS(Status) && *Field, "Enable %lu returned %08lx\n", Toggles[i].Option, Status);
        Status = Set(File, Toggles[i].Option, 0);
        ok(NT_SUCCESS(Status) && !*Field, "Disable %lu returned %08lx\n", Toggles[i].Option, Status);
    }
    Status = Set(File, AO_OPTION_UDP_SEND_MSG_SIZE, 65527);
    ok(NT_SUCCESS(Status) && File->SendMsgSize == 65527, "IPv6 segment status %08lx\n", Status);
    Status = Set(File, AO_OPTION_UDP_SEND_MSG_SIZE, 65528);
    ok(!NT_SUCCESS(Status) && File->SendMsgSize == 65527, "Oversized IPv6 segment status %08lx\n", Status);
    ok(File->RefCount == 1 && !ExIsResourceAcquiredExclusiveLite(&File->Resource), "Unbalanced option access\n");
}

static VOID
CheckQueries(PADDRESS_FILE File)
{
    TDIObjectID Id = {0};
    UCHAR Ttl = 127;
    ULONG Value = MAXULONG;
    UCHAR Options[] = {1, 1, 0, 0};
    NTSTATUS Status;
    PMDL Output;
    UINT Length;

    File->Family = TDI_ADDRESS_TYPE_IP;
    Output = IoAllocateMdl(&Value, sizeof(Value), FALSE, FALSE, NULL);
    ok(Output != NULL, "Unable to allocate query MDL\n");
    if (!Output)
        return;

    Id.toi_id = AO_OPTION_TTL;
    Status = SetAddressFileInfo(&Id, File, &Ttl, sizeof(Ttl));
    ok(NT_SUCCESS(Status) && File->TTL == Ttl, "Byte TTL status %08lx\n", Status);
    Length = sizeof(Value) - 1;
    Status = GetAddressFileInfo(&Id, File, Output, &Length);
    ok(Status == STATUS_BUFFER_TOO_SMALL && Length == sizeof(Value) && Value == MAXULONG,
       "Short TTL query %08lx, length %u, value %lu\n", Status, Length, Value);
    Length = sizeof(Value);
    Status = GetAddressFileInfo(&Id, File, Output, &Length);
    ok(NT_SUCCESS(Status) && Length == sizeof(Value) && Value == Ttl, "TTL query %08lx, value %lu\n", Status, Value);

    Id.toi_id = AO_OPTION_XSUM;
    Status = GetAddressFileInfo(&Id, File, Output, &Length);
    ok(NT_SUCCESS(Status) && Value == 1, "Checksum query %08lx, value %lu\n", Status, Value);
    Id.toi_id = AO_OPTION_IPOPTIONS;
    Status = SetAddressFileInfo(&Id, File, Options, sizeof(Options));
    ok(!NT_SUCCESS(Status) && !File->IpOptionsSize, "UDP option status %08lx\n", Status);
    File->Raw = TRUE;
    File->Protocol = IPPROTO_RAW;
    Status = SetAddressFileInfo(&Id, File, Options, sizeof(Options));
    ok(NT_SUCCESS(Status) && File->IpOptionsSize == sizeof(Options), "Raw option status %08lx\n", Status);
    Status = SetAddressFileInfo(&Id, File, Options, sizeof(Options) - 1);
    ok(!NT_SUCCESS(Status) && File->IpOptionsSize == sizeof(Options), "Unaligned option status %08lx\n", Status);
    Length = sizeof(Value);
    Status = GetAddressFileInfo(&Id, File, Output, &Length);
    ok(NT_SUCCESS(Status) && Length == sizeof(Options) && RtlEqualMemory(&Value, Options, Length),
       "Raw option query %08lx, length %u, value %lu\n", Status, Length, Value);
    Status = SetAddressFileInfo(&Id, File, NULL, 0);
    ok(NT_SUCCESS(Status) && !File->IpOptionsSize, "Clear options status %08lx\n", Status);
    Value = MAXULONG;
    Status = GetAddressFileInfo(&Id, File, Output, &Length);
    ok(NT_SUCCESS(Status) && !Length && Value == MAXULONG, "Empty query %08lx, length %u\n", Status, Length);
    ok(File->RefCount == 1 && !ExIsResourceAcquiredExclusiveLite(&File->Resource), "Unbalanced option query\n");
    IoFreeMdl(Output);
}

static VOID
CheckInterfaceQuery(VOID)
{
    static const struct
    {
        ULONG Input;
        ULONG Output;
        ULONG Returned;
    } Cases[] =
    {
        {sizeof(IP4_INTERFACE_INFO) - 1, sizeof(IP4_INTERFACE_INFO_EX), 0},
        {sizeof(IP4_INTERFACE_INFO), sizeof(IP4_INTERFACE_INFO) - 1, 0},
        {sizeof(IP4_INTERFACE_INFO), sizeof(IP4_INTERFACE_INFO), sizeof(IP4_INTERFACE_INFO)},
        {sizeof(IP4_INTERFACE_INFO), sizeof(IP4_INTERFACE_INFO_EX) - 1, sizeof(IP4_INTERFACE_INFO)},
        {sizeof(IP4_INTERFACE_INFO), sizeof(IP4_INTERFACE_INFO_EX), sizeof(IP4_INTERFACE_INFO_EX)}
    };
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Ip");
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    IP4_INTERFACE_INFO Input = {0};
    IP4_INTERFACE_INFO_EX Output;
    NTSTATUS Status;
    HANDLE Handle;
    ULONG i;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Handle, SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok(Status == STATUS_SUCCESS, "Open IP control channel returned %08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;

    Input.Index = 1;
    for (i = 0; i < RTL_NUMBER_OF(Cases); ++i)
    {
        RtlFillMemory(&Output, sizeof(Output), 0xff);
        Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatus, IOCTL_IP_QUERY_INTERFACE, &Input, Cases[i].Input, &Output, Cases[i].Output);
        if (!Cases[i].Returned)
        {
            ok(Status == STATUS_INVALID_PARAMETER, "Short query %lu returned %08lx\n", i, Status);
            ok(Output.Base.Index == MAXULONG, "Short query %lu changed output\n", i);
            continue;
        }
        ok(Status == STATUS_SUCCESS, "Query %lu returned %08lx\n", i, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok(IoStatus.Information == Cases[i].Returned, "Query %lu returned %Iu bytes, expected %lu\n", i, IoStatus.Information, Cases[i].Returned);
        ok(Output.Base.Index == Input.Index && Output.Base.Mtu != 0, "Query %lu returned invalid interface data\n", i);
        if (Cases[i].Returned == sizeof(Output))
            ok(Output.InOctets != MAXULONGLONG && Output.OutOctets != MAXULONGLONG, "Missing extended byte counters\n");
        else
            ok(Output.InOctets == MAXULONGLONG && Output.OutOctets == MAXULONGLONG, "Query %lu changed the optional tail\n", i);
    }
    ZwClose(Handle);
}

static NTSTATUS
QueryEntity(HANDLE Handle, TDIEntityID Entity, ULONG Class, ULONG Selector, PVOID Output, ULONG Size, PULONG Returned)
{
    TCP_REQUEST_QUERY_INFORMATION_EX Request = {0};
    IO_STATUS_BLOCK IoStatus = {0};
    NTSTATUS Status;

    Request.ID.toi_entity = Entity;
    Request.ID.toi_class = Class;
    Request.ID.toi_type = INFO_TYPE_PROVIDER;
    Request.ID.toi_id = Selector;
    Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatus, IOCTL_TCP_QUERY_INFORMATION_EX, &Request, sizeof(Request), Output, Size);
    *Returned = (ULONG)IoStatus.Information;
    return Status;
}

static VOID
CheckEntities(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(DD_TCP_DEVICE_NAME);
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    TDIEntityID Root = {GENERIC_ENTITY, 0}, *List;
    NTSTATUS Status;
    HANDLE Handle;
    ULONG Length, Size, i, Links = 0, Networks = 0, Type;
    union
    {
        IFEntry Link;
        IPSNMPInfo Network;
        UCHAR Bytes[sizeof(IFEntry) + MAX_IFDESCR_LEN];
    } Data;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenFile(&Handle, SYNCHRONIZE, &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_NONALERT);
    ok(NT_SUCCESS(Status), "open TCP returned %08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Size = sizeof(*List) * MAX_TDI_ENTITIES;
    List = ExAllocatePoolWithTag(NonPagedPool, Size, 'eTKM');
    if (!List)
    {
        ok(FALSE, "entity allocation failed\n");
        ZwClose(Handle);
        return;
    }
    Status = QueryEntity(Handle, Root, INFO_CLASS_GENERIC, ENTITY_LIST_ID, List, Size, &Length);
    ok(NT_SUCCESS(Status) && Length <= Size && !(Length % sizeof(*List)), "entity list %08lx, %lu bytes\n", Status, Length);
    for (i = 0; NT_SUCCESS(Status) && Length <= Size && i < Length / sizeof(*List); ++i)
    {
        TDIEntityID Entity = List[i];
        ULONG Used = 0;

        if (Entity.tei_entity != IF_ENTITY && Entity.tei_entity != CL_NL_ENTITY)
            continue;
        Type = 0;
        Status = QueryEntity(Handle, Entity, INFO_CLASS_GENERIC, ENTITY_TYPE_ID, &Type, sizeof(Type), &Used);
        ok(NT_SUCCESS(Status) && Used == sizeof(Type), "type status %08lx, %lu bytes\n", Status, Used);
        if (!NT_SUCCESS(Status))
            break;
        RtlFillMemory(&Data, sizeof(Data), 0xaa);
        if (Entity.tei_entity == IF_ENTITY)
        {
            ++Links;
            ok(Type == IF_MIB, "link type %lx\n", Type);
            Status = QueryEntity(Handle, Entity, INFO_CLASS_PROTOCOL, IF_MIB_STATS_ID, &Data, sizeof(Data), &Used);
            ok(NT_SUCCESS(Status) && Used >= FIELD_OFFSET(IFEntry, if_descr) && Used <= sizeof(Data), "link status %08lx size %lu\n", Status, Used);
            if (!NT_SUCCESS(Status))
                break;
            ok(Data.Link.if_index && Data.Link.if_mtu && Data.Link.if_physaddrlen <= MAX_PHYSADDR_SIZE, "invalid interface %lu\n", Data.Link.if_index);
            ok(Data.Link.if_descrlen <= MAX_IFDESCR_LEN && FIELD_OFFSET(IFEntry, if_descr) + Data.Link.if_descrlen <= Used, "invalid description %lu\n", Data.Link.if_descrlen);
        }
        else
        {
            ++Networks;
            ok(Type == CL_NL_IP, "network type %lx\n", Type);
            Status = QueryEntity(Handle, Entity, INFO_CLASS_PROTOCOL, IP_MIB_STATS_ID, &Data, sizeof(Data), &Used);
            ok(NT_SUCCESS(Status) && Used == sizeof(IPSNMPInfo), "network status %08lx size %lu\n", Status, Used);
            ok(Data.Network.ipsi_numif != 0, "missing interface count\n");
            ok(Data.Network.ipsi_numaddr != 0, "missing address slot on entity %lu\n", Entity.tei_instance);
            {
                IPAddrEntry Addresses[16] = {0};
                NTSTATUS Query = QueryEntity(Handle, Entity, INFO_CLASS_PROTOCOL, IP_MIB_ADDRTABLE_ENTRY_ID, Addresses, sizeof(Addresses), &Used);

                ok(Query == STATUS_BUFFER_OVERFLOW || (NT_SUCCESS(Query) && Used >= sizeof(Addresses[0]) &&
                   Used <= sizeof(Addresses) && !(Used % sizeof(Addresses[0])) && Addresses[0].iae_index != 0),
                   "address table for %lu returned %08lx, %lu bytes, index %lu\n", Entity.tei_instance, Query, Used, Addresses[0].iae_index);
            }
        }
    }
    ok(Links && Networks, "interfaces %lu network entities %lu\n", Links, Networks);
    ExFreePoolWithTag(List, 'eTKM');
    ZwClose(Handle);
}

static NTSTATUS NTAPI
SendComplete(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static VOID
CheckDatagramCompletion(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(DD_UDP_DEVICE_NAME);
    UCHAR Storage[FIELD_OFFSET(FILE_FULL_EA_INFORMATION, EaName[TDI_TRANSPORT_ADDRESS_LENGTH + 1]) + sizeof(TA_IP_ADDRESS)] = {0};
    PFILE_FULL_EA_INFORMATION Ea = (PVOID)Storage;
    TA_IP_ADDRESS Local = {0}, Remote;
    TDI_CONNECTION_INFORMATION Info = {0};
    PFILE_OBJECT File = NULL;
    PDEVICE_OBJECT Device;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE Handle;
    PIRP Irp;
    KEVENT Event;

    Ea->EaNameLength = TDI_TRANSPORT_ADDRESS_LENGTH;
    Ea->EaValueLength = sizeof(Local);
    RtlCopyMemory(Ea->EaName, TdiTransportAddress, TDI_TRANSPORT_ADDRESS_LENGTH);
    Local.TAAddressCount = 1;
    Local.Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Local.Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    Local.Address[0].Address[0].in_addr = LOOPBACK_ADDRESS_IPv4;
    RtlCopyMemory(Ea->EaName + TDI_TRANSPORT_ADDRESS_LENGTH + 1, &Local, sizeof(Local));
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle, GENERIC_READ | GENERIC_WRITE, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN_IF, 0, Ea, sizeof(Storage));
    ok(NT_SUCCESS(Status), "UDP bind %08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObReferenceObjectByHandle(Handle, GENERIC_WRITE, *IoFileObjectType, KernelMode, (PVOID *)&File, NULL);
    ok(NT_SUCCESS(Status), "UDP reference %08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        Device = IoGetRelatedDeviceObject(File);
        Irp = IoAllocateIrp(Device->StackSize, FALSE);
        ok(Irp != NULL, "allocate send IRP\n");
        if (Irp)
        {
            Remote = Local;
            Remote.Address[0].Address[0].sin_port = WH2N(9);
            Info.RemoteAddress = &Remote;
            Info.RemoteAddressLength = sizeof(Remote);
            KeInitializeEvent(&Event, NotificationEvent, FALSE);
            TdiBuildSendDatagram(Irp, Device, File, NULL, NULL, NULL, 0, &Info);
            IoSetCompletionRoutine(Irp, SendComplete, &Event, TRUE, TRUE, TRUE);
            Status = IoCallDriver(Device, Irp);
            if (Status == STATUS_PENDING)
                KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            ok(Status == STATUS_PENDING && Irp->PendingReturned, "UDP send returned %08lx pending %u\n", Status, Irp->PendingReturned);
            ok(KeReadStateEvent(&Event) && NT_SUCCESS(Irp->IoStatus.Status) && !Irp->IoStatus.Information,
               "send completed %08lx %Iu\n", Irp->IoStatus.Status, Irp->IoStatus.Information);
            IoFreeIrp(Irp);
        }
        ObDereferenceObject(File);
    }
    ZwClose(Handle);
}

static VOID
CheckEthernet(VOID)
{
    static const UCHAR Types[][2] = {{0x08, 0x00}, {0x08, 0x06}, {0x86, 0xdd}};
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Test");
    INET_OPEN Open;
    LAN_ADAPTER Adapter = {0};
    BOOLEAN States[12];
    KIRQL Irql;
    UINT Index;

    LANPrepareOpen(&Open, &Name);
    ok(Open.Parameters.AdapterName == &Name && Open.Parameters.MediumArraySize == 1 &&
       Open.Parameters.MediumArray[0] == NdisMedium802_3, "Unexpected Ethernet binding\n");
    ok_eq_uint(Open.Parameters.FrameTypeArraySize, RTL_NUMBER_OF(Types));
    for (Index = 0; Index < min(RTL_NUMBER_OF(Types), Open.Parameters.FrameTypeArraySize); ++Index)
        ok(RtlEqualMemory(&Open.Parameters.FrameTypeArray[Index], Types[Index], sizeof(Types[0])),
           "EtherType %u does not match the wire header\n", Index);

    KeInitializeSpinLock(&Adapter.Lock);
    KeAcquireSpinLock(&Adapter.Lock, &Irql);
    Adapter.Paused = TRUE;
    States[0] = LANMediaState(&Adapter, NDIS_STATUS_MEDIA_CONNECT);
    Adapter.Paused = FALSE;
    States[1] = LANMediaState(&Adapter, NDIS_STATUS_SUCCESS);
    States[2] = LANMediaState(&Adapter, NDIS_STATUS_MEDIA_DISCONNECT);
    States[3] = LANMediaState(&Adapter, NDIS_STATUS_RESET_START);
    States[4] = LANMediaState(&Adapter, NDIS_STATUS_RESET_END);
    States[5] = LANMediaState(&Adapter, NDIS_STATUS_MEDIA_CONNECT);
    States[6] = LANMediaState(&Adapter, NDIS_STATUS_RESET_START);
    States[7] = LANMediaState(&Adapter, NDIS_STATUS_MEDIA_CONNECT);
    States[8] = LANMediaState(&Adapter, NDIS_STATUS_RESET_END);
    States[9] = LANMediaState(&Adapter, NDIS_STATUS_RESET_START);
    States[10] = LANMediaState(&Adapter, NDIS_STATUS_MEDIA_DISCONNECT);
    States[11] = LANMediaState(&Adapter, NDIS_STATUS_RESET_END);
    KeReleaseSpinLock(&Adapter.Lock, Irql);
    ok(!States[0] && States[1], "Lost connect before restart\n");
    ok(!States[2] && !States[3] && !States[4], "Reset raised a disconnected link\n");
    ok(States[5] && !States[6] && !States[7] && States[8], "Incorrect carrier during reset\n");
    ok(!States[9] && !States[10] && !States[11], "Lost disconnect during reset\n");
}

VOID CheckEchoCompletion(PDEVICE_OBJECT Device);

KMT_MESSAGE_HANDLER TestSocketOptions;

NTSTATUS
TestSocketOptions(PDEVICE_OBJECT DeviceObject, ULONG Code, PVOID Buffer, SIZE_T InLength, PSIZE_T OutLength)
{
    ADDRESS_FILE File = {0};
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    File.RefCount = 1;
    Status = ExInitializeResourceLite(&File.Resource);
    if (!NT_SUCCESS(Status))
        return Status;
    CheckEthernet();
    CheckAddressOptions(&File);
    CheckQueries(&File);
    CheckInterfaceQuery();
    CheckEntities();
    CheckDatagramCompletion();
    CheckEchoCompletion(DeviceObject);
    ExDeleteResourceLite(&File.Resource);
    return STATUS_SUCCESS;
}
