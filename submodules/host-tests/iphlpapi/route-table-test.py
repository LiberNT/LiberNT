# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that the IPv4 route table and per-interface address lookups walk the TDI entity list once
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()


def cut(path, start, end):
    source = (args.root / path).read_text()
    first = source.index(start)
    return source[first:source.index(end, first)]


routes = cut("dll/win32/iphlpapi/ipstats_reactos.c", "DWORD getNumRoutes(void)", "DWORD getNumArpEntries(void)")
entity = cut("dll/win32/iphlpapi/ipstats_reactos.c", "NTSTATUS getNthIpEntity(", "static NTSTATUS\ntdiGetMibForIpEntity(")
addrs = cut("dll/win32/iphlpapi/ifenum_reactos.c", "DWORD getInterfaceIPAddrsByIndex(", "DWORD getInterfaceBCastAddrByName(")

fixture = r"""
#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int BOOL, NTSTATUS;
typedef uint32_t DWORD, ULONG, *PDWORD;
typedef void VOID, *HANDLE, *PVOID;
typedef char *PCHAR;
enum { FALSE, TRUE };
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define INADDR_ANY 0u
#define INADDR_NONE 0xffffffffu
#define IF_ENTITY 0x200
#define CL_NL_ENTITY 0x301
#define CO_NL_ENTITY 0x300
#define CL_TL_ENTITY 0x401
#define FIELD_OFFSET(t, f) ((long)offsetof(t, f))
#define GetProcessHeap() NULL
static int Outstanding;
static void *HeapAlloc(void *heap, DWORD flags, size_t size)
{
    (void)heap; (void)flags;
    Outstanding++;
    return malloc(size ? size : 1);
}
static void *HeapReAlloc(void *heap, DWORD flags, void *p, size_t size)
{
    (void)heap; (void)flags;
    return realloc(p, size ? size : 1);
}
static BOOL HeapFree(void *heap, DWORD flags, void *p)
{
    (void)heap; (void)flags;
    if (p)
        Outstanding--;
    free(p);
    return TRUE;
}
static void Trace(const char *format, ...)
{
    (void)format;
}
#define TRACE Trace
#define WARN Trace
#define ERR Trace
typedef struct { DWORD tei_entity, tei_instance; } TDIEntityID;
typedef struct { DWORD iae_addr, iae_index, iae_mask, iae_bcastaddr; } IPAddrEntry;
typedef struct { DWORD ire_dest, ire_index, ire_metric1, ire_gw, ire_mask; } IPRouteEntry;
typedef struct { DWORD dwForwarding, dwNumRoutes; } MIB_IPSTATS;
typedef struct { DWORD dest, mask, gateway, ifIndex, metric; } RouteEntry;
typedef struct { DWORD numRoutes; RouteEntry routes[1]; } RouteTable;

static const TDIEntityID Entities[] =
{
    { IF_ENTITY, 0 }, { CL_NL_ENTITY, 0 }, { CL_TL_ENTITY, 0 }, { IF_ENTITY, 1 }, { CL_NL_ENTITY, 1 },
    { IF_ENTITY, 2 }, { CL_TL_ENTITY, 1 }, { CL_NL_ENTITY, 2 },
};
static const DWORD RouteCounts[] = { 3, 0, 2 };
static unsigned Opens, Closes, EntityLists, MibQueries, RouteQueries, AddrQueries;
static DWORD FailingRoutes = ~0u;

static NTSTATUS openTcpFile(HANDLE *file, DWORD access)
{
    (void)access;
    Opens++;
    *file = (HANDLE)0x10;
    return STATUS_SUCCESS;
}
static void closeTcpFile(HANDLE file)
{
    assert(file == (HANDLE)0x10);
    Closes++;
}
static NTSTATUS tdiGetEntityIDSet(HANDLE file, TDIEntityID **set, PDWORD count)
{
    assert(file == (HANDLE)0x10);
    EntityLists++;
    *set = HeapAlloc(NULL, 0, sizeof(Entities));
    memcpy(*set, Entities, sizeof(Entities));
    *count = sizeof(Entities) / sizeof(Entities[0]);
    return STATUS_SUCCESS;
}
static void tdiFreeThingSet(PVOID things)
{
    HeapFree(NULL, 0, things);
}
static NTSTATUS tdiGetMibForIpEntity(HANDLE file, TDIEntityID *entity, MIB_IPSTATS *stats)
{
    (void)file;
    MibQueries++;
    stats->dwNumRoutes = RouteCounts[entity->tei_instance];
    return STATUS_SUCCESS;
}
static NTSTATUS tdiGetRoutesForIpEntity(HANDLE file, TDIEntityID *entity, IPRouteEntry **routes, PDWORD count)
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
static NTSTATUS tdiGetIpAddrsForIpEntity(HANDLE file, TDIEntityID *entity, IPAddrEntry **addrs, PDWORD count)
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
static BOOL isIpEntity(HANDLE file, TDIEntityID *entity)
{
    (void)file;
    return entity->tei_entity == CL_NL_ENTITY || entity->tei_entity == CO_NL_ENTITY;
}
""" + entity + routes + addrs + r"""
static void ResetCounts(void)
{
    Opens = Closes = EntityLists = MibQueries = RouteQueries = AddrQueries = 0;
}

int main(void)
{
    RouteTable *table;
    DWORD addresses[4], masks[4], i;

    table = getRouteTable();
    assert(table && table->numRoutes == 5);
    for (i = 0; i < 3; i++)
        assert(table->routes[i].dest == 0x0a000000u + i && table->routes[i].ifIndex == 1 &&
               table->routes[i].gateway == i && table->routes[i].metric == 10 + i &&
               table->routes[i].mask == 0xffffff00u);
    for (i = 0; i < 2; i++)
        assert(table->routes[3 + i].dest == 0x0a000020u + i && table->routes[3 + i].ifIndex == 3);
    HeapFree(NULL, 0, table);
    assert(EntityLists == 1 && MibQueries == 0 && RouteQueries == 3);
    assert(Opens == Closes && Outstanding == 0);

    ResetCounts();
    FailingRoutes = 2;
    assert(getRouteTable() == NULL);
    assert(Opens == Closes && Outstanding == 0);
    FailingRoutes = ~0u;

    ResetCounts();
    assert(getInterfaceIPAddrsByIndex(7, addresses, masks, 4) == 2);
    assert(addresses[0] == 0x0b00a8c0 && masks[0] == 0x00ffffff);
    assert(addresses[1] == 0x0c00a8c0 && masks[1] == 0x0000ffff);
    assert(EntityLists == 1 && AddrQueries == 2);

    ResetCounts();
    assert(getInterfaceIPAddrsByIndex(7, addresses, masks, 1) == 2 && addresses[0] == 0x0b00a8c0);
    assert(getInterfaceIPAddrsByIndex(9, addresses, masks, 4) == 0);
    assert(getInterfaceIPAddrsByIndex(5, addresses, masks, 4) == 0);
    assert(Opens == Closes && Outstanding == 0);
    puts("route table and interface addresses walk the entity list once");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "route-table"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-Wno-unused-variable", "-Wno-sign-compare",
                    "-fsanitize=address,undefined", "-x", "c", "-", "-o", str(exe)],
                   input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
