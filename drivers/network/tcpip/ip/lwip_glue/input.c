/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     lwIP input handoff and startup synchronization
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <lwip/tcpip.h>
#include <lwip/ip.h>

static err_t
ProcessInput(struct pbuf *Packet, struct netif *Interface)
{
    PIP_INTERFACE Owner = Interface->state;
    err_t Status;

    ASSERT(LibTCPCoreHeld());
    Status = ip_input(Packet, Interface);
    IPDereferenceInterface(Owner);
    return Status;
}

VOID
LibIPInsertPacket(PVOID Context, const void *Data, u32_t Length)
{
    struct netif *Interface = Context;
    struct pbuf *Buffer;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Interface || !Data || !Length || Length > MAXUSHORT)
        return;

    Buffer = pbuf_alloc(PBUF_RAW, (u16_t)Length, PBUF_RAM);
    if (!Buffer)
        return;
    if (pbuf_take(Buffer, Data, (u16_t)Length) == ERR_OK && IPReferenceInterface(Interface->state))
    {
        if (tcpip_inpkt(Buffer, Interface, ProcessInput) == ERR_OK)
            return;
        IPDereferenceInterface(Interface->state);
    }
    pbuf_free(Buffer);
}

static VOID
Ready(PVOID Context)
{
    LibIP6ConfigInit();
    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
}

NTSTATUS
LibIPInitialize(VOID)
{
    KEVENT Event;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);
    tcpip_init(Ready, &Event);
    if (!NT_SUCCESS(LibWorkerStatus()))
        return LibWorkerStatus();
    return KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
}
