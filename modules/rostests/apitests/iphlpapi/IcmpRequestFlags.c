/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the "don't fragment" flag and the IP options of an echo request
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

/*
 * The test needs a peer on the network that answers echo requests to 10.77.0.2.
 * The time to live of its answers is 100, plus 1 if the request had the "don't fragment" flag, plus 2 if it had
 * IP options, plus 4 if it came in fragments. The test is skipped when nobody answers like that.
 */
#define PEER "10.77.0.2"
#define PEER_TTL 100

static HANDLE Icmp;

static DWORD Echo(PCSTR Address, USHORT Size, IP_OPTION_INFORMATION *Options, ICMP_ECHO_REPLY **Reply)
{
    static UCHAR Data[4000], Buffer[8192];
    DWORD Count;

    ZeroMemory(Buffer, sizeof(Buffer));
    *Reply = (ICMP_ECHO_REPLY *)Buffer;
    SetLastError(0xdeadbeef);
    Count = IcmpSendEcho(Icmp, inet_addr(Address), Data, Size, Options, Buffer, sizeof(Buffer), 2000);
    return Count;
}

static BOOL FindPeer(VOID)
{
    ICMP_ECHO_REPLY *Reply;
    ULONG Attempt;

    for (Attempt = 0; Attempt < 20; Attempt++)
    {
        if (Echo(PEER, 32, NULL, &Reply) == 1 && Reply->Status == IP_SUCCESS)
            return Reply->Options.Ttl == PEER_TTL;
        Sleep(250);
    }
    return FALSE;
}

static VOID TestRequest(USHORT Size, UCHAR Flags, BOOL RecordRoute, UCHAR Ttl)
{
    UCHAR Route[8] = { 7, 7, 4 };
    IP_OPTION_INFORMATION Options = { 64, 0, Flags, RecordRoute ? sizeof(Route) : 0, RecordRoute ? Route : NULL };
    ICMP_ECHO_REPLY *Reply;
    DWORD Count, Error;

    Count = Echo(PEER, Size, &Options, &Reply);
    Error = GetLastError();
    if (Ttl == 0)
    {
        ok(Count == 0 && Error == IP_PACKET_TOO_BIG, "%u bytes, flags %u, route %d: %lu answers, error %lu\n", Size, Flags,
           RecordRoute, Count, Error);
        return;
    }
    ok(Count == 1, "%u bytes, flags %u, route %d: %lu answers, error %lu\n", Size, Flags, RecordRoute, Count, Error);
    if (Count != 1)
        return;
    ok(Reply->Status == IP_SUCCESS && Reply->DataSize == Size, "%u bytes, flags %u, route %d: status %lu, %u bytes\n", Size,
       Flags, RecordRoute, (DWORD)Reply->Status, Reply->DataSize);
    ok(Reply->Options.Ttl == Ttl, "%u bytes, flags %u, route %d: the peer saw %d, expected %d\n", Size, Flags, RecordRoute,
       Reply->Options.Ttl - PEER_TTL, Ttl - PEER_TTL);
    ok(Reply->Options.OptionsSize == Options.OptionsSize, "%u bytes, flags %u, route %d: %u bytes of options\n", Size, Flags,
       RecordRoute, Reply->Options.OptionsSize);
}

START_TEST(IcmpRequestFlags)
{
    UCHAR Broken[4] = { 7, 40, 4, 0 };
    IP_OPTION_INFORMATION Options = { 64, 0, 0, sizeof(Broken), Broken };
    ICMP_ECHO_REPLY *Reply;

    Icmp = IcmpCreateFile();
    ok(Icmp != INVALID_HANDLE_VALUE, "IcmpCreateFile failed: %lu\n", GetLastError());
    if (Icmp == INVALID_HANDLE_VALUE)
        return;
    if (FindPeer())
    {
        TestRequest(32, 0, FALSE, PEER_TTL);
        TestRequest(32, IP_FLAG_DF, FALSE, PEER_TTL + 1);
        /* 1472 bytes fill an Ethernet frame */
        TestRequest(1472, IP_FLAG_DF, FALSE, PEER_TTL + 1);
        TestRequest(1473, IP_FLAG_DF, FALSE, 0);
        TestRequest(1473, 0, FALSE, PEER_TTL + 4);
        TestRequest(3000, IP_FLAG_DF, FALSE, 0);
        TestRequest(3000, 0, FALSE, PEER_TTL + 4);
        TestRequest(32, 0, TRUE, PEER_TTL + 2);
        TestRequest(32, IP_FLAG_DF, TRUE, PEER_TTL + 3);
        TestRequest(1472, IP_FLAG_DF, TRUE, 0);
        TestRequest(3000, 0, TRUE, PEER_TTL + 6);
        ok(Echo(PEER, 32, &Options, &Reply) == 0, "a broken option was sent\n");
    }
    else
    {
        skip("No peer that tells what it received\n");
    }
    IcmpCloseHandle(Icmp);
}
