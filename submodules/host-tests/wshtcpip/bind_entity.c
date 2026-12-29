/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that binding a socket names its transport entity without fetching the TDI entity list
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "dll/win32/wshtcpip/wshtcpip.c"
#undef NDEBUG
#include <assert.h>
#include <hostcheck.h>
#include <string.h>

HANDLE WINAPI GetProcessHeap(void)
{
    return NULL;
}

void *WINAPI HeapAlloc(HANDLE heap, DWORD flags, SIZE_T size)
{
    return flags & HEAP_ZERO_MEMORY ? calloc(1, size) : malloc(size);
}

BOOL WINAPI HeapFree(HANDLE heap, DWORD flags, PVOID p)
{
    free(p);
    return TRUE;
}

static unsigned Opens, EntityLists, Sent;
static TDIEntityID SentEntity;
static HANDLE SentHandle;
NTSTATUS openTcpFile(HANDLE *File, DWORD Access)
{
    (void)Access;
    Opens++;
    *File = (HANDLE)0x10;
    return STATUS_SUCCESS;
}

void closeTcpFile(HANDLE File)
{
    (void)File;
}

NTSTATUS tdiGetEntityIDSet(HANDLE File, TDIEntityID **Set, PDWORD Count)
{
    (void)File;
    EntityLists++;
    *Set = calloc(2, sizeof(**Set));
    (*Set)[0].tei_entity = CL_TL_ENTITY;
    (*Set)[0].tei_instance = 4;
    (*Set)[1].tei_entity = CO_TL_ENTITY;
    (*Set)[1].tei_instance = 9;
    *Count = 2;
    return STATUS_SUCCESS;
}

void tdiFreeThingSet(PVOID Things)
{
    free(Things);
}

BOOL WINAPI DeviceIoControl(HANDLE Handle, DWORD Ioctl, PVOID Request, DWORD Size, PVOID Output,
                            DWORD OutputSize, PDWORD Returned, LPOVERLAPPED Overlapped)
{
    PTCP_REQUEST_SET_INFORMATION_EX Info = Request;

    assert(Ioctl == IOCTL_TCP_SET_INFORMATION_EX);
    assert(Size == sizeof(*Info) + Info->BufferSize);
    Sent++;
    SentEntity = Info->ID.toi_entity;
    SentHandle = Handle;
    *Returned = 0;
    return TRUE;
}

static void Bind(INT Type, INT Protocol, DWORD Entity)
{
    SOCKET_CONTEXT Context;
    PQUEUED_REQUEST Queued = calloc(1, sizeof(*Queued));

    memset(&Context, 0, sizeof(Context));
    Context.SocketType = Type;
    Context.Protocol = Protocol;
    Context.AddrFileEntityType = 0xdead;
    Context.AddrFileInstance = 0xbeef;
    Queued->Info = calloc(1, sizeof(*Queued->Info) + 4);
    Queued->Info->ID.toi_class = INFO_CLASS_PROTOCOL;
    Queued->Info->ID.toi_type = INFO_TYPE_ADDRESS_OBJECT;
    Queued->Info->BufferSize = 4;
    Context.RequestQueue = Queued;
    Sent = 0;

    HOST_CHECK(WSHNotify(&Context, 1, (HANDLE)0x20, NULL, WSH_NOTIFY_BIND) == NO_ERROR);
    HOST_CHECK(Context.SocketState == SocketStateBound && Context.RequestQueue == NULL);
    HOST_CHECK(Context.AddrFileEntityType == Entity && Context.AddrFileInstance == 0);
    HOST_CHECK(Sent == 1 && SentHandle == (HANDLE)0x20);
    HOST_CHECK(SentEntity.tei_entity == Entity && SentEntity.tei_instance == 0);
}

int main(void)
{
    Bind(SOCK_DGRAM, IPPROTO_UDP, CL_TL_ENTITY);
    Bind(SOCK_STREAM, IPPROTO_TCP, CO_TL_ENTITY);
    Bind(SOCK_RAW, IPPROTO_ICMP, ER_ENTITY);
    Bind(SOCK_RAW, 0, CL_TL_ENTITY);
    HOST_CHECK(Opens == 0 && EntityLists == 0);
    puts("bind names its transport entity without the TDI entity list");
    return HOST_CHECK_DONE();
}
