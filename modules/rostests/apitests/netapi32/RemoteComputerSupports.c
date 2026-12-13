/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for NetRemoteComputerSupports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <lm.h>

typedef NET_API_STATUS (WINAPI *SUPPORTS)(LPCWSTR, DWORD, LPDWORD);

static VOID TestLocal(PCSTR Module, SUPPORTS Supports)
{
    static const DWORD Wanted[] = { SUPPORTS_ANY, 0x2, 0x4, 0x8, 0x10, 0x20, 0x3e, 0x1, 0x40 };
    WCHAR Name[MAX_COMPUTERNAME_LENGTH + 1], Unc[MAX_COMPUTERNAME_LENGTH + 3];
    DWORD Size = ARRAYSIZE(Name), Supported;
    const WCHAR *Servers[4];
    NET_API_STATUS Status;
    UINT Server, Index;

    GetComputerNameW(Name, &Size);
    wcscpy(Unc, L"\\\\");
    wcscat(Unc, Name);
    Servers[0] = NULL;
    Servers[1] = L"";
    Servers[2] = Name;
    Servers[3] = Unc;
    for (Server = 0; Server < ARRAYSIZE(Servers); Server++)
    {
        for (Index = 0; Index < ARRAYSIZE(Wanted); Index++)
        {
            Supported = 0x5555;
            Status = Supports(Servers[Server], Wanted[Index], &Supported);
            ok(Status == NERR_Success && Supported == (Wanted[Index] & 0x3e), "%s: server %u wanted %lx: %lu %lx\n",
               Module, Server, Wanted[Index], Status, Supported);
        }
        Supported = 0x5555;
        Status = Supports(Servers[Server], 0, &Supported);
        ok(Status == ERROR_INVALID_PARAMETER && Supported == 0x5555, "%s: server %u nothing wanted: %lu %lx\n", Module,
           Server, Status, Supported);
    }
}

START_TEST(RemoteComputerSupports)
{
    SUPPORTS Netapi32 = (SUPPORTS)GetProcAddress(LoadLibraryW(L"netapi32.dll"), "NetRemoteComputerSupports");
    SUPPORTS Netutils = (SUPPORTS)GetProcAddress(LoadLibraryW(L"netutils.dll"), "NetRemoteComputerSupports");
    NET_API_STATUS Status;
    DWORD Supported;

    ok(Netapi32 && Netutils, "missing exports\n");
    if (!Netapi32 || !Netutils)
        return;
    ok(Netapi32 == Netutils, "netapi32 does not forward to netutils\n");
    TestLocal("netapi32", Netapi32);
    Supported = 0x5555;
    Status = Netapi32(L"\\\\nosuchserver12345", SUPPORTS_ANY, &Supported);
    ok(Status != NERR_Success && Supported == 0x5555, "unknown server: %lu %lx\n", Status, Supported);
}
