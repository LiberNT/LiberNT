/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive the TCP/IP worker with a finite mailbox
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/lwip/src/api/tcpip.c"
#include <hostrt.h>
#include <setjmp.h>

enum { Messages = 2 * LWIP_TCPIP_INPUT_BATCH + 44 };

static struct tcpip_msg Queue[Messages];
static struct pbuf Packets[Messages], Extra[3];
static struct netif Link;
static unsigned Batch, Next, Delivered, Waits, Deadline, Merged, Freed, Refused;
static BOOLEAN Join;
static jmp_buf Empty;

void LibTCPLockCore(void) { }
void LibTCPUnlockCore(void) { }

u32_t sys_timeouts_sleeptime(void) { return Next != Deadline; }

u32_t sys_arch_mbox_tryfetch(sys_mbox_t *Box, void **Message)
{
    HOST_CHECK(Box == &tcpip_mbox);
    if (Next == Messages)
        return SYS_MBOX_EMPTY;
    HOST_CHECK(++Batch <= LWIP_TCPIP_INPUT_BATCH);
    *Message = &Queue[Next++];
    return 0;
}

void sys_check_timeouts(void) { Deadline = ~0U; }

u32_t sys_arch_mbox_fetch(sys_mbox_t *Box, void **Message, u32_t Timeout)
{
    HOST_CHECK(Timeout != 0);
    Batch = 0;
    if (sys_arch_mbox_tryfetch(Box, Message) == SYS_MBOX_EMPTY)
        longjmp(Empty, 1);
    Waits++;
    return 0;
}

/* A joined packet belongs to the first message of its run, which is the next one to be delivered */
int LibIPMergeInput(struct tcpip_msg *Head, struct pbuf *Packet)
{
    if (Packet >= Extra && Packet < Extra + RTL_NUMBER_OF(Extra))
        return Packet == &Extra[0];
    HOST_CHECK(Head == &Queue[Delivered] && Packet == &Packets[Delivered + Merged + 1]);
    if (Join)
        Merged++;
    return Join;
}

void memp_free(memp_t Pool, void *Message)
{
    if (Pool == MEMP_TCPIP_MSG_INPKT && Merged && Message == &Queue[Delivered + Merged])
        Freed++;
}

static err_t Input(struct pbuf *Packet, struct netif *Interface)
{
    HOST_CHECK(Interface == &Link && Packet == &Packets[Delivered]);
    Delivered += 1 + Merged;
    Merged = 0;
    return ERR_OK;
}

static void Call(void *Context)
{
    HOST_CHECK(Context == &Queue[Delivered] && !Merged);
    Delivered++;
}

static void SetCall(unsigned Index)
{
    Queue[Index].type = TCPIP_MSG_CALLBACK;
    Queue[Index].msg.cb.function = Call;
    Queue[Index].msg.cb.ctx = &Queue[Index];
}

static void Check(unsigned Due, unsigned Expected, unsigned Joined)
{
    Next = Delivered = Waits = Merged = Freed = 0;
    Deadline = Due;
    if (!setjmp(Empty))
        tcpip_thread(NULL);
    HOST_CHECK_MSG(Delivered == Messages, "%u of %u messages delivered", Delivered, Messages);
    HOST_CHECK_MSG(Waits == Expected, "%u waits instead of %u", Waits, Expected);
    HOST_CHECK_MSG(Freed == Joined, "%u messages joined instead of %u", Freed, Joined);
}

static unsigned Order;

static err_t InputBatch(struct pbuf *Packet, struct netif *Interface)
{
    static struct pbuf *const Expected[] = { &Packets[0], &Extra[1], &Extra[2] };

    HOST_CHECK(Interface == &Link && Order < RTL_NUMBER_OF(Expected) && Packet == Expected[Order]);
    return Order++ == 1 ? ERR_MEM : ERR_OK;
}

u8_t pbuf_free(struct pbuf *Packet)
{
    HOST_CHECK(Packet == &Extra[1] && Order == 2);
    Refused++;
    return 1;
}

/* One message with several packets: a joined one is not delivered on its own, a refused one is freed */
static void CheckBatch(void)
{
    struct tcpip_msg Message = {0};
    unsigned i;

    Message.type = TCPIP_MSG_INPKT;
    Message.msg.inp.p = &Packets[0];
    Message.msg.inp.netif = &Link;
    Message.msg.inp.input_fn = InputBatch;
    for (i = 0; i < RTL_NUMBER_OF(Extra); i++)
        Message.msg.inp.pending[i] = &Extra[i];
    Message.msg.inp.extra = RTL_NUMBER_OF(Extra);
    tcpip_thread_input(&Message);
    HOST_CHECK(Order == 3 && Refused == 1);
}

int main(void)
{
    unsigned i;

    for (i = 0; i < Messages; i++)
    {
        Queue[i].type = TCPIP_MSG_INPKT;
        Queue[i].msg.inp.p = &Packets[i];
        Queue[i].msg.inp.netif = &Link;
        Queue[i].msg.inp.input_fn = Input;
    }
    CheckBatch();
    Check(0, 3, 0);
    Check(1, 4, 0);
    SetCall(0);
    SetCall(2);
    Check(0, 5, 0);
    Check(5, 6, 0);
    Join = TRUE;
    Check(5, 6, 1 + 2 * (LWIP_TCPIP_INPUT_BATCH - 1) + 38);
    Check(0, 5, 2 * (LWIP_TCPIP_INPUT_BATCH - 1) + 40);
    return HOST_CHECK_DONE();
}
