/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What programs read when a device text names a message of its bus driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include <initguid.h>
#include <devpkey.h>
#include <setupapi.h>
#include <cfgmgr32.h>

#include <devguid.h>

static void
CheckText(HDEVINFO Set, PSP_DEVINFO_DATA Data, const DEVPROPKEY *Key, DWORD Property, PCWSTR Expected)
{
    WCHAR Text[512];
    CHAR Ansi[512], ExpectedA[512];
    DWORD Size, Type, Bytes = (lstrlenW(Expected) + 1) * sizeof(WCHAR);
    DWORD BytesA = WideCharToMultiByte(CP_ACP, 0, Expected, -1, ExpectedA, sizeof(ExpectedA), NULL, NULL);
    CONFIGRET Cr;
    BOOL Result;

    if (!BytesA || Bytes > sizeof(Text))
    {
        ok(0, "invalid test string length %lu / %lu\n", Bytes, BytesA);
        return;
    }

    Size = Bytes - 1;
    Type = ~0u;
    Cr = CM_Get_DevNode_PropertyW(Data->DevInst, Key, &Type, (PBYTE)Text, &Size, 0);
    ok(Cr == CR_BUFFER_SMALL && Type == DEVPROP_TYPE_STRING && Size == Bytes,
       "%ls CM short %lx type %lx size %lu\n", Expected, Cr, Type, Size);
    Size = Bytes;
    Text[0] = 0;
    Cr = CM_Get_DevNode_PropertyW(Data->DevInst, Key, &Type, (PBYTE)Text, &Size, 0);
    ok(Cr == CR_SUCCESS && Type == DEVPROP_TYPE_STRING && Size == Bytes && !memcmp(Text, Expected, Bytes),
       "%ls CM %lx type %lx size %lu\n", Expected, Cr, Type, Size);
    Type = ~0u;
    Result = SetupDiGetDevicePropertyW(Set, Data, Key, &Type, NULL, 0, &Size, 0);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Type == DEVPROP_TYPE_STRING && Size == Bytes,
       "%ls Setup short %lu type %lx size %lu\n", Expected, GetLastError(), Type, Size);
    Text[0] = 0;
    Result = SetupDiGetDevicePropertyW(Set, Data, Key, &Type, (PBYTE)Text, Bytes, &Size, 0);
    ok(Result && Type == DEVPROP_TYPE_STRING && Size == Bytes && !memcmp(Text, Expected, Bytes),
       "%ls Setup %lu type %lx size %lu\n", Expected, GetLastError(), Type, Size);
    if (Property == ~0u)
        return;

    Size = 0;
    Type = ~0u;
    Cr = CM_Get_DevNode_Registry_PropertyW(Data->DevInst, Property + 1, &Type, NULL, &Size, 0);
    ok(Cr == CR_BUFFER_SMALL && Type == REG_SZ && Size == Bytes,
       "%ls CM registry short %lx type %lx size %lu\n", Expected, Cr, Type, Size);
    Size = Bytes;
    Text[0] = 0;
    Cr = CM_Get_DevNode_Registry_PropertyW(Data->DevInst, Property + 1, &Type, Text, &Size, 0);
    ok(Cr == CR_SUCCESS && Type == REG_SZ && Size == Bytes && !memcmp(Text, Expected, Bytes),
       "%ls CM registry %lx type %lx size %lu\n", Expected, Cr, Type, Size);
    Size = BytesA - 1;
    Type = ~0u;
    Cr = CM_Get_DevNode_Registry_PropertyA(Data->DevInst, Property + 1, &Type, Ansi, &Size, 0);
    ok(Cr == CR_BUFFER_SMALL && Type == REG_SZ && Size == BytesA,
       "%ls CM registry A short %lx type %lx size %lu\n", Expected, Cr, Type, Size);
    Size = BytesA;
    Ansi[0] = 0;
    Cr = CM_Get_DevNode_Registry_PropertyA(Data->DevInst, Property + 1, &Type, Ansi, &Size, 0);
    ok(Cr == CR_SUCCESS && Type == REG_SZ && Size == BytesA && !memcmp(Ansi, ExpectedA, BytesA),
       "%ls CM registry A %lx type %lx size %lu\n", Expected, Cr, Type, Size);

    Type = ~0u;
    Result = SetupDiGetDeviceRegistryPropertyW(Set, Data, Property, &Type, NULL, 0, &Size);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size == Bytes,
       "%ls Setup registry short %lu size %lu\n", Expected, GetLastError(), Size);
    Text[0] = 0;
    Result = SetupDiGetDeviceRegistryPropertyW(Set, Data, Property, &Type, (PBYTE)Text, Bytes, &Size);
    ok(Result && Type == REG_SZ && Size == Bytes && !memcmp(Text, Expected, Bytes),
       "%ls Setup registry %lu type %lx size %lu\n", Expected, GetLastError(), Type, Size);
    Ansi[0] = 0;
    Result = SetupDiGetDeviceRegistryPropertyA(Set, Data, Property, &Type, (PBYTE)Ansi, BytesA, &Size);
    ok(Result && Type == REG_SZ && Size == BytesA && !memcmp(Ansi, ExpectedA, BytesA),
       "%ls Setup registry A %lu type %lx size %lu\n", Expected, GetLastError(), Type, Size);
}

static void
CheckReferences(void)
{
    static const struct { PCWSTR Raw, Expected; } Cases[] =
    {
        { L"@System32\\drivers\\pci.sys,#512;Own words", L"Ethernet Controller" },
        { L"@System32\\drivers\\pci.sys,#65536;Own %1 words %2;(7,8,9)", L"PCI bus 7, device 8, function 9" },
        { L"@\\SystemRoot\\System32\\drivers\\pci.sys,#512", L"Ethernet Controller" },
        { L"@System32\\drivers\\pci.sys,#99999;Own words", L"Own words" },
        { L"@System32\\drivers\\pci.sys,#65536;Own words;(1)", L"PCI bus 1, device (null), function (null)" },
        { L"@missingfile.sys,#512", L"@missingfile.sys,#512" },
        { L"@missingfile.sys,#512;Own %1 words %2;(7,8,9)", L"Own 7 words 8" },
        { L"@some.inf,%name%;Words of an INF", L"Words of an INF" },
        { L"@missingfile.sys,#5;First;second %1;(value)", L"First;second value" },
        { L"plain;text", L"plain;text" }
    };
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Id[MAX_DEVICE_ID_LEN], Path[400], Raw[256];
    HDEVINFO Set;
    DWORD I, Size, Length, Type;
    LONG Error;
    HKEY Key;
    BOOL Created;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "creating set failed %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    Created = SetupDiCreateDeviceInfoW(Set, L"LNTBUSTEXT", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
              SetupDiRegisterDeviceInfo(Set, &Data, 0, NULL, NULL, NULL);
    ok(Created, "register failed %lu\n", GetLastError());
    if (Created)
    {
        Error = SetupDiGetDeviceInstanceIdW(Set, &Data, Id, ARRAYSIZE(Id), NULL) ? ERROR_SUCCESS : GetLastError();
        if (!Error)
        {
            wsprintfW(Path, L"SYSTEM\\CurrentControlSet\\Enum\\%ls", Id);
            Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_SET_VALUE | KEY_QUERY_VALUE, &Key);
        }
        ok(!Error, "opening instance key failed %ld\n", Error);
        if (!Error)
        {
            for (I = 0; I < ARRAYSIZE(Cases); ++I)
            {
                Length = (lstrlenW(Cases[I].Raw) + 1) * sizeof(WCHAR);
                Error = RegSetValueExW(Key, L"DeviceDesc", 0, REG_SZ, (const BYTE *)Cases[I].Raw, Length);
                ok(!Error, "setting %lu failed %ld\n", I, Error);
                if (Error)
                    break;
                CheckText(Set, &Data, &DEVPKEY_Device_DeviceDesc, SPDRP_DEVICEDESC, Cases[I].Expected);
                CheckText(Set, &Data, &DEVPKEY_NAME, ~0u, Cases[I].Expected);
                Size = sizeof(Raw);
                Error = RegQueryValueExW(Key, L"DeviceDesc", NULL, &Type, (PBYTE)Raw, &Size);
                ok(!Error && Size == Length && Type == REG_SZ && !memcmp(Raw, Cases[I].Raw, Length), "case %lu changed\n", I);
            }
            RegCloseKey(Key);
        }
        ok(SetupDiRemoveDevice(Set, &Data), "removing device failed %lu\n", GetLastError());
    }
    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(DeviceBusText)
{
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    WCHAR Expected[128], Text[512];
    DWORD I, Bus, Address, Size, Type;
    HDEVINFO Set;
    CONFIGRET Cr;

    CheckReferences();
    Set = SetupDiGetClassDevsW(NULL, L"PCI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;
    for (I = 0; SetupDiEnumDeviceInfo(Set, I, &Data); ++I)
    {
        Size = sizeof(Bus);
        Cr = CM_Get_DevNode_Registry_PropertyW(Data.DevInst, CM_DRP_BUSNUMBER, NULL, &Bus, &Size, 0);
        ok(Cr == CR_SUCCESS, "bus %lx\n", Cr);
        if (Cr != CR_SUCCESS)
            continue;
        Size = sizeof(Address);
        Cr = CM_Get_DevNode_Registry_PropertyW(Data.DevInst, CM_DRP_ADDRESS, NULL, &Address, &Size, 0);
        ok(Cr == CR_SUCCESS, "address %lx\n", Cr);
        if (Cr != CR_SUCCESS)
            continue;
        wsprintfW(Expected, L"PCI bus %lu, device %lu, function %lu", Bus, Address >> 16, Address & 0xffff);
        CheckText(Set, &Data, &DEVPKEY_Device_LocationInfo, SPDRP_LOCATION_INFORMATION, Expected);
        Size = sizeof(Text);
        Cr = CM_Get_DevNode_PropertyW(Data.DevInst, &DEVPKEY_Device_BusReportedDeviceDesc, &Type, (PBYTE)Text, &Size, 0);
        ok(Cr == CR_SUCCESS && Type == DEVPROP_TYPE_STRING && Size >= 4 && Size <= sizeof(Text) && Text[0] != L'@' &&
           Text[Size / sizeof(WCHAR) - 1] == 0 && Size == (lstrlenW(Text) + 1) * sizeof(WCHAR),
           "bus description %lx type %lx size %lu\n", Cr, Type, Size);
        if (Cr == CR_SUCCESS && Size >= 4 && Size <= sizeof(Text) && !Text[Size / sizeof(WCHAR) - 1])
            CheckText(Set, &Data, &DEVPKEY_Device_BusReportedDeviceDesc, ~0u, Text);
    }
    ok(I != 0, "no PCI device\n");
    SetupDiDestroyDeviceInfoList(Set);
}
