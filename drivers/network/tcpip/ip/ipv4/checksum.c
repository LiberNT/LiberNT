/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Internet checksum accumulation and IPv4 UDP pseudo-header
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

ULONG
ChecksumFold(ULONG Sum)
{
    Sum = (Sum & MAXUSHORT) + (Sum >> 16);
    return (Sum & MAXUSHORT) + (Sum >> 16);
}

ULONG
ChecksumCompute(PVOID Data, UINT Count, ULONG Seed)
{
    ULONG Sum;

    ASSERT(Data || !Count);
    ASSERT(Count <= 0x7fffffff);
    Sum = Seed + tcpip_chksum(Data, (int)Count);
    return Sum + (Sum < Seed);
}

ULONG
UDPv4ChecksumCalculate(PIPv4_HEADER Header, PUCHAR Datagram, ULONG Length)
{
    ULONG Sum;

    ASSERT(Header);
    ASSERT(Length <= MAXUSHORT);
    Sum = ChecksumCompute(Datagram, Length, WH2N(IPPROTO_UDP));
    Sum = ChecksumCompute(&Header->SrcAddr, sizeof(Header->SrcAddr), Sum);
    Sum = ChecksumCompute(&Header->DstAddr, sizeof(Header->DstAddr), Sum);
    Sum += WH2N((USHORT)Length);
    return ~(ULONG)WN2H((USHORT)ChecksumFold(Sum));
}
