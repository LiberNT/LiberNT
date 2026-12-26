/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later
 * PURPOSE:     Drive the real TCP/IP worker with a finite mailbox
 */

#include <assert.h>
#include <stddef.h>

#define LWIP_TCPIP_INPUT_BATCH 4
#define LWIP_TIMERS 1
#define LWIP_UNUSED_ARG(x) (void)(x)
#define LWIP_MARK_TCPIP_THREAD()
#define LOCK_TCPIP_CORE()
#define LWIP_TCPIP_THREAD_ALIVE()
#define LWIP_DEBUGF(level, args)
#define LWIP_ASSERT(s, x) assert(x)
#define SYS_MBOX_EMPTY 1
enum { TCPIP_MSG_INPKT, TCPIP_MSG_CALLBACK };
#define LWIP_HOOK_TCPIP_APPEND_INPUT LibIPAppendInput
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define ASSERT(x) assert(x)
#define ERR_OK 0
#define DISPATCH_LEVEL 2
#define KeGetCurrentIrql() 0
#define KeAcquireSpinLock(p,k) do { assert(!*(p)); *(k) = 0; *(p) = 1; } while (0)
#define KeReleaseSpinLock(p,k) do { assert(*(p) && !(k)); *(p) = 0; } while (0)

typedef int KIRQL;
struct netif { int index; };
struct pbuf { unsigned id, count, freed; };
typedef int (*netif_input_fn)(struct pbuf *, struct netif *);
struct tcpip_msg
{
    int type;
    struct
    {
        struct
        {
            struct pbuf *p;
            struct netif *netif;
            netif_input_fn input_fn;
            struct pbuf *pending[LWIP_TCPIP_INPUT_BATCH - 1];
            unsigned extra;
        } inp;
    } msg;
};
typedef struct
{
    int Lock;
    unsigned Head, Tail, Capacity;
    struct tcpip_msg *Messages[3];
} sys_mbox_t;

static void (*tcpip_init_done)(void *);
static void *tcpip_init_done_arg;
static struct tcpip_msg Queue[10];
static unsigned Next, Delivered, Waits, Deadline, Merged, Freed;
static int Join;
static int tcpip_mbox;

static unsigned sys_timeouts_sleeptime(void)
{
    return Next != Deadline;
}

static unsigned sys_arch_mbox_tryfetch(int *Box, void **Message)
{
    assert(Box == &tcpip_mbox);
    if (Next == sizeof(Queue) / sizeof(Queue[0]))
        return SYS_MBOX_EMPTY;
    *Message = &Queue[Next++];
    return 0;
}

#define TCPIP_MBOX_FETCH(box, slot) do { \
    if (sys_arch_mbox_tryfetch(box, slot) == SYS_MBOX_EMPTY) return; \
    ++Waits; \
} while (0)

static void tcpip_thread_handle_msg(struct tcpip_msg *Message)
{
    assert(Message == &Queue[Delivered]);
    Delivered += 1 + Merged;
    Merged = 0;
}

static int TryJoin(struct tcpip_msg *Head, struct pbuf *Tail)
{
    if (Head->msg.inp.p)
    {
        assert(Head->msg.inp.p->id < Tail->id);
        if (Tail->id == 1)
        {
            Tail->count++;
            return 1;
        }
        return 0;
    }
    assert(Head == &Queue[Delivered] && !Tail);
    assert(Head->type == TCPIP_MSG_INPKT && Queue[Delivered + Merged + 1].type == TCPIP_MSG_INPKT);
    if (Join)
        ++Merged;
    return Join;
}

#define LWIP_HOOK_TCPIP_MERGE_INPUT TryJoin
#define memp_free(pool, msg) do { assert((msg) == &Queue[Delivered + Merged]); ++Freed; } while (0)

#include "tcpip-thread.h"

static void Check(unsigned Due, unsigned Expected)
{
    Next = Delivered = Waits = Merged = Freed = 0;
    Deadline = Due;
    tcpip_thread(NULL);
    assert(Delivered == sizeof(Queue) / sizeof(Queue[0]));
    assert(Waits == Expected);
}

static unsigned Order;

static int ProcessInput(struct pbuf *Packet, struct netif *Interface)
{
    assert(Interface->index == 1);
    assert(Packet->id == Order);
    Packet->count++;
    Order += Order ? 1 : 2;
    return Packet->id == 2 ? -1 : ERR_OK;
}

static void pbuf_free(struct pbuf *Packet)
{
    assert(Packet->id == 2 && Packet->count == 1);
    Packet->freed++;
}

#include "tcpip-append.h"
#include "tcpip-dispatch.h"

static void CheckAppend(void)
{
    struct netif Link = {1}, Other = {2};
    struct pbuf Packets[5] = {{0}, {1}, {2}, {3}, {4}};
    struct tcpip_msg Msg = {0};
    sys_mbox_t Box = {0, 2, 0, 3, {NULL, NULL, &Msg}};

    Msg.type = TCPIP_MSG_CALLBACK;
    Msg.msg.inp.p = Packets;
    Msg.msg.inp.netif = &Link;
    Msg.msg.inp.input_fn = ProcessInput;
    assert(!LibIPAppendInput(&Box, &Link, &Packets[1], ProcessInput));
    Msg.type = TCPIP_MSG_INPKT;
    assert(!LibIPAppendInput(&Box, &Other, &Packets[1], ProcessInput));
    assert(!LibIPAppendInput(&Box, &Link, &Packets[1], NULL));
    assert(!Msg.msg.inp.extra);
    for (unsigned i = 1; i < LWIP_TCPIP_INPUT_BATCH; i++)
        assert(LibIPAppendInput(&Box, &Link, &Packets[i], ProcessInput));
    assert(!LibIPAppendInput(&Box, &Link, &Packets[4], ProcessInput));
    assert(Box.Head == 2 && Box.Tail == 0 && !Box.Lock && Msg.msg.inp.extra == 3);
    Box.Messages[2] = NULL;
    Box.Head = 0;
    assert(!LibIPAppendInput(&Box, &Link, &Packets[4], ProcessInput));
    tcpip_thread_input(&Msg);
    assert(Order == 4 && !Box.Lock);
    for (unsigned i = 0; i < RTL_NUMBER_OF(Packets); i++)
        assert(Packets[i].count == (i < 4) && Packets[i].freed == (i == 2));

    Msg.msg.inp.extra = 0;
    Box.Messages[0] = &Msg;
    Box.Tail = 1;
    assert(LibIPAppendInput(&Box, &Link, &Packets[4], ProcessInput));
    assert(Msg.msg.inp.pending[0] == &Packets[4] && !Box.Lock);
    Box.Messages[1] = &Msg;
    Box.Tail = 2;
    assert(!LibIPAppendInput(&Box, &Link, &Packets[4], ProcessInput));
    Box.Head = Box.Tail;
    assert(!LibIPAppendInput(&Box, &Link, &Packets[4], ProcessInput));
}

int main(void)
{
    CheckAppend();
    Check(0, 3);
    Check(1, 4);
    Queue[0].type = TCPIP_MSG_CALLBACK;
    Queue[2].type = TCPIP_MSG_CALLBACK;
    Check(0, 4);
    Check(5, 5);
    Join = 1;
    Check(5, 5);
    assert(Freed == 4);
    Check(0, 4);
    assert(Freed == 5);
    Queue[4].msg.inp.extra = 1;
    Check(0, 5);
    assert(Freed == 3);
    return 0;
}
