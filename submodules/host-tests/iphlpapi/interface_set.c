/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the TDI interface walk fetches the entity list and each address table once
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/iphlpapi/ifenum_reactos.c"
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

static const TDIEntityID Entities[] =
{
    { IF_ENTITY, 0 }, { IF_ENTITY, 1 }, { CL_TL_ENTITY, 0 }, { IF_ENTITY, 2 }, { CL_NL_ENTITY, 2 },
    { CO_TL_ENTITY, 0 }, { CL_NL_ENTITY, 1 }, { CL_NL_ENTITY, 0 }, { CL_TL_ENTITY, 1 },
};
static const DWORD InstanceIndex[] = { 1, 7, 9 };
static int Outstanding;
static unsigned EntityListCalls, MibCalls, AddrCalls;
static DWORD FailingMib = ~0u;
static NTSTATUS EntityListStatus = STATUS_SUCCESS;

void *WINAPI HeapAlloc(void *heap, DWORD flags, SIZE_T size)
{
    (void)heap;
    Outstanding++;
    return (flags & HEAP_ZERO_MEMORY) ? calloc(1, size) : malloc(size);
}

BOOL WINAPI HeapFree(void *heap, DWORD flags, void *p)
{
    (void)heap; (void)flags;
    if (p)
        Outstanding--;
    free(p);
    return TRUE;
}

NTSTATUS tdiGetEntityIDSet(HANDLE file, TDIEntityID **set, PDWORD count)
{
    assert(file == (HANDLE)0x10);
    EntityListCalls++;
    if (!NT_SUCCESS(EntityListStatus))
        return EntityListStatus;
    *set = HeapAlloc(NULL, 0, sizeof(Entities));
    memcpy(*set, Entities, sizeof(Entities));
    *count = sizeof(Entities) / sizeof(Entities[0]);
    return STATUS_SUCCESS;
}

void tdiFreeThingSet(PVOID things)
{
    HeapFree(NULL, 0, things);
}

BOOL isIpEntity(HANDLE file, TDIEntityID *entity)
{
    (void)file;
    return entity->tei_entity == CL_NL_ENTITY;
}

BOOL WINAPI DeviceIoControl(HANDLE file, DWORD code, PVOID input, DWORD length, PVOID output,
                            DWORD size, PDWORD returned, LPOVERLAPPED overlapped)
{
    TCP_REQUEST_QUERY_INFORMATION_EX *req = input;
    TDIEntityID *entity = &req->ID.toi_entity;
    IFEntrySafelySized *entry = output;

    assert(code == IOCTL_TCP_QUERY_INFORMATION_EX);
    assert(req->ID.toi_id == IF_MIB_STATS_ID);
    assert(size == sizeof(*entry));
    *returned = size;
    assert(file == (HANDLE)0x10 && entity->tei_entity == IF_ENTITY && entity->tei_instance < 3);
    MibCalls++;
    if (entity->tei_instance == FailingMib)
        return FALSE;
    memset(entry, 0, sizeof(*entry));
    entry->ent.if_index = InstanceIndex[entity->tei_instance];
    entry->ent.if_mtu = 1400 + entity->tei_instance;
    return TRUE;
}

NTSTATUS tdiGetIpAddrsForIpEntity(HANDLE file, TDIEntityID *entity, IPAddrEntry **addrs, PDWORD count)
{
    assert(file == (HANDLE)0x10 && entity->tei_entity == CL_NL_ENTITY && entity->tei_instance < 3);
    AddrCalls++;
    *addrs = HeapAlloc(NULL, HEAP_ZERO_MEMORY, sizeof(**addrs));
    (*addrs)->iae_index = InstanceIndex[entity->tei_instance];
    (*addrs)->iae_addr = 0x0a000000u + InstanceIndex[entity->tei_instance];
    *count = 1;
    return STATUS_SUCCESS;
}

static const IFInfo *Find(const IFInfo *set, DWORD count, DWORD index)
{
    DWORD i;

    for (i = 0; i < count; i++)
        if (set[i].if_info.ent.if_index == index)
            return &set[i];
    return NULL;
}

int main(void)
{
    IFInfo *set = NULL;
    DWORD count = 0, i;

    HOST_CHECK(getInterfaceInfoSet((HANDLE)0x10, &set, &count) == STATUS_SUCCESS);
    HOST_CHECK(set && count == 3);
    if (!set || count != 3)
        return HOST_CHECK_DONE();
    for (i = 0; i < 3; i++)
    {
        const IFInfo *info = Find(set, count, InstanceIndex[i]);

        HOST_CHECK(info != NULL);
        if (!info)
            continue;
        HOST_CHECK(info->entity_id.tei_entity == IF_ENTITY && info->entity_id.tei_instance == i);
        HOST_CHECK(info->ip_addr.iae_index == InstanceIndex[i] && info->ip_addr.iae_addr == 0x0a000000u + InstanceIndex[i]);
        HOST_CHECK(info->if_info.ent.if_mtu == 1400 + i);
    }
    HeapFree(NULL, 0, set);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(EntityListCalls == 1);
    HOST_CHECK(MibCalls == 3);
    HOST_CHECK(AddrCalls == 3);

    FailingMib = 1;
    set = NULL;
    count = 0;
    HOST_CHECK(getInterfaceInfoSet((HANDLE)0x10, &set, &count) == STATUS_SUCCESS);
    HOST_CHECK(set && count == 2 && Find(set, count, 1) && Find(set, count, 9) && !Find(set, count, 7));
    if (set)
        HeapFree(NULL, 0, set);
    HOST_CHECK(Outstanding == 0);
    FailingMib = ~0u;

    EntityListStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(getInterfaceInfoSet((HANDLE)0x10, &set, &count) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(Outstanding == 0);
    return HOST_CHECK_DONE();
}
