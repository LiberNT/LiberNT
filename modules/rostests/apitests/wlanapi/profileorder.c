/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WlanSetProfilePosition parameter checks and profile order
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#include <winreg.h>
#include <winuser.h>
#include <wlanapi.h>
#include <setupapi.h>
#include <stdio.h>
#include <pseh/pseh2.h>

#include "vwifi.h"

static const LPCWSTR ProfileNames[] = { L"Order-A", L"Order-B", L"Order-C" };

static DWORD
SetPosition(HANDLE Client, const GUID *Interface, LPCWSTR Name, DWORD Position, PVOID Reserved)
{
    DWORD Error;

    _SEH2_TRY
    {
        Error = WlanSetProfilePosition(Client, Interface, Name, Position, Reserved);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Error;
}

static DWORD
AddProfile(HANDLE Client, const GUID *Interface, LPCWSTR Name)
{
    WLAN_REASON_CODE Reason = 0;
    WCHAR Xml[768] = {0};

    _snwprintf(Xml, ARRAYSIZE(Xml) - 1,
               L"<?xml version=\"1.0\"?>"
               L"<WLANProfile xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"
               L"<name>%ls</name>"
               L"<SSIDConfig><SSID><name>%ls</name></SSID></SSIDConfig>"
               L"<connectionType>ESS</connectionType><connectionMode>manual</connectionMode>"
               L"<MSM><security><authEncryption><authentication>open</authentication>"
               L"<encryption>none</encryption><useOneX>false</useOneX></authEncryption></security></MSM>"
               L"</WLANProfile>",
               Name, Name);
    return WlanSetProfile(Client, Interface, 0, Xml, NULL, TRUE, NULL, &Reason);
}

static VOID
CheckOrder(HANDLE Client, const GUID *Interface, const DWORD *Expected, LPCSTR Step)
{
    PWLAN_PROFILE_INFO_LIST List = NULL;
    DWORD Error, Index, Found = 0;

    Error = WlanGetProfileList(Client, Interface, NULL, &List);
    ok(Error == ERROR_SUCCESS, "%s: WlanGetProfileList failed: %lu\n", Step, Error);
    if (Error != ERROR_SUCCESS || List == NULL)
        return;

    for (Index = 0; Index < List->dwNumberOfItems && Found < ARRAYSIZE(ProfileNames); Index++)
    {
        LPCWSTR Name = List->ProfileInfo[Index].strProfileName;

        if (wcsncmp(Name, L"Order-", 6) != 0)
            continue;
        ok(wcscmp(Name, ProfileNames[Expected[Found]]) == 0, "%s: profile %lu is %ls, expected %ls\n",
           Step, Found, Name, ProfileNames[Expected[Found]]);
        Found++;
    }
    ok(Found == ARRAYSIZE(ProfileNames), "%s: found %lu of the test profiles\n", Step, Found);
    WlanFreeMemory(List);
}

static VOID
TestNullHandle(VOID)
{
    GUID Interface = {0};

    ok(SetPosition(NULL, &Interface, L"Order-A", 0, NULL) == ERROR_INVALID_PARAMETER,
       "NULL client handle did not fail with ERROR_INVALID_PARAMETER\n");
    ok(SetPosition(NULL, &Interface, L"Order-A", 0, (PVOID)1) == ERROR_INVALID_PARAMETER,
       "NULL client handle and non-NULL reserved did not fail with ERROR_INVALID_PARAMETER\n");
    ok(SetPosition(NULL, NULL, NULL, 0, NULL) == ERROR_INVALID_PARAMETER,
       "NULL client handle, interface and name did not fail with ERROR_INVALID_PARAMETER\n");
}

static VOID
TestParameters(HANDLE Client)
{
    GUID Interface = {0};

    ok(SetPosition(Client, NULL, L"Order-A", 0, NULL) == ERROR_INVALID_PARAMETER,
       "NULL interface did not fail with ERROR_INVALID_PARAMETER\n");
    ok(SetPosition(Client, &Interface, NULL, 0, NULL) == ERROR_INVALID_PARAMETER,
       "NULL profile name did not fail with ERROR_INVALID_PARAMETER\n");
    ok(SetPosition(Client, &Interface, L"Order-A", 0, (PVOID)1) == ERROR_INVALID_PARAMETER,
       "Non-NULL reserved did not fail with ERROR_INVALID_PARAMETER\n");
}

static VOID
TestOrder(HANDLE Client, const GUID *Interface)
{
    static const DWORD Initial[] = { 0, 1, 2 };
    static const DWORD LastFirst[] = { 2, 0, 1 };
    static const DWORD FirstLast[] = { 0, 1, 2 };
    static const DWORD MiddleFirst[] = { 1, 0, 2 };
    DWORD Index, Error;

    for (Index = 0; Index < ARRAYSIZE(ProfileNames); Index++)
    {
        Error = AddProfile(Client, Interface, ProfileNames[Index]);
        ok(Error == ERROR_SUCCESS, "WlanSetProfile %ls failed: %lu\n", ProfileNames[Index], Error);
        if (Error != ERROR_SUCCESS)
            return;
    }
    CheckOrder(Client, Interface, Initial, "initial");

    Error = SetPosition(Client, Interface, L"Order-C", 0, NULL);
    ok(Error == ERROR_SUCCESS, "Moving Order-C to position 0 failed: 0x%lx\n", Error);
    CheckOrder(Client, Interface, LastFirst, "Order-C to 0");

    Error = SetPosition(Client, Interface, L"Order-C", 2, NULL);
    ok(Error == ERROR_SUCCESS, "Moving Order-C to position 2 failed: 0x%lx\n", Error);
    CheckOrder(Client, Interface, FirstLast, "Order-C to 2");

    Error = SetPosition(Client, Interface, L"order-b", 0, NULL);
    ok(Error == ERROR_SUCCESS, "Moving order-b to position 0 failed: 0x%lx\n", Error);
    CheckOrder(Client, Interface, MiddleFirst, "order-b to 0");

    for (Index = 0; Index < ARRAYSIZE(ProfileNames); Index++)
        WlanDeleteProfile(Client, Interface, ProfileNames[Index], NULL);
}

START_TEST(WlanProfilePosition)
{
    SP_DEVINFO_DATA Device;
    HDEVINFO Devices = INVALID_HANDLE_VALUE;
    DWORD NegotiatedVersion;
    HANDLE Client;
    GUID Interface;
    DWORD Error;

    TestNullHandle();

    Error = WlanOpenHandle(WLAN_API_VERSION_2_0, NULL, &NegotiatedVersion, &Client);
    if (Error == ERROR_SERVICE_NOT_ACTIVE)
    {
        skip("WlanSvc is not running\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "WlanOpenHandle failed: %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    TestParameters(Client);

    if (InstallVwifi(&Devices, &Device))
    {
        if (WaitInterface(Client, Devices, &Device, &Interface))
            TestOrder(Client, &Interface);
        else
            ok(FALSE, "No wireless interface appeared for the vwifi adapter\n");
        RemoveVwifi(Devices, &Device);
    }
    WlanCloseHandle(Client, NULL);
}
