/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify CIMV2 device classes even when a device is absent
 */

#include "wmitest.h"

static void
CheckUsbReferences(IWbemServices *Services)
{
    static const WCHAR *Properties[] = { L"Antecedent", L"Dependent" };
    BSTR Class = SysAllocString(L"Win32_USBControllerDevice");
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Row, *Device;
    WCHAR Path[1024];
    ULONG Count = 0, i;
    HRESULT hr;

    hr = IWbemServices_CreateInstanceEnum(Services, Class, 0, NULL, &Enum);
    SysFreeString(Class);
    ok(hr == S_OK, "USB enumeration returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    while ((hr = WmiNextRow(Enum, Count, &Row)) == S_OK)
    {
        for (i = 0; i < ARRAYSIZE(Properties); ++i)
        {
            BOOL Found = WmiGetString(Row, Properties[i], Path, ARRAYSIZE(Path));
            ok(Found, "Missing %ls in association %lu\n", Properties[i], Count);
            if (!Found)
                continue;
            hr = WmiGetObject(Services, Path, &Device);
            ok(hr == S_OK && Device, "GetObject(%ls) returned %#lx\n", Path, hr);
            if (Device)
                IWbemClassObject_Release(Device);
        }
        IWbemClassObject_Release(Row);
        ++Count;
    }
    ok(hr == WBEM_S_FALSE, "USB enumeration ended with %#lx\n", hr);
    IEnumWbemClassObject_Release(Enum);
}

START_TEST(DeviceClasses)
{
    static const WCHAR *Queries[] =
    {
        L"SELECT DeviceID, Name, PNPDeviceID, Status FROM Win32_Keyboard",
        L"SELECT DeviceID, Name, PNPDeviceID, Status FROM Win32_PointingDevice",
        L"SELECT DeviceID, Name, PNPDeviceID, Status FROM Win32_SCSIController",
        L"SELECT DeviceID, Name, PNPDeviceID, Status FROM Win32_USBController",
        L"SELECT Antecedent, Dependent FROM Win32_USBControllerDevice",
        L"SELECT DeviceID, Name, BatteryStatus, EstimatedChargeRemaining FROM Win32_Battery",
    };
    IWbemServices *Services;
    HRESULT hr;
    UINT i;
    LONG Count;

    hr = WmiInitialize();
    ok(SUCCEEDED(hr), "WmiInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "Connecting to ROOT\\CIMV2 returned %#lx\n", hr);
    if (Services)
    {
        for (i = 0; i < ARRAYSIZE(Queries); i++)
        {
            Count = -1;
            hr = WmiQuery(Services, Queries[i], &Count);
            ok(hr == S_OK && Count >= 0, "%ls returned %#lx with %ld rows\n", Queries[i], hr, Count);
            trace("%ls returned %ld rows\n", Queries[i], Count);
        }
        CheckUsbReferences(Services);
        IWbemServices_Release(Services);
    }
    CoUninitialize();
}
