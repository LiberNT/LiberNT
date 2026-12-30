/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the base classes of the WMI classes and the queries on them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

#define SOME_ROWS (-1)
#define NO_ROWS_READ (-2)

static
LONG
CountQuery(IWbemServices *Services, const WCHAR *Query)
{
    LONG Count = 0;
    HRESULT hr = WmiQuery(Services, Query, &Count);

    ok(hr == S_OK, "%ls: returned 0x%08lx\n", Query, hr);
    return Count;
}

static
void
Test_Queries(IWbemServices *Services)
{
    static const struct
    {
        const WCHAR *Query;
        HRESULT Result;
        LONG Rows;
    } Tests[] =
    {
        { L"SELECT * FROM CIM_Service", S_OK, SOME_ROWS },
        { L"SELECT * FROM cim_service WHERE Name='EventLog'", S_OK, 1 },
        { L"SELECT * FROM Win32_BaseService WHERE Name='EventLog'", S_OK, 1 },
        { L"SELECT Name FROM CIM_Service WHERE Name='EventLog'", S_OK, 1 },
        { L"SELECT * FROM CIM_Service WHERE Name='LntNoSuchService'", S_OK, 0 },
        { L"SELECT * FROM CIM_Service WHERE __CLASS='Win32_Service' AND Name='EventLog'", S_OK, 1 },
        { L"SELECT * FROM CIM_Service WHERE __CLASS='Win32_SystemDriver' AND Name='EventLog'", S_OK, 0 },
        { L"SELECT * FROM CIM_Service WHERE __CLASS='Win32_SystemDriver' AND Name='Null'", S_OK, 1 },
        { L"SELECT * FROM Win32_Service WHERE __CLASS='Win32_Service' AND Name='EventLog'", S_OK, 1 },
        { L"SELECT * FROM Win32_Service WHERE __CLASS='CIM_Service' AND Name='EventLog'", S_OK, 0 },
        { L"SELECT * FROM CIM_Service WHERE ProcessId=0", WBEM_E_INVALID_QUERY, NO_ROWS_READ },
        { L"SELECT ProcessId FROM CIM_Service", WBEM_E_INVALID_QUERY, NO_ROWS_READ },
        { L"SELECT NoSuchProperty FROM CIM_Service", WBEM_E_INVALID_QUERY, NO_ROWS_READ },
        { L"SELECT * FROM CIM_Service WHERE Name='EventLog' OR NoSuchProperty=1", WBEM_E_INVALID_QUERY, NO_ROWS_READ },
        { L"SELECT * FROM CIM_ComputerSystem", S_OK, 1 },
        { L"SELECT * FROM CIM_OperatingSystem", S_OK, 1 },
        { L"SELECT * FROM CIM_LogicalDisk WHERE DeviceID='C:'", S_OK, 1 },
        { L"SELECT * FROM CIM_Process WHERE Handle='4'", S_OK, 1 },
        { L"SELECT * FROM CIM_Processor", S_OK, SOME_ROWS },
        { L"SELECT * FROM CIM_DiskDrive", S_OK, SOME_ROWS },
        { L"SELECT * FROM CIM_NoSuchClass", WBEM_E_INVALID_CLASS, NO_ROWS_READ }
    };
    LONG Count, Services32, Drivers;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Count = NO_ROWS_READ;
        hr = WmiQuery(Services, Tests[i].Query, &Count);
        ok(hr == Tests[i].Result, "%ls: returned 0x%08lx, expected 0x%08lx\n", Tests[i].Query, hr, Tests[i].Result);
        if (Tests[i].Rows == SOME_ROWS)
            ok(Count > 0, "%ls: %ld rows\n", Tests[i].Query, Count);
        else if (Tests[i].Rows != NO_ROWS_READ)
            ok(Count == Tests[i].Rows, "%ls: %ld rows, expected %ld\n", Tests[i].Query, Count, Tests[i].Rows);
    }
    Services32 = CountQuery(Services, L"SELECT * FROM Win32_Service");
    Drivers = CountQuery(Services, L"SELECT * FROM Win32_SystemDriver");
    Count = CountQuery(Services, L"SELECT * FROM Win32_BaseService");
    ok(Count == Services32 + Drivers, "%ld base services, %ld services, %ld drivers\n", Count, Services32, Drivers);
    Count = CountQuery(Services, L"SELECT * FROM CIM_LogicalDisk");
    ok(Count >= CountQuery(Services, L"SELECT * FROM Win32_LogicalDisk"), "%ld disks\n", Count);
}

static
void
CheckDerivation(IWbemClassObject *Object, const WCHAR *Label, const WCHAR *Expected)
{
    WCHAR Text[512] = L"";
    LONG Last = -1, i;
    SAFEARRAY *Names;
    VARIANT Value;
    BSTR Name;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, L"__DERIVATION", 0, &Value, NULL, NULL);
    ok(hr == S_OK, "%ls: Get returned 0x%08lx\n", Label, hr);
    ok(V_VT(&Value) == (VT_ARRAY | VT_BSTR), "%ls: type %u\n", Label, V_VT(&Value));
    if (V_VT(&Value) == (VT_ARRAY | VT_BSTR))
    {
        Names = V_ARRAY(&Value);
        SafeArrayGetUBound(Names, 1, &Last);
        for (i = 0; i <= Last; i++)
        {
            if (SafeArrayGetElement(Names, &i, &Name) != S_OK)
                break;
            swprintf(Text + wcslen(Text), ARRAYSIZE(Text) - wcslen(Text), i ? L" %ls" : L"%ls", Name);
            SysFreeString(Name);
        }
        ok(!wcscmp(Text, Expected), "%ls: derivation '%ls', expected '%ls'\n", Label, Text, Expected);
    }
    VariantClear(&Value);
}

static
void
CheckNull(IWbemClassObject *Object, const WCHAR *Name)
{
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, NULL, NULL);
    ok(hr == S_OK, "%ls: Get returned 0x%08lx\n", Name, hr);
    ok(V_VT(&Value) == VT_NULL, "%ls: type %u\n", Name, V_VT(&Value));
    VariantClear(&Value);
}

static
IWbemClassObject *
FirstRow(IWbemServices *Services, const WCHAR *Query)
{
    BSTR Language = SysAllocString(L"WQL"), Text = SysAllocString(Query);
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Object = NULL;
    ULONG Count = 0;
    HRESULT hr;

    hr = IWbemServices_ExecQuery(Services, Language, Text, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, NULL,
                                 &Enum);
    ok(hr == S_OK, "%ls: ExecQuery returned 0x%08lx\n", Query, hr);
    if (Enum)
    {
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Count);
        ok(hr == S_OK && Count == 1, "%ls: Next returned 0x%08lx, %lu objects\n", Query, hr, Count);
        IEnumWbemClassObject_Release(Enum);
    }
    SysFreeString(Text);
    SysFreeString(Language);
    return Object;
}

static
void
Test_Instances(IWbemServices *Services)
{
    IWbemClassObject *Object;

    Object = FirstRow(Services, L"SELECT * FROM CIM_Service WHERE Name='EventLog'");
    if (Object)
    {
        WmiCheckString(Object, L"__CLASS", L"Win32_Service");
        WmiCheckString(Object, L"__SUPERCLASS", L"Win32_BaseService");
        WmiCheckString(Object, L"__DYNASTY", L"CIM_ManagedSystemElement");
        WmiCheckString(Object, L"__RELPATH", L"Win32_Service.Name=\"EventLog\"");
        CheckDerivation(Object, L"EventLog",
                        L"Win32_BaseService CIM_Service CIM_LogicalElement CIM_ManagedSystemElement");
        IWbemClassObject_Release(Object);
    }
    Object = FirstRow(Services, L"SELECT Name FROM CIM_Service WHERE Name='EventLog'");
    if (Object)
    {
        WmiCheckString(Object, L"__CLASS", L"Win32_Service");
        CheckNull(Object, L"__SUPERCLASS");
        CheckNull(Object, L"__DYNASTY");
        CheckNull(Object, L"__PATH");
        IWbemClassObject_Release(Object);
    }
}

static
void
Test_Classes(IWbemServices *Services)
{
    static const struct
    {
        const WCHAR *Class;
        const WCHAR *Derivation;
    } Tests[] =
    {
#define ELEMENT L"CIM_LogicalElement CIM_ManagedSystemElement"
#define DEVICE L"CIM_LogicalDevice " ELEMENT
#define PHYSICAL L"CIM_PhysicalElement CIM_ManagedSystemElement"
        { L"CIM_ManagedSystemElement", L"" },
        { L"CIM_LogicalElement", L"CIM_ManagedSystemElement" },
        { L"CIM_Service", ELEMENT },
        { L"Win32_BaseService", L"CIM_Service " ELEMENT },
        { L"Win32_Service", L"Win32_BaseService CIM_Service " ELEMENT },
        { L"Win32_SystemDriver", L"Win32_BaseService CIM_Service " ELEMENT },
        { L"Win32_Process", L"CIM_Process " ELEMENT },
        { L"Win32_OperatingSystem", L"CIM_OperatingSystem " ELEMENT },
        { L"Win32_ComputerSystem", L"CIM_UnitaryComputerSystem CIM_ComputerSystem CIM_System " ELEMENT },
        { L"Win32_LogicalDisk", L"CIM_LogicalDisk CIM_StorageExtent " DEVICE },
        { L"Win32_DiskPartition", L"CIM_DiskPartition CIM_StorageExtent " DEVICE },
        { L"Win32_DiskDrive", L"CIM_DiskDrive CIM_MediaAccessDevice " DEVICE },
        { L"Win32_Volume", L"CIM_StorageVolume CIM_StorageExtent " DEVICE },
        { L"Win32_Processor", L"CIM_Processor " DEVICE },
        { L"Win32_NetworkAdapter", L"CIM_NetworkAdapter " DEVICE },
        { L"Win32_NetworkAdapterConfiguration", L"CIM_Setting" },
        { L"Win32_VideoController", L"CIM_PCVideoController CIM_VideoController CIM_Controller " DEVICE },
        { L"Win32_BIOS", L"CIM_BIOSElement CIM_SoftwareElement " ELEMENT },
        { L"Win32_BaseBoard", L"CIM_Card CIM_PhysicalPackage " PHYSICAL },
        { L"Win32_PhysicalMemory", L"CIM_PhysicalMemory CIM_Chip CIM_PhysicalComponent " PHYSICAL },
        { L"Win32_UserAccount", L"Win32_Account " ELEMENT },
        { L"Win32_DependentService", L"CIM_ServiceServiceDependency CIM_Dependency" },
        { L"Win32_NetworkAdapterSetting", L"Win32_DeviceSettings CIM_ElementSetting" },
        { L"Win32_ProcessStartup", L"Win32_MethodParameterClass" }
    };
    static const struct
    {
        const WCHAR *Class;
        const WCHAR *Property;
        CIMTYPE Type;
        LONG Flavor;
    } Properties[] =
    {
        { L"CIM_ManagedSystemElement", L"Name", CIM_STRING, WBEM_FLAVOR_ORIGIN_LOCAL },
        { L"CIM_Service", L"Name", CIM_STRING, WBEM_FLAVOR_ORIGIN_PROPAGATED },
        { L"CIM_Service", L"Started", CIM_BOOLEAN, WBEM_FLAVOR_ORIGIN_LOCAL },
        { L"Win32_BaseService", L"ExitCode", CIM_UINT32, WBEM_FLAVOR_ORIGIN_LOCAL },
        { L"Win32_Service", L"ExitCode", CIM_UINT32, WBEM_FLAVOR_ORIGIN_PROPAGATED },
        { L"Win32_Service", L"ProcessId", CIM_UINT32, WBEM_FLAVOR_ORIGIN_LOCAL },
        { L"Win32_LogicalDisk", L"FreeSpace", CIM_UINT64, WBEM_FLAVOR_ORIGIN_PROPAGATED },
        { L"Win32_LogicalDisk", L"DriveType", CIM_UINT32, WBEM_FLAVOR_ORIGIN_LOCAL },
        { L"Win32_LogicalDisk", L"InstallDate", CIM_DATETIME, WBEM_FLAVOR_ORIGIN_PROPAGATED },
        { L"CIM_LogicalDevice", L"PowerManagementCapabilities", CIM_UINT16 | CIM_FLAG_ARRAY,
          WBEM_FLAVOR_ORIGIN_LOCAL }
    };
    IWbemClassObject *Class;
    CIMTYPE Type;
    VARIANT Value;
    LONG Flavor;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        WCHAR Super[64];
        const WCHAR *End = wcschr(Tests[i].Derivation, L' ');

        Class = NULL;
        hr = WmiGetObject(Services, Tests[i].Class, &Class);
        ok(hr == S_OK, "%ls: GetObject returned 0x%08lx\n", Tests[i].Class, hr);
        if (!Class)
            continue;
        WmiCheckString(Class, L"__CLASS", Tests[i].Class);
        CheckDerivation(Class, Tests[i].Class, Tests[i].Derivation);
        lstrcpynW(Super, Tests[i].Derivation, End ? (int)(End - Tests[i].Derivation) + 1 : ARRAYSIZE(Super));
        if (*Super)
            WmiCheckString(Class, L"__SUPERCLASS", Super);
        else
            CheckNull(Class, L"__SUPERCLASS");
        hr = IWbemClassObject_InheritsFrom(Class, L"CIM_ManagedSystemElement");
        ok(hr == (wcsstr(Tests[i].Derivation, L"CIM_ManagedSystemElement") || !*Super ? S_OK : WBEM_S_FALSE),
           "%ls: InheritsFrom returned 0x%08lx\n", Tests[i].Class, hr);
        IWbemClassObject_Release(Class);
    }
    for (i = 0; i < ARRAYSIZE(Properties); i++)
    {
        Class = NULL;
        hr = WmiGetObject(Services, Properties[i].Class, &Class);
        if (!Class)
            continue;
        VariantInit(&Value);
        Type = 0;
        Flavor = -1;
        hr = IWbemClassObject_Get(Class, Properties[i].Property, 0, &Value, &Type, &Flavor);
        ok(hr == S_OK, "%ls.%ls: Get returned 0x%08lx\n", Properties[i].Class, Properties[i].Property, hr);
        ok(Type == Properties[i].Type, "%ls.%ls: type %ld\n", Properties[i].Class, Properties[i].Property, Type);
        ok(Flavor == Properties[i].Flavor, "%ls.%ls: flavor %ld\n", Properties[i].Class, Properties[i].Property,
           Flavor);
        VariantClear(&Value);
        IWbemClassObject_Release(Class);
    }
}

static
LONG
CountClasses(IWbemServices *Services, const WCHAR *Superclass, LONG Flags, const WCHAR *Name)
{
    BSTR Super = SysAllocString(Superclass);
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Class;
    LONG Found = 0;
    WCHAR Text[128];
    ULONG Count;
    HRESULT hr;

    hr = IWbemServices_CreateClassEnum(Services, Super, Flags | WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY,
                                       NULL, &Enum);
    SysFreeString(Super);
    ok(hr == S_OK, "%ls flags %lx: CreateClassEnum returned 0x%08lx\n", Superclass, Flags, hr);
    if (FAILED(hr))
        return -1;
    while (IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Class, &Count) == S_OK)
    {
        if (WmiGetString(Class, L"__CLASS", Text, ARRAYSIZE(Text)) && !wcscmp(Text, Name))
            Found++;
        IWbemClassObject_Release(Class);
    }
    IEnumWbemClassObject_Release(Enum);
    return Found;
}

static
void
Test_Enumerate(IWbemServices *Services)
{
    static const struct
    {
        const WCHAR *Superclass;
        const WCHAR *Class;
        LONG Deep;
        LONG Shallow;
    } Tests[] =
    {
        { L"", L"CIM_Service", 1, 0 },
        { L"", L"CIM_ManagedSystemElement", 1, 1 },
        { L"CIM_Service", L"Win32_BaseService", 1, 1 },
        { L"CIM_Service", L"Win32_Service", 1, 0 },
        { L"cim_service", L"Win32_SystemDriver", 1, 0 },
        { L"CIM_Service", L"CIM_Service", 0, 0 },
        { L"CIM_Service", L"Win32_Process", 0, 0 },
        { L"Win32_BaseService", L"Win32_Service", 1, 1 },
        { L"CIM_ManagedSystemElement", L"CIM_LogicalElement", 1, 1 },
        { L"CIM_ManagedSystemElement", L"Win32_LogicalDisk", 1, 0 },
        { L"CIM_LogicalDisk", L"Win32_LogicalDisk", 1, 1 }
    };
    static const struct
    {
        const WCHAR *Class;
        LONG Shallow;
    } Instances[] =
    {
        { L"CIM_ComputerSystem", 0 },
        { L"CIM_OperatingSystem", 0 },
        { L"Win32_OperatingSystem", 1 }
    };
    LONG Count;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Count = CountClasses(Services, Tests[i].Superclass, WBEM_FLAG_DEEP, Tests[i].Class);
        ok(Count == Tests[i].Deep, "%ls below '%ls': %ld times\n", Tests[i].Class, Tests[i].Superclass, Count);
        Count = CountClasses(Services, Tests[i].Superclass, WBEM_FLAG_SHALLOW, Tests[i].Class);
        ok(Count == Tests[i].Shallow, "%ls directly below '%ls': %ld times\n", Tests[i].Class, Tests[i].Superclass,
           Count);
    }
    for (i = 0; i < ARRAYSIZE(Instances); i++)
    {
        Count = -1;
        hr = WmiEnumInstances(Services, Instances[i].Class, WBEM_FLAG_DEEP, &Count);
        ok(hr == S_OK && Count == 1, "%ls: returned 0x%08lx, %ld instances\n", Instances[i].Class, hr, Count);
        Count = -1;
        hr = WmiEnumInstances(Services, Instances[i].Class, WBEM_FLAG_SHALLOW, &Count);
        ok(hr == S_OK && Count == Instances[i].Shallow, "%ls shallow: returned 0x%08lx, %ld instances\n",
           Instances[i].Class, hr, Count);
    }
}

START_TEST(BaseClass)
{
    IWbemServices *Services;
    HRESULT hr;

    hr = WmiInitialize();
    ok(SUCCEEDED(hr), "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok(Services != NULL, "ConnectServer returned 0x%08lx\n", hr);
    if (!Services)
        return;
    Test_Queries(Services);
    Test_Instances(Services);
    Test_Classes(Services);
    Test_Enumerate(Services);
    IWbemServices_Release(Services);
}
