/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify queued input holds the interface through delivery and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef void *PVOID, VOID;
typedef int KEVENT, NTSTATUS, err_t;
typedef uint32_t u32_t;
typedef uint16_t u16_t;
typedef struct { unsigned Active; int Removing; } IP_INTERFACE, *PIP_INTERFACE;
struct pbuf { uint8_t Bytes[4]; };
struct netif
{
    PIP_INTERFACE state;
    err_t (*input)(struct pbuf *, struct netif *);
};

#define ASSERT assert
#define ERR_OK 0
#define ERR_MEM (-1)
#define MAXUSHORT UINT16_MAX
#define KeGetCurrentIrql() 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define NT_SUCCESS(s) ((s) >= 0)
#define LibWorkerStatus() 0
#define LibIP6ConfigInit() ((void)0)
#define KeSetEvent(e,i,b) (*(int *)(e) = 1)
#define KeInitializeEvent(e,t,s) (*(e) = 0)
#define KeWaitForSingleObject(e,r,m,a,t) (!*(e))
#define tcpip_init(f,c) f(c)
#define LibTCPCoreHeld() 1
#define pbuf_alloc(layer,n,type) Allocate(n)
#define pbuf_take(p,d,n) (memcpy((p)->Bytes, d, n), ERR_OK)
#define IPReferenceInterface(p) Reference(p)
#define IPDereferenceInterface(p) Release(p)

static unsigned Live;
static int Reject;
static err_t (*Queued)(struct pbuf *, struct netif *);
static struct pbuf *Packet;
static struct netif *Interface;

static int Reference(PIP_INTERFACE State)
{
    if (State->Removing)
        return 0;
    ++State->Active;
    return 1;
}

static void Release(PIP_INTERFACE State)
{
    ASSERT(State->Active);
    --State->Active;
}

static struct pbuf *Allocate(u32_t Size)
{
    ASSERT(Size == 4);
    ++Live;
    return malloc(sizeof(struct pbuf));
}

static void pbuf_free(struct pbuf *Buffer)
{
    ASSERT(Live);
    --Live;
    free(Buffer);
}

static err_t ip_input(struct pbuf *Buffer, struct netif *Port)
{
    ASSERT(Port->state->Active);
    ASSERT(!memcmp(Buffer->Bytes, "test", 4));
    pbuf_free(Buffer);
    return ERR_OK;
}

static err_t tcpip_inpkt(struct pbuf *Buffer, struct netif *Port, err_t (*Handle)(struct pbuf *, struct netif *))
{
    if (Reject)
        return ERR_MEM;
    ASSERT(!Queued);
    Queued = Handle;
    Packet = Buffer;
    Interface = Port;
    return ERR_OK;
}

static err_t Post(struct pbuf *Buffer, struct netif *Port)
{
    return tcpip_inpkt(Buffer, Port, ip_input);
}

#include "input.c"

int main(void)
{
    IP_INTERFACE State = {0};
    struct netif Port = {&State, Post};
    NTSTATUS Status = LibIPInitialize();

    ASSERT(!Status);
    Reject = 1;
    LibIPInsertPacket(&Port, "test", 4);
    ASSERT(!Live && !State.Active && !Queued);
    Reject = 0;
    LibIPInsertPacket(&Port, "test", 4);
    ASSERT(Live == 1 && Queued);
    State.Removing = 1;
    ASSERT(State.Active == 1);
    Status = Queued(Packet, Interface);
    ASSERT(Status == ERR_OK && !Live && !State.Active);
    Queued = NULL;
    Interface = NULL;
    Packet = NULL;
    LibIPInsertPacket(&Port, "test", 4);
    ASSERT(!Live && !State.Active && !Queued);
    return 0;
}
