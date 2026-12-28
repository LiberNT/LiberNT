/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for setting a PCI device aside for virtual machines
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#include <winreg.h>
#include <setupapi.h>
#include <cfgmgr32.h>

static const WCHAR UpperFilters[] = L"LntUpperA\0LntUpperB\0";
static const WCHAR LowerFilters[] = L"LntLower\0";

static
BOOL
GetProperty(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Device,
    _In_ DWORD Property,
    _Out_writes_bytes_(Size) PWSTR Text,
    _In_ DWORD Size,
    _Out_opt_ PDWORD Length)
{
    ZeroMemory(Text, Size);
    return SetupDiGetDeviceRegistryPropertyW(Set, Device, Property, NULL, (PBYTE)Text, Size, Length);
}

/* A device that nothing uses: it has no driver, no filters, and is not a bridge */
static
BOOL
FindSpareDevice(
    _In_ HDEVINFO Set,
    _Out_ PSP_DEVINFO_DATA Device)
{
    WCHAR Text[1024];
    PCWSTR Id;
    DWORD Index;

    Device->cbSize = sizeof(*Device);
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, Device); Index++)
    {
        if (GetProperty(Set, Device, SPDRP_SERVICE, Text, sizeof(Text), NULL) ||
            GetProperty(Set, Device, SPDRP_UPPERFILTERS, Text, sizeof(Text), NULL) ||
            GetProperty(Set, Device, SPDRP_LOWERFILTERS, Text, sizeof(Text), NULL) ||
            !GetProperty(Set, Device, SPDRP_HARDWAREID, Text, sizeof(Text) - 2 * sizeof(WCHAR), NULL))
        {
            continue;
        }
        for (Id = Text; *Id != 0 && wcsstr(Id, L"&CC_06") == NULL; Id += lstrlenW(Id) + 1);
        if (*Id == 0)
            return TRUE;
    }
    return FALSE;
}

static
VOID
CheckFilters(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Device,
    _In_ DWORD Property,
    _In_reads_bytes_opt_(Size) PCWSTR Expected,
    _In_ DWORD Size)
{
    WCHAR Text[256];
    DWORD Length = 0;
    BOOL Found;

    Found = GetProperty(Set, Device, Property, Text, sizeof(Text), &Length);
    ok(Found == (Expected != NULL), "Property %lu: found %d\n", Property, Found);
    if (!Found || Expected == NULL)
        return;
    ok(Length == Size, "Property %lu: %lu bytes instead of %lu\n", Property, Length, Size);
    ok(memcmp(Text, Expected, Size) == 0, "Property %lu changed to '%ls'\n", Property, Text);
}

static
VOID
RunAndCheck(
    _In_ HDEVINFO Set,
    _In_ PSP_DEVINFO_DATA Device,
    _In_ PCWSTR Verb,
    _In_ PCWSTR Id,
    _In_ BOOL Filters)
{
    BOOL Take = lstrcmpW(Verb, L"take") == 0;
    WCHAR Arguments[MAX_DEVICE_ID_LEN + 16], Service[64];
    DWORD Result;

    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"%ls \"%ls\"", Verb, Id);
    Result = RunTool(L"hvpci.exe", Arguments, NULL);
    ok(Result == 0, "hvpci %ls returned %lu: %s%s\n", Verb, Result, Output, Errors);

    GetProperty(Set, Device, SPDRP_SERVICE, Service, sizeof(Service), NULL);
    ok(lstrcmpW(Service, Take ? L"pcip" : L"") == 0, "After %ls the driver is '%ls'\n", Verb, Service);
    CheckFilters(Set, Device, SPDRP_UPPERFILTERS, Filters && !Take ? UpperFilters : NULL, sizeof(UpperFilters));
    CheckFilters(Set, Device, SPDRP_LOWERFILTERS, Filters && !Take ? LowerFilters : NULL, sizeof(LowerFilters));
}

/* The filters of a device belong to its own driver: they go while it is set aside, and come back with the driver */
START_TEST(hvpci)
{
    SP_DEVINFO_DATA Device;
    WCHAR Id[MAX_DEVICE_ID_LEN];
    HDEVINFO Set;

    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    if (!FindSpareDevice(Set, &Device))
    {
        skip("There is no PCI device without a driver\n");
        SetupDiDestroyDeviceInfoList(Set);
        return;
    }
    ok(SetupDiGetDeviceInstanceIdW(Set, &Device, Id, ARRAYSIZE(Id), NULL), "No instance path: %lu\n", GetLastError());

    ok(SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_UPPERFILTERS, (const BYTE *)UpperFilters, sizeof(UpperFilters)),
       "The upper filters cannot be set: %lu\n", GetLastError());
    ok(SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_LOWERFILTERS, (const BYTE *)LowerFilters, sizeof(LowerFilters)),
       "The lower filters cannot be set: %lu\n", GetLastError());
    RunAndCheck(Set, &Device, L"take", Id, TRUE);
    RunAndCheck(Set, &Device, L"give", Id, TRUE);

    ok(SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_UPPERFILTERS, NULL, 0), "error %lu\n", GetLastError());
    ok(SetupDiSetDeviceRegistryPropertyW(Set, &Device, SPDRP_LOWERFILTERS, NULL, 0), "error %lu\n", GetLastError());
    RunAndCheck(Set, &Device, L"take", Id, FALSE);
    RunAndCheck(Set, &Device, L"give", Id, FALSE);

    SetupDiDestroyDeviceInfoList(Set);
}
