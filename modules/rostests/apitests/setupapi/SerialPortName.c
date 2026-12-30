/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the names and DOS links of running serial ports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include <apitest.h>
#include <windows.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <ddk/msports.h>
#include <devguid.h>

static void
CheckPort(HDEVINFO Set, SP_DEVINFO_DATA *Device, WCHAR *Id, BYTE *Used)
{
    WCHAR Port[8] = {0}, Friendly[512], Path[16], Target[MAX_PATH], Value[8];
    DWORD Size = sizeof(Port), Type, Length, Number = 0, i;
    HKEY Key;
    LONG Error;
    HANDLE Handle;
    BOOL Result;
    GUID Interface = GUID_DEVINTERFACE_COMPORT;
    ULONG Chars = 0;
    CONFIGRET Cr;

    if (!_wcsnicmp(Id, L"ACPI\\PNP0501\\", ARRAYSIZE(L"ACPI\\PNP0501\\") - 1))
    {
        LOG_CONF Boot;
        RES_DES Resource;

        Cr = CM_Get_First_Log_Conf(&Boot, Device->DevInst, BOOT_LOG_CONF);
        ok(Cr == CR_SUCCESS, "%ls boot configuration cr %lu\n", Id, Cr);
        if (Cr == CR_SUCCESS)
        {
            Cr = CM_Get_Next_Res_Des(&Resource, Boot, ResType_IO, NULL, 0);
            if (Cr == CR_NO_MORE_RES_DES)
                Cr = CM_Get_Next_Res_Des(&Resource, Boot, ResType_Mem, NULL, 0);
            ok(Cr == CR_SUCCESS, "%ls no boot I/O or memory range, cr %lu\n", Id, Cr);
            if (Cr == CR_SUCCESS)
                CM_Free_Res_Des_Handle(Resource);
            CM_Free_Log_Conf_Handle(Boot);
        }
    }

    Key = SetupDiOpenDevRegKey(Set, Device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
    ok(Key != INVALID_HANDLE_VALUE, "%ls opening device parameters failed %lu\n", Id, GetLastError());
    if (Key == INVALID_HANDLE_VALUE)
        return;

    Error = RegQueryValueExW(Key, L"PortName", NULL, &Type, (BYTE *)Port, &Size);
    RegCloseKey(Key);
    ok(!Error, "%ls reading PortName failed %ld\n", Id, Error);
    if (Error)
        return;

    Result = Type == REG_SZ && Size >= 5 * sizeof(WCHAR) && Size <= sizeof(Port) &&
             !(Size % sizeof(WCHAR)) && !Port[Size / sizeof(WCHAR) - 1] &&
             !wcsncmp(Port, L"COM", 3) && Port[3] != L'0';
    for (i = 3; Result && i + 1 < Size / sizeof(WCHAR); ++i)
    {
        Result = Port[i] >= L'0' && Port[i] <= L'9';
        Number = 10 * Number + Port[i] - L'0';
    }
    ok(Result && Number <= COMDB_MAX_PORTS_ARBITRATED, "%ls invalid PortName type %lu size %lu\n", Id, Type, Size);
    if (!Result || Number > COMDB_MAX_PORTS_ARBITRATED)
        return;

    ok(!Used[Number], "%ls duplicate %ls\n", Id, Port);
    Used[Number] = TRUE;
    Result = SetupDiGetDeviceRegistryPropertyW(Set, Device, SPDRP_FRIENDLYNAME, &Type, (BYTE *)Friendly, sizeof(Friendly), &Length);
    ok(Result && Type == REG_SZ && Length >= sizeof(WCHAR) && Length <= sizeof(Friendly) &&
       !Friendly[Length / sizeof(WCHAR) - 1] && wcsstr(Friendly, Port), "%ls friendly name missing %ls\n", Id, Port);

    Length = QueryDosDeviceW(Port, Target, ARRAYSIZE(Target));
    ok(Length != 0, "%ls QueryDosDevice(%ls) failed %lu\n", Id, Port, GetLastError());
    if (Length)
    {
        Length = sizeof(Value);
        Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", Target, RRF_RT_REG_SZ, NULL, Value, &Length);
        ok(!Error && Length == Size && !wcscmp(Value, Port), "%ls SERIALCOMM %ls expected %ls, error %ld\n", Id, Target, Port, Error);
    }

    Cr = CM_Get_Device_Interface_List_SizeW(&Chars, &Interface, Id, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    ok(Cr == CR_SUCCESS && Chars > 1, "%ls %ls COM interface cr %lu length %lu\n", Id, Port, Cr, Chars);
    _snwprintf(Path, ARRAYSIZE(Path), L"\\\\.\\%ls", Port);
    Handle = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%ls opening %ls failed %lu\n", Id, Path, GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Handle);
}

START_TEST(SerialPortName)
{
    BYTE Used[COMDB_MAX_PORTS_ARBITRATED + 1] = {0};
    WCHAR Service[MAX_PATH], Id[MAX_DEVICE_ID_LEN];
    SP_DEVINFO_DATA Device = { sizeof(Device) };
    ULONG Status, Problem;
    DWORD Index, Count = 0;
    CONFIGRET Cr;
    HDEVINFO Set;

    Set = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, NULL, NULL, DIGCF_PRESENT);
    ok(Set != INVALID_HANDLE_VALUE, "Enumerating ports failed %lu\n", GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    for (Index = 0; SetupDiEnumDeviceInfo(Set, Index, &Device); ++Index)
    {
        if (!SetupDiGetDeviceRegistryPropertyW(Set, &Device, SPDRP_SERVICE, NULL, (BYTE *)Service, sizeof(Service), NULL) ||
            _wcsicmp(Service, L"serial") != 0)
            continue;

        Cr = CM_Get_DevNode_Status(&Status, &Problem, Device.DevInst, 0);
        ok(Cr == CR_SUCCESS, "Port %lu status cr %lu\n", Index, Cr);
        if (Cr != CR_SUCCESS || !(Status & DN_STARTED) || ((Status & DN_HAS_PROBLEM) && Problem == CM_PROB_USED_BY_DEBUGGER))
            continue;

        Cr = CM_Get_Device_IDW(Device.DevInst, Id, ARRAYSIZE(Id), 0);
        ok(Cr == CR_SUCCESS, "Port %lu ID cr %lu\n", Index, Cr);
        if (Cr == CR_SUCCESS)
        {
            CheckPort(Set, &Device, Id, Used);
            ++Count;
        }
    }
    ok(GetLastError() == ERROR_NO_MORE_ITEMS, "Enumeration failed %lu\n", GetLastError());
    SetupDiDestroyDeviceInfoList(Set);
    if (!Count)
        skip("No started serial ports\n");
}
