/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Win32_PnPEntity setup class names and WQL filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <setupapi.h>
#include <cfgmgr32.h>

START_TEST(PnPEntity)
{
    IWbemServices *Services;
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object;
    WCHAR Id[MAX_DEVICE_ID_LEN], Class[MAX_CLASS_NAME_LEN];
    HDEVINFO Devices;
    LONG Known = 0, Usb = 0, Count;
    BSTR Name;
    ULONG Got;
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
    hr = IWbemServices_CreateInstanceEnum(Services, Name, WBEM_FLAG_FORWARD_ONLY, NULL, &Enum);
    SysFreeString(Name);
    ok_hex(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        while ((hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Got)) == S_OK && Got)
        {
            SP_DEVINFO_DATA Device = { sizeof(Device) };
            VARIANT Value;
            CIMTYPE Type;

            if (WmiGetString(Object, L"DeviceID", Id, ARRAYSIZE(Id)) &&
                SetupDiOpenDeviceInfoW(Devices, Id, NULL, 0, &Device) &&
                SetupDiGetDeviceRegistryPropertyW(Devices, &Device, SPDRP_CLASS, NULL, (BYTE *)Class, sizeof(Class), NULL))
            {
                Known++;
                if (!_wcsicmp(Class, L"USB"))
                    Usb++;
                hr = WmiGet(Object, L"PNPClass", &Value, &Type, NULL);
                ok(hr == S_OK && Type == CIM_STRING, "%ls: PNPClass returned 0x%08lx, type %ld\n", Id, hr, Type);
                ok(V_VT(&Value) == VT_BSTR && V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), Class),
                   "%ls: PNPClass type %u, value %ls, expected %ls\n", Id, V_VT(&Value),
                   V_VT(&Value) == VT_BSTR && V_BSTR(&Value) ? V_BSTR(&Value) : L"(null)", Class);
                VariantClear(&Value);
            }
            IWbemClassObject_Release(Object);
        }
        ok_hex(hr, WBEM_S_FALSE);
        IEnumWbemClassObject_Release(Enum);
    }
    SetupDiDestroyDeviceInfoList(Devices);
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
