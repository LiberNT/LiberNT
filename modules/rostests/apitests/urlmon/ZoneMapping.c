/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the security zone of URLs whose host has no dot
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <urlmon.h>

static void CheckZone(IInternetSecurityManager *Manager, PCWSTR Url, DWORD Expected)
{
    SIZE_T Size = wcslen(Url) * sizeof(WCHAR);
    DWORD Zone = 0xdead;
    PVOID Block;
    HRESULT hr;

    Block = CoTaskMemAlloc(Size);
    if (Block)
    {
        memset(Block, 'z', Size);
        CoTaskMemFree(Block);
    }
    hr = IInternetSecurityManager_MapUrlToZone(Manager, Url, &Zone, 0);
    ok(hr == S_OK, "%ls: hr %08lx\n", Url, hr);
    ok(Zone == Expected, "%ls: zone %lu, expected %lu\n", Url, Zone, Expected);
}

START_TEST(ZoneMapping)
{
    IInternetSecurityManager *Manager = NULL;
    HRESULT hr;

    CoInitialize(NULL);
    hr = CoInternetCreateSecurityManager(NULL, &Manager, 0);
    ok(hr == S_OK, "CoInternetCreateSecurityManager failed %08lx\n", hr);
    if (Manager)
    {
        CheckZone(Manager, L"http://localhost:8080/", URLZONE_INTRANET);
        CheckZone(Manager, L"https://localhost/", URLZONE_INTRANET);
        CheckZone(Manager, L"http://intranethost/", URLZONE_INTRANET);
        CheckZone(Manager, L"file://server/share/foo", URLZONE_INTRANET);
        CheckZone(Manager, L"file:////server/share/foo", URLZONE_INTRANET);
        CheckZone(Manager, L"file://///server/share/foo", URLZONE_INTRANET);
        CheckZone(Manager, L"http://127.0.0.1/", URLZONE_INTERNET);
        CheckZone(Manager, L"http://example.com/", URLZONE_INTERNET);
        IInternetSecurityManager_Release(Manager);
    }
    CoUninitialize();
}
