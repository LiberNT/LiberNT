/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Transport provider registration and reference acquisition
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "entities.h"

BOOLEAN
InetLinkKind(ULONG Kind)
{
    return Kind == IF_ENTITY || Kind == AT_ENTITY || Kind == CL_NL_ENTITY;
}

BOOLEAN
InetTransportKind(ULONG Kind)
{
    return Kind == CO_TL_ENTITY || Kind == CL_TL_ENTITY;
}

TDIEntityInfo *
InetFindEntityLocked(TDIEntityID Id)
{
    ULONG i;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(EntityCount <= EntityMax);
    for (i = 0; i < EntityCount; ++i)
    {
        TDIEntityInfo *Item = EntityList + i;

        if (Item->tei_entity == Id.tei_entity && Item->tei_instance == Id.tei_instance)
            return Item;
    }
    return NULL;
}

VOID
AddEntity(ULONG Kind, PVOID Context, ULONG Flags)
{
    KIRQL Irql;
    ULONG i, Instance = 0;
    TDIEntityInfo *Item;
    ULONG Used[(MAX_TDI_ENTITIES + 31) / 32] = {0};

    ASSERT(Context != NULL);
    KeAcquireSpinLock(&EntityListLock, &Irql);
    ASSERT(EntityMax <= MAX_TDI_ENTITIES);
    if (EntityCount < EntityMax)
    {
        for (i = 0; i < EntityCount; ++i)
        {
            Item = EntityList + i;
            if (Item->tei_entity != Kind)
                continue;
            ASSERT(Item->tei_instance < EntityMax);
            Used[Item->tei_instance / 32] |= 1UL << (Item->tei_instance % 32);
        }
        while (Used[Instance / 32] & (1UL << (Instance % 32)))
            ++Instance;
        ASSERT(Instance < EntityMax);
        Item = &EntityList[EntityCount++];
        Item->tei_entity = Kind;
        Item->tei_instance = Instance;
        Item->context = Context;
        Item->flags = Flags;
    }
    KeReleaseSpinLock(&EntityListLock, Irql);
}

VOID
RemoveEntityByContext(PVOID Context)
{
    ULONG In, Out = 0;
    KIRQL Irql;

    ASSERT(Context != NULL);
    KeAcquireSpinLock(&EntityListLock, &Irql);
    ASSERT(EntityCount <= EntityMax);
    for (In = 0; In < EntityCount; ++In)
    {
        if (EntityList[In].context == Context)
            continue;
        if (Out != In)
            EntityList[Out] = EntityList[In];
        ++Out;
    }
    RtlZeroMemory(EntityList + Out, (EntityCount - Out) * sizeof(*EntityList));
    EntityCount = Out;
    KeReleaseSpinLock(&EntityListLock, Irql);
}

PIP_INTERFACE
InetReferenceLink(TDIEntityID Id)
{
    TDIEntityInfo *Item;
    PIP_INTERFACE Interface = NULL;
    KIRQL Irql;

    if (!InetLinkKind(Id.tei_entity))
        return NULL;
    KeAcquireSpinLock(&EntityListLock, &Irql);
    Item = InetFindEntityLocked(Id);
    if (Item && ReadBooleanAcquire(&((PIP_INTERFACE)Item->context)->Registered) && IPReferenceInterface(Item->context))
        Interface = Item->context;
    KeReleaseSpinLock(&EntityListLock, Irql);
    return Interface;
}

VOID
InsertTDIInterfaceEntity(PIP_INTERFACE Interface)
{
    ASSERT(Interface != NULL);
    AddEntity(IF_ENTITY, Interface, IF_MIB);
    AddEntity(CL_NL_ENTITY, Interface, CL_NL_IP);
    AddEntity(AT_ENTITY, Interface, AT_ARP);
}

VOID
RemoveTDIInterfaceEntity(PIP_INTERFACE Interface)
{
    ASSERT(Interface != NULL);
    RemoveEntityByContext(Interface);
}
