/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the provider limit and instance reuse in the transport entity list
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "drivers/network/inet/providers.c"
#include <hostrt.h>

KSPIN_LOCK EntityListLock;
TDIEntityInfo *EntityList;
ULONG EntityCount, EntityMax;

int main(void)
{
    static int Contexts[MAX_TDI_ENTITIES + 2];
    static TDIEntityInfo Items[MAX_TDI_ENTITIES];
    ULONG Index;

    KeInitializeSpinLock(&EntityListLock);
    EntityList = Items;
    EntityMax = RTL_NUMBER_OF(Items);
    for (Index = 0; Index < RTL_NUMBER_OF(Contexts); Index++)
        AddEntity(Index % 2 ? CL_TL_ENTITY : IF_ENTITY, &Contexts[Index], 0);
    HOST_CHECK(EntityCount == EntityMax);
    HOST_CHECK(Items[EntityMax - 1].context == &Contexts[EntityMax - 1]);
    HOST_CHECK(Items[EntityMax - 1].tei_instance == EntityMax / 2 - 1);

    RemoveEntityByContext(&Contexts[0]);
    HOST_CHECK(EntityCount == EntityMax - 1);
    HOST_CHECK(Items[EntityMax - 1].context == NULL);
    AddEntity(IF_ENTITY, &Contexts[EntityMax], 0);
    HOST_CHECK(EntityCount == EntityMax);
    HOST_CHECK(Items[EntityMax - 1].context == &Contexts[EntityMax]);
    HOST_CHECK(Items[EntityMax - 1].tei_instance == 0);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
