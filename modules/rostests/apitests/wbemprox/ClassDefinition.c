/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the path of a class returns the class, with and without instances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static
void
CheckClass(IWbemServices *Services, const WCHAR *Name, const WCHAR *Key)
{
    IWbemClassObject *Class = NULL, *Instance = NULL;
    LONG Count = 0, Expected;
    CIMTYPE Type;
    WCHAR Text[128];
    VARIANT Value;
    HRESULT hr;
    BSTR Property;

    hr = WmiGetObject(Services, Name, &Class);
    ok(hr == S_OK, "%ls: GetObject returned 0x%08lx\n", Name, hr);
    if (FAILED(hr) || !Class)
        return;
    ok(WmiGetLong(Class, L"__GENUS", 0) == WBEM_GENUS_CLASS, "%ls: __GENUS %ld\n", Name, WmiGetLong(Class, L"__GENUS", 0));
    WmiCheckString(Class, L"__CLASS", Name);
    WmiCheckString(Class, L"__RELPATH", Name);
    ok(WmiGetString(Class, L"__PATH", Text, ARRAYSIZE(Text)) && wcschr(Text, L':') &&
       !_wcsicmp(wcschr(Text, L':') + 1, Name), "%ls: __PATH %ls\n", Name, Text);
    WmiCheckEmpty(Class, Key, CIM_STRING);
    WmiCheckEmpty(Class, L"Caption", CIM_STRING);

    Expected = WmiGetLong(Class, L"__PROPERTY_COUNT", -1);
    ok(Expected > 0, "%ls: __PROPERTY_COUNT %ld\n", Name, Expected);
    hr = IWbemClassObject_BeginEnumeration(Class, WBEM_FLAG_NONSYSTEM_ONLY);
    ok(hr == S_OK, "%ls: BeginEnumeration returned 0x%08lx\n", Name, hr);
    while (Count <= Expected && (hr = IWbemClassObject_Next(Class, 0, &Property, &Value, &Type, NULL)) == S_OK)
    {
        ok(V_VT(&Value) == VT_NULL, "%ls: %ls has a value of type %u\n", Name, Property, V_VT(&Value));
        SysFreeString(Property);
        VariantClear(&Value);
        Count++;
    }
    ok(hr == WBEM_S_NO_MORE_DATA, "%ls: the last Next returned 0x%08lx\n", Name, hr);
    ok(Count == Expected, "%ls: %ld properties enumerated, expected %ld\n", Name, Count, Expected);

    hr = IWbemClassObject_SpawnInstance(Class, 0, &Instance);
    ok(hr == S_OK, "%ls: SpawnInstance returned 0x%08lx\n", Name, hr);
    if (Instance)
    {
        V_VT(&Value) = VT_BSTR;
        V_BSTR(&Value) = SysAllocString(L"a key");
        hr = IWbemClassObject_Put(Instance, Key, 0, &Value, 0);
        ok(hr == S_OK, "%ls: Put returned 0x%08lx\n", Name, hr);
        VariantClear(&Value);
        WmiCheckString(Instance, Key, L"a key");
        IWbemClassObject_Release(Instance);
    }
    WmiCheckEmpty(Class, Key, CIM_STRING);
    IWbemClassObject_Release(Class);
}

START_TEST(ClassDefinition)
{
    IWbemServices *Services;
    HRESULT hr;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "Connecting to ROOT\\CIMV2 returned 0x%08lx\n", hr);
    if (!Services)
        return;
    CheckClass(Services, L"Win32_Process", L"Handle");
    CheckClass(Services, L"Win32_SerialPort", L"DeviceID");
    CheckClass(Services, L"Win32_USBHub", L"DeviceID");
    IWbemServices_Release(Services);
    CoUninitialize();
}
