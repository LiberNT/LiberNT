/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Register transport providers and dispatch typed information queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "entities.h"

static PADDRESS_FILE
ReferenceTransport(TDIEntityID Id)
{
    TDIEntityInfo *Item;
    PADDRESS_FILE File = NULL;
    KIRQL Irql;

    if (!InetTransportKind(Id.tei_entity))
        return NULL;
    KeAcquireSpinLock(&EntityListLock, &Irql);
    Item = InetFindEntityLocked(Id);
    if (Item && InetTryReferenceFile(Item->context))
        File = Item->context;
    KeReleaseSpinLock(&EntityListLock, Irql);
    return File;
}

TDI_STATUS
InfoCopyOut(PCHAR Data, UINT Size, PNDIS_BUFFER Output, PUINT Length)
{
    UINT Available;

    if (!Length || (Size && !Data))
        return STATUS_INVALID_PARAMETER;
    Available = *Length;
    *Length = Size;
    if (!Available || !Size)
        return STATUS_SUCCESS;
    if (Available < Size)
        return STATUS_BUFFER_TOO_SMALL;
    if (!Output || CopyBufferToBufferChain(Output, 0, Data, Size) != Size)
        return STATUS_INVALID_USER_BUFFER;
    return STATUS_SUCCESS;
}

static NTSTATUS
ListEntities(PNDIS_BUFFER Output, PUINT Length)
{
    TDIEntityID *Ids = NULL;
    KIRQL Irql;
    UINT Count, i, Capacity = min(MAX_TDI_ENTITIES, *Length / sizeof(*Ids));
    NTSTATUS Status;

    if (Output && Capacity)
    {
        Ids = ExAllocatePoolWithTag(NonPagedPool, Capacity * sizeof(*Ids), TDI_ENTITY_TAG);
        if (!Ids)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeAcquireSpinLock(&EntityListLock, &Irql);
    Count = 0;
    ASSERT(EntityCount <= EntityMax);
    for (i = 0; i < EntityCount; ++i)
    {
        TDIEntityInfo *Item = EntityList + i;

        if (InetLinkKind(Item->tei_entity) && !ReadBooleanAcquire(&((PIP_INTERFACE)Item->context)->Registered))
            continue;
        if (Ids && Count < Capacity)
        {
            Ids[Count].tei_entity = Item->tei_entity;
            Ids[Count].tei_instance = Item->tei_instance;
        }
        ++Count;
    }
    KeReleaseSpinLock(&EntityListLock, Irql);
    if (!Ids || Count > Capacity)
    {
        Status = *Length && Count ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS;
        *Length = Count * sizeof(*Ids);
    }
    else
        Status = InfoCopyOut((PCHAR)Ids, Count * sizeof(*Ids), Output, Length);
    if (Ids)
        ExFreePoolWithTag(Ids, TDI_ENTITY_TAG);
    return Status;
}

static NTSTATUS
QueryLink(TDIObjectID *Id, PNDIS_BUFFER Output, PUINT Length, PVOID Context)
{
    TDIEntityID Entity = Id->toi_entity;
    PIP_INTERFACE Interface;
    ULONG Selector = Id->toi_id;
    NTSTATUS Status = TDI_INVALID_QUERY;

    if (Entity.tei_entity == CL_NL_ENTITY && Selector == IP_MIB_ADDRTABLE_ENTRY_ID)
        return InfoTdiQueryGetAddrTable(Entity, Output, Length);
    if (Entity.tei_entity == CL_NL_ENTITY && Selector == IP_INTFC_INFO_ID)
        return InfoTdiQueryGetIFInfo(Context, Output, Length);
    Interface = InetReferenceLink(Entity);
    if (!Interface)
        return TDI_INVALID_PARAMETER;
    switch (Entity.tei_entity)
    {
        case IF_ENTITY:
            if (Selector == IF_MIB_STATS_ID)
                Status = InfoTdiQueryGetInterfaceMIB(Entity, Interface, Output, Length);
            break;
        case CL_NL_ENTITY:
            if (Selector == IP_MIB_STATS_ID)
                Status = InfoTdiQueryGetIPSnmpInfo(Entity, Interface, Output, Length);
            else if (Selector == IP_MIB_ARPTABLE_ENTRY_ID)
                Status = InfoTdiQueryGetRouteTable(Interface, Output, Length);
            else if (Selector == ICMP_MIB_STATS_ID)
                Status = InfoTdiQueryGetIcmpStats(Output, Length);
            break;
        case AT_ENTITY:
            if (Selector == IP_MIB_ARPTABLE_ENTRY_ID)
                Status = InfoTdiQueryGetArptableMIB(Entity, Interface, Output, Length);
            else if (Selector == IP_MIB_STATS_ID)
            {
                ULONG Data[] = {NBCopyNeighbors(Interface, NULL, 0), Interface->Index};
                Status = InfoCopyOut((PCHAR)Data, sizeof(Data), Output, Length);
            }
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    IPDereferenceInterface(Interface);
    return Status;
}

static NTSTATUS
QueryTransport(TDIObjectID *Id, PNDIS_BUFFER Output, PUINT Length)
{
    BOOLEAN Tcp = Id->toi_entity.tei_entity == CO_TL_ENTITY;
    PADDRESS_FILE File;
    TDI_TCPUDP_CLASS_INFO Class;
    NTSTATUS Status;

    switch (Id->toi_id)
    {
        case TCP_MIB_STAT_ID:
            return Tcp ? InfoTdiQueryGetTcpStatistics(Output, Length) : InfoTdiQueryGetUdpStatistics(Output, Length);
        case TCP_MIB_TABLE_ID:
            Class = TcpUdpClassBasic;
            break;
        case IP_MIB_ADDRTABLE_ENTRY_ID:
            Class = TcpUdpClassOwnerPid;
            break;
        case IP_SPECIFIC_MODULE_ENTRY_ID:
            Class = TcpUdpClassOwner;
            break;
        default:
            return TDI_INVALID_QUERY;
    }
    File = ReferenceTransport(Id->toi_entity);
    if (!File)
        return TDI_INVALID_PARAMETER;
    Status = Tcp ? InfoTdiQueryGetConnectionTcpTable(File, Output, Length, Class) :
                   InfoTdiQueryGetConnectionUdpTable(File, Output, Length, Class);
    DereferenceObject(File);
    return Status;
}

TDI_STATUS
InfoTdiQueryInformationEx(PTDI_REQUEST Request, TDIObjectID *Id, PNDIS_BUFFER Output, PUINT Length, PVOID Context)
{
    ULONG Kind;
    KIRQL Irql;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Id || !Length || (!Output && *Length))
        return STATUS_INVALID_PARAMETER;
    Kind = Id->toi_entity.tei_entity;
    if (Id->toi_class == INFO_CLASS_GENERIC && Id->toi_type == INFO_TYPE_PROVIDER)
    {
        TDIEntityInfo *Item;
        ULONG Type = 0;

        if (Kind == GENERIC_ENTITY && Id->toi_id == ENTITY_LIST_ID)
            return ListEntities(Output, Length);
        if (Id->toi_id != ENTITY_TYPE_ID)
            return TDI_INVALID_QUERY;
        KeAcquireSpinLock(&EntityListLock, &Irql);
        Item = InetFindEntityLocked(Id->toi_entity);
        if (Item)
            Type = Item->flags;
        KeReleaseSpinLock(&EntityListLock, Irql);
        if (!Type)
            return TDI_INVALID_PARAMETER;
        return InfoCopyOut((PCHAR)&Type, sizeof(Type), Output, Length);
    }
    if (Id->toi_class != INFO_CLASS_PROTOCOL)
        return TDI_INVALID_QUERY;
    if (Id->toi_type == INFO_TYPE_ADDRESS_OBJECT && Request && Request->Handle.AddressHandle)
        return GetAddressFileInfo(Id, Request->Handle.AddressHandle, Output, Length);
    if (Id->toi_type != INFO_TYPE_PROVIDER)
        return TDI_INVALID_QUERY;
    if (InetLinkKind(Kind))
        return QueryLink(Id, Output, Length, Context);
    if (InetTransportKind(Kind))
        return QueryTransport(Id, Output, Length);
    return TDI_INVALID_QUERY;
}

TDI_STATUS
InfoTdiSetInformationEx(PTDI_REQUEST Request, TDIObjectID *Id, PVOID Input, UINT Size)
{
    TDIEntityID Entity;
    NTSTATUS Status = TDI_INVALID_REQUEST;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Id || (!Input && Size) || Id->toi_class != INFO_CLASS_PROTOCOL)
        return STATUS_INVALID_PARAMETER;
    Entity = Id->toi_entity;
    if (Id->toi_type == INFO_TYPE_ADDRESS_OBJECT && Request && Request->Handle.AddressHandle)
        return SetAddressFileInfo(Id, Request->Handle.AddressHandle, Input, Size);
    if (Id->toi_type == INFO_TYPE_CONNECTION && Request && Request->Handle.AddressHandle)
        return SetConnectionInfo(Id, Request->Handle.AddressHandle, Input, Size);
    if (Id->toi_type != INFO_TYPE_PROVIDER || Id->toi_id != IP_MIB_ARPTABLE_ENTRY_ID)
        return TDI_INVALID_REQUEST;
    if (Entity.tei_entity == CO_TL_ENTITY)
    {
        PADDRESS_FILE File = ReferenceTransport(Entity);

        if (!File)
            return TDI_INVALID_PARAMETER;
        Status = InfoTdiSetConnectionTcp(File, Input, Size);
        DereferenceObject(File);
    }
    else if (Entity.tei_entity == AT_ENTITY || Entity.tei_entity == CL_NL_ENTITY)
    {
        PIP_INTERFACE Interface = InetReferenceLink(Entity);

        if (!Interface)
            return TDI_INVALID_PARAMETER;
        if (Entity.tei_entity == AT_ENTITY)
            Status = InfoTdiSetArptableMIB(Interface, Input, Size);
        else
            Status = InfoTdiSetRoute(Interface, Input, Size);
        IPDereferenceInterface(Interface);
    }
    return Status;
}
