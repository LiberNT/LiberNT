/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that common onboard network adapters have a driver before anything is downloaded
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>

#define RANK_COMPATIBLE_IN_INF 0x3000

static const GUID NetClass = { 0x4d36e972, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

static const struct
{
    WORD Vendor;
    WORD Device;
    DWORD Subsystem;
    BYTE Revision;
} Adapters[] =
{
    { 0x10EC, 0x8168, 0x85541043, 0x0C },
    { 0x10EC, 0x8168, 0x86771043, 0x15 },
    { 0x10EC, 0x8125, 0x87D71043, 0x05 },
    { 0x10EC, 0x8136, 0x84321043, 0x05 },
};

static DWORD
FormatIds(PWSTR Ids, DWORD Count, PCWSTR Format, WORD Vendor, WORD Device, DWORD Value)
{
    DWORD Length = _snwprintf(Ids, Count, Format, Vendor, Device, Value);

    return Length + 1;
}

static BOOL
SetIds(HDEVINFO Set, SP_DEVINFO_DATA *Info, ULONG Index)
{
    WORD Vendor = Adapters[Index].Vendor, Device = Adapters[Index].Device;
    WCHAR Ids[256], Format[64];
    DWORD Length;

    _snwprintf(Format, ARRAYSIZE(Format), L"PCI\\VEN_%%04X&DEV_%%04X&SUBSYS_%%08X&REV_%02X", Adapters[Index].Revision);
    Length = FormatIds(Ids, ARRAYSIZE(Ids), Format, Vendor, Device, Adapters[Index].Subsystem);
    Length += FormatIds(Ids + Length, ARRAYSIZE(Ids) - Length, L"PCI\\VEN_%04X&DEV_%04X&SUBSYS_%08X", Vendor, Device,
                        Adapters[Index].Subsystem);
    Length += FormatIds(Ids + Length, ARRAYSIZE(Ids) - Length, L"PCI\\VEN_%04X&DEV_%04X&CC_%06X", Vendor, Device, 0x020000);
    Length += FormatIds(Ids + Length, ARRAYSIZE(Ids) - Length, L"PCI\\VEN_%04X&DEV_%04X&CC_%04X", Vendor, Device, 0x0200);
    Ids[Length++] = UNICODE_NULL;
    if (!SetupDiSetDeviceRegistryPropertyW(Set, Info, SPDRP_HARDWAREID, (const BYTE *)Ids, Length * sizeof(WCHAR)))
        return FALSE;

    Length = FormatIds(Ids, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X&REV_%02X", Vendor, Device, Adapters[Index].Revision);
    Length += FormatIds(Ids + Length, ARRAYSIZE(Ids) - Length, L"PCI\\VEN_%04X&DEV_%04X", Vendor, Device, 0);
    Ids[Length++] = UNICODE_NULL;
    return SetupDiSetDeviceRegistryPropertyW(Set, Info, SPDRP_COMPATIBLEIDS, (const BYTE *)Ids, Length * sizeof(WCHAR));
}

static VOID
CheckBasicDriverRank(HDEVINFO Set, SP_DEVINFO_DATA *Info, SP_DRVINFO_DATA_W *Driver)
{
    BYTE Buffer[4096];
    SP_DRVINFO_DETAIL_DATA_W *Detail = (SP_DRVINFO_DETAIL_DATA_W *)Buffer;
    SP_DRVINSTALL_PARAMS Params = { sizeof(Params) };
    PCWSTR Name;
    BOOL Result;

    Detail->cbSize = sizeof(*Detail);
    Result = SetupDiGetDriverInfoDetailW(Set, Info, Driver, Detail, sizeof(Buffer), NULL);
    ok(Result, "SetupDiGetDriverInfoDetailW failed, error %lu\n", GetLastError());
    if (!Result)
        return;

    Name = wcsrchr(Detail->InfFileName, L'\\');
    if (!Name || _wcsicmp(Name + 1, L"netbasic.inf"))
        return;

    Result = SetupDiGetDriverInstallParamsW(Set, Info, Driver, &Params);
    ok(Result, "SetupDiGetDriverInstallParamsW failed, error %lu\n", GetLastError());
    ok((Params.Rank & 0xF000) == RANK_COMPATIBLE_IN_INF,
       "the basic driver has rank 0x%lx and may keep a driver made for the adapter away\n", Params.Rank);
}

START_TEST(InboxNetworkAdapters)
{
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    SP_DEVINFO_DATA Info;
    HDEVINFO Set;
    ULONG Index;
    BOOL Result;

    for (Index = 0; Index < ARRAYSIZE(Adapters); Index++)
    {
        winetest_push_context("%04X:%04X rev %02X", Adapters[Index].Vendor, Adapters[Index].Device,
                              Adapters[Index].Revision);
        Set = SetupDiCreateDeviceInfoList(&NetClass, NULL);
        ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed, error %lu\n", GetLastError());
        Info.cbSize = sizeof(Info);
        Result = SetupDiCreateDeviceInfoW(Set, L"LNT_INBOX_NIC", &NetClass, NULL, NULL, DICD_GENERATE_ID, &Info);
        ok(Result, "SetupDiCreateDeviceInfoW failed, error %lu\n", GetLastError());
        Result = Result && SetIds(Set, &Info, Index);
        ok(Result, "setting the device IDs failed, error %lu\n", GetLastError());
        Result = Result && SetupDiBuildDriverInfoList(Set, &Info, SPDIT_COMPATDRIVER);
        ok(Result, "SetupDiBuildDriverInfoList failed, error %lu\n", GetLastError());
        Result = Result && SetupDiEnumDriverInfoW(Set, &Info, SPDIT_COMPATDRIVER, 0, &Driver);
        ok(Result, "no driver for this adapter, error %lu\n", GetLastError());
        if (Result)
            CheckBasicDriverRank(Set, &Info, &Driver);
        SetupDiDestroyDeviceInfoList(Set);
        winetest_pop_context();
    }
}
