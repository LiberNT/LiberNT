/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Definitions and lists of the built-in classes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <wchar.h>
#include <assert.h>
#include "wbemprox_private.h"
#include "wmirepo.h"

#define WMI_PROPAGATED_FLAVOR (WBEM_FLAVOR_FLAG_PROPAGATE_TO_INSTANCE | WBEM_FLAVOR_FLAG_PROPAGATE_TO_DERIVED_CLASS)
#define WMI_DERIVED_FLAVOR WBEM_FLAVOR_FLAG_PROPAGATE_TO_DERIVED_CLASS
#define WMI_FIXED_FLAVOR (WMI_PROPAGATED_FLAVOR | WBEM_FLAVOR_NOT_OVERRIDABLE)

static const struct
{
    const WCHAR *Class;
    const WCHAR *Property;
} WmiUnmarkedProperties[] =
{
    { NULL, L"LocalAccount" },
    { NULL, L"NumberOfBlocks" },
    { L"Win32_PerfRawData_Counters_ThermalZoneInformation", NULL },
    { L"Win32_ProcessStartup", NULL },
    { L"CIM_USBDevice", NULL },
    { L"CIM_USBHub", NULL },
    { L"Win32_Perf", NULL },
    { L"Win32_USBHub", L"ClassCode" },
    { L"Win32_USBHub", L"CurrentAlternateSettings" },
    { L"Win32_USBHub", L"CurrentConfigValue" },
    { L"Win32_USBHub", L"GangSwitched" },
    { L"Win32_USBHub", L"NumberOfConfigs" },
    { L"Win32_USBHub", L"NumberOfPorts" },
    { L"Win32_USBHub", L"ProtocolCode" },
    { L"Win32_USBHub", L"SubclassCode" },
    { L"Win32_USBHub", L"USBVersion" },
    { L"Win32_WinSAT", L"TimeTaken" }
};

/* Inherited properties that a class defines once more, and the flavor of the qualifier that says so */
static const struct
{
    const WCHAR *Class;
    const WCHAR *Property;
    const WCHAR *Overridden;
    LONG Flavor;
} WmiOverrides[] =
{
    { L"Win32_BaseBoard", L"Tag", L"Tag", WMI_DERIVED_FLAVOR },
    { L"Win32_Battery", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_BIOS", L"Version", L"Version", WMI_DERIVED_FLAVOR },
    { L"Win32_CacheMemory", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_CDROMDrive", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_DependentService", L"Antecedent", L"Antecedent", WMI_DERIVED_FLAVOR },
    { L"Win32_DependentService", L"Dependent", L"Dependent", WMI_DERIVED_FLAVOR },
    { L"Win32_DesktopMonitor", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_DiskDrive", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_DiskDriveToDiskPartition", L"Antecedent", L"Antecedent", WMI_DERIVED_FLAVOR },
    { L"Win32_DiskDriveToDiskPartition", L"Dependent", L"Dependent", WMI_DERIVED_FLAVOR },
    { L"Win32_DiskPartition", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_Environment", L"Name", L"Name", WMI_DERIVED_FLAVOR },
    { L"Win32_Fan", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_Keyboard", L"DeviceID", L"DeviceId", 0 },
    { L"Win32_LogicalDisk", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_LogicalDiskToPartition", L"Antecedent", L"Antecedent", WMI_DERIVED_FLAVOR },
    { L"Win32_LogicalDiskToPartition", L"Dependent", L"Dependent", WMI_DERIVED_FLAVOR },
    { L"Win32_NetworkAdapter", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_NetworkAdapterSetting", L"Element", L"Element", WMI_DERIVED_FLAVOR },
    { L"Win32_NetworkAdapterSetting", L"Setting", L"Setting", WMI_DERIVED_FLAVOR },
    { L"Win32_OperatingSystem", L"Version", L"Version", WMI_DERIVED_FLAVOR },
    { L"Win32_PageFileUsage", L"Name", L"Name", WMI_DERIVED_FLAVOR },
    { L"Win32_PhysicalMedia", L"SerialNumber", L"SerialNumber", WMI_DERIVED_FLAVOR },
    { L"Win32_PhysicalMedia", L"Tag", L"Tag", WMI_DERIVED_FLAVOR },
    { L"Win32_PhysicalMemory", L"Tag", L"Tag", WMI_DERIVED_FLAVOR },
    { L"Win32_PhysicalMemoryArray", L"Tag", L"Tag", WMI_DERIVED_FLAVOR },
    { L"Win32_PnPEntity", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_PointingDevice", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_Process", L"KernelModeTime", L"KernelModeTime", 0 },
    { L"Win32_Process", L"Priority", L"Priority", WMI_DERIVED_FLAVOR },
    { L"Win32_Process", L"UserModeTime", L"UserModeTime", 0 },
    { L"Win32_Processor", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_SCSIController", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_SerialPort", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_SoundDevice", L"DeviceID", L"DeviceId", 0 },
    { L"Win32_SystemEnclosure", L"Tag", L"Tag", WMI_DERIVED_FLAVOR },
    { L"Win32_USBController", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_USBControllerDevice", L"Antecedent", L"Antecedent", WMI_DERIVED_FLAVOR },
    { L"Win32_USBControllerDevice", L"Dependent", L"Dependent", WMI_DERIVED_FLAVOR },
    { L"Win32_USBHub", L"DeviceID", L"DeviceID", WMI_DERIVED_FLAVOR },
    { L"Win32_USBHub", L"Name", L"Name", WMI_DERIVED_FLAVOR },
    { L"Win32_UserAccount", L"Domain", L"Domain", WMI_DERIVED_FLAVOR },
    { L"Win32_UserAccount", L"Name", L"Name", WMI_DERIVED_FLAVOR },
    { L"Win32_VideoController", L"CurrentRefreshRate", L"CurrentRefreshRate", WMI_DERIVED_FLAVOR },
    { L"Win32_VideoController", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR },
    { L"Win32_Volume", L"DeviceID", L"DeviceId", WMI_DERIVED_FLAVOR }
};

static HRESULT
WmiPutTrue(IWbemQualifierSet *Qualifiers, const WCHAR *Name, LONG Flavor)
{
    VARIANT Value;

    V_VT(&Value) = VT_BOOL;
    V_BOOL(&Value) = VARIANT_TRUE;
    return IWbemQualifierSet_Put(Qualifiers, Name, &Value, Flavor);
}

static HRESULT
WmiPutNumber(IWbemQualifierSet *Qualifiers, const WCHAR *Name, LONG Number, LONG Flavor)
{
    VARIANT Value;

    V_VT(&Value) = VT_I4;
    V_I4(&Value) = Number;
    return IWbemQualifierSet_Put(Qualifiers, Name, &Value, Flavor);
}

static HRESULT
WmiPutText(IWbemClassObject *Object, const WCHAR *Name, const WCHAR *Text)
{
    VARIANT Value;
    HRESULT hr;

    V_VT(&Value) = VT_BSTR;
    if (!(V_BSTR(&Value) = SysAllocString(Text)))
        return WBEM_E_OUT_OF_MEMORY;
    hr = IWbemClassObject_Put(Object, Name, 0, &Value, 0);
    VariantClear(&Value);
    return hr;
}

static HRESULT
WmiCopyValues(IWbemClassObject *Source, IWbemClassObject *Copy)
{
    VARIANT Value;
    BSTR Name;
    HRESULT hr;

    hr = IWbemClassObject_BeginEnumeration(Source, WBEM_FLAG_NONSYSTEM_ONLY);
    while (SUCCEEDED(hr) && (hr = IWbemClassObject_Next(Source, 0, &Name, &Value, NULL, NULL)) == S_OK)
    {
        if (V_VT(&Value) != VT_NULL)
            hr = IWbemClassObject_Put(Copy, Name, 0, &Value, 0);
        SysFreeString(Name);
        VariantClear(&Value);
    }
    IWbemClassObject_EndEnumeration(Source);
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT
WmiPutDefault(IWbemClassObject *Parameter, IWbemClassObject *Copy)
{
    VARIANT Name, Default;
    HRESULT hr;

    VariantInit(&Name);
    VariantInit(&Default);
    hr = IWbemClassObject_Get(Parameter, L"Parameter", 0, &Name, NULL, NULL);
    if (SUCCEEDED(hr))
        hr = IWbemClassObject_Get(Parameter, L"DefaultValue", 0, &Default, NULL, NULL);
    if (SUCCEEDED(hr) && V_VT(&Default) == VT_I4 && V_I4(&Default))
        hr = IWbemClassObject_Put(Copy, V_BSTR(&Name), 0, &Default, 0);
    VariantClear(&Name);
    VariantClear(&Default);
    return hr;
}

static HRESULT
WmiPutDefaults(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Method, IWbemClassObject *Copy)
{
    static const WCHAR Format[] = L"SELECT * FROM __PARAMETERS WHERE Class='%s' AND Method='%s' AND Direction>=0";
    const SIZE_T Length = ARRAY_SIZE(Format) + wcslen(Class) + wcslen(Method);
    IEnumWbemClassObject *Parameters;
    IWbemClassObject *Parameter;
    WCHAR *Query;
    ULONG Count;
    HRESULT hr;

    if (!(Query = malloc(Length * sizeof(*Query))))
        return WBEM_E_OUT_OF_MEMORY;
    swprintf(Query, Length, Format, Class, Method);
    hr = exec_query(Namespace, Query, &Parameters);
    free(Query);
    if (FAILED(hr))
        return hr;
    while (SUCCEEDED(hr) && IEnumWbemClassObject_Next(Parameters, WBEM_INFINITE, 1, &Parameter, &Count) == S_OK)
    {
        hr = WmiPutDefault(Parameter, Copy);
        IWbemClassObject_Release(Parameter);
    }
    IEnumWbemClassObject_Release(Parameters);
    return hr;
}

static HRESULT
WmiMarkParameter(IWbemClassObject *Signature, const WCHAR *Name, enum param_direction Direction, LONG Id)
{
    IWbemQualifierSet *Qualifiers;
    HRESULT hr;

    hr = IWbemClassObject_GetPropertyQualifierSet(Signature, Name, &Qualifiers);
    if (FAILED(hr))
        return hr;
    hr = WmiPutTrue(Qualifiers, Direction == PARAM_IN ? L"In" : L"Out", WMI_FIXED_FLAVOR);
    if (SUCCEEDED(hr))
        hr = WmiPutNumber(Qualifiers, L"ID", Id, WMI_FIXED_FLAVOR);
    IWbemQualifierSet_Release(Qualifiers);
    return hr;
}

static HRESULT
WmiMarkParameters(IWbemClassObject *Signature, enum param_direction Direction, LONG *Id, IWbemClassObject *Copy)
{
    BSTR Name;
    HRESULT hr;

    hr = IWbemClassObject_BeginEnumeration(Signature, WBEM_FLAG_NONSYSTEM_ONLY);
    while (SUCCEEDED(hr) && (hr = IWbemClassObject_Next(Signature, 0, &Name, NULL, NULL, NULL)) == S_OK)
    {
        if (_wcsicmp(Name, L"ReturnValue"))
            hr = WmiMarkParameter(Copy, Name, Direction, (*Id)++);
        SysFreeString(Name);
    }
    IWbemClassObject_EndEnumeration(Signature);
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT
WmiBuildSignature(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Method, enum param_direction Direction,
                  LONG *Id, IWbemClassObject **Result)
{
    IWbemClassObject *Signature = NULL;
    HRESULT hr;

    *Result = NULL;
    hr = create_signature(Namespace, Class, Method, Direction, &Signature);
    if (FAILED(hr) || !Signature)
        return hr;
    hr = WmiObjectImport(Signature, Result);
    if (SUCCEEDED(hr) && Direction == PARAM_IN)
        hr = WmiPutDefaults(Namespace, Class, Method, *Result);
    if (SUCCEEDED(hr))
        hr = WmiPutText(*Result, L"__CLASS", L"__PARAMETERS");
    if (SUCCEEDED(hr))
        hr = WmiMarkParameters(Signature, Direction, Id, *Result);
    IWbemClassObject_Release(Signature);
    if (FAILED(hr) && *Result)
    {
        IWbemClassObject_Release(*Result);
        *Result = NULL;
    }
    return hr;
}

HRESULT
WmiCreateMethodResult(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Method, IWbemClassObject **Result)
{
    IWbemClassObject *Signature;
    LONG Id = 0;
    HRESULT hr;

    *Result = NULL;
    hr = WmiBuildSignature(Namespace, Class, Method, PARAM_OUT, &Id, &Signature);
    if (FAILED(hr))
        return hr;
    if (!Signature)
        return WBEM_E_NOT_FOUND;
    hr = IWbemClassObject_SpawnInstance(Signature, 0, Result);
    IWbemClassObject_Release(Signature);
    return hr;
}

HRESULT
WmiCompleteMethodResult(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Method, IWbemClassObject **Result)
{
    IWbemClassObject *Copy;
    HRESULT hr;

    if (!*Result || WmiObjectIsOurs(*Result))
        return S_OK;
    hr = WmiCreateMethodResult(Namespace, Class, Method, &Copy);
    if (FAILED(hr))
        return hr;
    hr = WmiCopyValues(*Result, Copy);
    IWbemClassObject_Release(*Result);
    *Result = Copy;
    if (FAILED(hr))
    {
        IWbemClassObject_Release(Copy);
        *Result = NULL;
    }
    return hr;
}

static HRESULT
WmiAddMethod(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Method, IWbemClassObject *Object)
{
    IWbemClassObject *In = NULL, *Out = NULL;
    LONG Id = 0;
    HRESULT hr;

    hr = WmiBuildSignature(Namespace, Class, Method, PARAM_IN, &Id, &In);
    if (SUCCEEDED(hr))
        hr = WmiBuildSignature(Namespace, Class, Method, PARAM_OUT, &Id, &Out);
    if (SUCCEEDED(hr))
        hr = IWbemClassObject_PutMethod(Object, Method, 0, In, Out);
    if (In)
        IWbemClassObject_Release(In);
    if (Out)
        IWbemClassObject_Release(Out);
    return hr;
}

static BOOL
WmiIsMarkedReadable(const WCHAR *Class, const WCHAR *Property)
{
    UINT i;

    for (i = 0; i < ARRAY_SIZE(WmiUnmarkedProperties); i++)
    {
        if ((!WmiUnmarkedProperties[i].Class || !_wcsicmp(WmiUnmarkedProperties[i].Class, Class)) &&
            (!WmiUnmarkedProperties[i].Property || !_wcsicmp(WmiUnmarkedProperties[i].Property, Property)))
            return FALSE;
    }
    return TRUE;
}

static BOOL
WmiHasQualifier(IWbemQualifierSet *Qualifiers, const WCHAR *Name)
{
    return IWbemQualifierSet_Get(Qualifiers, Name, 0, NULL, NULL) == S_OK;
}

static HRESULT
WmiPutOverride(const WCHAR *Class, const WCHAR *Property, IWbemQualifierSet *Qualifiers, BOOL *Overrides)
{
    VARIANT Value;
    HRESULT hr;
    UINT i;

    *Overrides = FALSE;
    for (i = 0; i < ARRAY_SIZE(WmiOverrides); i++)
    {
        if (_wcsicmp(WmiOverrides[i].Class, Class) || _wcsicmp(WmiOverrides[i].Property, Property))
            continue;
        *Overrides = TRUE;
        V_VT(&Value) = VT_BSTR;
        if (!(V_BSTR(&Value) = SysAllocString(WmiOverrides[i].Overridden)))
            return WBEM_E_OUT_OF_MEMORY;
        hr = IWbemQualifierSet_Put(Qualifiers, L"Override", &Value, WmiOverrides[i].Flavor);
        VariantClear(&Value);
        return hr;
    }
    return S_OK;
}

static HRESULT
WmiAddProperty(const WCHAR *Class, const struct column *Column, IWbemClassObject *Object)
{
    IWbemQualifierSet *Qualifiers;
    BOOL Overrides;
    HRESULT hr;

    hr = IWbemClassObject_Put(Object, Column->name, 0, NULL, Column->type & COL_TYPE_MASK);
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_GetPropertyQualifierSet(Object, Column->name, &Qualifiers);
    if (FAILED(hr))
        return hr;
    hr = WmiPutOverride(Class, Column->name, Qualifiers, &Overrides);
    if (SUCCEEDED(hr) && (Column->type & COL_FLAG_KEY) && !WmiHasQualifier(Qualifiers, L"key"))
        hr = WmiPutTrue(Qualifiers, L"key", WMI_FIXED_FLAVOR);
    /* TODO: the write qualifier, once providers store changed instances */
    if (SUCCEEDED(hr) && WmiIsMarkedReadable(Class, Column->name))
        hr = WmiPutTrue(Qualifiers, L"read", WMI_PROPAGATED_FLAVOR);
    IWbemQualifierSet_Release(Qualifiers);
    if (SUCCEEDED(hr) && !Overrides)
        WmiObjectInheritQualifiers(Object, Column->name);
    return hr;
}

static HRESULT
WmiCreateBuiltinClass(enum wbm_namespace Namespace, const WCHAR *Superclass, IWbemClassObject **Result)
{
    IWbemClassObject *Parent;
    HRESULT hr;

    if (!Superclass)
        return WmiObjectCreateClass(Result);
    hr = WmiGetBuiltinClass(Namespace, Superclass, &Parent);
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_SpawnDerivedClass(Parent, 0, Result);
    IWbemClassObject_Release(Parent);
    return hr;
}

static HRESULT
WmiBuildClass(enum wbm_namespace Namespace, const struct table *Table, IWbemClassObject **Result)
{
    IWbemQualifierSet *Qualifiers;
    IWbemClassObject *Object;
    struct table Abstract;
    HRESULT hr;
    UINT i;

    *Result = NULL;
    hr = WmiCreateBuiltinClass(Namespace, WmiGetSuperclass(Namespace, Table->name), &Object);
    if (FAILED(hr))
        return hr;
    hr = WmiPutText(Object, L"__CLASS", Table->name);
    if (SUCCEEDED(hr))
        hr = IWbemClassObject_GetQualifierSet(Object, &Qualifiers);
    if (SUCCEEDED(hr))
    {
        if (!WmiGetAbstractClass(Namespace, Table->name, &Abstract) && _wcsicmp(Table->name, L"Win32_ProcessStartup"))
            hr = WmiPutTrue(Qualifiers, L"dynamic", WBEM_FLAVOR_FLAG_PROPAGATE_TO_INSTANCE);
        else
            hr = WmiPutTrue(Qualifiers, L"Abstract", WBEM_FLAVOR_NOT_OVERRIDABLE);
        if (SUCCEEDED(hr) && WmiIsSingleton(Table->name))
            hr = WmiPutTrue(Qualifiers, L"Singleton", WMI_FIXED_FLAVOR);
        IWbemQualifierSet_Release(Qualifiers);
    }
    for (i = 0; SUCCEEDED(hr) && i < Table->num_cols; i++)
    {
        const struct column *Column = &Table->columns[i];

        if (Column->type & COL_FLAG_METHOD)
            hr = WmiAddMethod(Namespace, Table->name, Column->name, Object);
        else
            hr = WmiAddProperty(Table->name, Column, Object);
    }
    if (FAILED(hr))
    {
        IWbemClassObject_Release(Object);
        return hr;
    }
    WmiPlaceObject(Object, wbemprox_namespace_name(Namespace));
    *Result = Object;
    return S_OK;
}

static BOOL
WmiIsListedClass(const WCHAR *Class)
{
    return Class[0] != L'_' || Class[1] != L'_';
}

HRESULT
WmiGetBuiltinClass(enum wbm_namespace Namespace, const WCHAR *Class, IWbemClassObject **Result)
{
    const struct table *Table = NULL;
    struct table Abstract;

    *Result = NULL;
    if (!WmiIsListedClass(Class))
        return WBEM_E_NOT_FOUND;
    while ((Table = get_next_builtin_table(Namespace, Table)))
    {
        if (!_wcsicmp(Table->name, Class))
            return WmiBuildClass(Namespace, Table, Result);
    }
    if (WmiGetAbstractClass(Namespace, Class, &Abstract))
        return WmiBuildClass(Namespace, &Abstract, Result);
    return WBEM_E_NOT_FOUND;
}

static BOOL
WmiIsSelectedClass(enum wbm_namespace Namespace, const WCHAR *Class, const WCHAR *Superclass, LONG Flags)
{
    const WCHAR *Parent = WmiGetSuperclass(Namespace, Class);

    if (!WmiIsListedClass(Class))
        return FALSE;
    if (!Superclass || !*Superclass)
        return !Parent || !(Flags & WBEM_FLAG_SHALLOW);
    if (!Parent)
        return FALSE;
    return (Flags & WBEM_FLAG_SHALLOW) ? !_wcsicmp(Parent, Superclass) : WmiIsKindOf(Namespace, Parent, Superclass);
}

static HRESULT
WmiAppendClass(enum wbm_namespace Namespace, const struct table *Table, ULONG *Count, IWbemClassObject ***Classes)
{
    IWbemClassObject *Object;
    HRESULT hr;

    hr = WmiBuildClass(Namespace, Table, &Object);
    return SUCCEEDED(hr) ? WmiAppendObject(Count, Classes, Object) : hr;
}

HRESULT
WmiListClasses(enum wbm_namespace Namespace, const WCHAR *Superclass, LONG Flags, ULONG *Count,
               IWbemClassObject ***Classes)
{
    const BOOL All = !Superclass || !*Superclass;
    const struct table *Table = NULL;
    struct table Abstract;
    const WCHAR *Class;
    ULONG Index = 0;
    HRESULT hr;

    hr = WmiRepoEnumClasses(wbemprox_namespace_name(Namespace), Superclass, !(Flags & WBEM_FLAG_SHALLOW), Count,
                            Classes);
    if (hr == WBEM_E_INVALID_CLASS && !All && WmiIsListedClass(Superclass))
    {
        if (WmiGetAbstractClass(Namespace, Superclass, &Abstract))
            hr = S_OK;
        while (hr != S_OK && (Table = get_next_builtin_table(Namespace, Table)))
        {
            if (!_wcsicmp(Table->name, Superclass))
                return S_OK;
        }
    }
    Table = NULL;
    while (SUCCEEDED(hr) && (Table = get_next_builtin_table(Namespace, Table)))
    {
        if (WmiIsSelectedClass(Namespace, Table->name, Superclass, Flags))
            hr = WmiAppendClass(Namespace, Table, Count, Classes);
    }
    while (SUCCEEDED(hr) && (Class = WmiNextAbstractClass(Namespace, &Index)))
    {
        if (WmiGetAbstractClass(Namespace, Class, &Abstract) &&
            WmiIsSelectedClass(Namespace, Class, Superclass, Flags))
        {
            hr = WmiAppendClass(Namespace, &Abstract, Count, Classes);
        }
    }
    if (FAILED(hr))
    {
        WmiFreeObjects(*Count, *Classes);
        *Count = 0;
        *Classes = NULL;
    }
    return hr;
}
