# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Pin that binding a socket names its transport entity without fetching the TDI entity list
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
source = (args.root / "dll/win32/wshtcpip/wshtcpip.c").read_text()
first = source.index("INT\nEXPORT\nWSHNotify(")
notify = source[first:source.index("INT\nEXPORT\nWSHOpenSocket(", first)]

fixture = r"""
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define IN
#define OUT
#define EXPORT
#define TRUE 1
#define FALSE 0
#define NO_ERROR 0
#define WSAEINVAL 10022
#define STATUS_SUCCESS 0
#define WSH_NOTIFY_BIND 0x01
#define WSH_NOTIFY_CLOSE 0x40
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define SOCK_RAW 3
#define IPPROTO_ICMP 1
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define CO_TL_ENTITY 0x400
#define CL_TL_ENTITY 0x401
#define ER_ENTITY 0x380
#define TL_INSTANCE 0
#define INFO_CLASS_PROTOCOL 0x200
#define INFO_TYPE_ADDRESS_OBJECT 0x300
#define IOCTL_TCP_SET_INFORMATION_EX 0x00120028
#define GetProcessHeap() NULL
#define HeapFree(h, f, p) free(p)
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
typedef int INT, BOOL, NTSTATUS;
typedef uint32_t DWORD, ULONG, *PDWORD;
typedef void VOID, *PVOID, *HANDLE;
typedef uintptr_t SOCKET;
typedef struct { DWORD tei_entity, tei_instance; } TDIEntityID;
typedef struct { TDIEntityID toi_entity; DWORD toi_class, toi_type, toi_id; } TDIObjectID;
typedef struct { TDIObjectID ID; ULONG BufferSize; unsigned char Buffer[1]; } TCP_REQUEST_SET_INFORMATION_EX,
    *PTCP_REQUEST_SET_INFORMATION_EX;
typedef enum { SocketStateCreated, SocketStateBound } SOCKET_STATE;
typedef struct _QUEUED_REQUEST { PTCP_REQUEST_SET_INFORMATION_EX Info; PVOID Next; } QUEUED_REQUEST, *PQUEUED_REQUEST;
typedef struct
{
    INT AddressFamily, SocketType, Protocol;
    DWORD Flags, AddrFileEntityType, AddrFileInstance;
    SOCKET_STATE SocketState;
    PQUEUED_REQUEST RequestQueue;
    HANDLE MembershipHandle;
} SOCKET_CONTEXT, *PSOCKET_CONTEXT;
static unsigned Opens, EntityLists, Sent;
static TDIEntityID SentEntity;
static HANDLE SentHandle;
static NTSTATUS openTcpFile(HANDLE *File, DWORD Access)
{
    (void)Access;
    Opens++;
    *File = (HANDLE)0x10;
    return STATUS_SUCCESS;
}
static void closeTcpFile(HANDLE File)
{
    (void)File;
}
static NTSTATUS tdiGetEntityIDSet(HANDLE File, TDIEntityID **Set, PDWORD Count)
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
static void tdiFreeThingSet(PVOID Things)
{
    free(Things);
}
static INT SendRequest(PVOID Request, DWORD Size, DWORD Ioctl, HANDLE Handle)
{
    PTCP_REQUEST_SET_INFORMATION_EX Info = Request;

    (void)Size;
    assert(Ioctl == IOCTL_TCP_SET_INFORMATION_EX);
    Sent++;
    SentEntity = Info->ID.toi_entity;
    SentHandle = Handle;
    return NO_ERROR;
}
static void CloseMembershipHandle(PSOCKET_CONTEXT Context)
{
    Context->MembershipHandle = NULL;
}
""" + notify + r"""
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

    assert(WSHNotify(&Context, 1, (HANDLE)0x20, NULL, WSH_NOTIFY_BIND) == NO_ERROR);
    assert(Context.SocketState == SocketStateBound && Context.RequestQueue == NULL);
    assert(Context.AddrFileEntityType == Entity && Context.AddrFileInstance == TL_INSTANCE);
    assert(Sent == 1 && SentHandle == (HANDLE)0x20);
    assert(SentEntity.tei_entity == Entity && SentEntity.tei_instance == TL_INSTANCE);
}

int main(void)
{
    Bind(SOCK_DGRAM, IPPROTO_UDP, CL_TL_ENTITY);
    Bind(SOCK_STREAM, IPPROTO_TCP, CO_TL_ENTITY);
    Bind(SOCK_RAW, IPPROTO_ICMP, ER_ENTITY);
    Bind(SOCK_RAW, 0, CL_TL_ENTITY);
    assert(Opens == 0 && EntityLists == 0);
    puts("bind names its transport entity without the TDI entity list");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "bind-entity"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-Wno-unused-variable", "-Wno-sign-compare",
                    "-fsanitize=address,undefined", "-x", "c", "-", "-o", str(exe)],
                   input=fixture, text=True, check=True)
    subprocess.run([str(exe)], check=True)
