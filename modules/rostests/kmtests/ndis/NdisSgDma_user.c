/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Checks NdisMRegisterScatterGatherDma and the scatter/gather lists NDIS builds for a miniport
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#include <kmt_test.h>
#include <winuser.h>
#include <setupapi.h>
#include <newdev.h>
#include "NdisSgDma.h"

static BOOL NdisSgDevicePresent(VOID)
{
    static const DWORD Properties[] = { SPDRP_HARDWAREID, SPDRP_COMPATIBLEIDS };
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    WCHAR Ids[512];
    HDEVINFO Devices;
    BOOL Found = FALSE;
    DWORD Index, Property;
    PWSTR Id;

    Devices = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (Devices == INVALID_HANDLE_VALUE)
        return FALSE;
    for (Index = 0; !Found && SetupDiEnumDeviceInfo(Devices, Index, &Device); ++Index)
    {
        for (Property = 0; !Found && Property < RTL_NUMBER_OF(Properties); ++Property)
        {
            ZeroMemory(Ids, sizeof(Ids));
            if (!SetupDiGetDeviceRegistryPropertyW(Devices, &Device, Properties[Property], NULL, (PBYTE)Ids,
                                                   sizeof(Ids) - sizeof(WCHAR), NULL))
                continue;
            for (Id = Ids; *Id && !Found; Id += wcslen(Id) + 1)
                Found = !_wcsicmp(Id, NDISSG_HARDWARE_ID);
        }
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Found;
}

static BOOL NdisSgRead(HKEY Key, PCWSTR Name, PULONG Value)
{
    DWORD Size = sizeof(*Value), Type = 0;

    return RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)Value, &Size) == ERROR_SUCCESS && Type == REG_DWORD;
}

static PCSTR NdisSgCacheName(ULONG Cache)
{
    switch (Cache)
    {
        case NDISSG_CACHE_WRITEBACK: return "write-back (PCD, PWT and PAT clear)";
        case NDISSG_CACHE_NONCACHED: return "non-cached (PCD and PWT set)";
        default: return "of an unrecognised cache type";
    }
}

START_TEST(NdisSgDma)
{
    WCHAR InfPath[MAX_PATH];
    ULONG Done = 0, Value, Size, Required;
    BOOL Reboot = FALSE;
    PWSTR Filename;
    HKEY Key = NULL;
    DWORD Length, Start;
    ULONG i;

    if (skip(NdisSgDevicePresent(), "No %ls device to bind the test miniport to\n", NDISSG_HARDWARE_ID))
        return;
    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = Length && Length < RTL_NUMBER_OF(InfPath) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_ndissg.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "Cannot build the INF path\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_ndissg.inf");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY);

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Installing the test miniport failed: %lu\n", GetLastError());

    Start = GetTickCount();
    do
    {
        if (!Key)
            RegOpenKeyExW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY, 0, KEY_QUERY_VALUE, &Key);
        if (Key && NdisSgRead(Key, L"Done", &Done) && Done)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Done == 1, "The test miniport did not report its results\n");
    if (!Key || Done != 1)
    {
        if (Key)
            RegCloseKey(Key);
        return;
    }

    ok(NdisSgRead(Key, L"Registration", &Value) && Value == STATUS_SUCCESS, "Registration attributes: %#lx\n", Value);
    for (i = 0; i < NDISSG_MAPPING_COUNT; ++i)
    {
        Value = Size = Required = 0;
        ok(NdisSgRead(Key, NdisSgStatusNames[i], &Value) && Value == STATUS_SUCCESS,
           "Mapping %lu: NdisMRegisterScatterGatherDma returned %#lx\n", NdisSgMappings[i], Value);
        ok(NdisSgRead(Key, NdisSgSizeNames[i], &Size), "Mapping %lu: no size recorded\n", NdisSgMappings[i]);
        ok(NdisSgRead(Key, NdisSgRequiredNames[i], &Required), "Mapping %lu: no required size recorded\n", NdisSgMappings[i]);
        ok(Size != NDISSG_UNSET, "Mapping %lu: ScatterGatherListSize was not set\n", NdisSgMappings[i]);
        ok(Size >= Required, "Mapping %lu: ScatterGatherListSize %lu, a list needs %lu\n", NdisSgMappings[i], Size, Required);
        trace("Mapping %lu: ScatterGatherListSize %lu, list needs %lu\n", NdisSgMappings[i], Size, Required);
    }

    for (i = 0; i < NDISSG_CACHE_COUNT; ++i)
    {
        ULONG Allocated = 0, Cache = NDISSG_CACHE_UNREADABLE, Logical = 0, Data = 0;
        BOOL Cached = i != 0;

        NdisSgRead(Key, NdisSgSharedNames[i][NDISSG_SHARED_ALLOCATED], &Allocated);
        NdisSgRead(Key, NdisSgSharedNames[i][NDISSG_SHARED_CACHE], &Cache);
        NdisSgRead(Key, NdisSgSharedNames[i][NDISSG_SHARED_LOGICAL], &Logical);
        NdisSgRead(Key, NdisSgSharedNames[i][NDISSG_SHARED_DATA], &Data);
        ok(Allocated == 1, "Cached %d: NdisMAllocateSharedMemory returned no memory\n", Cached);
        if (skip(Cache != NDISSG_CACHE_UNREADABLE, "Cached %d: no page table entry reader for this architecture\n", Cached))
            continue;
        ok(Cache == (Cached ? NDISSG_CACHE_WRITEBACK : NDISSG_CACHE_NONCACHED),
           "Cached %d: the page table entry maps the buffer %s, expected %s\n",
           Cached, NdisSgCacheName(Cache), NdisSgCacheName(Cached ? NDISSG_CACHE_WRITEBACK : NDISSG_CACHE_NONCACHED));
        ok(Logical == 1, "Cached %d: the logical address is not the buffer's physical address\n", Cached);
        ok(Data == 1, "Cached %d: the buffer did not keep its bytes\n", Cached);
    }

    Value = 0;
    if (!skip(!NdisSgRead(Key, L"NoHighMemory", &Value) || !Value, "No memory above 4 GB to map\n"))
    {
        for (i = 0; i < NDISSG_WIDTH_COUNT; ++i)
        {
            ULONG Status = NDISSG_UNSET, SharedHigh = NDISSG_UNSET, ListStatus = NDISSG_UNSET, Elements = 0;
            ULONG ListLength = 0, Reachable = NDISSG_UNSET, Matches = NDISSG_UNSET, Direct = NDISSG_UNSET;
            ULONG Bits = NdisSgWidthFlags[i] ? 64 : 32;

            NdisSgRead(Key, NdisSgWidthNames[i][0], &Status);
            NdisSgRead(Key, NdisSgWidthNames[i][1], &SharedHigh);
            NdisSgRead(Key, NdisSgWidthNames[i][2], &ListStatus);
            NdisSgRead(Key, NdisSgWidthNames[i][3], &Elements);
            NdisSgRead(Key, NdisSgWidthNames[i][4], &ListLength);
            NdisSgRead(Key, NdisSgWidthNames[i][5], &Reachable);
            NdisSgRead(Key, NdisSgWidthNames[i][6], &Matches);
            NdisSgRead(Key, NdisSgWidthNames[i][7], &Direct);
            ok(Status == STATUS_SUCCESS, "%lu-bit: NdisMRegisterScatterGatherDma returned %#lx\n", Bits, Status);
            ok(ListStatus == STATUS_SUCCESS, "%lu-bit: NdisMAllocateNetBufferSGList returned %#lx\n", Bits, ListStatus);
            ok(Elements >= 1, "%lu-bit: %lu list elements\n", Bits, Elements);
            ok(ListLength == NDISSG_HIGH_LENGTH, "%lu-bit: the list covers %lu bytes\n", Bits, ListLength);
            ok(Matches == 1, "%lu-bit: the list does not hold the buffer's bytes (%#lx)\n", Bits, Matches);
            if (NdisSgWidthFlags[i])
            {
                ok(Direct == 1, "64-bit: the list does not point at the buffer (%#lx)\n", Direct);
            }
            else
            {
                ok(SharedHigh == 0, "32-bit: shared memory above 4 GB (%#lx)\n", SharedHigh);
                ok(Reachable == 1, "32-bit: the list reaches above 4 GB (%#lx)\n", Reachable);
                ok(Direct == 0, "32-bit: the list points at the buffer above 4 GB (%#lx)\n", Direct);
            }
        }
    }
    RegCloseKey(Key);
}

START_TEST(NdisCheckForHang)
{
    WCHAR InfPath[MAX_PATH];
    ULONG Irql = NDISSG_UNSET, One = 1, Zero = 0, Done = 0;
    BOOL Reboot = FALSE, Found = FALSE;
    PWSTR Filename;
    HKEY Key = NULL;
    DWORD Length, Start;

    if (skip(NdisSgDevicePresent(), "No %ls device to bind the test miniport to\n", NDISSG_HARDWARE_ID))
        return;
    Length = GetModuleFileNameW(NULL, InfPath, RTL_NUMBER_OF(InfPath));
    Filename = Length && Length < RTL_NUMBER_OF(InfPath) ? wcsrchr(InfPath, L'\\') : NULL;
    if (!Filename || Filename - InfPath + RTL_NUMBER_OF(L"\\kmtest_ndissg.inf") > RTL_NUMBER_OF(InfPath))
    {
        ok(FALSE, "Cannot build the INF path\n");
        return;
    }
    wcscpy(Filename + 1, L"kmtest_ndissg.inf");
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY);
    ok(RegCreateKeyExW(HKEY_LOCAL_MACHINE, NDISSG_PARAMETERS_KEY, 0, NULL, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS,
       "Cannot create the parameters key\n");
    if (!Key)
        return;
    RegSetValueExW(Key, L"HangCheck", 0, REG_DWORD, (PBYTE)&One, sizeof(One));

    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Installing the test miniport failed: %lu\n", GetLastError());

    Start = GetTickCount();
    do
    {
        Found = NdisSgRead(Key, L"HangIrql", &Irql);
        if (Found)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Found, "MiniportCheckForHangEx was not called\n");
    if (Found)
        ok(Irql == 0, "MiniportCheckForHangEx ran at IRQL %lu, expected PASSIVE_LEVEL\n", Irql);

    RegSetValueExW(Key, L"HangCheck", 0, REG_DWORD, (PBYTE)&Zero, sizeof(Zero));
    RegDeleteValueW(Key, L"Done");
    Reboot = TRUE;
    ok(UpdateDriverForPlugAndPlayDevicesW(NULL, NDISSG_HARDWARE_ID, InfPath, INSTALLFLAG_FORCE | INSTALLFLAG_NONINTERACTIVE, &Reboot),
       "Reinstalling the test miniport failed: %lu\n", GetLastError());
    ok(!Reboot, "Reinstalling the started test miniport needs a reboot\n");
    Start = GetTickCount();
    do
    {
        if (NdisSgRead(Key, L"Done", &Done) && Done)
            break;
        Sleep(100);
    } while (GetTickCount() - Start < 10000);
    ok(Done == 1, "The started test miniport was not restarted by the reinstall\n");
    RegCloseKey(Key);
}
