/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the empty class that GetObject returns without a path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static
VOID
CheckNames(IWbemClassObject *Class, LONG Flags, LONG Expected)
{
    SAFEARRAY *Names = NULL;
    LONG Last = -2;

    ok_hex(IWbemClassObject_GetNames(Class, NULL, Flags, NULL, &Names), S_OK);
    if (!Names)
        return;
    ok_hex(SafeArrayGetUBound(Names, 1, &Last), S_OK);
    ok_long(Last + 1, Expected);
    SafeArrayDestroy(Names);
}

static
VOID
TestNewClass(const WCHAR *Namespace, const WCHAR *Path)
{
    IWbemClassObject *Class;
    IWbemServices *Services;
    BSTR Empty, Name = NULL;
    CIMTYPE Type = 0;
    VARIANT Value;
    HRESULT hr;

    Services = WmiConnect(Namespace, &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;
    Empty = SysAllocString(L"");
    ok_hex(IWbemServices_GetObject(Services, Empty, 0, NULL, NULL, NULL), S_OK);
    SysFreeString(Empty);
    hr = WmiGetObject(Services, Path, &Class);
    ok_hex(hr, S_OK);
    if (!Class)
    {
        IWbemServices_Release(Services);
        return;
    }

    ok_long(WmiGetLong(Class, L"__GENUS", -1), WBEM_GENUS_CLASS);
    ok_long(WmiGetLong(Class, L"__PROPERTY_COUNT", -1), 0);
    WmiCheckEmpty(Class, L"__CLASS", CIM_STRING);
    WmiCheckEmpty(Class, L"__SUPERCLASS", CIM_STRING);
    WmiCheckEmpty(Class, L"__RELPATH", CIM_STRING);
    WmiCheckEmpty(Class, L"__NAMESPACE", CIM_STRING);
    WmiCheckEmpty(Class, L"__PATH", CIM_STRING);
    ok_hex(WmiGet(Class, L"Id", &Value, NULL, NULL), WBEM_E_NOT_FOUND);
    CheckNames(Class, WBEM_FLAG_NONSYSTEM_ONLY, 0);
    CheckNames(Class, WBEM_FLAG_ALWAYS, 10);
    ok_hex(IWbemClassObject_BeginEnumeration(Class, WBEM_FLAG_NONSYSTEM_ONLY), S_OK);
    ok_hex(IWbemClassObject_Next(Class, 0, NULL, NULL, NULL, NULL), WBEM_S_NO_MORE_DATA);
    ok_hex(IWbemClassObject_EndEnumeration(Class), S_OK);

    ok_hex(WmiPutString(Class, L"__CLASS", L"Lnt_NewClass"), S_OK);
    ok_hex(IWbemClassObject_Put(Class, L"Id", 0, NULL, CIM_UINT32), S_OK);
    WmiCheckString(Class, L"__CLASS", L"Lnt_NewClass");
    WmiCheckString(Class, L"__RELPATH", L"Lnt_NewClass");
    WmiCheckEmpty(Class, L"__PATH", CIM_STRING);
    WmiCheckEmpty(Class, L"Id", CIM_UINT32);
    ok_long(WmiGetLong(Class, L"__PROPERTY_COUNT", -1), 1);
    CheckNames(Class, WBEM_FLAG_NONSYSTEM_ONLY, 1);
    ok_hex(IWbemClassObject_BeginEnumeration(Class, WBEM_FLAG_NONSYSTEM_ONLY), S_OK);
    ok_hex(IWbemClassObject_Next(Class, 0, &Name, NULL, &Type, NULL), S_OK);
    ok(Name && !wcscmp(Name, L"Id"), "Wrong property %ls\n", Name ? Name : L"(null)");
    ok_long(Type, CIM_UINT32);
    SysFreeString(Name);
    ok_hex(IWbemClassObject_EndEnumeration(Class), S_OK);

    IWbemClassObject_Release(Class);
    IWbemServices_Release(Services);
}

START_TEST(NewClass)
{
    static const WCHAR *const Namespaces[] = { L"root", L"root\\cimv2", L"root\\default" };
    ULONG i;

    ok_hex(WmiInitialize(), S_OK);
    for (i = 0; i < _countof(Namespaces); i++)
    {
        winetest_push_context("%ls", Namespaces[i]);
        TestNewClass(Namespaces[i], NULL);
        TestNewClass(Namespaces[i], L"");
        winetest_pop_context();
    }
    CoUninitialize();
}
