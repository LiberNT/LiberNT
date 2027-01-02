/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A built-in class shows the properties it defines or overrides, and leaves the others to its base classes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <initguid.h>
#include <stdlib.h>
#include <windef.h>

WCHAR *_wcsdup(const WCHAR *Text);

#include "dll/win32/wbemprox/wmiobject.c"
#include "wbemprox_private.h"
#include <hostcheck.h>

#define KEY (CIM_STRING | COL_FLAG_KEY)
#define COUNTED(Columns) ARRAYSIZE(Columns), Columns

static const struct column SerialPort[] =
    { { L"DeviceID", KEY }, { L"Availability", CIM_UINT16 }, { L"Name", CIM_STRING }, { L"ProviderType", CIM_STRING } };
static const struct column Hub[] = { { L"DeviceID", KEY }, { L"Name", CIM_STRING }, { L"USBVersion", CIM_UINT16 } };
static const struct column Service[] = { { L"Name", KEY }, { L"Caption", CIM_STRING }, { L"ProcessId", CIM_UINT32 } };
static const struct column Sound[] = { { L"DeviceID", KEY }, { L"ProductName", CIM_STRING } };
static const struct table Tables[] =
{
    { L"Win32_SerialPort", COUNTED(SerialPort) },
    { L"Win32_USBHub", COUNTED(Hub) },
    { L"Win32_Service", COUNTED(Service) },
    { L"Win32_SoundDevice", COUNTED(Sound) },
};

const struct table *get_next_builtin_table(enum wbm_namespace Namespace, const struct table *Table)
{
    Table = Table ? Table + 1 : Tables;
    return Table < Tables + ARRAYSIZE(Tables) ? Table : NULL;
}

const WCHAR *wbemprox_namespace_name(enum wbm_namespace Namespace)
{
    return L"ROOT\\CIMV2";
}

BOOL WmiIsSingleton(const WCHAR *Class)
{
    return FALSE;
}

void WmiPlaceObject(IWbemClassObject *Object, const WCHAR *Namespace)
{
}

WCHAR *_wcsdup(const WCHAR *Text)
{
    const SIZE_T Size = (wcslen(Text) + 1) * sizeof(*Text);
    WCHAR *Copy = malloc(Size);

    memcpy(Copy, Text, Size);
    return Copy;
}

BSTR WINAPI SysAllocString(const OLECHAR *Text)
{
    return _wcsdup(Text);
}

void WINAPI SysFreeString(BSTR Text)
{
    free(Text);
}

void WINAPI VariantInit(VARIANTARG *Value)
{
    V_VT(Value) = VT_EMPTY;
}

HRESULT WINAPI VariantClear(VARIANTARG *Value)
{
    if (V_VT(Value) == VT_BSTR)
        SysFreeString(V_BSTR(Value));
    V_VT(Value) = VT_EMPTY;
    return S_OK;
}

SAFEARRAY *WINAPI SafeArrayCreateVector(VARTYPE Type, LONG Lower, ULONG Count)
{
    return NULL;
}

HRESULT WINAPI VariantCopy(VARIANTARG *Target, const VARIANTARG *Source)
{
    *Target = *Source;
    if (V_VT(Source) == VT_BSTR)
        V_BSTR(Target) = SysAllocString(V_BSTR(Source));
    return S_OK;
}

static BOOL Enumerates(IWbemClassObject *Class, LONG Flags, const WCHAR *Expected)
{
    WCHAR Names[4096] = L"";
    HRESULT Status;
    BSTR Name;

    IWbemClassObject_BeginEnumeration(Class, Flags);
    while ((Status = IWbemClassObject_Next(Class, 0, &Name, NULL, NULL, NULL)) == S_OK)
    {
        wcscat(Names, Name);
        wcscat(Names, L" ");
        SysFreeString(Name);
    }
    return Status == WBEM_S_NO_MORE_DATA && !wcscmp(Names, Expected);
}

/* -1 is a qualifier that is not there */
static LONG QualifierFlavor(IWbemClassObject *Class, const WCHAR *Property, const WCHAR *Name)
{
    IWbemQualifierSet *Qualifiers;
    LONG Flavor = -1;

    if (IWbemClassObject_GetPropertyQualifierSet(Class, Property, &Qualifiers) != S_OK)
        return -1;
    if (IWbemQualifierSet_Get(Qualifiers, Name, 0, NULL, &Flavor) != S_OK)
        Flavor = -1;
    IWbemQualifierSet_Release(Qualifiers);
    return Flavor;
}

static void CheckClass(const WCHAR *Name, const WCHAR *Text, const WCHAR *Overrides, const WCHAR *Both, const WCHAR *Local)
{
    IWbemClassObject *Class = NULL;
    BSTR Result = NULL;
    HRESULT Status;

    Status = WmiGetBuiltinClass(WBEMPROX_NAMESPACE_CIMV2, Name, &Class);
    HOST_CHECK(Status == S_OK && Class);
    if (!Class)
        return;
    HOST_CHECK(IWbemClassObject_GetObjectText(Class, 0, &Result) == S_OK);
    HOST_CHECK(Result && !wcscmp(Result, Text));
    HOST_CHECK(Enumerates(Class, WBEM_FLAG_CLASS_OVERRIDES_ONLY, Overrides));
    HOST_CHECK(Enumerates(Class, WBEM_FLAG_CLASS_LOCAL_AND_OVERRIDES, Both));
    HOST_CHECK(Enumerates(Class, WBEM_FLAG_LOCAL_ONLY, Local));
    SysFreeString(Result);
    IWbemClassObject_Release(Class);
}

int main(void)
{
    IWbemClassObject *Class = NULL, *Instance = NULL;

    CheckClass(L"Win32_SerialPort", L"class Win32_SerialPort : CIM_SerialController\n{\n\tstring DeviceID = NULL;\n"
               L"\tstring ProviderType;\n};\n", L"DeviceID ", L"DeviceID ProviderType ", L"ProviderType ");
    CheckClass(L"Win32_USBHub", L"class Win32_USBHub : CIM_USBHub\n{\n\tstring Name = NULL;\n\tstring DeviceID = NULL;\n};\n",
               L"Name DeviceID ", L"Name DeviceID ", L"");
    CheckClass(L"Win32_Service", L"class Win32_Service : Win32_BaseService\n{\n\tuint32 ProcessId;\n};\n", L"", L"ProcessId ",
               L"ProcessId ");
    CheckClass(L"Win32_SoundDevice", L"class Win32_SoundDevice : CIM_LogicalDevice\n{\n\tstring DeviceID = NULL;\n"
               L"\tstring ProductName;\n};\n", L"DeviceID ", L"DeviceID ProductName ", L"ProductName ");

    HOST_CHECK(WmiGetBuiltinClass(WBEMPROX_NAMESPACE_CIMV2, L"Win32_SerialPort", &Class) == S_OK);
    HOST_CHECK(QualifierFlavor(Class, L"DeviceID", L"Override") == WBEM_FLAVOR_FLAG_PROPAGATE_TO_DERIVED_CLASS);
    HOST_CHECK(!(QualifierFlavor(Class, L"DeviceID", L"read") & WBEM_FLAVOR_ORIGIN_PROPAGATED));
    HOST_CHECK(QualifierFlavor(Class, L"Availability", L"Override") == -1);
    HOST_CHECK(QualifierFlavor(Class, L"Availability", L"read") & WBEM_FLAVOR_ORIGIN_PROPAGATED);
    HOST_CHECK(!(QualifierFlavor(Class, L"ProviderType", L"read") & WBEM_FLAVOR_ORIGIN_PROPAGATED));
    HOST_CHECK(IWbemClassObject_SpawnInstance(Class, 0, &Instance) == S_OK);
    HOST_CHECK(QualifierFlavor(Instance, L"DeviceID", L"key") != -1);
    HOST_CHECK(Enumerates(Instance, WBEM_FLAG_CLASS_OVERRIDES_ONLY, L""));
    IWbemClassObject_Release(Instance);
    IWbemClassObject_Release(Class);

    HOST_CHECK(WmiGetBuiltinClass(WBEMPROX_NAMESPACE_CIMV2, L"Win32_Service", &Class) == S_OK);
    HOST_CHECK(QualifierFlavor(Class, L"Name", L"key") & WBEM_FLAVOR_ORIGIN_PROPAGATED);
    IWbemClassObject_Release(Class);
    return HOST_CHECK_DONE();
}
