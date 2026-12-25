/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check address object options and IPv4 interface query sizes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include "precomp.h"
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
    CheckAddressOptions(&File);
    CheckQueries(&File);
    CheckInterfaceQuery();
    ExDeleteResourceLite(&File.Resource);
    return STATUS_SUCCESS;
}
