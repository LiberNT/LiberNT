/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check IPv4 DHCP lease renewal by adapter name
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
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

    /* Bounded name: valid prefix and GUID filling the buffer with no
     * terminator in bounds. Windows 11 returns ERROR_INVALID_PARAMETER. */
    {
        SIZE_T cap = ARRAYSIZE(map.Name);
        SIZE_T n;
        const WCHAR *filled = L"\\Device\\Tcpip_{12345678-1234-1234-1234-1234567890AB}";
        SIZE_T filled_len = lstrlenW(filled);

        for (n = 0; n < cap; n++)
            map.Name[n] = (n < filled_len) ? filled[n] : L'9';
        status = IpRenewAddress(&map);
        ok(status == ERROR_INVALID_PARAMETER,
           "Unterminated full-buffer name returned %lu\n", status);
        memset(&map, 0, sizeof(map));
    }

    /* Well-formed but non-existent adapter: valid prefix plus a GUID that
     * no interface carries. Windows 11 returns ERROR_INVALID_PARAMETER and
     * never reaches the service. */
    lstrcpyW(map.Name, L"\\Device\\Tcpip_{12345678-1234-1234-1234-1234567890AB}");
    status = IpRenewAddress(&map);
    ok(status == ERROR_INVALID_PARAMETER,
       "Non-existent adapter name returned %lu\n", status);
    memset(&map, 0, sizeof(map));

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
