/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify port reservation, bounded wrap and dual-stack exclusion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/tcpip/ip/stream/ports.c"
#include <hostrt.h>

#define Allocations (HostPoolAllocations - HostPoolFrees)

static PKSPIN_LOCK Outer;

/* The lock of the set at the lower address comes first */
KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock)
{
    HOST_CHECK(!Outer && !*Lock && KeGetCurrentIrql() == PASSIVE_LEVEL);
    Outer = Lock;
    *Lock = 1;
    return KfRaiseIrql(DISPATCH_LEVEL);
}

VOID NTAPI KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK Lock)
{
    HOST_CHECK(Outer && Outer < Lock && !*Lock && KeGetCurrentIrql() == DISPATCH_LEVEL);
    *Lock = 1;
}

VOID NTAPI KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK Lock)
{
    HOST_CHECK(Outer && Outer != Lock && *Lock);
    *Lock = 0;
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Irql)
{
    HOST_CHECK(Outer == Lock && *Lock && Irql == PASSIVE_LEVEL);
    *Lock = 0;
    Outer = NULL;
    KeLowerIrql(Irql);
}

int main(void)
{
    PORT_SET Set[2];
    ULONG Port, Ports[3];
    NTSTATUS Status;

    HostPoolFailAfter = 0;
    Status = PortsStartup(&Set[0], 1, 65535);
    HOST_CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !Allocations);
    Status = PortsStartup(&Set[0], 1, 65535);
    HOST_CHECK(NT_SUCCESS(Status));
    Status = PortsStartup(&Set[1], 29, 65507);
    HOST_CHECK(NT_SUCCESS(Status) && Allocations == 2);
    Port = AllocatePort(&Set[0], 0);
    HOST_CHECK(!Port);
    Port = AllocatePort(&Set[1], WH2N(28));
    HOST_CHECK(!Port);
    Port = AllocatePort(&Set[1], WH2N(32));
    HOST_CHECK(Port);
    Port = AllocatePort(&Set[1], WH2N(32));
    HOST_CHECK(!Port);
    for (UINT i = 0; i < 3; i++)
    {
        Ports[i] = AllocatePortFromRangeExcluding(&Set[0], 30, 33, &Set[1]);
        HOST_CHECK(Ports[i] == WH2N(30 + i + (i == 2)));
    }
    Port = AllocatePortFromRangeExcluding(&Set[1], 30, 33, &Set[0]);
    HOST_CHECK(Port == MAXULONG);
    DeallocatePort(&Set[0], Ports[1]);
    Port = AllocatePortFromRangeExcluding(&Set[1], 30, 33, &Set[0]);
    HOST_CHECK(Port == Ports[1]);
    Port = AllocatePortFromRange(&Set[0], 2, 1);
    HOST_CHECK(Port == MAXULONG);
    for (UINT i = DYNAMIC_PORT_FIRST; i <= DYNAMIC_PORT_LAST; i++)
    {
        Port = AllocatePortFromRangeExcluding(&Set[i & 1], DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &Set[!(i & 1)]);
        HOST_CHECK(Port == WH2N(i));
    }
    Port = AllocatePortFromRangeExcluding(&Set[1], DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &Set[0]);
    HOST_CHECK(Port == MAXULONG);
    DeallocatePort(&Set[1], WH2N(65535));
    Port = AllocatePortFromRangeExcluding(&Set[0], DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &Set[1]);
    HOST_CHECK(Port == WH2N(65535));
    PortsShutdown(&Set[1]);
    PortsShutdown(&Set[0]);
    HOST_CHECK(!Allocations && !Outer);
    return HOST_CHECK_DONE();
}
