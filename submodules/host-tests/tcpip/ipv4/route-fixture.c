/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Share network interface and neighbor state between IPv4 routing tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

PIP_INTERFACE Loopback;
ULONGLONG TestClock;
ULONG Changes, Allocations;
BOOLEAN Fail;
NEIGHBOR_CACHE_ENTRY Hops[4];

PVOID TestAllocate(UINT Size)
{
    if (Fail) return NULL;
    Allocations++;
    return calloc(1, Size);
}

VOID TestFree(PVOID Pointer)
{
    ASSERT(Allocations && Pointer);
    Allocations--;
    free(Pointer);
}

BOOLEAN AddrIsEqual(PIP_ADDRESS A, PIP_ADDRESS B)
{
    return A->Address.IPv4Address == B->Address.IPv4Address;
}

BOOLEAN AddrIsUnspecified(PIP_ADDRESS A) { return !A->Address.IPv4Address; }
BOOLEAN IsInterfaceOperational(PIP_INTERFACE If) { return If->Registered && !If->Context; }
BOOLEAN IsInterfaceAddress(PIP_INTERFACE If, PIP_ADDRESS A) { return AddrIsEqual(&If->Unicast, A); }
BOOLEAN IsInterfaceBroadcast(PIP_INTERFACE If, PIP_ADDRESS A) { return A->Address.IPv4Address == MAXULONG; }
BOOLEAN IsInterfaceOnLink(PIP_INTERFACE If, PIP_ADDRESS A) { return FALSE; }
PIP_INTERFACE GetDefaultInterface(VOID) { return NULL; }
PIP_INTERFACE GetMulticastInterface(ULONG Selector) { return NULL; }
PIP_INTERFACE FindOnLinkInterface(PIP_ADDRESS A) { return NULL; }
LIST_ENTRY NetTableListHead;
KSPIN_LOCK NetTableListLock;
ULONG References;
BOOLEAN IPReferenceInterface(PIP_INTERFACE If)
{
    ASSERT(If);
    References++;
    return TRUE;
}

VOID IPDereferenceInterface(PIP_INTERFACE If) { ASSERT(If && References); References--; }
UINT AddrCountPrefixBits(PIP_ADDRESS Mask) { return 0; }
BOOLEAN HasPrefix(PIP_ADDRESS Address, PIP_ADDRESS Prefix, UINT Bits) { return FALSE; }
#include "source.h"

PIP_INTERFACE AddrLocateInterface(PIP_ADDRESS A) { return IPLocateUnicastInterface(A); }
VOID NBReferenceNeighbor(PNEIGHBOR_CACHE_ENTRY N) { ASSERT(N->RefCount > 0); N->RefCount++; }
VOID NBDereferenceNeighbor(PNEIGHBOR_CACHE_ENTRY N) { ASSERT(N->RefCount > 1); N->RefCount--; }

PNEIGHBOR_CACHE_ENTRY NBLocateNeighbor(PIP_ADDRESS Address, PIP_INTERFACE If)
{
    for (UINT i = 0; i < RTL_NUMBER_OF(Hops); i++)
    {
        if (If == Hops[i].Interface && AddrIsEqual(Address, &Hops[i].Address))
        {
            NBReferenceNeighbor(&Hops[i]);
            return &Hops[i];
        }
    }
    return NULL;
}

PNEIGHBOR_CACHE_ENTRY NBFindOrCreateNeighbor(PIP_INTERFACE If, PIP_ADDRESS A)
{
    return NBLocateNeighbor(A, If);
}

PNEIGHBOR_CACHE_ENTRY NBAddNeighbor(PIP_INTERFACE If, PIP_ADDRESS A, PVOID Mac, UINT Size, UCHAR State)
{
    return NBLocateNeighbor(A, If);
}
