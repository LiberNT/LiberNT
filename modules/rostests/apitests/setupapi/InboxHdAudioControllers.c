/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which PCI HD Audio controllers the inbox HD Audio bus driver matches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>

static const GUID SystemClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

static const struct
{
    WORD Vendor;
    WORD Device;
    DWORD Subsystem;
    BYTE Revision;
    DWORD ClassCode;
    BOOL Matches;
    BOOL X86Only;
    BOOL LiberNTOnly;
} Controllers[] =
{
    { 0x1234, 0x5678, 0x00011234, 0x00, 0x040300, TRUE, FALSE, FALSE },
    { 0x1234, 0x5678, 0x00011234, 0x00, 0x040100, FALSE, FALSE, FALSE },
    /* LiberNTOnly: the inbox driver of Windows 11 does not match these, LiberNT has no other driver for them */
    { 0x8086, 0xA0C8, 0x00011234, 0x00, 0x040100, TRUE, TRUE, TRUE },
    { 0x8086, 0x43C8, 0x00011234, 0x00, 0x040300, TRUE, FALSE, FALSE },
    { 0x8086, 0x43C8, 0x00011234, 0x00, 0x040100, TRUE, TRUE, TRUE },
    { 0x8086, 0x7A50, 0x00011234, 0x00, 0x040100, TRUE, TRUE, TRUE },
    { 0x8086, 0x7A50, 0x00011234, 0x00, 0x040300, TRUE, FALSE, FALSE },
    { 0x8086, 0x7A51, 0x00011234, 0x00, 0x040100, FALSE, FALSE, FALSE },
    { 0x8086, 0x43C7, 0x00011234, 0x00, 0x040100, FALSE, FALSE, FALSE },
};

static DWORD
AppendId(PWSTR Ids, DWORD Used, DWORD Count, PCWSTR Format, ...)
{
    va_list Args;
    int Length;

    va_start(Args, Format);
    Length = _vsnwprintf(Ids + Used, Count - Used, Format, Args);
    va_end(Args);
    ok(Length > 0, "the ID buffer is too small\n");
    return Used + (Length > 0 ? Length + 1 : 0);
}

static BOOL
SetIds(HDEVINFO Set, SP_DEVINFO_DATA *Info, ULONG Index)
{
    WORD Vendor = Controllers[Index].Vendor, Device = Controllers[Index].Device;
    DWORD Class = Controllers[Index].ClassCode;
    WCHAR Ids[512];
    DWORD Used;

    Used = AppendId(Ids, 0, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X&SUBSYS_%08X&REV_%02X", Vendor, Device,
                    Controllers[Index].Subsystem, Controllers[Index].Revision);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X&SUBSYS_%08X", Vendor, Device,
                    Controllers[Index].Subsystem);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X&CC_%06X", Vendor, Device, Class);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X&CC_%04X", Vendor, Device, Class >> 8);
    Ids[Used++] = UNICODE_NULL;
    if (!SetupDiSetDeviceRegistryPropertyW(Set, Info, SPDRP_HARDWAREID, (const BYTE *)Ids, Used * sizeof(WCHAR)))
        return FALSE;

    Used = AppendId(Ids, 0, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X&REV_%02X", Vendor, Device,
                    Controllers[Index].Revision);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&DEV_%04X", Vendor, Device);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&CC_%06X", Vendor, Class);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X&CC_%04X", Vendor, Class >> 8);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\VEN_%04X", Vendor);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\CC_%06X", Class);
    Used = AppendId(Ids, Used, ARRAYSIZE(Ids), L"PCI\\CC_%04X", Class >> 8);
    Ids[Used++] = UNICODE_NULL;
    return SetupDiSetDeviceRegistryPropertyW(Set, Info, SPDRP_COMPATIBLEIDS, (const BYTE *)Ids, Used * sizeof(WCHAR));
}

static BOOL
InstallsHdAudioBus(HDEVINFO Set, SP_DEVINFO_DATA *Info, SP_DRVINFO_DATA_W *Driver, PWSTR Package, DWORD Count)
{
    BYTE Buffer[8192];
    SP_DRVINFO_DETAIL_DATA_W *Detail = (SP_DRVINFO_DETAIL_DATA_W *)Buffer;
    WCHAR Section[MAX_PATH], Service[64];
    INFCONTEXT Context;
    PCWSTR Name;
    HINF Inf;
    BOOL Found = FALSE, Result;

    Detail->cbSize = sizeof(*Detail);
    Result = SetupDiGetDriverInfoDetailW(Set, Info, Driver, Detail, sizeof(Buffer), NULL);
    ok(Result, "SetupDiGetDriverInfoDetailW failed, error %lu\n", GetLastError());
    if (!Result)
        return FALSE;

    Inf = SetupOpenInfFileW(Detail->InfFileName, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "SetupOpenInfFileW(%ls) failed, error %lu\n", Detail->InfFileName, GetLastError());
    if (Inf == INVALID_HANDLE_VALUE)
        return FALSE;

    Result = SetupDiGetActualSectionToInstallW(Inf, Detail->SectionName, Section, ARRAYSIZE(Section) - 10, NULL, NULL);
    ok(Result, "SetupDiGetActualSectionToInstallW(%ls) failed, error %lu\n", Detail->SectionName, GetLastError());
    if (Result)
    {
        wcscat(Section, L".Services");
        Result = SetupFindFirstLineW(Inf, Section, L"AddService", &Context);
        while (Result && !Found)
        {
            if (SetupGetStringFieldW(&Context, 1, Service, ARRAYSIZE(Service), NULL))
                Found = !_wcsicmp(Service, L"HDAudBus");
            Result = SetupFindNextMatchLineW(&Context, L"AddService", &Context);
        }
    }
    SetupCloseInfFile(Inf);

    Name = wcsrchr(Detail->InfFileName, L'\\');
    _snwprintf(Package, Count, L"%ls [%ls] %ls", Name ? Name + 1 : Detail->InfFileName, Detail->SectionName,
               Found ? Service : L"");
    Package[Count - 1] = UNICODE_NULL;
    return Found;
}

START_TEST(InboxHdAudioControllers)
{
    SP_DRVINFO_DATA_W Driver = { sizeof(Driver) };
    SP_DEVINFO_DATA Info;
    SYSTEM_INFO System;
    WCHAR Package[MAX_PATH], BusPackage[MAX_PATH];
    HDEVINFO Set;
    ULONG Index, Member, BusDrivers;
    BOOL Result, IsX86, Matches;
    DWORD Error;

    GetNativeSystemInfo(&System);
    IsX86 = System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL ||
            System.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64;

    for (Index = 0; Index < ARRAYSIZE(Controllers); Index++)
    {
        winetest_push_context("%04X:%04X class %06lX", Controllers[Index].Vendor, Controllers[Index].Device,
                              Controllers[Index].ClassCode);
        Set = SetupDiCreateDeviceInfoList(NULL, NULL);
        ok(Set != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed, error %lu\n", GetLastError());
        Info.cbSize = sizeof(Info);
        Result = SetupDiCreateDeviceInfoW(Set, L"LNT_INBOX_HDAUDIO", &SystemClass, NULL, NULL, DICD_GENERATE_ID, &Info);
        ok(Result, "SetupDiCreateDeviceInfoW failed, error %lu\n", GetLastError());
        Result = Result && SetIds(Set, &Info, Index);
        ok(Result, "setting the device IDs failed, error %lu\n", GetLastError());
        Result = Result && SetupDiBuildDriverInfoList(Set, &Info, SPDIT_COMPATDRIVER);
        ok(Result, "SetupDiBuildDriverInfoList failed, error %lu\n", GetLastError());

        BusDrivers = 0;
        BusPackage[0] = UNICODE_NULL;
        for (Member = 0; Result; Member++)
        {
            if (!SetupDiEnumDriverInfoW(Set, &Info, SPDIT_COMPATDRIVER, Member, &Driver))
            {
                Error = GetLastError();
                ok(Error == ERROR_NO_MORE_ITEMS, "SetupDiEnumDriverInfoW(%lu) failed, error %lu\n", Member, Error);
                break;
            }
            Package[0] = UNICODE_NULL;
            if (InstallsHdAudioBus(Set, &Info, &Driver, Package, ARRAYSIZE(Package)))
            {
                BusDrivers++;
                wcscpy(BusPackage, Package);
            }
            trace("driver %lu: %ls\n", Member, Package);
        }

        Matches = Controllers[Index].Matches && (IsX86 || !Controllers[Index].X86Only) &&
                  (is_reactos() || !Controllers[Index].LiberNTOnly);
        if (Matches)
            ok(BusDrivers > 0, "no HD Audio bus driver matches this controller\n");
        else
            ok(BusDrivers == 0, "%lu HD Audio bus drivers match this device, %ls\n", BusDrivers, BusPackage);

        SetupDiDestroyDeviceInfoList(Set);
        winetest_pop_context();
    }
}
