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
    Error = GetBestInterface(0x08080808, &Index);
    if (Error != NO_ERROR)
    {
        skip("No route: %lu\n", Error);
        return;
    }

    memset(&Estimates, 0xcc, sizeof(Estimates));
    Error = pEstimates(Index, AF_INET, &Estimates);
    ok(Error == NO_ERROR, "got %lu\n", Error);
    ok(Estimates.InboundBandwidthInformation.Bandwidth != 0, "no inbound bandwidth\n");
    ok(Estimates.OutboundBandwidthInformation.Bandwidth != 0, "no outbound bandwidth\n");
    Error = pEstimates(Index, AF_UNSPEC, &Estimates);
    ok(Error == ERROR_INVALID_PARAMETER, "got %lu\n", Error);
    Error = pEstimates(Index, 5, &Estimates);
    ok(Error == ERROR_INVALID_PARAMETER, "got %lu\n", Error);
    memset(&Estimates, 0xcc, sizeof(Estimates));
    Error = pEstimates(0, AF_INET, &Estimates);
    ok(Error == ERROR_FILE_NOT_FOUND, "got %lu\n", Error);
    ok(!memcmp(&Estimates, Zero, sizeof(Estimates)), "the output was not cleared\n");
    Error = pEstimates(0xffffff, AF_INET, &Estimates);
    ok(Error == ERROR_FILE_NOT_FOUND, "got %lu\n", Error);
}
