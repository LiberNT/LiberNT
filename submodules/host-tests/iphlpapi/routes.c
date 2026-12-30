/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keep one row set per IP provider when enumeration order changes
 * COPYRIGHT:   Copyright 2026 LiberNT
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

static unsigned handles, buffers, snapshots, queries, allocations;
static unsigned fail_query, fail_alloc;
static int fail_open, fail_list, empty_list;
static DWORD rows[2] = {1, 1};

NTSTATUS openTcpFile(HANDLE *file, DWORD access)
{
    if (fail_open)
        return STATUS_UNSUCCESSFUL;
    assert(!handles && !access);
    *file = (HANDLE)1;
    handles++;
    return STATUS_SUCCESS;
}

void closeTcpFile(HANDLE file)
{
    assert(file == (HANDLE)1 && handles == 1);
    handles--;
}

static void *allocate(void *old, size_t bytes)
{
    void *p;

    if (++allocations == fail_alloc)
        return NULL;
    if (!old)
        buffers++;
    p = realloc(old, bytes);
    assert(p);
    return p;
}

static void release(void *p)
{
    assert(p && buffers);
    buffers--;
    free(p);
}

void *WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T bytes)
{
    return allocate(NULL, bytes);
}

void *WINAPI HeapReAlloc(HANDLE heap, DWORD flags, void *p, SIZE_T bytes)
{
    return allocate(p, bytes);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, void *p)
{
    release(p);
    return TRUE;
}

void tdiFreeThingSet(void *p)
{
    release(p);
}

NTSTATUS tdiGetEntityIDSet(HANDLE file, TDIEntityID **set, DWORD *count)
{
    TDIEntityID providers[] = {{CL_NL_ENTITY, 1}, {IF_ENTITY, 7}, {CL_NL_ENTITY, 2}};

    assert(file == (HANDLE)1 && handles);
    if (fail_list)
        return STATUS_UNSUCCESSFUL;
    if (snapshots++ % 2)
    {
        providers[0].tei_instance = 2;
        providers[2].tei_instance = 1;
    }
    *count = empty_list ? 0 : sizeof(providers) / sizeof(providers[0]);
    *set = malloc(sizeof(providers));
    assert(*set);
    buffers++;
    memcpy(*set, providers, sizeof(providers));
    return STATUS_SUCCESS;
}

static NTSTATUS Routes(HANDLE file, TDIEntityID *entity, IPRouteEntry **set, DWORD *count)
{
    DWORD i, id = entity->tei_instance;

    assert(file == (HANDLE)1 && handles && entity->tei_entity == CL_NL_ENTITY);
    assert(id == 1 || id == 2);
    if (++queries == fail_query)
        return STATUS_UNSUCCESSFUL;
    *count = rows[id - 1];
    *set = calloc(*count ? *count : 1, sizeof(**set));
    assert(*set);
    buffers++;
    for (i = 0; i < *count; i++)
    {
        (*set)[i].ire_dest = id * 10 + i + 1;
        (*set)[i].ire_index = id;
        (*set)[i].ire_mask = 100 + id;
        (*set)[i].ire_gw = 200 + id;
        (*set)[i].ire_metric1 = 300 + id;
    }
    return STATUS_SUCCESS;
}

NTSTATUS tdiGetSetOfThings(HANDLE file, DWORD cls, DWORD type, DWORD id, DWORD kind, DWORD instance,
                           DWORD fixed, DWORD size, void **set, PDWORD count)
{
    TDIEntityID entity = { kind, instance };

    assert(id == IP_MIB_ARPTABLE_ENTRY_ID && size == sizeof(IPRouteEntry));
    return Routes(file, &entity, (IPRouteEntry **)set, count);
}

static void check_table(int failure)
{
    DWORD i, j, index = 0;
    RouteTable *table;

    snapshots = queries = allocations = 0;
    table = getRouteTable();
    HOST_CHECK(!handles);
    if (failure)
    {
        HOST_CHECK(!table && !buffers);
        if (table)
            release(table);
        return;
    }
    HOST_CHECK(table && table->numRoutes == (empty_list ? 0 : rows[0] + rows[1]));
    if (!table)
        return;
    if (table->numRoutes != (empty_list ? 0 : rows[0] + rows[1]))
    {
        release(table);
        return;
    }
    if (snapshots > 1 && table->numRoutes == 2)
        fprintf(stderr, "collected %u,%u\n", table->routes[0].dest, table->routes[1].dest);
    for (i = 1; !empty_list && i <= 2; i++)
    {
        for (j = 0; j < rows[i - 1]; j++)
        {
            RouteEntry *row;
            HOST_CHECK(index < table->numRoutes);
            row = &table->routes[index++];
            if (row->dest != i * 10 + j + 1)
                fprintf(stderr, "row %u: expected %u, got %u after %u snapshots\n", index, i * 10 + j + 1, row->dest, snapshots);
            HOST_CHECK(row->dest == i * 10 + j + 1);
            HOST_CHECK(row->mask == 100 + i && row->gateway == 200 + i);
            HOST_CHECK(row->ifIndex == i && row->metric == 300 + i);
        }
    }
    HOST_CHECK(index == table->numRoutes);
    HOST_CHECK(snapshots == 1 && queries == (empty_list ? 0 : 2));
    release(table);
    HOST_CHECK(!buffers);
}

int main(void)
{
    check_table(0);
    rows[0] = 0;
    rows[1] = 3;
    check_table(0);
    rows[1] = 0;
    check_table(0);
    rows[0] = 2;
    rows[1] = 1;
    check_table(0);
    empty_list = 1;
    check_table(0);
    fail_alloc = 1;
    check_table(1);
    empty_list = 0;
    for (fail_alloc = 1; fail_alloc <= 2; fail_alloc++)
        check_table(1);
    fail_alloc = 0;
    for (fail_query = 1; fail_query <= 2; fail_query++)
        check_table(1);
    fail_query = 0;
    fail_list = 1;
    check_table(1);
    fail_list = 0;
    fail_open = 1;
    check_table(1);
    fail_open = 0;
    check_table(0);
    return HOST_CHECK_DONE();
}
