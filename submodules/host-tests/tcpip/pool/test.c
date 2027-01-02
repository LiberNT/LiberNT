/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check allocation failure, integer limits and network buffer lifetime
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* On x86 this includes the mm_malloc.h of the compiler, which calls malloc and free */
#include <intrin.h>

#define malloc NetAllocate
#define free NetFree
#define realloc NetResize
#define calloc NetAllocateZero
#include "drivers/network/tcpip/ip/lwip_glue/pool.c"
#undef malloc
#undef free
#undef realloc
#undef calloc
#include <hostrt.h>

#define Live (HostPoolAllocations - HostPoolFrees)
#define Hits (FullPackets.L.TotalAllocates - FullPackets.L.AllocateMisses + \
              ReceivePackets.L.TotalAllocates - ReceivePackets.L.AllocateMisses)

/* The next allocation from the pool fails. One that a list satisfies leaves this in force */
#define DenyNext() (HostPoolFailAfter = 0)

int main(void)
{
    UCHAR *Data, *Grown;
    PVOID Result;

    LibIPPoolInit();
    FullPackets.L.Depth = ReceivePackets.L.Depth = 1;
    Result = NetAllocate(SIZE_MAX);
    HOST_CHECK(!Result && !Live);
    Result = NetAllocateZero(SIZE_MAX / 2 + 1, 2);
    HOST_CHECK(!Result && !Live);
    Result = NetAllocateZero(SIZE_MAX / 2 + 2, 2);
    HOST_CHECK(!Result && !Live);
    Data = NetAllocateZero(8, 2);
    HOST_CHECK(Data && Live == 1 && (uintptr_t)Data % MEMORY_ALLOCATION_ALIGNMENT == 0);
    for (unsigned i = 0; i < 16; ++i)
    {
        HOST_CHECK(Data[i] == 0);
        Data[i] = (UCHAR)(i + 1);
    }
    DenyNext();
    Grown = NetResize(Data, 64);
    HOST_CHECK(!Grown && Live == 1 && Data[15] == 16);
    HostPoolFailAfter = -1;
    Grown = NetResize(Data, 64);
    HOST_CHECK(Grown && Live == 1);
    for (unsigned i = 0; i < 16; ++i)
        HOST_CHECK(Grown[i] == i + 1);
    Data = NetResize(Grown, 4);
    HOST_CHECK(Data && Data[3] == 4 && Live == 1);
    Result = NetResize(Data, 0);
    HOST_CHECK(!Live && !Result);
    NetFree(NULL);
    Data = NetAllocate(LWIP_LOOPBACK_MTU);
    HOST_CHECK(Data != NULL);
    memset(Data, 0x55, LWIP_LOOPBACK_MTU);
    NetFree(Data);
    Grown = NetAllocateZero(1, LWIP_LOOPBACK_MTU + 64);
    HOST_CHECK(Hits == 1 && Grown);
    for (unsigned i = 0; i < LWIP_LOOPBACK_MTU + 64; ++i)
        HOST_CHECK(!Grown[i]);
    DenyNext();
    HOST_CHECK(!NetAllocate(LWIP_LOOPBACK_MTU));
    DenyNext();
    HOST_CHECK(!NetResize(Grown, (size_t)2 * LWIP_LOOPBACK_MTU));
    HostPoolFailAfter = -1;
    NetFree(Grown);
    Result = NetAllocate((size_t)2 * LWIP_LOOPBACK_MTU);
    HOST_CHECK(Result && Hits == 1);
    NetFree(Result);
    /* A full Ethernet receive must be reusable even when a fresh pool
     * allocation fails. Its storage is separate from the loopback cache. */
    Data = NetAllocate(1500 + LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)));
    HOST_CHECK(Data);
    memset(Data, 0x7d, 1500);
    NetFree(Data);
    DenyNext();
    Grown = NetAllocateZero(1, 1500 + LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf)));
    HOST_CHECK(Grown && Hits == 2 && Live == 2);
    for (unsigned i = 0; i < 1500; ++i)
        HOST_CHECK(!Grown[i]);
    HOST_CHECK(!NetAllocate(1500 + LWIP_MEM_ALIGN_SIZE(sizeof(struct pbuf))));
    NetFree(Grown);
    DenyNext();
    HOST_CHECK(!NetAllocate(4096));
    HostPoolFailAfter = -1;
    LibIPPoolShutdown();
    HOST_CHECK(!Live);
    return HOST_CHECK_DONE();
}
