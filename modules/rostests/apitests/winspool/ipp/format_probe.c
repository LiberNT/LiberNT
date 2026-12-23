/*
 * PROJECT:     LiberNT printing tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check IPP queue eligibility without submitting print jobs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <winspool.h>
#include <stdio.h>
#include <wchar.h>

int wmain(int argc, WCHAR **argv)
{
    PRINTER_DEFAULTSW access = {NULL, NULL, SERVER_ACCESS_ADMINISTER};
    WCHAR object[256], uri[512];
    static BYTE output[65536];
    HANDLE monitor;
    int i, failures = 0;

    if (argc < 4 || wcslen(argv[1]) > 230 || wcslen(argv[2]) > 500)
    {
        puts("Usage: format_probe MONITOR URI_PREFIX PROFILE...");
        return 2;
    }

    swprintf(object, ARRAYSIZE(object), L", XcvMonitor %ls", argv[1]);
    if (!OpenPrinterW(object, &monitor, &access))
    {
        printf("OpenPrinter failed %lu\n", GetLastError());
        return 2;
    }

    for (i = 3; i < argc; ++i)
    {
        DWORD needed = 0, status = ERROR_GEN_FAILURE, expected = ERROR_SUCCESS;
        WCHAR *end;
        long profile = wcstol(argv[i], &end, 10);
        BOOL ok;

        if (*end || profile < 1 || profile > 12)
        {
            ClosePrinter(monitor);
            return 2;
        }
        if (profile == 11)
            expected = ERROR_INVALID_DATA;
        else if (profile == 4 || profile >= 8)
            expected = ERROR_UNSUPPORTED_TYPE;

        swprintf(uri, ARRAYSIZE(uri), L"%ls%ld", argv[2], profile);
        ok = XcvDataW(monitor, L"IppMonProbeUri", (PBYTE)uri,
                      (wcslen(uri) + 1) * sizeof(WCHAR), output, sizeof(output),
                      &needed, &status);
        if (!ok)
            printf("XcvData failed %lu\n", GetLastError());
        ok = ok && status == expected && (status != ERROR_SUCCESS || needed != 0);
        printf("profile %ld expected %lu got %lu bytes %lu %s\n",
               profile, expected, status, needed, ok ? "PASS" : "FAIL");
        if (!ok)
            ++failures;
    }
    ClosePrinter(monitor);
    return failures != 0;
}
