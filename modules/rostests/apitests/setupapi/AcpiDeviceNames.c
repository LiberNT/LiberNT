/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the names and capabilities ACPI gives the devices of AcpiDeviceNames.asl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>

typedef struct _DEVICE_NAMES
{
    PCWSTR Name;
    PCWSTR Device;
    /* NULL for a device without _UID, which gets its instance from its parent */
    PCWSTR Instance;
    PCWSTR Hardware;
    PCWSTR Compatible;
    ULONG Capabilities;
    BOOL Hidden;
} DEVICE_NAMES;

/* The lists are written with one ; between their strings */
static const DEVICE_NAMES Devices[] =
{
    { L"LNTT0001", L"ACPI\\VEN_LNTT&DEV_0001&SUBSYS_LNTS0002&REV_0012", L"Unit_1",
      L"ACPI\\VEN_LNTT&DEV_0001&SUBSYS_LNTS0002&REV_0012;ACPI\\VEN_LNTT&DEV_0001&SUBSYS_LNTS0002;"
      L"ACPI\\VEN_LNTT&DEV_0001&CLS_0001&SUBCLS_0006&PI_02;ACPI\\VEN_LNTT&DEV_0001&CLS_0001&SUBCLS_0006;"
      L"ACPI\\LNTT0001;*LNTT0001",
      L"ACPI\\VEN_LNTT&DEV_0001&REV_0012;ACPI\\VEN_LNTT&DEV_0001;"
      L"ACPI\\VEN_LNTT&CLS_0001&SUBCLS_0006&PI_02;ACPI\\VEN_LNTT&CLS_0001&SUBCLS_0006;ACPI\\VEN_LNTT;"
      L"ACPI\\CLS_0001&SUBCLS_0006&PI_02;ACPI\\CLS_0001&SUBCLS_0006;"
      L"*LNT0C01;ACPI\\LNTC0002;LNTC0002;ACPI\\LNTC0003", 0 },
    { L"LNT0002", L"ACPI\\LNT0002", NULL,
      L"ACPI\\VEN_LNT&DEV_0002&REV_1010006;ACPI\\VEN_LNT&DEV_0002;ACPI\\LNT0002;*LNT0002",
      L"ACPI\\LNTC0004;LNTC0004", 0 },
    { L"LNTT0003", L"ACPI\\LNTT0003", L"55661abc",
      L"ACPI\\VEN_LNTT&DEV_0003&SUBSYS_LNT0B0B;ACPI\\LNTT0003;*LNTT0003",
      L"ACPI\\VEN_LNTT&DEV_0003", 0 },
    { L"LNTT0004", L"ACPI\\LNTT0004", L"0",
      L"ACPI\\VEN_LNTT&DEV_0004&REV_0012;ACPI\\VEN_LNTT&DEV_0004;"
      L"ACPI\\VEN_LNTT&DEV_0004&CLS_00FE&SUBCLS_0000&PI_15;ACPI\\VEN_LNTT&DEV_0004&CLS_00FE&SUBCLS_0000;"
      L"ACPI\\LNTT0004;*LNTT0004",
      L"ACPI\\VEN_LNTT&CLS_00FE&SUBCLS_0000&PI_15;ACPI\\VEN_LNTT&CLS_00FE&SUBCLS_0000;ACPI\\VEN_LNTT;"
      L"ACPI\\CLS_00FE&SUBCLS_0000&PI_15;ACPI\\CLS_00FE&SUBCLS_0000", 0 },
    { L"LNTT0005", L"ACPI\\LNTT0005", L"1",
      L"ACPI\\VEN_LNTT&DEV_0005;ACPI\\LNTT0005;*LNTT0005",
      L"*LNT0C05", 0 },
    { L"LNT0008", L"ACPI\\LNT0008", NULL,
      L"ACPI\\VEN_LNT&DEV_0008;ACPI\\LNT0008;*LNT0008",
      L"", 0 },
    { L"LNTT0009", L"ACPI\\LNTT0009", L"1",
      L"ACPI\\VEN_LNTT&DEV_0009;ACPI\\LNTT0009;*LNTT0009",
      L"", CM_DEVCAP_EJECTSUPPORTED | CM_DEVCAP_REMOVABLE, TRUE },
    { L"LNTT0010", L"ACPI\\LNTT0010", L"1",
      L"ACPI\\VEN_LNTT&DEV_0010;ACPI\\LNTT0010;*LNTT0010",
      L"", CM_DEVCAP_REMOVABLE },
    { L"LNTR0000", L"ACPI\\LNTR0000", L"1",
      L"ACPI\\VEN_LNTR&DEV_0000;ACPI\\LNTR0000;*LNTR0000",
      L"*PNP0D80", CM_DEVCAP_RAWDEVICEOK },
    { L"LNTR0001", L"ACPI\\LNTR0001", L"1",
      L"ACPI\\VEN_LNTR&DEV_0001;ACPI\\LNTR0001;*LNTR0001",
      L"*PNP0A05", CM_DEVCAP_RAWDEVICEOK },
    { L"LNTR0002", L"ACPI\\LNTR0002", L"1",
      L"ACPI\\VEN_LNTR&DEV_0002;ACPI\\LNTR0002;*LNTR0002",
      L"*PNP0A06", CM_DEVCAP_RAWDEVICEOK },
    { L"LNTR0003", L"ACPI\\LNTR0003", L"1",
      L"ACPI\\VEN_LNTR&DEV_0003;ACPI\\LNTR0003;*LNTR0003",
      L"ACPI\\ACPI0010;ACPI0010", CM_DEVCAP_RAWDEVICEOK },
    { L"LNTR0004", L"ACPI\\LNTR0004", L"1",
      L"ACPI\\VEN_LNTR&DEV_0004;ACPI\\LNTR0004;*LNTR0004",
      L"ACPI\\ACPI0004;ACPI0004", CM_DEVCAP_RAWDEVICEOK },
    { L"LNTR0005", L"ACPI\\LNTR0005", L"1",
      L"ACPI\\VEN_LNTR&DEV_0005;ACPI\\LNTR0005;*LNTR0005",
      L"*PNP0B00", CM_DEVCAP_RAWDEVICEOK },
    { L"LNTR0006", L"ACPI\\LNTR0006", L"1",
      L"ACPI\\VEN_LNTR&DEV_0006;ACPI\\LNTR0006;*LNTR0006",
      L"*PNP0C32", CM_DEVCAP_RAWDEVICEOK },
};

/* A PCI interrupt link, a device without _HID and an absent device get no device node */
static const PCWSTR Absent[] = { L"LNTT0006", L"LNT0007", L"LNTT0011" };

static VOID
ReadList(DEVINST Device, ULONG Property, PWSTR List, ULONG Chars)
{
    ULONG Size = (Chars - 2) * sizeof(WCHAR), Type;
    ULONG Index;

    ZeroMemory(List, Chars * sizeof(WCHAR));
    if (CM_Get_DevNode_Registry_PropertyW(Device, Property, &Type, List, &Size, 0) != CR_SUCCESS)
    {
        List[0] = UNICODE_NULL;
        return;
    }
    for (Index = 0; List[Index] || List[Index + 1]; Index++)
    {
        if (!List[Index])
            List[Index] = L';';
    }
}

static VOID
ReadPrefix(PCWSTR Parent, PWSTR Prefix, DWORD Chars)
{
    DWORD Size = (Chars - 1) * sizeof(WCHAR), Type = REG_NONE;
    WCHAR Path[MAX_DEVICE_ID_LEN + 40];
    LONG Error;
    HKEY Key;

    ZeroMemory(Prefix, Chars * sizeof(WCHAR));
    _snwprintf(Path, ARRAYSIZE(Path) - 1, L"SYSTEM\\CurrentControlSet\\Enum\\%ls", Parent);
    Path[ARRAYSIZE(Path) - 1] = UNICODE_NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "%ls: error %ld\n", Path, Error);
    if (Error != ERROR_SUCCESS)
        return;
    Error = RegQueryValueExW(Key, L"ParentIdPrefix", NULL, &Type, (PBYTE)Prefix, &Size);
    ok(Error == ERROR_SUCCESS && Type == REG_SZ, "%ls: no prefix for its devices, error %ld type %lu\n", Path, Error, Type);
    RegCloseKey(Key);
}

START_TEST(AcpiDeviceNames)
{
    WCHAR Id[MAX_DEVICE_ID_LEN], Parent[MAX_DEVICE_ID_LEN], Prefix[64], Bare[32], List[1024];
    ULONG Found[ARRAYSIZE(Devices)] = { 0 };
    ULONG Caps, Size, Type, Status, Problem, Total = 0;
    SP_DEVINFO_DATA Data;
    PWSTR Instance;
    HDEVINFO Set;
    DEVINST Above;
    DWORD Index, I;

    Set = SetupDiGetClassDevsW(NULL, L"ACPI", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "SetupDiGetClassDevsW failed with %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Data.cbSize = sizeof(Data);
    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Data); Index++)
    {
        ReadList(Data.DevInst, CM_DRP_HARDWAREID, List, ARRAYSIZE(List));
        for (I = 0; I < ARRAYSIZE(Devices); I++)
        {
            _snwprintf(Bare, ARRAYSIZE(Bare) - 1, L"*%ls", Devices[I].Name);
            Bare[ARRAYSIZE(Bare) - 1] = UNICODE_NULL;
            if (wcsstr(List, Bare))
                break;
        }
        for (Size = 0; Size < ARRAYSIZE(Absent); Size++)
            ok(!wcsstr(List, Absent[Size]), "%ls has a device node\n", Absent[Size]);
        if (I == ARRAYSIZE(Devices) || !SetupDiGetDeviceInstanceIdW(Set, &Data, Id, ARRAYSIZE(Id), NULL))
            continue;
        Total++;
        Instance = wcsrchr(Id, L'\\');
        ok(Instance != NULL, "%ls has no instance\n", Id);
        if (!Instance)
            continue;
        *Instance++ = UNICODE_NULL;
        Found[I]++;

        Parent[0] = UNICODE_NULL;
        if (CM_Get_Parent(&Above, Data.DevInst, 0) == CR_SUCCESS)
            CM_Get_Device_IDW(Above, Parent, ARRAYSIZE(Parent), 0);
        ok(!_wcsicmp(Id, Devices[I].Device), "%ls: device ID '%ls', expected '%ls'\n", Devices[I].Name, Id, Devices[I].Device);
        trace("%ls instance '%ls' below %ls\n", Id, Instance, Parent);
        if (Devices[I].Instance)
            ok(!_wcsicmp(Instance, Devices[I].Instance), "%ls: instance '%ls', expected '%ls'\n", Id, Instance, Devices[I].Instance);
        else
        {
            ReadPrefix(Parent, Prefix, ARRAYSIZE(Prefix));
            ok(Prefix[0] && !_wcsicmp(Instance, Prefix), "%ls: instance '%ls', expected the parent's '%ls'\n", Id, Instance, Prefix);
        }

        ok(!wcscmp(List, Devices[I].Hardware), "%ls: hardware IDs '%ls', expected '%ls'\n", Id, List, Devices[I].Hardware);
        ReadList(Data.DevInst, CM_DRP_COMPATIBLEIDS, List, ARRAYSIZE(List));
        ok(!wcscmp(List, Devices[I].Compatible), "%ls: compatible IDs '%ls', expected '%ls'\n", Id, List, Devices[I].Compatible);

        Caps = 0;
        Size = sizeof(Caps);
        ok(CM_Get_DevNode_Registry_PropertyW(Data.DevInst, CM_DRP_CAPABILITIES, &Type, &Caps, &Size, 0) == CR_SUCCESS, "%ls: no capabilities\n", Id);
        ok(Caps == (CM_DEVCAP_SILENTINSTALL | (Devices[I].Instance ? CM_DEVCAP_UNIQUEID : 0) | Devices[I].Capabilities), "%ls: capabilities 0x%lx\n", Id, Caps);
        Status = Problem = 0;
        CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0);
        ok(!(Status & DN_STARTED) == !(Devices[I].Capabilities & CM_DEVCAP_RAWDEVICEOK), "%ls: status 0x%lx problem %lu\n", Id, Status, Problem);
        ok(!(Status & DN_NO_SHOW_IN_DM) == !Devices[I].Hidden, "%ls: status 0x%lx, expected %s\n", Id, Status, Devices[I].Hidden ? "hidden" : "shown");
    }
    SetupDiDestroyDeviceInfoList(Set);

    if (!Total)
    {
        skip("The firmware has no AcpiDeviceNames table\n");
        return;
    }
    for (I = 0; I < ARRAYSIZE(Devices); I++)
        ok(Found[I] == 1, "%lu devices named %ls\n", Found[I], Devices[I].Name);
}
