/*
 * COPYRIGHT:   See COPYING in the top level directory
 * PROJECT:     ReactOS TCP/IP protocol driver
 * FILE:        network/receive.c
 * PURPOSE:     Internet Protocol receive routines
 * PROGRAMMERS: Casper S. Hornstrup (chorns@users.sourceforge.net)
 * NOTES:       The IP datagram reassembly algorithm is taken from
 *              from RFC 815
 * REVISIONS:
 *   CSH 01/08-2000 Created
 */

#include "precomp.h"

#include <icmp.h>

LIST_ENTRY ReassemblyListHead;
KSPIN_LOCK ReassemblyListLock;
NPAGED_LOOKASIDE_LIST IPDRList;
NPAGED_LOOKASIDE_LIST IPHoleList;
ULONGLONG ReassemblyLimit;
static volatile LONG64 ReassemblyBytes;

PIPDATAGRAM_HOLE CreateHoleDescriptor(
  ULONG First,
  ULONG Last)
/*
 * FUNCTION: Returns a pointer to a IP datagram hole descriptor
 * ARGUMENTS:
 *     First = Offset of first octet of the hole
 *     Last  = Offset of last octet of the hole
 * RETURNS:
 *     Pointer to descriptor, NULL if there was not enough free
 *     resources
 */
{
	PIPDATAGRAM_HOLE Hole;

	TI_DbgPrint(DEBUG_IP, ("Called. First (%d)  Last (%d).\n", First, Last));

	Hole = ExAllocateFromNPagedLookasideList(&IPHoleList);
	if (!Hole) {
	    TI_DbgPrint(MIN_TRACE, ("Insufficient resources.\n"));
	    return NULL;
	}

	Hole->First = First;
	Hole->Last  = Last;

	TI_DbgPrint(DEBUG_IP, ("Returning hole descriptor at (0x%X).\n", Hole));

	return Hole;
}


VOID FreeIPDR(
  PIPDATAGRAM_REASSEMBLY IPDR)
/*
 * FUNCTION: Frees an IP datagram reassembly structure
 * ARGUMENTS:
 *     IPDR = Pointer to IP datagram reassembly structure
 */
{
  PLIST_ENTRY CurrentEntry;
  PLIST_ENTRY NextEntry;
  PIPDATAGRAM_HOLE CurrentH;
  PIP_FRAGMENT CurrentF;
  LONG64 Remaining;

  TI_DbgPrint(DEBUG_IP, ("Freeing IP datagram reassembly descriptor (0x%X).\n", IPDR));

  Remaining = InterlockedExchangeAdd64(&ReassemblyBytes, -(LONG64)IPDR->Bytes) - (LONG64)IPDR->Bytes;
  ASSERT(Remaining >= 0);
  UNREFERENCED_PARAMETER(Remaining);

  while (!IsListEmpty(&IPDR->OutOfOrderListHead)) {
    CurrentEntry = RemoveHeadList(&IPDR->OutOfOrderListHead);
    InsertTailList(&IPDR->FragmentListHead, CurrentEntry);
  }

  /* Free all descriptors */
  CurrentEntry = IPDR->HoleListHead.Flink;
  while (CurrentEntry != &IPDR->HoleListHead) {
    NextEntry = CurrentEntry->Flink;
	  CurrentH = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_HOLE, ListEntry);
    /* Unlink it from the list */
    RemoveEntryList(CurrentEntry);

    TI_DbgPrint(DEBUG_IP, ("Freeing hole descriptor at (0x%X).\n", CurrentH));

    /* And free the hole descriptor */
    ExFreeToNPagedLookasideList(&IPHoleList, CurrentH);

    CurrentEntry = NextEntry;
  }

  /* Free all fragments */
  CurrentEntry = IPDR->FragmentListHead.Flink;
  while (CurrentEntry != &IPDR->FragmentListHead) {
    NextEntry = CurrentEntry->Flink;
	  CurrentF = CONTAINING_RECORD(CurrentEntry, IP_FRAGMENT, ListEntry);
    /* Unlink it from the list */
    RemoveEntryList(CurrentEntry);

    TI_DbgPrint(DEBUG_IP, ("Freeing fragment at (0x%X).\n", CurrentF));

    /* And free the fragment descriptor */
    ExFreePoolWithTag(CurrentF, DATAGRAM_FRAGMENT_TAG);
    CurrentEntry = NextEntry;
  }

  if (IPDR->IPv4Header)
  {
      TI_DbgPrint(DEBUG_IP, ("Freeing IPDR header at (0x%X).\n", IPDR->IPv4Header));
      ExFreePoolWithTag(IPDR->IPv4Header, PACKET_BUFFER_TAG);
  }

  TI_DbgPrint(DEBUG_IP, ("Freeing IPDR data at (0x%X).\n", IPDR));

  ExFreeToNPagedLookasideList(&IPDRList, IPDR);
}


VOID DereferenceIPDR(
  PIPDATAGRAM_REASSEMBLY IPDR)
{
  ASSERT(IPDR->RefCount > 0);

  if (InterlockedDecrement(&IPDR->RefCount) == 0)
    FreeIPDR(IPDR);
}


BOOLEAN RemoveIPDR(
  PIPDATAGRAM_REASSEMBLY IPDR)
{
  KIRQL OldIrql;
  BOOLEAN Removed = FALSE;

  TcpipAcquireSpinLock(&ReassemblyListLock, &OldIrql);
  TcpipAcquireSpinLockAtDpcLevel(&IPDR->Lock);

  if (!IPDR->Removed)
  {
    RemoveEntryList(&IPDR->ListEntry);
    IPDR->Removed = TRUE;
    Removed = TRUE;
  }

  TcpipReleaseSpinLockFromDpcLevel(&IPDR->Lock);
  TcpipReleaseSpinLock(&ReassemblyListLock, OldIrql);

  if (Removed)
    DereferenceIPDR(IPDR);

  return Removed;
}


static PIPDATAGRAM_REASSEMBLY FindReassemblyInfo(
  PIP_PACKET IPPacket)
/*
 * FUNCTION: Returns a pointer to an IP datagram reassembly structure
 * ARGUMENTS:
 *     IPPacket = Pointer to IP packet
 * NOTES:
 *     A datagram is identified by four paramters, which are
 *     Source and destination address, protocol number and
 *     identification number
 */
{
  PLIST_ENTRY CurrentEntry;
  PIPDATAGRAM_REASSEMBLY Current;
  PIPv4_HEADER Header = (PIPv4_HEADER)IPPacket->Header;

  /* FIXME: Assume IPv4 */

  CurrentEntry = ReassemblyListHead.Flink;
  while (CurrentEntry != &ReassemblyListHead) {
	  Current = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_REASSEMBLY, ListEntry);
	    if (AddrIsEqual(&IPPacket->SrcAddr, &Current->SrcAddr) &&
	      (Header->Id == Current->Id) &&
	      (Header->Protocol == Current->Protocol) &&
	      (AddrIsEqual(&IPPacket->DstAddr, &Current->DstAddr))) {
      return Current;
    }
    CurrentEntry = CurrentEntry->Flink;
  }

  return NULL;
}


PIPDATAGRAM_REASSEMBLY GetReassemblyInfo(
  PIP_PACKET IPPacket,
  PKIRQL OldIrql)
{
  PIPDATAGRAM_REASSEMBLY IPDR;

  TI_DbgPrint(DEBUG_IP, ("Searching for IPDR for IP packet at (0x%X).\n", IPPacket));

  TcpipAcquireSpinLock(&ReassemblyListLock, OldIrql);
  IPDR = FindReassemblyInfo(IPPacket);

  if (IPDR)
  {
    ASSERT(!IPDR->Removed);
    InterlockedIncrement(&IPDR->RefCount);
    TcpipAcquireSpinLockAtDpcLevel(&IPDR->Lock);
    TcpipReleaseSpinLockFromDpcLevel(&ReassemblyListLock);
    return IPDR;
  }

  TcpipReleaseSpinLock(&ReassemblyListLock, *OldIrql);
  return NULL;
}


BOOLEAN
ReassembleDatagram(
  PIP_PACKET             IPPacket,
  PIPDATAGRAM_REASSEMBLY IPDR)
/*
 * FUNCTION: Reassembles an IP datagram
 * ARGUMENTS:
 *     IPDR = Pointer to IP datagram reassembly structure
 * NOTES:
 *     This routine concatenates fragments into a complete IP datagram.
 *     The lock is held when this routine is called
 * RETURNS:
 *     Pointer to IP packet, NULL if there was not enough free resources
 * NOTES:
 *     At this point, header is expected to point to the IP header
 */
{
  PLIST_ENTRY CurrentEntry;
  PIP_FRAGMENT Fragment;
  PIPv4_HEADER Header;
  PCHAR Data;

  PAGED_CODE();

  TI_DbgPrint(DEBUG_IP, ("Reassembling datagram from IPDR at (0x%X).\n", IPDR));
  TI_DbgPrint(DEBUG_IP, ("IPDR->HeaderSize = %d\n", IPDR->HeaderSize));
  TI_DbgPrint(DEBUG_IP, ("IPDR->DataSize = %d\n", IPDR->DataSize));

  IPPacket->TotalSize  = IPDR->HeaderSize + IPDR->DataSize;
  IPPacket->HeaderSize = IPDR->HeaderSize;
  IPPacket->LargestFragment = IPDR->LargestFragment;

  RtlCopyMemory(&IPPacket->SrcAddr, &IPDR->SrcAddr, sizeof(IP_ADDRESS));
  RtlCopyMemory(&IPPacket->DstAddr, &IPDR->DstAddr, sizeof(IP_ADDRESS));

  /* Allocate space for full IP datagram */
  IPPacket->Header = ExAllocatePoolWithTag(NonPagedPool, IPPacket->TotalSize, PACKET_BUFFER_TAG);
  if (!IPPacket->Header) {
    TI_DbgPrint(MIN_TRACE, ("Insufficient resources.\n"));
    (*IPPacket->Free)(IPPacket);
    return FALSE;
  }
  IPPacket->MappedHeader = FALSE;

  /* Copy the header into the buffer */
  RtlCopyMemory(IPPacket->Header, IPDR->IPv4Header, IPDR->HeaderSize);

  /* It is the header of the first fragment: let it describe the whole datagram */
  Header = IPPacket->Header;
  Header->TotalLength = WH2N((USHORT)IPPacket->TotalSize);
  Header->FlagsFragOfs &= ~WH2N(IPv4_FRAGOFS_MASK | IPv4_MF_MASK);
  Header->Checksum = 0;
  Header->Checksum = (USHORT)IPv4Checksum(Header, IPPacket->HeaderSize, 0);

  Data = (PVOID)((ULONG_PTR)IPPacket->Header + IPDR->HeaderSize);
  IPPacket->Data = Data;

  /* Copy data from all fragments into buffer */
  CurrentEntry = IPDR->FragmentListHead.Flink;
  while (CurrentEntry != &IPDR->FragmentListHead) {
    Fragment = CONTAINING_RECORD(CurrentEntry, IP_FRAGMENT, ListEntry);

    /* Copy fragment data into datagram buffer */
    RtlCopyMemory(Data + Fragment->Offset, Fragment->Data, Fragment->Size);

    CurrentEntry = CurrentEntry->Flink;
  }

  return TRUE;
}


static inline VOID Cleanup(
  PKSPIN_LOCK Lock,
  KIRQL OldIrql,
  PIPDATAGRAM_REASSEMBLY IPDR)
/*
 * FUNCTION: Performs cleaning operations on errors
 * ARGUMENTS:
 *     Lock     = Pointer to spin lock to be released
 *     OldIrql  = Value of IRQL when spin lock was acquired
 *     IPDR     = Pointer to IP datagram reassembly structure to free
 *     Buffer   = Optional pointer to a buffer to free
 */
{
  TI_DbgPrint(MIN_TRACE, ("Insufficient resources.\n"));

  TcpipReleaseSpinLock(Lock, OldIrql);
  RemoveIPDR(IPDR);
  DereferenceIPDR(IPDR);
}


VOID ProcessFragment(
  PIP_INTERFACE IF,
  PIP_PACKET IPPacket)
/*
 * FUNCTION: Processes an IP datagram or fragment
 * ARGUMENTS:
 *     IF       = Pointer to IP interface packet was receive on
 *     IPPacket = Pointer to IP packet
 * NOTES:
 *     This routine reassembles fragments and, if a whole datagram can
 *     be assembled, passes the datagram on to the IP protocol dispatcher
 */
{
  BOOLEAN Forward;
  KIRQL OldIrql;
  PIPDATAGRAM_REASSEMBLY IPDR;
  PLIST_ENTRY CurrentEntry, NextEntry;
  PIPDATAGRAM_HOLE Hole, NewHole;
  ULONG FragFirst;
  ULONG FragEnd;
  ULONG FragSize;
  BOOLEAN MoreFragments;
  BOOLEAN Overlap;
  BOOLEAN Contained;
  PIPv4_HEADER IPv4Header, DatagramHeader;
  IP_PACKET Datagram;
  PIP_FRAGMENT Fragment;
  BOOLEAN Success;
  PIPDATAGRAM_REASSEMBLY NewIPDR;
  ULONGLONG Charge;
  BOOLEAN PastPrefix;

  /* FIXME: Assume IPv4 */

  IPv4Header = (PIPv4_HEADER)IPPacket->Header;
  FragFirst = (WN2H(IPv4Header->FlagsFragOfs) & IPv4_FRAGOFS_MASK) << 3;
  MoreFragments = (WN2H(IPv4Header->FlagsFragOfs) & IPv4_MF_MASK) > 0;
  FragSize = IPPacket->TotalSize - IPPacket->HeaderSize;
  FragEnd = FragFirst + FragSize;

  if (MoreFragments && (FragSize == 0 || (FragSize & 7)))
      return;

  if (IPPacket->HeaderSize + FragEnd > 65535)
      return;

  Charge = FIELD_OFFSET(IP_FRAGMENT, Data) + (ULONGLONG)FragSize;
  if ((ULONGLONG)InterlockedCompareExchange64(&ReassemblyBytes, 0, 0) >= ReassemblyLimit)
      return;

  /* Check if we already have an reassembly structure for this datagram */
  IPDR = GetReassemblyInfo(IPPacket, &OldIrql);
  if (IPDR) {
    TI_DbgPrint(DEBUG_IP, ("Continueing assembly.\n"));
    /* Reset the timeout since we received a fragment */
    IPDR->TimeoutCount = 0;
  } else {
    TI_DbgPrint(DEBUG_IP, ("Starting new assembly.\n"));

    /* We don't have a reassembly structure, create one */
    NewIPDR = ExAllocateFromNPagedLookasideList(&IPDRList);
    if (!NewIPDR)
      /* We don't have the resources to process this packet, discard it */
      return;

    RtlZeroMemory(NewIPDR, sizeof(*NewIPDR));

    /* Create a descriptor spanning from zero to infinity.
       Actually, we use a value slightly greater than the
       maximum number of octets an IP datagram can contain */
    Hole = CreateHoleDescriptor(0, 65536);
    if (!Hole) {
      /* We don't have the resources to process this packet, discard it */
      ExFreeToNPagedLookasideList(&IPDRList, NewIPDR);
      return;
    }
    AddrInitIPv4(&NewIPDR->SrcAddr, IPv4Header->SrcAddr);
    AddrInitIPv4(&NewIPDR->DstAddr, IPv4Header->DstAddr);
    NewIPDR->Id = IPv4Header->Id;
    NewIPDR->Protocol = IPv4Header->Protocol;
    InitializeListHead(&NewIPDR->FragmentListHead);
    InitializeListHead(&NewIPDR->OutOfOrderListHead);
    InitializeListHead(&NewIPDR->HoleListHead);
    InsertTailList(&NewIPDR->HoleListHead, &Hole->ListEntry);
    TcpipInitializeSpinLock(&NewIPDR->Lock);

    TcpipAcquireSpinLock(&ReassemblyListLock, &OldIrql);
    IPDR = FindReassemblyInfo(IPPacket);
    if (IPDR)
    {
      ASSERT(!IPDR->Removed);
      InterlockedIncrement(&IPDR->RefCount);
      TcpipAcquireSpinLockAtDpcLevel(&IPDR->Lock);
      TcpipReleaseSpinLockFromDpcLevel(&ReassemblyListLock);
      FreeIPDR(NewIPDR);
      IPDR->TimeoutCount = 0;
    }
    else
    {
      IPDR = NewIPDR;
      IPDR->RefCount = 2;
      TcpipAcquireSpinLockAtDpcLevel(&IPDR->Lock);
      InsertTailList(&ReassemblyListHead, &IPDR->ListEntry);
      TcpipReleaseSpinLockFromDpcLevel(&ReassemblyListLock);
    }
  }

  if (IPDR->DataSize != 0 &&
      (FragEnd > IPDR->DataSize || (!MoreFragments && FragEnd != IPDR->DataSize)))
    goto Discard;

  if (!MoreFragments && IPDR->DataSize == 0) {
    for (CurrentEntry = IPDR->FragmentListHead.Flink;
         CurrentEntry != &IPDR->FragmentListHead;
         CurrentEntry = CurrentEntry->Flink) {
      Fragment = CONTAINING_RECORD(CurrentEntry, IP_FRAGMENT, ListEntry);
      if (Fragment->Offset + Fragment->Size > FragEnd)
        goto Discard;
    }
    for (CurrentEntry = IPDR->OutOfOrderListHead.Flink;
         CurrentEntry != &IPDR->OutOfOrderListHead;
         CurrentEntry = CurrentEntry->Flink) {
      Fragment = CONTAINING_RECORD(CurrentEntry, IP_FRAGMENT, ListEntry);
      if (Fragment->Offset + Fragment->Size > FragEnd)
        goto Discard;
    }

    IPDR->DataSize = FragEnd;
  }

  IPDR->LargestFragment = max(IPDR->LargestFragment, IPPacket->TotalSize);

  Overlap = FALSE;
  Contained = FALSE;
  for (CurrentEntry = IPDR->HoleListHead.Flink;
       CurrentEntry != &IPDR->HoleListHead;
       CurrentEntry = CurrentEntry->Flink) {
    Hole = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_HOLE, ListEntry);
    if (FragFirst <= Hole->Last && FragEnd > Hole->First) {
      Overlap = TRUE;
      if (FragFirst >= Hole->First && FragEnd <= Hole->Last + 1)
        Contained = TRUE;
    }
  }

  if (Overlap && !Contained)
    goto Discard;

  ASSERT(!Overlap || FragFirst >= IPDR->PrefixEnd);
  PastPrefix = FragFirst > IPDR->PrefixEnd;
  if (Overlap && FragSize != 0 && PastPrefix &&
      IPDR->OutOfOrderCount >= MAX_OUT_OF_ORDER_FRAGMENTS)
    goto Discard;

  Overlap = FALSE;
  CurrentEntry = IPDR->HoleListHead.Flink;
  while (CurrentEntry != &IPDR->HoleListHead) {
    NextEntry = CurrentEntry->Flink;
    Hole = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_HOLE, ListEntry);

    TI_DbgPrint(DEBUG_IP, ("Comparing Fragment (%d,%d) to Hole (%d,%d).\n",
      FragFirst, FragEnd, Hole->First, Hole->Last));

    if (!MoreFragments && Hole->First >= FragEnd) {
      RemoveEntryList(CurrentEntry);
      ExFreeToNPagedLookasideList(&IPHoleList, Hole);
      CurrentEntry = NextEntry;
      continue;
    }

    if ((FragFirst > Hole->Last) || (FragEnd <= Hole->First)) {
      TI_DbgPrint(MID_TRACE, ("No overlap.\n"));
      /* The fragment does not overlap with the hole, try next
         descriptor in the list */

      CurrentEntry = NextEntry;
      continue;
    }

    /* The fragment overlap with the hole, unlink the descriptor */
    Overlap = TRUE;
    RemoveEntryList(CurrentEntry);

    if (FragFirst > Hole->First) {
      NewHole = CreateHoleDescriptor(Hole->First, FragFirst - 1);
      if (!NewHole) {
        /* We don't have the resources to process this packet, discard it */
        ExFreeToNPagedLookasideList(&IPHoleList, Hole);
        Cleanup(&IPDR->Lock, OldIrql, IPDR);
        return;
      }

      /* Put the new descriptor in the list */
      InsertTailList(NextEntry, &NewHole->ListEntry);
    }

    if (MoreFragments && (FragEnd <= Hole->Last)) {
      NewHole = CreateHoleDescriptor(FragEnd, Hole->Last);
      if (!NewHole) {
        /* We don't have the resources to process this packet, discard it */
        ExFreeToNPagedLookasideList(&IPHoleList, Hole);
        Cleanup(&IPDR->Lock, OldIrql, IPDR);
        return;
      }

      /* Put the new hole descriptor in the list */
      InsertTailList(NextEntry, &NewHole->ListEntry);
    }

    ExFreeToNPagedLookasideList(&IPHoleList, Hole);
    CurrentEntry = NextEntry;
  }

  /* If this is the first fragment, save the IP header */
  if (FragFirst == 0 && !IPDR->IPv4Header) {
    IPDR->IPv4Header = ExAllocatePoolWithTag(NonPagedPool,
                                             IPPacket->HeaderSize,
                                             PACKET_BUFFER_TAG);
    if (!IPDR->IPv4Header)
    {
      Cleanup(&IPDR->Lock, OldIrql, IPDR);
      return;
    }

    RtlCopyMemory(IPDR->IPv4Header, IPPacket->Header, IPPacket->HeaderSize);
    IPDR->HeaderSize = IPPacket->HeaderSize;

    TI_DbgPrint(DEBUG_IP, ("First fragment found. Header buffer is at (0x%X). "
                           "Header size is (%d).\n", &IPDR->IPv4Header, IPPacket->HeaderSize));
  }

  if (Overlap && FragSize != 0) {
    /* Create a buffer, copy the data into it and put it
       in the fragment list */

    Fragment = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)Charge, DATAGRAM_FRAGMENT_TAG);
    if (!Fragment) {
      /* We don't have the resources to process this packet, discard it */
      Cleanup(&IPDR->Lock, OldIrql, IPDR);
      return;
    }

    TI_DbgPrint(DEBUG_IP, ("Fragment descriptor allocated at (0x%X).\n", Fragment));

    Fragment->Size = FragSize;
    Fragment->Offset = FragFirst;
    if (CopyPacketToBuffer((PCHAR)Fragment->Data,
                           IPPacket->NdisPacket,
                           IPPacket->Position + IPPacket->HeaderSize,
                           FragSize) != FragSize) {
      ExFreePoolWithTag(Fragment, DATAGRAM_FRAGMENT_TAG);
      Cleanup(&IPDR->Lock, OldIrql, IPDR);
      return;
    }

    IPDR->Bytes += Charge;
    InterlockedExchangeAdd64(&ReassemblyBytes, (LONG64)Charge);

    /* Put the fragment in the list */
    if (PastPrefix) {
      InsertTailList(&IPDR->OutOfOrderListHead, &Fragment->ListEntry);
      IPDR->OutOfOrderCount++;
      ASSERT(IPDR->OutOfOrderCount <= MAX_OUT_OF_ORDER_FRAGMENTS);
    } else {
      InsertTailList(&IPDR->FragmentListHead, &Fragment->ListEntry);
    }
  }

  if (Overlap || !MoreFragments) {
    IPDR->PrefixEnd = IsListEmpty(&IPDR->HoleListHead) ?
        MAXUINT : CONTAINING_RECORD(IPDR->HoleListHead.Flink, IPDATAGRAM_HOLE, ListEntry)->First;
    CurrentEntry = IPDR->OutOfOrderListHead.Flink;
    while (CurrentEntry != &IPDR->OutOfOrderListHead) {
      NextEntry = CurrentEntry->Flink;
      Fragment = CONTAINING_RECORD(CurrentEntry, IP_FRAGMENT, ListEntry);
      if (Fragment->Offset < IPDR->PrefixEnd) {
        RemoveEntryList(CurrentEntry);
        InsertTailList(&IPDR->FragmentListHead, CurrentEntry);
        ASSERT(IPDR->OutOfOrderCount > 0);
        IPDR->OutOfOrderCount--;
      }
      CurrentEntry = NextEntry;
    }
  }

  TI_DbgPrint(DEBUG_IP, ("Done searching for hole descriptor.\n"));

  if (IsListEmpty(&IPDR->HoleListHead)) {
    /* Hole list is empty which means a complete datagram can be assembled.
       Assemble the datagram and pass it to an upper layer protocol */
    ASSERT(IsListEmpty(&IPDR->OutOfOrderListHead) && IPDR->OutOfOrderCount == 0);

    TcpipReleaseSpinLock(&IPDR->Lock, OldIrql);

    if (!RemoveIPDR(IPDR))
    {
      DereferenceIPDR(IPDR);
      return;
    }

    if (IPDR->DataSize > 65535 - IPDR->HeaderSize)
    {
      DereferenceIPDR(IPDR);
      return;
    }

    /* FIXME: Assumes IPv4 */
    IPInitializePacket(&Datagram, IP_ADDRESS_V4);

    Success = ReassembleDatagram(&Datagram, IPDR);

    DereferenceIPDR(IPDR);

    if (!Success)
      /* Not enough free resources, discard the packet */
      return;

    DISPLAY_IP_PACKET(&Datagram);

    /* Give the packet to the protocol dispatcher */
    if (IPv4AcceptDestination(IF, &Datagram.DstAddr, &Forward))
    {
        /* Windows gives the receiver no flags of a datagram that came in fragments */
        DatagramHeader = Datagram.Header;
        DatagramHeader->FlagsFragOfs = 0;
        DatagramHeader->Checksum = 0;
        DatagramHeader->Checksum = (USHORT)IPv4Checksum(DatagramHeader, Datagram.HeaderSize, 0);

        IPDispatchProtocol(IF, &Datagram);
    }
    else if (Forward)
    {
        IPv4Forward(IF, &Datagram);
    }

    /* We're done with this datagram */
    TI_DbgPrint(MAX_TRACE, ("Freeing datagram at (0x%X).\n", Datagram));
    Datagram.Free(&Datagram);
  } else {
    TcpipReleaseSpinLock(&IPDR->Lock, OldIrql);
    DereferenceIPDR(IPDR);
  }
  return;

Discard:
  TcpipReleaseSpinLock(&IPDR->Lock, OldIrql);
  RemoveIPDR(IPDR);
  DereferenceIPDR(IPDR);
}


VOID IPFreeReassemblyList(
  VOID)
/*
 * FUNCTION: Frees all IP datagram reassembly structures in the list
 */
{
  KIRQL OldIrql;
  LIST_ENTRY RemovedList;
  PLIST_ENTRY CurrentEntry;
  PIPDATAGRAM_REASSEMBLY Current;

  InitializeListHead(&RemovedList);

  TcpipAcquireSpinLock(&ReassemblyListLock, &OldIrql);

  while (!IsListEmpty(&ReassemblyListHead)) {
    CurrentEntry = RemoveHeadList(&ReassemblyListHead);
    Current = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_REASSEMBLY, ListEntry);

    TcpipAcquireSpinLockAtDpcLevel(&Current->Lock);
    Current->Removed = TRUE;
    TcpipReleaseSpinLockFromDpcLevel(&Current->Lock);
    InsertTailList(&RemovedList, CurrentEntry);
  }

  TcpipReleaseSpinLock(&ReassemblyListLock, OldIrql);

  while (!IsListEmpty(&RemovedList)) {
    CurrentEntry = RemoveHeadList(&RemovedList);
    Current = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_REASSEMBLY, ListEntry);
    DereferenceIPDR(Current);
  }
}


VOID IPDatagramReassemblyTimeout(
  VOID)
/*
 * FUNCTION: IP datagram reassembly timeout handler
 * NOTES:
 *     This routine is called by IPTimeout to free any resources used
 *     to hold IP fragments that have taken too long to reassemble
 */
{
    LIST_ENTRY RemovedList;
    PLIST_ENTRY CurrentEntry, NextEntry;
    PIPDATAGRAM_REASSEMBLY CurrentIPDR;

    InitializeListHead(&RemovedList);

    TcpipAcquireSpinLockAtDpcLevel(&ReassemblyListLock);

    CurrentEntry = ReassemblyListHead.Flink;
    while (CurrentEntry != &ReassemblyListHead)
    {
       NextEntry = CurrentEntry->Flink;
       CurrentIPDR = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_REASSEMBLY, ListEntry);

       TcpipAcquireSpinLockAtDpcLevel(&CurrentIPDR->Lock);

       if (++CurrentIPDR->TimeoutCount == MAX_TIMEOUT_COUNT)
       {
           RemoveEntryList(CurrentEntry);
           CurrentIPDR->Removed = TRUE;
           TcpipReleaseSpinLockFromDpcLevel(&CurrentIPDR->Lock);
           InsertTailList(&RemovedList, CurrentEntry);
       }
       else
       {
           ASSERT(CurrentIPDR->TimeoutCount < MAX_TIMEOUT_COUNT);
           TcpipReleaseSpinLockFromDpcLevel(&CurrentIPDR->Lock);
       }

       CurrentEntry = NextEntry;
    }

    TcpipReleaseSpinLockFromDpcLevel(&ReassemblyListLock);

    while (!IsListEmpty(&RemovedList))
    {
       CurrentEntry = RemoveHeadList(&RemovedList);
       CurrentIPDR = CONTAINING_RECORD(CurrentEntry, IPDATAGRAM_REASSEMBLY, ListEntry);
       DereferenceIPDR(CurrentIPDR);
    }
}

VOID IPv4Forward(PIP_INTERFACE IF, PIP_PACKET IPPacket)
{
    PNEIGHBOR_CACHE_ENTRY NCE;
    IP_PACKET NewPacket;
    PCHAR Buffer = NULL;
    UINT BufferSize = 0;
    UINT LargestPiece = IPPacket->LargestFragment ? IPPacket->LargestFragment : IPPacket->TotalSize;

    if (((PIPv4_HEADER)IPPacket->Header)->Ttl <= 1 || IPPacket->TotalSize < IPPacket->HeaderSize)
        return;

    NCE = RouteGetRouteToDestination(&IPPacket->DstAddr);
    if (!NCE)
        return;
    if (NCE->Interface == IF || !NCE->Interface->Forwarding)
    {
        NBDereferenceNeighbor(NCE);
        return;
    }
    if ((WN2H(((PIPv4_HEADER)IPPacket->Header)->FlagsFragOfs) & IPv4_DF_MASK) &&
        LargestPiece > NCE->Interface->MTU)
    {
        ICMPSendFragmentationNeeded(IF, IPPacket, NCE->Interface->MTU);
        NBDereferenceNeighbor(NCE);
        return;
    }

    IPInitializePacket(&NewPacket, IP_ADDRESS_V4);
    NewPacket.TotalSize = IPPacket->TotalSize;
    if (!NT_SUCCESS(AllocatePacketWithBuffer(&NewPacket.NdisPacket, NULL, NewPacket.TotalSize)))
    {
        NBDereferenceNeighbor(NCE);
        return;
    }
    GetDataPtr(NewPacket.NdisPacket, 0, &Buffer, &BufferSize);
    RtlCopyMemory(Buffer, IPPacket->Header, IPPacket->HeaderSize);
    RtlCopyMemory(Buffer + IPPacket->HeaderSize, IPPacket->Data, IPPacket->TotalSize - IPPacket->HeaderSize);
    ((PIPv4_HEADER)Buffer)->Ttl--;

    /* It came in fragments that fit the next link, so it can leave in fragments too */
    if (NewPacket.TotalSize > NCE->Interface->MTU)
        ((PIPv4_HEADER)Buffer)->FlagsFragOfs &= ~WH2N(IPv4_DF_MASK);

    NewPacket.Header = Buffer;
    NewPacket.MappedHeader = TRUE;
    NewPacket.HeaderSize = IPPacket->HeaderSize;
    NewPacket.Data = Buffer + IPPacket->HeaderSize;
    NewPacket.SrcAddr = IPPacket->SrcAddr;
    NewPacket.DstAddr = IPPacket->DstAddr;
    NewPacket.Flags |= IP_PACKET_FLAG_RAW;

    IPSendDatagram(&NewPacket, NCE);
    NBDereferenceNeighbor(NCE);
}

static BOOLEAN IPv4IsDhcpClientDatagram(PIP_PACKET IPPacket)
{
    PIPv4_HEADER Header = (PIPv4_HEADER)IPPacket->Header;
    USHORT DestinationPort;

    if (Header->Protocol != IPPROTO_UDP ||
        (WN2H(Header->FlagsFragOfs) & (IPv4_FRAGOFS_MASK | IPv4_MF_MASK)) != 0 ||
        IPPacket->TotalSize < IPPacket->HeaderSize + 4)
    {
        return FALSE;
    }

    if (CopyPacketToBuffer((PCHAR)&DestinationPort,
                           IPPacket->NdisPacket,
                           IPPacket->Position + IPPacket->HeaderSize + 2,
                           sizeof(DestinationPort)) != sizeof(DestinationPort))
    {
        return FALSE;
    }

    return DestinationPort == WH2N(IP_DHCP_CLIENT_PORT);
}

VOID IPv4Receive(PIP_INTERFACE IF, PIP_PACKET IPPacket)
/*
 * FUNCTION: Receives an IPv4 datagram (or fragment)
 * ARGUMENTS:
 *     Context  = Pointer to context information (IP_INTERFACE)
 *     IPPacket = Pointer to IP packet
 */
{
    UCHAR FirstByte;
    PCHAR PacketData;
    UINT AvailableSize;
    UINT ContiguousSize;
    ULONG BytesCopied;
    USHORT FragmentOffset;
    BOOLEAN Forward;

    AvailableSize = IPPacket->TotalSize >= IPPacket->Position ?
                    IPPacket->TotalSize - IPPacket->Position : 0;
    /* Read in the first IP header byte for size information */
    BytesCopied = CopyPacketToBuffer((PCHAR)&FirstByte,
                                     IPPacket->NdisPacket,
                                     IPPacket->Position,
                                     sizeof(UCHAR));
    if (BytesCopied != sizeof(UCHAR))
    {
        TI_DbgPrint(MIN_TRACE, ("Failed to copy in first byte\n"));
        /* Discard packet */
        return;
    }

    IPPacket->HeaderSize = (FirstByte & 0x0F) << 2;
    TI_DbgPrint(DEBUG_IP, ("IPPacket->HeaderSize = %d\n", IPPacket->HeaderSize));

    if (IPPacket->HeaderSize < sizeof(IPv4_HEADER) ||
        IPPacket->HeaderSize > IPv4_MAX_HEADER_SIZE) {
        TI_DbgPrint(MIN_TRACE, ("Datagram received with incorrect header size (%d).\n",
	      IPPacket->HeaderSize));
        /* Discard packet */
        return;
    }

    PacketData = NULL;
    ContiguousSize = 0;
    GetDataPtr(IPPacket->NdisPacket, IPPacket->Position, &PacketData, &ContiguousSize);
    if (PacketData != NULL && ContiguousSize >= IPPacket->HeaderSize)
    {
        IPPacket->Header = PacketData;
        IPPacket->MappedHeader = TRUE;
    }
    else
    {
        /* This is freed by IPPacket->Free() */
        IPPacket->Header = ExAllocatePoolWithTag(NonPagedPool,
                                                 IPPacket->HeaderSize,
                                                 PACKET_BUFFER_TAG);
        if (!IPPacket->Header)
        {
            TI_DbgPrint(MIN_TRACE, ("No resources to allocate header\n"));
            /* Discard packet */
            return;
        }

        IPPacket->MappedHeader = FALSE;

        BytesCopied = CopyPacketToBuffer((PCHAR)IPPacket->Header,
                                         IPPacket->NdisPacket,
                                         IPPacket->Position,
                                         IPPacket->HeaderSize);
        if (BytesCopied != IPPacket->HeaderSize)
        {
            TI_DbgPrint(MIN_TRACE, ("Failed to copy in header\n"));
            /* Discard packet */
            return;
        }
    }

    /* Checksum IPv4 header */
    if (!IPv4CorrectChecksum(IPPacket->Header, IPPacket->HeaderSize)) {
        /* Discard packet */
        return;
    }

    IPPacket->TotalSize = WN2H(((PIPv4_HEADER)IPPacket->Header)->TotalLength);

    if (IPPacket->TotalSize < IPPacket->HeaderSize ||
        IPPacket->TotalSize > AvailableSize)
    {
        return;
    }

    AddrInitIPv4(&IPPacket->SrcAddr, ((PIPv4_HEADER)IPPacket->Header)->SrcAddr);
    AddrInitIPv4(&IPPacket->DstAddr, ((PIPv4_HEADER)IPPacket->Header)->DstAddr);

    if (!IPv4AcceptDestination(IF, &IPPacket->DstAddr, &Forward) &&
        (Forward || !IPv4IsDhcpClientDatagram(IPPacket)))
    {
        if (!Forward)
            return;
        if ((WN2H(((PIPv4_HEADER)IPPacket->Header)->FlagsFragOfs) & (IPv4_FRAGOFS_MASK | IPv4_MF_MASK)) == 0)
        {
            PacketData = NULL;
            ContiguousSize = 0;
            GetDataPtr(IPPacket->NdisPacket, IPPacket->Position, &PacketData, &ContiguousSize);
            if (PacketData != NULL && ContiguousSize >= IPPacket->TotalSize)
            {
                if (!IPPacket->MappedHeader)
                    ExFreePoolWithTag(IPPacket->Header, PACKET_BUFFER_TAG);
                IPPacket->Header = PacketData;
                IPPacket->MappedHeader = TRUE;
                IPPacket->Data = PacketData + IPPacket->HeaderSize;
                IPv4Forward(IF, IPPacket);
                return;
            }
        }
        ProcessFragment(IF, IPPacket);
        return;
    }

    /* FIXME: Possibly forward packets with multicast addresses */

    /* FIXME: Should we allow packets to be received on the wrong interface? */
    /* XXX Find out if this packet is destined for us */
    FragmentOffset = WN2H(((PIPv4_HEADER)IPPacket->Header)->FlagsFragOfs);
    if ((FragmentOffset & (IPv4_FRAGOFS_MASK | IPv4_MF_MASK)) == 0)
    {
        PacketData = NULL;
        ContiguousSize = 0;
        GetDataPtr(IPPacket->NdisPacket,
                   IPPacket->Position,
                   &PacketData,
                   &ContiguousSize);
        if (PacketData != NULL && ContiguousSize >= IPPacket->TotalSize)
        {
            if (!IPPacket->MappedHeader)
                ExFreePoolWithTag(IPPacket->Header, PACKET_BUFFER_TAG);
            IPPacket->Header = PacketData;
            IPPacket->MappedHeader = TRUE;
            IPPacket->Data = PacketData + IPPacket->HeaderSize;
            IPDispatchProtocol(IF, IPPacket);
            return;
        }
    }

    ProcessFragment(IF, IPPacket);
}


static VOID IPv6Receive(PIP_INTERFACE IF, PIP_PACKET IPPacket)
{
    UINT AvailableSize;
    PCHAR Data;

    AvailableSize = IPPacket->TotalSize >= IPPacket->Position ?
                    IPPacket->TotalSize - IPPacket->Position : 0;

    if (!IF->TCPContext || AvailableSize < sizeof(IPv6_HEADER))
        return;

    Data = ExAllocatePoolWithTag(NonPagedPool, AvailableSize, PACKET_BUFFER_TAG);
    if (!Data)
        return;

    if (CopyPacketToBuffer(Data, IPPacket->NdisPacket, IPPacket->Position, AvailableSize) == AvailableSize)
        LibIPInsertPacket(IF->TCPContext, Data, AvailableSize);

    ExFreePoolWithTag(Data, PACKET_BUFFER_TAG);
}

VOID IPReceive( PIP_INTERFACE IF, PIP_PACKET IPPacket )
/*
 * FUNCTION: Receives an IP datagram (or fragment)
 * ARGUMENTS:
 *     IF       = Interface
 *     IPPacket = Pointer to IP packet
 */
{
    UCHAR FirstByte;
    UINT Version, BytesCopied;

    /* Read in the first IP header byte for version information */
    BytesCopied = CopyPacketToBuffer((PCHAR)&FirstByte,
                                     IPPacket->NdisPacket,
                                     IPPacket->Position,
                                     sizeof(UCHAR));
    if (BytesCopied != sizeof(UCHAR))
    {
        TI_DbgPrint(MIN_TRACE, ("Failed to copy in first byte\n"));
        IPPacket->Free(IPPacket);
        return;
    }

    /* Check that IP header has a supported version */
    Version = (FirstByte >> 4);

    switch (Version) {
        case 4:
            IPPacket->Type = IP_ADDRESS_V4;
            IPv4Receive(IF, IPPacket);
            break;
        case 6:
            IPPacket->Type = IP_ADDRESS_V6;
            IPv6Receive(IF, IPPacket);
            break;
        default:
            TI_DbgPrint(MIN_TRACE, ("Datagram has an unsupported IP version %d.\n", Version));
            break;
    }

    IPPacket->Free(IPPacket);
}

/* EOF */
