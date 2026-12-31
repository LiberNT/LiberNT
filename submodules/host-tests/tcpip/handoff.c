/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify queued input holds the interface through delivery and rollback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/lwip_glue/input.c"
#include <hostrt.h>

static unsigned Live, Active;
static BOOLEAN Reject, Removing;
static netif_input_fn Queued;
static struct pbuf *Packet;
static IP_INTERFACE State;

BOOLEAN LibTCPCoreHeld(void) { return TRUE; }
NTSTATUS LibWorkerStatus(VOID) { return STATUS_SUCCESS; }
VOID LibIP6ConfigInit(VOID) { }
void tcpip_init(tcpip_init_done_fn Done, void *Context) { Done(Context); }

BOOLEAN IPReferenceInterface(PIP_INTERFACE Interface)
{
    HOST_CHECK(Interface == &State);
    if (Removing)
        return FALSE;
    ++Active;
    return TRUE;
}

VOID IPDereferenceInterface(PIP_INTERFACE Interface)
{
    HOST_CHECK(Interface == &State && Active);
    --Active;
}

struct pbuf *pbuf_alloc(pbuf_layer Layer, u16_t Size, pbuf_type Type)
{
    struct pbuf *Buffer = calloc(1, sizeof(*Buffer) + Size);

    HOST_CHECK(Layer == PBUF_RAW && Type == PBUF_RAM && Size == 4);
    Buffer->payload = Buffer + 1;
    Buffer->len = Buffer->tot_len = Size;
    Buffer->ref = 1;
    ++Live;
    return Buffer;
}

err_t pbuf_take(struct pbuf *Buffer, const void *Data, u16_t Size)
{
    HOST_CHECK(Size <= Buffer->tot_len);
    memcpy(Buffer->payload, Data, Size);
    return ERR_OK;
}

u8_t pbuf_free(struct pbuf *Buffer)
{
    HOST_CHECK(Live);
    --Live;
    free(Buffer);
    return 1;
}

err_t ip_input(struct pbuf *Buffer, struct netif *Port)
{
    HOST_CHECK(Port->state == &State && Active);
    HOST_CHECK(Buffer->len == 4 && !memcmp(Buffer->payload, "test", 4));
    pbuf_free(Buffer);
    return ERR_OK;
}

err_t tcpip_inpkt(struct pbuf *Buffer, struct netif *Port, netif_input_fn Handle)
{
    if (Reject)
        return ERR_MEM;
    HOST_CHECK(!Queued);
    Queued = Handle;
    Packet = Buffer;
    return ERR_OK;
}

int main(void)
{
    static struct netif Port;

    Port.state = &State;
    HOST_CHECK(LibIPInitialize() == STATUS_SUCCESS);
    Reject = TRUE;
    LibIPInsertPacket(&Port, "test", 4);
    HOST_CHECK(!Live && !Active && !Queued);
    Reject = FALSE;
    LibIPInsertPacket(&Port, "test", 4);
    HOST_CHECK(Live == 1 && Queued);
    Removing = TRUE;
    HOST_CHECK(Active == 1);
    HOST_CHECK(Queued(Packet, &Port) == ERR_OK && !Live && !Active);
    Queued = NULL;
    LibIPInsertPacket(&Port, "test", 4);
    HOST_CHECK(!Live && !Active && !Queued);
    return HOST_CHECK_DONE();
}
