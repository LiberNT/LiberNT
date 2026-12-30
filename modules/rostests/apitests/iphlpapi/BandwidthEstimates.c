/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test GetIpNetworkConnectionBandwidthEstimates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

typedef DWORD (WINAPI *FN_ESTIMATES)(NET_IFINDEX, ADDRESS_FAMILY, PMIB_IP_NETWORK_CONNECTION_BANDWIDTH_ESTIMATES);

/* The estimate is a measured throughput, zero while there is none, and never the link speed */
static void CheckNotLinkSpeed(FN_ESTIMATES Estimate, DWORD Index, ADDRESS_FAMILY Family)
{
    MIB_IP_NETWORK_CONNECTION_BANDWIDTH_ESTIMATES Estimates;
    MIB_IF_ROW2 Row;
    DWORD Error;

    memset(&Row, 0, sizeof(Row));
    Row.InterfaceIndex = Index;
    Error = GetIfEntry2(&Row);
    ok(Error == NO_ERROR, "got %lu\n", Error);
    ok(Row.ReceiveLinkSpeed != 0, "interface %lu has no link speed\n", Index);

    memset(&Estimates, 0xcc, sizeof(Estimates));
    Error = Estimate(Index, Family, &Estimates);
    ok(Error == NO_ERROR, "got %lu\n", Error);
    ok(Estimates.InboundBandwidthInformation.Bandwidth != 0xccccccccccccccccull, "inbound was not written\n");
    ok(Estimates.OutboundBandwidthInformation.Bandwidth != 0xccccccccccccccccull, "outbound was not written\n");
    ok(Estimates.InboundBandwidthInformation.Bandwidth != Row.ReceiveLinkSpeed, "inbound is the link speed %I64u\n",
       Estimates.InboundBandwidthInformation.Bandwidth);
    ok(Estimates.OutboundBandwidthInformation.Bandwidth != Row.TransmitLinkSpeed, "outbound is the link speed %I64u\n",
       Estimates.OutboundBandwidthInformation.Bandwidth);
}

START_TEST(BandwidthEstimates)
{
    MIB_IP_NETWORK_CONNECTION_BANDWIDTH_ESTIMATES Estimates;
    static const BYTE Zero[sizeof(Estimates)];
    FN_ESTIMATES pEstimates;
    DWORD Index, Error;

    pEstimates = (FN_ESTIMATES)GetProcAddress(GetModuleHandleW(L"iphlpapi.dll"),
                                              "GetIpNetworkConnectionBandwidthEstimates");
    ok(pEstimates != NULL, "GetIpNetworkConnectionBandwidthEstimates is missing\n");
    if (!pEstimates)
        return;
    memset(&Estimates, 0xcc, sizeof(Estimates));
    Error = pEstimates(0, AF_INET, &Estimates);
    ok(Error == ERROR_FILE_NOT_FOUND, "got %lu\n", Error);
    ok(!memcmp(&Estimates, Zero, sizeof(Estimates)), "the output was not cleared\n");
    Error = pEstimates(0xffffff, AF_INET, &Estimates);
    ok(Error == ERROR_FILE_NOT_FOUND, "got %lu\n", Error);

    Error = GetBestInterface(0x0100007f, &Index);
    ok(Error == NO_ERROR, "no loopback interface: %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    Error = pEstimates(Index, AF_UNSPEC, &Estimates);
    ok(Error == ERROR_INVALID_PARAMETER, "got %lu\n", Error);
    Error = pEstimates(Index, 5, &Estimates);
    ok(Error == ERROR_INVALID_PARAMETER, "got %lu\n", Error);
    CheckNotLinkSpeed(pEstimates, Index, AF_INET);
    CheckNotLinkSpeed(pEstimates, Index, AF_INET6);

    Error = GetBestInterface(0x08080808, &Index);
    if (Error != NO_ERROR)
    {
        skip("No route: %lu\n", Error);
        return;
    }
    CheckNotLinkSpeed(pEstimates, Index, AF_INET);
}
