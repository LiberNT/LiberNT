/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that per-index interface lookups share one TDI interface walk per snapshot and query only their
 *              own interface outside one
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

static int Outstanding, TlsSlots;
static unsigned TcpOpens, TcpCloses, EntityListCalls, MibCalls, AddrCalls;
static NTSTATUS EntityListStatus = STATUS_SUCCESS;
static void *TlsValue;
static BOOL FailAlloc, LoseElection, FailInstall, FailClear;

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

DWORD WINAPI TlsAlloc(void)
{
    if (FailAlloc)
        return TLS_OUT_OF_INDEXES;
    TlsSlots++;
    if (LoseElection)
    {
        LONG previous = InterlockedCompareExchange((volatile LONG *)&snapshotTls, 7, (LONG)TLS_OUT_OF_INDEXES);
        assert(previous == (LONG)TLS_OUT_OF_INDEXES);
        TlsSlots++;
        return 8;
    }
    return 7;
}

BOOL WINAPI TlsFree(DWORD index)
{
    assert(index == (LoseElection ? 8 : 7));
    TlsSlots--;
    return TRUE;
}

void *WINAPI TlsGetValue(DWORD index)
{
    assert(index == 7);
    return TlsValue;
}

BOOL WINAPI TlsSetValue(DWORD index, void *value)
{
    assert(index == 7);
    if (value ? FailInstall : FailClear)
        return FALSE;
    TlsValue = value;
    return TRUE;
}

NTSTATUS openTcpFile(HANDLE *file, DWORD access)
{
    (void)access;
    TcpOpens++;
    *file = (HANDLE)0x10;
    return STATUS_SUCCESS;
}

void closeTcpFile(HANDLE file)
{
    assert(file == (HANDLE)0x10);
    TcpCloses++;
}

static const TDIEntityID Entities[] =
{
    { IF_ENTITY, 0 }, { CL_NL_ENTITY, 0 }, { IF_ENTITY, 1 }, { CL_NL_ENTITY, 1 }, { IF_ENTITY, 2 },
    { CL_NL_ENTITY, 2 }, { CL_TL_ENTITY, 0 }, { CO_TL_ENTITY, 0 }, { CL_TL_ENTITY, 1 },
};
static const DWORD InstanceIndex[] = { 1, 7, 9 };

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

static void SetEntry(IFInfo *info, DWORD index, DWORD type, DWORD mtu, const char *description)
{
    memset(info, 0, sizeof(*info));
    info->if_info.ent.if_index = index;
    info->if_info.ent.if_type = type;
    info->if_info.ent.if_mtu = mtu;
    info->if_info.ent.if_operstatus = 1;
    info->if_info.ent.if_descrlen = (DWORD)strlen(description);
    memcpy(info->if_info.ent.if_descr, description, strlen(description));
    info->ip_addr.iae_addr = 0x0100000a + (index << 24);
    info->ip_addr.iae_index = index;
}

static void SetEntryForInstance(IFInfo *info, DWORD instance)
{
    static const char *const Names[] = { "loopback", "ethernet", "wireless" };
    static const DWORD Types[] = { 24, 6, 71 }, Mtus[] = { 1500, 1500, 1400 };

    SetEntry(info, InstanceIndex[instance], Types[instance], Mtus[instance], Names[instance]);
}

BOOL WINAPI DeviceIoControl(HANDLE file, DWORD code, PVOID input, DWORD length, PVOID output,
                            DWORD size, PDWORD returned, LPOVERLAPPED overlapped)
{
    TCP_REQUEST_QUERY_INFORMATION_EX *req = input;
    TDIEntityID *entity = &req->ID.toi_entity;
    IFEntrySafelySized *entry = output;
    IFInfo info;

    assert(code == IOCTL_TCP_QUERY_INFORMATION_EX);
    assert(req->ID.toi_id == IF_MIB_STATS_ID);
    assert(size == sizeof(*entry));
    *returned = size;
    assert(file == (HANDLE)0x10 && entity->tei_entity == IF_ENTITY && entity->tei_instance < 3);
    MibCalls++;
    SetEntryForInstance(&info, entity->tei_instance);
    *entry = info.if_info;
    return TRUE;
}

NTSTATUS tdiGetIpAddrsForIpEntity(HANDLE file, TDIEntityID *entity, IPAddrEntry **addrs, PDWORD count)
{
    IFInfo info;

    assert(file == (HANDLE)0x10 && entity->tei_entity == CL_NL_ENTITY && entity->tei_instance < 3);
    AddrCalls++;
    SetEntryForInstance(&info, entity->tei_instance);
    *addrs = HeapAlloc(NULL, 0, sizeof(**addrs));
    **addrs = info.ip_addr;
    *count = 1;
    return STATUS_SUCCESS;
}

static DWORD MtuOf(DWORD index)
{
    HANDLE file;
    IFInfo info;
    DWORD mtu = 0;

    openTcpFile(&file, 0);
    if (NT_SUCCESS(getInterfaceInfoByIndex(file, index, &info)))
        mtu = info.if_info.ent.if_mtu;
    closeTcpFile(file);
    return mtu;
}

int main(void)
{
    InterfaceIndexTable *table;
    const char *name;
    DWORD index;

    HOST_CHECK(MtuOf(7) == 1500 && MtuOf(9) == 1400 && MtuOf(5) == 0);
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(EntityListCalls == 3);
    HOST_CHECK(MibCalls == 2 + 3 + 3);
    HOST_CHECK(AddrCalls == 2 + 3);

    EntityListStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(MtuOf(7) == 0 && Outstanding == 0);
    EntityListStatus = STATUS_SUCCESS;

    FailAlloc = TRUE;
    enterInterfaceSnapshot();
    HOST_CHECK(!TlsSlots && !TlsValue && !Outstanding);
    leaveInterfaceSnapshot();
    FailAlloc = FALSE;

    EntityListCalls = 0;
    LoseElection = TRUE;
    enterInterfaceSnapshot();
    LoseElection = FALSE;
    HOST_CHECK(TlsSlots == 1 && TlsValue);
    HOST_CHECK(EntityListCalls == 0);
    table = getInterfaceIndexTableInt(FALSE);
    HOST_CHECK(table && table->numIndexes == 3);
    if (!table || table->numIndexes != 3)
    {
        free(table);
        return HOST_CHECK_DONE();
    }
    HOST_CHECK(table->indexes[0] == 1 && table->indexes[1] == 7 && table->indexes[2] == 9);
    free(table);
    HOST_CHECK(MtuOf(7) == 1500 && MtuOf(9) == 1400 && MtuOf(5) == 0);
    name = getInterfaceNameByIndex(9);
    HOST_CHECK(name && !strcmp(name, "wireless"));
    consumeInterfaceName(name);
    HOST_CHECK(!getInterfaceIndexByName("ethernet", &index) && index == 7);

    enterInterfaceSnapshot();
    HOST_CHECK(MtuOf(1) == 1500);
    leaveInterfaceSnapshot();
    HOST_CHECK(MtuOf(9) == 1400);
    HOST_CHECK(EntityListCalls == 1);
    leaveInterfaceSnapshot();
    HOST_CHECK(TlsValue == NULL && Outstanding == 0);

    HOST_CHECK(MtuOf(9) == 1400 && EntityListCalls == 2);

    EntityListCalls = 0;
    EntityListStatus = STATUS_UNSUCCESSFUL;
    enterInterfaceSnapshot();
    HOST_CHECK(MtuOf(7) == 0 && MtuOf(9) == 0);
    table = getInterfaceIndexTableInt(FALSE);
    HOST_CHECK(table == NULL);
    free(table);
    name = getInterfaceNameByIndex(7);
    HOST_CHECK(name == NULL);
    if (name)
        consumeInterfaceName(name);
    HOST_CHECK(EntityListCalls == 1);
    leaveInterfaceSnapshot();
    HOST_CHECK(Outstanding == 0);

    EntityListStatus = STATUS_SUCCESS;
    leaveInterfaceSnapshot();
    HOST_CHECK(TlsValue == NULL && MtuOf(7) == 1500 && EntityListCalls == 2);

    FailInstall = TRUE;
    enterInterfaceSnapshot();
    HOST_CHECK(TlsValue == NULL);
    HOST_CHECK(MtuOf(7) == 1500);
    leaveInterfaceSnapshot();
    HOST_CHECK(Outstanding == 0);
    FailInstall = FALSE;

    enterInterfaceSnapshot();
    HOST_CHECK(MtuOf(7) == 1500);
    FailClear = TRUE;
    leaveInterfaceSnapshot();
    HOST_CHECK(TlsValue != NULL && Outstanding == 1);
    if (HostCheckFailures)
        return HOST_CHECK_DONE();
    FailClear = FALSE;
    EntityListStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK(MtuOf(7) == 0);
    enterInterfaceSnapshot();
    HOST_CHECK(MtuOf(7) == 0);
    leaveInterfaceSnapshot();
    HOST_CHECK(TlsValue == NULL && Outstanding == 0);
    EntityListStatus = STATUS_SUCCESS;

    HOST_CHECK(TcpOpens == TcpCloses);
    freeInterfaceSnapshotTls();
    HOST_CHECK(TlsSlots == 0 && Outstanding == 0);
    return HOST_CHECK_DONE();
}
