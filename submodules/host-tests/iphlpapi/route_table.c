/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that the IPv4 route table and per-interface address lookups walk the TDI entity list once
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/iphlpapi/ipstats_reactos.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *channel, const char *file,
                const char *func, int line, const char *format, ...)
{
    return 0;
}

static int Outstanding;
void *WINAPI HeapAlloc(void *heap, DWORD flags, SIZE_T size)
{
    (void)heap; (void)flags;
    Outstanding++;
    return malloc(size ? size : 1);
}

void *WINAPI HeapReAlloc(void *heap, DWORD flags, void *p, SIZE_T size)
{
    (void)heap; (void)flags;
    return realloc(p, size ? size : 1);
}

BOOL WINAPI HeapFree(void *heap, DWORD flags, void *p)
{
    (void)heap; (void)flags;
    if (p)
        Outstanding--;
    free(p);
    return TRUE;
}

static const TDIEntityID Entities[] =
{
    { IF_ENTITY, 0 }, { CL_NL_ENTITY, 0 }, { CL_TL_ENTITY, 0 }, { IF_ENTITY, 1 }, { CL_NL_ENTITY, 1 },
    { IF_ENTITY, 2 }, { CL_TL_ENTITY, 1 }, { CL_NL_ENTITY, 2 },
};
static const DWORD RouteCounts[] = { 3, 0, 2 };
static unsigned Opens, Closes, EntityLists, RouteQueries, AddrQueries;
static DWORD FailingRoutes = ~0u;

NTSTATUS openTcpFile(HANDLE *file, DWORD access)
{
    (void)access;
    Opens++;
    *file = (HANDLE)0x10;
    return STATUS_SUCCESS;
}

void closeTcpFile(HANDLE file)
{
    assert(file == (HANDLE)0x10);
    Closes++;
}

NTSTATUS tdiGetEntityIDSet(HANDLE file, TDIEntityID **set, PDWORD count)
{
    assert(file == (HANDLE)0x10);
    EntityLists++;
    *set = HeapAlloc(NULL, 0, sizeof(Entities));
    memcpy(*set, Entities, sizeof(Entities));
    *count = sizeof(Entities) / sizeof(Entities[0]);
    return STATUS_SUCCESS;
}

void tdiFreeThingSet(PVOID things)
{
    HeapFree(NULL, 0, things);
}

static NTSTATUS Routes(HANDLE file, TDIEntityID *entity, IPRouteEntry **routes, PDWORD count)
{
    DWORD i, n = RouteCounts[entity->tei_instance];

    (void)file;
    assert(entity->tei_entity == CL_NL_ENTITY && entity->tei_instance < 3);
    RouteQueries++;
    if (entity->tei_instance == FailingRoutes)
        return STATUS_UNSUCCESSFUL;
    *routes = HeapAlloc(NULL, 0, n * sizeof(**routes));
    for (i = 0; i < n; i++)
    {
        (*routes)[i].ire_dest = 0x0a000000u + entity->tei_instance * 16 + i;
        (*routes)[i].ire_mask = 0xffffff00u;
        (*routes)[i].ire_gw = i;
        (*routes)[i].ire_index = entity->tei_instance + 1;
        (*routes)[i].ire_metric1 = 10 + i;
    }
    *count = n;
    return STATUS_SUCCESS;
}

static NTSTATUS Addresses(HANDLE file, TDIEntityID *entity, IPAddrEntry **addrs, PDWORD count)
{
    (void)file;
    assert(entity->tei_entity == CL_NL_ENTITY && entity->tei_instance < 3);
    AddrQueries++;
    *addrs = HeapAlloc(NULL, 0, 3 * sizeof(**addrs));
    memset(*addrs, 0, 3 * sizeof(**addrs));
    switch (entity->tei_instance)
    {
        case 0:
            (*addrs)[0].iae_index = 1; (*addrs)[0].iae_addr = 0x0100007f;
            *count = 1;
            break;
        case 1:
            (*addrs)[0].iae_index = 7; (*addrs)[0].iae_addr = 0x0b00a8c0; (*addrs)[0].iae_mask = 0x00ffffff;
            (*addrs)[1].iae_index = 7; (*addrs)[1].iae_addr = INADDR_ANY;
            (*addrs)[2].iae_index = 7; (*addrs)[2].iae_addr = 0x0c00a8c0; (*addrs)[2].iae_mask = 0x0000ffff;
            *count = 3;
            break;
        default:
            (*addrs)[0].iae_index = 9; (*addrs)[0].iae_addr = INADDR_NONE;
            *count = 1;
            break;
    }
    return STATUS_SUCCESS;
}

NTSTATUS tdiGetSetOfThings(HANDLE file, DWORD cls, DWORD type, DWORD id, DWORD kind, DWORD instance,
                           DWORD fixed, DWORD size, void **set, PDWORD count)
{
    TDIEntityID entity = { kind, instance };

    if (id == IP_MIB_ARPTABLE_ENTRY_ID)
    {
        assert(size == sizeof(IPRouteEntry));
        return Routes(file, &entity, (IPRouteEntry **)set, count);
    }
    assert(id == IP_MIB_ADDRTABLE_ENTRY_ID && size == sizeof(IPAddrEntry));
    return Addresses(file, &entity, (IPAddrEntry **)set, count);
}

static void ResetCounts(void)
{
    Opens = Closes = EntityLists = RouteQueries = AddrQueries = 0;
}

int main(void)
{
    RouteTable *table;
    DWORD addresses[4] = {0}, masks[4] = {0}, i;

    table = getRouteTable();
    HOST_CHECK(table && table->numRoutes == 5);
    if (!table)
        return HOST_CHECK_DONE();
    if (table->numRoutes != 5)
    {
        HeapFree(NULL, 0, table);
        return HOST_CHECK_DONE();
    }
    for (i = 0; i < 3; i++)
        HOST_CHECK(table->routes[i].dest == 0x0a000000u + i && table->routes[i].ifIndex == 1 &&
               table->routes[i].gateway == i && table->routes[i].metric == 10 + i &&
               table->routes[i].mask == 0xffffff00u);
    for (i = 0; i < 2; i++)
        HOST_CHECK(table->routes[3 + i].dest == 0x0a000020u + i && table->routes[3 + i].ifIndex == 3);
    HeapFree(NULL, 0, table);
    HOST_CHECK(EntityLists == 1 && RouteQueries == 3);
    HOST_CHECK(Opens == Closes && Outstanding == 0);

    ResetCounts();
    FailingRoutes = 2;
    table = getRouteTable();
    HOST_CHECK(table == NULL);
    if (table)
        HeapFree(NULL, 0, table);
    HOST_CHECK(Opens == Closes && Outstanding == 0);
    FailingRoutes = ~0u;

    ResetCounts();
    HOST_CHECK(getInterfaceIPAddrsByIndex(7, addresses, masks, 4) == 2);
    HOST_CHECK(addresses[0] == 0x0b00a8c0 && masks[0] == 0x00ffffff);
    HOST_CHECK(addresses[1] == 0x0c00a8c0 && masks[1] == 0x0000ffff);
    HOST_CHECK(EntityLists == 1 && AddrQueries == 2);

    ResetCounts();
    HOST_CHECK(getInterfaceIPAddrsByIndex(7, addresses, masks, 1) == 2 && addresses[0] == 0x0b00a8c0);
    HOST_CHECK(getInterfaceIPAddrsByIndex(9, addresses, masks, 4) == 0);
    HOST_CHECK(getInterfaceIPAddrsByIndex(5, addresses, masks, 4) == 0);
    HOST_CHECK(Opens == Closes && Outstanding == 0);
    puts("route table and interface addresses walk the entity list once");
    return HOST_CHECK_DONE();
}
