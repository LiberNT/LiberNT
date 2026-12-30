/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the path of a class returns the class, with and without instances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static
void
CheckObjectText(IWbemClassObject *Object, const WCHAR *Name, const WCHAR *Start, const WCHAR *Part)
{
    BSTR Text = NULL;
    HRESULT hr;

    hr = IWbemClassObject_GetObjectText(Object, 0, NULL);
    ok(hr == WBEM_E_INVALID_PARAMETER, "%ls: GetObjectText without a result returned 0x%08lx\n", Name, hr);
    hr = IWbemClassObject_GetObjectText(Object, 0, &Text);
    ok(hr == S_OK, "%ls: GetObjectText returned 0x%08lx\n", Name, hr);
    ok(Text && wcsstr(Text, Start), "%ls: the text does not name the object\n", Name);
    ok(Text && wcsstr(Text, Part), "%ls: the text has no complete %.32ls\n", Name, Part);
    SysFreeString(Text);
}

static
void
CheckClass(IWbemServices *Services, const WCHAR *Name, const WCHAR *Key)
{
    IWbemClassObject *Class = NULL, *Instance = NULL;
    LONG Count = 0, Expected;
    CIMTYPE Type;
    WCHAR Text[128], Long[700], Assignment[800];
    VARIANT Value;
    ULONG Index;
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
        swprintf(Text, ARRAYSIZE(Text), L"instance of %ls", Name);
        for (Index = 0; Index < ARRAYSIZE(Long) - 1; Index++)
            Long[Index] = L'k';
        Long[Index] = 0;
        hr = WmiPutString(Instance, Key, Long);
        ok(hr == S_OK, "%ls: Put of a long key returned 0x%08lx\n", Name, hr);
        swprintf(Assignment, ARRAYSIZE(Assignment), L"%ls = \"%ls\";\n", Key, Long);
        CheckObjectText(Instance, Name, Text, Assignment);
        IWbemClassObject_Release(Instance);
    }
    WmiCheckEmpty(Class, Key, CIM_STRING);
    swprintf(Text, ARRAYSIZE(Text), L"class %ls", Name);
    CheckObjectText(Class, Name, Text, Key);
    IWbemClassObject_Release(Class);
}

static
LONG
GetQualifierFlavor(IWbemClassObject *Class, const WCHAR *Property, const WCHAR *Name)
{
    IWbemQualifierSet *Qualifiers = NULL;
    LONG Flavor = -1;

    if (IWbemClassObject_GetPropertyQualifierSet(Class, Property, &Qualifiers) != S_OK)
        return -1;
    if (IWbemQualifierSet_Get(Qualifiers, Name, 0, NULL, &Flavor) != S_OK)
        Flavor = -1;
    IWbemQualifierSet_Release(Qualifiers);
    return Flavor;
}

/* The text and the enumeration of a class hold the inherited properties that it defines once more, and no others */
static
void
CheckOverrides(IWbemServices *Services, const WCHAR *Name, const WCHAR *Overrides, LONG Expected, const WCHAR *Inherited)
{
    WCHAR Line[64];
    LONG Count = 0;
    IWbemClassObject *Class = NULL;
    BSTR Property, Text = NULL;
    LONG Flavor;
    HRESULT hr;

    hr = WmiGetObject(Services, Name, &Class);
    ok(hr == S_OK, "%ls: GetObject returned 0x%08lx\n", Name, hr);
    if (FAILED(hr) || !Class)
        return;
    hr = IWbemClassObject_GetObjectText(Class, 0, &Text);
    ok(hr == S_OK, "%ls: GetObjectText returned 0x%08lx\n", Name, hr);
    hr = IWbemClassObject_BeginEnumeration(Class, WBEM_FLAG_CLASS_OVERRIDES_ONLY);
    ok(hr == S_OK, "%ls: BeginEnumeration returned 0x%08lx\n", Name, hr);
    while (IWbemClassObject_Next(Class, 0, &Property, NULL, NULL, &Flavor) == S_OK)
    {
        ok(Flavor == WBEM_FLAVOR_ORIGIN_PROPAGATED, "%ls: %ls has the flavor 0x%lx\n", Name, Property, Flavor);
        ok(!(GetQualifierFlavor(Class, Property, L"Override") & WBEM_FLAVOR_ORIGIN_PROPAGATED),
           "%ls: %ls does not say that it overrides\n", Name, Property);
        swprintf(Line, ARRAYSIZE(Line), L" %ls = NULL;", Property);
        ok(Text && wcsstr(Text, Line), "%ls: the text has no%ls\n", Name, Line);
        swprintf(Line, ARRAYSIZE(Line), L" %ls ", Property);
        ok(wcsstr(Overrides, Line) != NULL, "%ls: overrides%ls\n", Name, Line);
        SysFreeString(Property);
        Count++;
    }
    ok(Count == Expected, "%ls: overrides %ld properties, expected %ld\n", Name, Count, Expected);
    swprintf(Line, ARRAYSIZE(Line), L" %ls;", Inherited);
    ok(Text && !wcsstr(Text, Line), "%ls: the text has the inherited%ls\n", Name, Line);
    Flavor = GetQualifierFlavor(Class, Inherited, L"read");
    ok(Flavor != -1 && (Flavor & WBEM_FLAVOR_ORIGIN_PROPAGATED), "%ls: read of %ls has the flavor 0x%lx\n", Name, Inherited, Flavor);
    SysFreeString(Text);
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
    CheckOverrides(Services, L"Win32_SerialPort", L" DeviceID ", 1, L"Availability");
    CheckOverrides(Services, L"Win32_USBHub", L" DeviceID Name ", 2, L"Status");
    CheckOverrides(Services, L"Win32_UserAccount", L" Domain Name ", 2, L"Caption");
    CheckOverrides(Services, L"Win32_DiskDrive", L" DeviceID ", 1, L"Name");
    CheckOverrides(Services, L"Win32_Service", L"", 0, L"Name");
    CheckOverrides(Services, L"CIM_LogicalDevice", L"", 0, L"Name");
    IWbemServices_Release(Services);
    CoUninitialize();
}
