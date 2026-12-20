/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Win32_PnPEntity setup class names and WQL filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <setupapi.h>
#include <cfgmgr32.h>
#include <winreg.h>

/* SPDRP_CLASS may be available even when the device has no Class value. */
enum ClassValueState
{
    ClassUnknown,
    ClassAbsent,
    ClassPresent
};

static
enum ClassValueState
QueryClassValue(const WCHAR *Id)
{
    static const WCHAR Prefix[] = L"SYSTEM\\CurrentControlSet\\Enum\\";
    WCHAR Path[ARRAYSIZE(Prefix) + MAX_DEVICE_ID_LEN], Name[MAX_CLASS_NAME_LEN];
    DWORD Size = sizeof(Name);
    HKEY Key;
    LONG Status;

    swprintf(Path, ARRAYSIZE(Path), L"%ls%ls", Prefix, Id);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return ClassUnknown;
    Status = RegGetValueW(Key, NULL, L"Class", RRF_RT_REG_SZ, NULL, Name, &Size);
    RegCloseKey(Key);
    if (Status == ERROR_FILE_NOT_FOUND)
        return ClassAbsent;
    if (Status == ERROR_SUCCESS && Size >= sizeof(WCHAR) && Name[0])
        return ClassPresent;
    return ClassUnknown;
}

START_TEST(PnPEntity)
{
    IWbemServices *Services;
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object;
    WCHAR Id[MAX_DEVICE_ID_LEN], Class[MAX_CLASS_NAME_LEN];
    HDEVINFO Devices;
    LONG Known = 0, Usb = 0, Count;
    BSTR Name;
    ULONG Row = 0, Missing = 0, Unresolved = 0;
    HRESULT hr;

    hr = WmiInitialize();
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        goto done;

    Devices = SetupDiCreateDeviceInfoList(NULL, NULL);
    ok(Devices != INVALID_HANDLE_VALUE, "SetupDiCreateDeviceInfoList failed with %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        goto done;

    Name = SysAllocString(L"Win32_PnPEntity");
    hr = IWbemServices_CreateInstanceEnum(Services, Name, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL, &Enum);
    SysFreeString(Name);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        while ((hr = WmiNextRow(Enum, Row, &Object)) == S_OK)
        {
            SP_DEVINFO_DATA Device = { sizeof(Device) };
            WCHAR GuidName[MAX_CLASS_NAME_LEN];
            const WCHAR *Expected = NULL;
            BOOL Resolved;
            enum ClassValueState State;
            VARIANT Value;
            CIMTYPE Type;

            Row++;
            if (!WmiGetString(Object, L"DeviceID", Id, ARRAYSIZE(Id)) ||
                !SetupDiOpenDeviceInfoW(Devices, Id, NULL, 0, &Device))
            {
                IWbemClassObject_Release(Object);
                continue;
            }

            State = QueryClassValue(Id);
            if (SetupDiGetDeviceRegistryPropertyW(Devices, &Device, SPDRP_CLASS, NULL, (BYTE *)Class, sizeof(Class), NULL))
                Expected = Class;

            Resolved = SetupDiClassNameFromGuidW(&Device.ClassGuid, GuidName, ARRAYSIZE(GuidName), NULL);
            if (State == ClassAbsent && Resolved)
            {
                Missing++;
                if (Expected)
                    ok(!wcscmp(Expected, GuidName), "%ls: setup class %ls, GUID resolves to %ls\n", Id, Expected, GuidName);
                Expected = GuidName;
            }
            else if (State == ClassPresent && !Resolved && GetLastError() == ERROR_INVALID_CLASS)
            {
                /* Windows ignores a stale Class string for an unregistered setup class. */
                Unresolved++;
                WmiCheckEmpty(Object, L"PNPClass", CIM_STRING);
                Expected = NULL;
            }

            if (Expected)
            {
                Known++;
                if (!_wcsicmp(Expected, L"USB"))
                    Usb++;
                hr = WmiGet(Object, L"PNPClass", &Value, &Type, NULL);
                ok(hr == S_OK && Type == CIM_STRING, "%ls: PNPClass returned 0x%08lx, type %ld\n", Id, hr, Type);
                ok(V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), Expected),
                   "%ls: PNPClass type %u, value %ls, expected %ls\n", Id, V_VT(&Value),
                   V_VT(&Value) == VT_BSTR && V_BSTR(&Value) ? V_BSTR(&Value) : L"(null)", Expected);
                VariantClear(&Value);
            }
            IWbemClassObject_Release(Object);
        }
        IEnumWbemClassObject_Release(Enum);
    }
    SetupDiDestroyDeviceInfoList(Devices);
    if (FAILED(hr))
        goto done;
    trace("%lu devices without Class resolved by GUID, %lu with Class and an unregistered GUID\n", Missing, Unresolved);
    ok(Known > 0, "No devices with a setup class\n");

    hr = WmiQuery(Services, L"SELECT DeviceID FROM Win32_PnPEntity WHERE PNPClass = 'USB'", &Count);
    ok_hex(hr, S_OK);
    ok_long(Count, Usb);
    trace("%ld devices with a setup class, %ld USB devices\n", Known, Usb);

done:
    if (Services)
        IWbemServices_Release(Services);
    CoUninitialize();
}
