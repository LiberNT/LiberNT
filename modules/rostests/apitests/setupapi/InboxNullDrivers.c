/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that system devices the kernel or the firmware runs have an inbox entry without a driver service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>

static const GUID SystemClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
static const GUID SecurityClass = { 0xd94ee5d8, 0xd189, 0x4994, { 0x83, 0xd2, 0xf6, 0x8d, 0x7d, 0x41, 0xb0, 0xe6 } };

static const struct
{
    PCSTR Name;
    const GUID *Class;
    BOOL Inbox; /* FALSE: Windows gets the entry from the package of the vendor */
    WCHAR HardwareIds[96];
    WCHAR CompatibleIds[160];
} Devices[] =
{
    { "IOMMU 1022:1419", &SystemClass, TRUE,
      L"PCI\\VEN_1022&DEV_1419&SUBSYS_14191022&REV_00\0PCI\\VEN_1022&DEV_1419&CC_0806\0",
      L"PCI\\VEN_1022&DEV_1419\0PCI\\VEN_1022&CC_0806\0PCI\\CC_080600\0PCI\\CC_0806\0" },
    { "IOMMU 1002:5A23", &SystemClass, TRUE,
      L"PCI\\VEN_1002&DEV_5A23&SUBSYS_5A231002&REV_00\0PCI\\VEN_1002&DEV_5A23&CC_0806\0",
      L"PCI\\VEN_1002&DEV_5A23\0PCI\\VEN_1002&CC_0806\0PCI\\CC_080600\0PCI\\CC_0806\0" },
    { "IOMMU 1022:15D1", &SystemClass, FALSE,
      L"PCI\\VEN_1022&DEV_15D1&SUBSYS_15D11022&REV_00\0PCI\\VEN_1022&DEV_15D1&CC_0806\0",
      L"PCI\\VEN_1022&DEV_15D1\0PCI\\VEN_1022&CC_0806\0PCI\\CC_080600\0PCI\\CC_0806\0" },
    { "IOMMU 1022:14E9", &SystemClass, FALSE,
      L"PCI\\VEN_1022&DEV_14E9&SUBSYS_14E91022&REV_00\0PCI\\VEN_1022&DEV_14E9&CC_0806\0",
      L"PCI\\VEN_1022&DEV_14E9\0PCI\\VEN_1022&CC_0806\0PCI\\CC_080600\0PCI\\CC_0806\0" },
    { "Pluton", &SecurityClass, FALSE, L"ACPI\\VEN_MSFT&DEV_0200\0ACPI\\MSFT0200\0*MSFT0200\0", L"" },
};

static BOOL
SetIds(HDEVINFO Set, SP_DEVINFO_DATA *Info, DWORD Property, PCWSTR Ids)
{
    PCWSTR End = Ids;

    while (*End != UNICODE_NULL)
        End += wcslen(End) + 1;
    if (End == Ids)
        return TRUE;
    return SetupDiSetDeviceRegistryPropertyW(Set, Info, Property, (const BYTE *)Ids, (DWORD)((End + 1 - Ids) * sizeof(WCHAR)));
}

/* TRUE when the install section names a null service: an AddService line without a name that carries SPSVCINST_ASSOCSERVICE */
static BOOL
HasNullService(PCWSTR InfName, PCWSTR InstallSection)
{
    WCHAR Section[MAX_PATH], Service[64] = L"";
    INFCONTEXT Context;
    INT Flags = 0;
    BOOL Found, Result;
    HINF Inf;

    Inf = SetupOpenInfFileW(InfName, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "SetupOpenInfFileW(%ls) failed, error %lu\n", InfName, GetLastError());
    if (Inf == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = SetupDiGetActualSectionToInstallW(Inf, InstallSection, Section, ARRAYSIZE(Section) - 10, NULL, NULL);
    ok(Result, "SetupDiGetActualSectionToInstallW(%ls) failed, error %lu\n", InstallSection, GetLastError());
    Found = FALSE;
    if (Result)
    {
        wcscat(Section, L".Services");
        Found = SetupFindFirstLineW(Inf, Section, L"AddService", &Context) &&
                (!SetupGetStringFieldW(&Context, 1, Service, ARRAYSIZE(Service), NULL) || Service[0] == UNICODE_NULL) &&
                SetupGetIntField(&Context, 2, &Flags) && (Flags & SPSVCINST_ASSOCSERVICE);
    }
    SetupCloseInfFile(Inf);
    return Found;
}

START_TEST(InboxNullDrivers)
{
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    BYTE Buffer[8192];
    SP_DRVINFO_DETAIL_DATA_W *Detail = (SP_DRVINFO_DETAIL_DATA_W *)Buffer;
    SP_DEVINFO_DATA Info;
    HDEVINFO Set;
    ULONG Index;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Devices); Index++)
    {
        winetest_push_context("%s", Devices[Index].Name);
        Set = SetupDiCreateDeviceInfoList(NULL, NULL);
        ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed, error %lu\n", GetLastError());
        Info.cbSize = sizeof(Info);
        Result = SetupDiCreateDeviceInfoW(Set, L"LNT_INBOX_NULL", Devices[Index].Class, NULL, NULL, DICD_GENERATE_ID, &Info);
        ok(Result, "SetupDiCreateDeviceInfoW failed, error %lu\n", GetLastError());
        Result = Result && SetIds(Set, &Info, SPDRP_HARDWAREID, Devices[Index].HardwareIds);
        ok(Result, "setting the hardware IDs failed, error %lu\n", GetLastError());
        Result = Result && SetIds(Set, &Info, SPDRP_COMPATIBLEIDS, Devices[Index].CompatibleIds);
        ok(Result, "setting the compatible IDs failed, error %lu\n", GetLastError());
        Result = Result && SetupDiBuildDriverInfoList(Set, &Info, SPDIT_COMPATDRIVER);
        ok(Result, "SetupDiBuildDriverInfoList failed, error %lu\n", GetLastError());

        if (Result && !SetupDiEnumDriverInfoW(Set, &Info, SPDIT_COMPATDRIVER, 0, &Driver))
        {
            if (Devices[Index].Inbox || is_reactos())
                ok(FALSE, "no inbox entry matches the device\n");
            else
                skip("the package of the vendor is not installed\n");
        }
        else if (Result)
        {
            Detail->cbSize = sizeof(*Detail);
            Result = SetupDiGetDriverInfoDetailW(Set, &Info, &Driver, Detail, sizeof(Buffer), NULL);
            ok(Result, "SetupDiGetDriverInfoDetailW failed, error %lu\n", GetLastError());
            if (Result)
            {
                trace("%ls [%ls] \"%ls\"\n", Detail->InfFileName, Detail->SectionName, Driver.Description);
                ok(HasNullService(Detail->InfFileName, Detail->SectionName), "%ls [%ls] names a service\n",
                   Detail->InfFileName, Detail->SectionName);
            }
        }

        SetupDiDestroyDeviceInfoList(Set);
        winetest_pop_context();
    }
}
