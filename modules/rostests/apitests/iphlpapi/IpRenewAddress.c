/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check IPv4 DHCP lease renewal by adapter name
 * COPYRIGHT:   Copyright 2026 xor2003
 */

#include <apitest.h>
#include <windows.h>
#include <iphlpapi.h>

START_TEST(IpRenewAddress)
{
    IP_ADAPTER_INDEX_MAP map = {0};
    DWORD length, status;

    status = IpRenewAddress(NULL);
    ok(status == ERROR_INVALID_PARAMETER, "Null adapter returned %lu\n", status);
    status = IpRenewAddress(&map);
    ok(status == ERROR_INVALID_PARAMETER, "Empty adapter name returned %lu\n", status);

    lstrcpyW(map.Name, L"invalid");
    status = IpRenewAddress(&map);
    ok(status == ERROR_INVALID_PARAMETER, "Short adapter name returned %lu\n", status);
    lstrcpyW(map.Name, L"{99999999-9999-9999-9999-999999999999}");
    status = IpRenewAddress(&map);
    ok(status == ERROR_INVALID_NAME, "Bare GUID returned %lu\n", status);

    length = GetEnvironmentVariableW(L"LIBERNT_TEST_DHCP_ADAPTER", map.Name, ARRAYSIZE(map.Name));
    if (!length)
    {
        skip("Set LIBERNT_TEST_DHCP_ADAPTER to a DHCP test interface device name for live renewal\n");
        return;
    }
    ok(length < ARRAYSIZE(map.Name), "Test adapter name is too long (%lu)\n", length);
    if (length >= ARRAYSIZE(map.Name))
        return;

    map.Index = MAXDWORD;
    status = IpRenewAddress(&map);
    ok(status == NO_ERROR, "Renewal by name with an invalid index returned %lu\n", status);
    map.Name[1] = L'X';
    status = IpRenewAddress(&map);
    ok(status == NO_ERROR, "Renewal with a changed prefix returned %lu\n", status);
}
