/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packets join the last queued message only when it is input for the same interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/lwip_glue/input.c"
#include <hostrt.h>

static struct pbuf Packets[LWIP_TCPIP_INPUT_BATCH + 1];
static struct netif Link, Other;
static struct tcpip_msg Message;
static sys_mbox_t Box;

static err_t OtherInput(struct pbuf *Packet, struct netif *Interface) { return ERR_OK; }

static void Queue(ULONG Capacity, ULONG Head, ULONG Tail)
{
    memset(&Box, 0, sizeof(Box));
    memset(&Message, 0, sizeof(Message));
    KeInitializeSpinLock(&Box.Lock);
    Box.Capacity = Capacity;
    Box.Head = Head;
    Box.Tail = Tail;
    Box.Messages[Tail ? Tail - 1 : Capacity - 1] = &Message;
    Message.type = TCPIP_MSG_INPKT;
    Message.msg.inp.p = &Packets[0];
    Message.msg.inp.netif = &Link;
    Message.msg.inp.input_fn = ProcessInput;
}

static int Append(struct pbuf *Packet)
{
    int Added = LibIPAppendInput(&Box, &Link, Packet, ProcessInput);

    HOST_CHECK(KeTestSpinLock(&Box.Lock) && KeGetCurrentIrql() == PASSIVE_LEVEL);
    return Added;
}

int main(void)
{
    ULONG Capacity = RTL_NUMBER_OF(Box.Messages), i;

    Queue(3, 2, 0);
    Message.type = TCPIP_MSG_CALLBACK;
    HOST_CHECK(!Append(&Packets[1]));
    Message.type = TCPIP_MSG_INPKT;
    HOST_CHECK(!LibIPAppendInput(&Box, &Other, &Packets[1], ProcessInput));
    HOST_CHECK(!LibIPAppendInput(&Box, &Link, &Packets[1], OtherInput));
    HOST_CHECK(!Message.msg.inp.extra);
    for (i = 1; i < LWIP_TCPIP_INPUT_BATCH; i++)
        HOST_CHECK(Append(&Packets[i]) && Message.msg.inp.pending[i - 1] == &Packets[i]);
    HOST_CHECK(!Append(&Packets[i]));
    HOST_CHECK(Box.Head == 2 && Box.Tail == 0 && Message.msg.inp.extra == LWIP_TCPIP_INPUT_BATCH - 1);

    Queue(3, 0, 0);
    HOST_CHECK(!Append(&Packets[1]));
    Queue(3, 0, 1);
    HOST_CHECK(Append(&Packets[1]) && Message.msg.inp.pending[0] == &Packets[1]);
    Queue(3, 0, 2);
    HOST_CHECK(!Append(&Packets[1]));

    /* A mailbox of the driver's size takes extra packets until a ring's worth can be waiting */
    Queue(Capacity, 0, Capacity / LWIP_TCPIP_INPUT_BATCH);
    HOST_CHECK(Append(&Packets[1]));
    Queue(Capacity, 0, Capacity / LWIP_TCPIP_INPUT_BATCH + 1);
    HOST_CHECK(!Append(&Packets[1]));
    Queue(Capacity, Capacity - 1, Capacity / LWIP_TCPIP_INPUT_BATCH - 1);
    HOST_CHECK(Append(&Packets[1]));
    Queue(Capacity, Capacity - 1, Capacity / LWIP_TCPIP_INPUT_BATCH);
    HOST_CHECK(!Append(&Packets[1]));
    return HOST_CHECK_DONE();
}
