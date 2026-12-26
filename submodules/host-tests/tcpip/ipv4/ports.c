/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify port reservation, bounded wrap and dual-stack exclusion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ports.h>

static UINT Live;
static BOOLEAN Deny;
static KSPIN_LOCK *Outer;

PVOID TestAllocate(UINT Size)
{
    if (Deny)
        return NULL;
    Live++;
    return calloc(1, Size);
}

VOID TestFree(PVOID Pointer)
{
    ASSERT(Pointer && Live);
    Live--;
    free(Pointer);
}

VOID KeAcquireSpinLock(PKSPIN_LOCK Lock, KIRQL *Irql)
{
    ASSERT(!Outer && !*Lock);
    Outer = Lock;
    *Lock = 1;
    *Irql = 0;
}

VOID KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK Lock)
{
    ASSERT(Outer && (uintptr_t)Outer < (uintptr_t)Lock && !*Lock);
    *Lock = 1;
}

VOID KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK Lock)
{
    ASSERT(Outer && Outer != Lock && *Lock);
    *Lock = 0;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL Irql)
{
    ASSERT(Outer == Lock && *Lock && !Irql);
    *Lock = 0;
    Outer = NULL;
}

int main(void)
{
    PORT_SET Set[2];
    ULONG Port, Ports[3];
    NTSTATUS Status;

    Deny = TRUE;
    Status = PortsStartup(&Set[0], 1, 65535);
    ASSERT(Status == STATUS_INSUFFICIENT_RESOURCES && !Live);
    Deny = FALSE;
    Status = PortsStartup(&Set[0], 1, 65535);
    ASSERT(NT_SUCCESS(Status));
    Status = PortsStartup(&Set[1], 29, 65507);
    ASSERT(NT_SUCCESS(Status) && Live == 2);
    Port = AllocatePort(&Set[0], 0);
    ASSERT(!Port);
    Port = AllocatePort(&Set[1], WH2N(28));
    ASSERT(!Port);
    Port = AllocatePort(&Set[1], WH2N(32));
    ASSERT(Port);
    Port = AllocatePort(&Set[1], WH2N(32));
    ASSERT(!Port);
    for (UINT i = 0; i < 3; i++)
    {
        Ports[i] = AllocatePortFromRangeExcluding(&Set[0], 30, 33, &Set[1]);
        ASSERT(Ports[i] == WH2N(30 + i + (i == 2)));
    }
    Port = AllocatePortFromRangeExcluding(&Set[1], 30, 33, &Set[0]);
    ASSERT(Port == MAXULONG);
    DeallocatePort(&Set[0], Ports[1]);
    Port = AllocatePortFromRangeExcluding(&Set[1], 30, 33, &Set[0]);
    ASSERT(Port == Ports[1]);
    Port = AllocatePortFromRange(&Set[0], 2, 1);
    ASSERT(Port == MAXULONG);
    for (UINT i = DYNAMIC_PORT_FIRST; i <= DYNAMIC_PORT_LAST; i++)
    {
        Port = AllocatePortFromRangeExcluding(&Set[i & 1], DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &Set[!(i & 1)]);
        ASSERT(Port == WH2N(i));
    }
    Port = AllocatePortFromRangeExcluding(&Set[1], DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &Set[0]);
    ASSERT(Port == MAXULONG);
    DeallocatePort(&Set[1], WH2N(65535));
    Port = AllocatePortFromRangeExcluding(&Set[0], DYNAMIC_PORT_FIRST, DYNAMIC_PORT_LAST, &Set[1]);
    ASSERT(Port == WH2N(65535));
    PortsShutdown(&Set[1]);
    PortsShutdown(&Set[0]);
    ASSERT(!Live && !Outer);
    puts("Port ranges, cross-family exclusion and exhaustion passed");
    return 0;
}
