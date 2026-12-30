/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the caller of IcmpSendEcho learns whether an answer may be fragmented
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

/*
 * The test needs a peer on the network that answers echo requests to 10.77.0.2 without and to
 * 10.77.0.3 with the "don't fragment" flag.
 * The time to live of its answers is 100, plus 1 if the request had the "don't fragment" flag, plus 2 if it had
 * IP options, plus 4 if it came in fragments. The test is skipped when nobody answers like that.
 */
#define PEER "10.77.0.2"
#define PEER_DF "10.77.0.3"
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

static VOID TestReply(PCSTR Address, USHORT Size, UCHAR Flags, UCHAR Expected)
{
    IP_OPTION_INFORMATION Options = { 64, 0, Flags, 0, NULL };
    ICMP_ECHO_REPLY *Reply;
    DWORD Count;

    Count = Echo(Address, Size, &Options, &Reply);
    ok(Count == 1, "%s, %u bytes: %lu answers, error %lu\n", Address, Size, Count, GetLastError());
    if (Count != 1)
        return;
    ok(Reply->Status == IP_SUCCESS, "%s, %u bytes: status %lu\n", Address, Size, (DWORD)Reply->Status);
    ok(Reply->DataSize == Size, "%s, %u bytes: got %u bytes\n", Address, Size, Reply->DataSize);
    ok(Reply->Options.Flags == Expected, "%s, %u bytes: flags 0x%x, expected 0x%x\n", Address, Size, Reply->Options.Flags,
       Expected);
}

START_TEST(IcmpReplyFlags)
{
    Icmp = IcmpCreateFile();
    ok(Icmp != INVALID_HANDLE_VALUE, "IcmpCreateFile failed: %lu\n", GetLastError());
    if (Icmp == INVALID_HANDLE_VALUE)
        return;
    if (FindPeer())
    {
        TestReply(PEER, 32, 0, 0);
        TestReply(PEER_DF, 32, 0, IP_FLAG_DF);
        TestReply(PEER, 32, IP_FLAG_DF, 0);
        TestReply(PEER_DF, 32, IP_FLAG_DF, IP_FLAG_DF);
        /* The answer comes in fragments. Their flag is not reported. */
        TestReply(PEER, 3000, 0, 0);
        TestReply(PEER_DF, 3000, 0, 0);
    }
    else
    {
        skip("No peer that answers with known flags\n");
    }
    IcmpCloseHandle(Icmp);
}
