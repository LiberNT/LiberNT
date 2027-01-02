/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     Check IPv4 and ICMP counters during a loopback echo exchange.
 */
#include <apitest.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

START_TEST(IpIcmpStatistics)
{
    MIB_IPSTATS BeforeIp, AfterIp;
    MIB_ICMP Before, After;
    static MIB_ICMP_EX BeforeEx, AfterEx;
    ULONG Payload = 0, Echoes = 4;
    union { ULONGLONG Align; BYTE Bytes[128]; } Reply;
    HANDLE Icmp;
    DWORD i, Count;

    Icmp = IcmpCreateFile();
    ok(Icmp != INVALID_HANDLE_VALUE, "IcmpCreateFile failed: %lu\n", GetLastError());
    if (Icmp == INVALID_HANDLE_VALUE) return;

    if (GetIpStatistics(&BeforeIp) || GetIcmpStatistics(&Before) ||
        GetIcmpStatisticsEx(&BeforeEx, AF_INET))
    {
        ok(0, "could not read initial IPv4 statistics\n");
        goto done;
    }
    for (i = 0; i < Echoes; i++)
    {
        Count = IcmpSendEcho(Icmp, htonl(INADDR_LOOPBACK), &Payload, sizeof(Payload),
                             NULL, Reply.Bytes, sizeof(Reply.Bytes), 2000);
        ok(Count && ((PICMP_ECHO_REPLY)Reply.Bytes)->Status == IP_SUCCESS, "echo %lu failed\n", i);
        if (!Count || ((PICMP_ECHO_REPLY)Reply.Bytes)->Status != IP_SUCCESS) goto done;
    }
    if (GetIcmpStatisticsEx(&AfterEx, AF_INET) || GetIcmpStatistics(&After) || GetIpStatistics(&AfterIp))
    {
        ok(0, "could not read final IPv4 statistics\n");
        goto done;
    }
#define CHECK_DELTA(a, b, field) \
    ok((b).field - (a).field >= Echoes, #field " increased by %lu\n", (b).field - (a).field)
    /* Windows can deliver loopback traffic without advancing dwInReceives. */
    CHECK_DELTA(BeforeIp, AfterIp, dwOutRequests);
    CHECK_DELTA(BeforeIp, AfterIp, dwInDelivers);
    CHECK_DELTA(Before, After, stats.icmpOutStats.dwEchos);
    CHECK_DELTA(Before, After, stats.icmpInStats.dwEchoReps);
    CHECK_DELTA(BeforeEx, AfterEx, icmpOutStats.rgdwTypeCount[ICMP4_ECHO_REQUEST]);
    CHECK_DELTA(BeforeEx, AfterEx, icmpInStats.rgdwTypeCount[ICMP4_ECHO_REPLY]);
    CHECK_DELTA(BeforeEx, AfterEx, icmpOutStats.dwMsgs);
    CHECK_DELTA(BeforeEx, AfterEx, icmpInStats.dwMsgs);
#undef CHECK_DELTA
done:
    IcmpCloseHandle(Icmp);
}
