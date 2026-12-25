/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Manage per-adapter multicast MAC filters for IPv4 and IPv6
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static NDIS_STATUS
ApplyMulticastListLocked(PLAN_ADAPTER Adapter, const UCHAR *Address, BOOLEAN Add)
{
    UCHAR List[LAN_MAX_MULTICAST][IEEE_802_ADDR_LENGTH];
    ULONG Count = Adapter->MulticastCount;
    ULONG NewCount, Index;
    NDIS_STATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(KeReadStateMutex(&Adapter->MulticastMutex) == 0);
    ASSERT(Count <= RTL_NUMBER_OF(List));
    for (Index = 0; Index < Count; ++Index)
    {
        ASSERT(Adapter->MulticastRefs[Index] != 0);
        if (RtlEqualMemory(Adapter->MulticastList[Index], Address, sizeof(List[0])))
            break;
    }
    if (Add)
    {
        if (Index != Count)
        {
            if (Adapter->MulticastRefs[Index] == MAXULONG)
                return NDIS_STATUS_RESOURCES;
            ++Adapter->MulticastRefs[Index];
            return NDIS_STATUS_SUCCESS;
        }
        if (Count == RTL_NUMBER_OF(List))
            return NDIS_STATUS_MULTICAST_FULL;
        RtlCopyMemory(List, Adapter->MulticastList, Count * sizeof(List[0]));
        RtlCopyMemory(List[Index], Address, sizeof(List[0]));
        NewCount = Count + 1;
    }
    else
    {
        if (Index == Count)
            return NDIS_STATUS_SUCCESS;
        if (Adapter->MulticastRefs[Index] > 1)
        {
            --Adapter->MulticastRefs[Index];
            return NDIS_STATUS_SUCCESS;
        }
        NewCount = Count - 1;
        RtlCopyMemory(List, Adapter->MulticastList, NewCount * sizeof(List[0]));
        if (Index != NewCount)
            RtlCopyMemory(List[Index], Adapter->MulticastList[NewCount], sizeof(List[0]));
    }

    ASSERT(NewCount <= RTL_NUMBER_OF(List));
    Status = NDISCall(Adapter, NdisRequestSetInformation, OID_802_3_MULTICAST_LIST, List, NewCount * sizeof(List[0]));
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;

    if (Add)
        Adapter->MulticastRefs[Index] = 1;
    else
    {
        Adapter->MulticastRefs[Index] = Adapter->MulticastRefs[NewCount];
        Adapter->MulticastRefs[NewCount] = 0;
    }
    RtlCopyMemory(Adapter->MulticastList, List, NewCount * sizeof(List[0]));
    Adapter->MulticastCount = NewCount;
    return NDIS_STATUS_SUCCESS;
}

NDIS_STATUS
LANUpdateMulticastList(PVOID Context, const UCHAR *Address, BOOLEAN Add)
{
    PLAN_ADAPTER Adapter = Context;
    NDIS_STATUS Status;
    NTSTATUS Wait;
    KIRQL Irql;
    LONG Previous;

    ASSERT(Address != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    if (!Adapter || Adapter->Media != NdisMedium802_3)
        return NDIS_STATUS_NOT_SUPPORTED;

    KeAcquireSpinLock(&Adapter->Lock, &Irql);
    if (!Adapter->MulticastReady)
    {
        KeInitializeMutex(&Adapter->MulticastMutex, 0);
        Adapter->MulticastReady = TRUE;
    }
    KeReleaseSpinLock(&Adapter->Lock, Irql);

    Wait = KeWaitForSingleObject(&Adapter->MulticastMutex, Executive, KernelMode, FALSE, NULL);
    ASSERT(Wait == STATUS_SUCCESS);
    if (!NT_SUCCESS(Wait))
        return NDIS_STATUS_FAILURE;
    Status = ApplyMulticastListLocked(Adapter, Address, Add);
    Previous = KeReleaseMutex(&Adapter->MulticastMutex, FALSE);
    ASSERT(Previous == 0);
    return Status;
}
