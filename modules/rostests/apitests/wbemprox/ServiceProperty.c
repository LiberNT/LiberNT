/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the properties of Win32_Service and Win32_SystemDriver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <winsvc.h>

#define SERVICE_PREFIX L"LntServiceProperty"
#define DRIVER_TYPES (SERVICE_KERNEL_DRIVER | SERVICE_FILE_SYSTEM_DRIVER | SERVICE_RECOGNIZER_DRIVER)

typedef struct _SERVICE_LIST
{
    ENUM_SERVICE_STATUS_PROCESSW *Entries;
    DWORD Count;
} SERVICE_LIST;

typedef struct _NEW_SERVICE
{
    const WCHAR *Name;
    DWORD Type;
    DWORD Start;
    DWORD Error;
    BOOL Delayed;
    const WCHAR *Path;
    const WCHAR *Description;
    const WCHAR *TypeText;
    const WCHAR *StartText;
    const WCHAR *ErrorText;
} NEW_SERVICE;

static const NEW_SERVICE NewServices[] =
{
    { SERVICE_PREFIX L"1", SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START, SERVICE_ERROR_IGNORE, TRUE,
      L"\"C:\\a b\\x.exe\" -q", NULL, L"Own Process", L"Auto", L"Ignore" },
    { SERVICE_PREFIX L"2", SERVICE_WIN32_SHARE_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, FALSE,
      L"%SystemRoot%\\x.exe -k y", L"Some text", L"Share Process", L"Manual", L"Normal" },
    { SERVICE_PREFIX L"3", SERVICE_WIN32_OWN_PROCESS | SERVICE_INTERACTIVE_PROCESS, SERVICE_DISABLED,
      SERVICE_ERROR_SEVERE, FALSE, L"x.exe", L"", L"Own Process", L"Disabled", L"Severe" },
    { SERVICE_PREFIX L"4", SERVICE_WIN32_SHARE_PROCESS | SERVICE_INTERACTIVE_PROCESS, SERVICE_AUTO_START,
      SERVICE_ERROR_CRITICAL, FALSE, L"x.exe", L"Other text", L"Share Process", L"Auto", L"Critical" },
};

static SC_HANDLE Manager;

static
void
CheckText(IWbemClassObject *Object, const WCHAR *Service, const WCHAR *Name, CIMTYPE Type, const WCHAR *Expected)
{
    CIMTYPE Actual = 0;
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, &Actual, NULL);
    ok(hr == S_OK, "%ls.%ls: Get returned 0x%08lx\n", Service, Name, hr);
    if (FAILED(hr))
        return;
    ok(Actual == Type, "%ls.%ls: type is %ld, expected %ld\n", Service, Name, Actual, Type);
    if (!Expected)
        ok(V_VT(&Value) == VT_NULL, "%ls.%ls: variant type %d\n", Service, Name, V_VT(&Value));
    else if (V_VT(&Value) != VT_BSTR)
        ok(0, "%ls.%ls: variant type %d, expected '%ls'\n", Service, Name, V_VT(&Value), Expected);
    else
        ok(!wcscmp(V_BSTR(&Value), Expected), "%ls.%ls: '%ls', expected '%ls'\n", Service, Name, V_BSTR(&Value),
           Expected);
    VariantClear(&Value);
}

static
void
CheckBoolean(IWbemClassObject *Object, const WCHAR *Service, const WCHAR *Name, BOOL Expected)
{
    CIMTYPE Actual = 0;
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, &Actual, NULL);
    ok(hr == S_OK, "%ls.%ls: Get returned 0x%08lx\n", Service, Name, hr);
    if (FAILED(hr))
        return;
    ok(Actual == CIM_BOOLEAN, "%ls.%ls: type is %ld\n", Service, Name, Actual);
    ok(V_VT(&Value) == VT_BOOL, "%ls.%ls: variant type %d\n", Service, Name, V_VT(&Value));
    ok(!V_BOOL(&Value) == !Expected, "%ls.%ls: %d, expected %d\n", Service, Name, V_BOOL(&Value), Expected);
    VariantClear(&Value);
}

static
void
CheckNumber(IWbemClassObject *Object, const WCHAR *Service, const WCHAR *Name, DWORD Expected)
{
    CIMTYPE Actual = 0;
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, &Actual, NULL);
    ok(hr == S_OK, "%ls.%ls: Get returned 0x%08lx\n", Service, Name, hr);
    if (FAILED(hr))
        return;
    ok(Actual == CIM_UINT32, "%ls.%ls: type is %ld\n", Service, Name, Actual);
    ok(V_VT(&Value) == VT_I4, "%ls.%ls: variant type %d\n", Service, Name, V_VT(&Value));
    ok((DWORD)V_I4(&Value) == Expected, "%ls.%ls: %lu, expected %lu\n", Service, Name, V_I4(&Value), Expected);
    VariantClear(&Value);
}

static
void
CheckMissing(IWbemClassObject *Object, const WCHAR *Service, const WCHAR *Name)
{
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, Name, 0, &Value, NULL, NULL);
    ok(hr == WBEM_E_NOT_FOUND, "%ls.%ls: Get returned 0x%08lx\n", Service, Name, hr);
    VariantClear(&Value);
}

static
const WCHAR *
TypeText(DWORD Type)
{
    switch (Type & ~SERVICE_INTERACTIVE_PROCESS)
    {
        case SERVICE_KERNEL_DRIVER:
            return L"Kernel Driver";
        case SERVICE_FILE_SYSTEM_DRIVER:
            return L"File System Driver";
        case SERVICE_RECOGNIZER_DRIVER:
            return L"Recognizer Driver";
        case SERVICE_WIN32_OWN_PROCESS:
            return L"Own Process";
        case SERVICE_WIN32_SHARE_PROCESS:
            return L"Share Process";
        default:
            return L"Unknown";
    }
}

static
const WCHAR *
StateText(DWORD State)
{
    static const WCHAR *const Names[] =
    {
        L"Unknown", L"Stopped", L"Start Pending", L"Stop Pending", L"Running", L"Continue Pending", L"Pause Pending",
        L"Paused"
    };

    return Names[State < ARRAYSIZE(Names) ? State : 0];
}

static
void *
QueryConfig(SC_HANDLE Service, DWORD Level)
{
    DWORD Size = 8192;
    void *Buffer = calloc(1, Size);
    BOOL Result;

    Result = Level ? QueryServiceConfig2W(Service, Level, Buffer, Size, &Size)
                   : QueryServiceConfigW(Service, Buffer, Size, &Size);
    if (!Result)
        memset(Buffer, 0, 8192);
    return Buffer;
}

static
void
CheckConfig(IWbemClassObject *Object, const WCHAR *Name, DWORD Type)
{
    static const WCHAR *const Starts[] = { L"Boot", L"System", L"Auto", L"Manual", L"Disabled" };
    static const WCHAR *const Errors[] = { L"Ignore", L"Normal", L"Severe", L"Critical" };
    BOOL Driver = (Type & DRIVER_TYPES) != 0;
    SERVICE_DESCRIPTIONW *Description;
    QUERY_SERVICE_CONFIGW *Config;
    SC_HANDLE Service;
    BOOL *Delayed;

    Service = OpenServiceW(Manager, Name, SERVICE_QUERY_CONFIG);
    if (!Service)
        return;
    Config = QueryConfig(Service, 0);
    CheckText(Object, Name, L"Caption", CIM_STRING, Config->lpDisplayName);
    CheckText(Object, Name, L"DisplayName", CIM_STRING, Config->lpDisplayName);
    CheckText(Object, Name, L"ServiceType", CIM_STRING, TypeText(Config->dwServiceType));
    CheckBoolean(Object, Name, L"DesktopInteract", (Config->dwServiceType & SERVICE_INTERACTIVE_PROCESS) != 0);
    CheckText(Object, Name, L"ErrorControl", CIM_STRING, Errors[Config->dwErrorControl]);
    CheckText(Object, Name, L"StartMode", CIM_STRING, Starts[Config->dwStartType]);
    CheckNumber(Object, Name, L"TagId", Config->dwTagId);
    if (Driver)
    {
        CheckText(Object, Name, L"Description", CIM_STRING, Config->lpDisplayName);
        CheckText(Object, Name, L"StartName", CIM_STRING, Config->lpServiceStartName ? Config->lpServiceStartName : L"");
    }
    else
    {
        Description = QueryConfig(Service, SERVICE_CONFIG_DESCRIPTION);
        CheckText(Object, Name, L"Description", CIM_STRING, Description->lpDescription);
        free(Description);
        Delayed = QueryConfig(Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO);
        CheckBoolean(Object, Name, L"DelayedAutoStart", *Delayed);
        free(Delayed);
        CheckText(Object, Name, L"PathName", CIM_STRING, Config->lpBinaryPathName);
        CheckText(Object, Name, L"StartName", CIM_STRING,
                  Config->lpServiceStartName && *Config->lpServiceStartName ? Config->lpServiceStartName : NULL);
    }
    free(Config);
    CloseServiceHandle(Service);
}

static
void
CheckDriverPath(IWbemClassObject *Object, const WCHAR *Name)
{
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, L"PathName", 0, &Value, NULL, NULL);
    ok(hr == S_OK, "%ls: Get returned 0x%08lx\n", Name, hr);
    if (hr == S_OK && V_VT(&Value) == VT_BSTR)
    {
        ok(V_BSTR(&Value)[0] && V_BSTR(&Value)[1] == L':' && V_BSTR(&Value)[2] == L'\\', "%ls: path '%ls'\n", Name,
           V_BSTR(&Value));
    }
    VariantClear(&Value);
}

static
void
CheckStatus(IWbemClassObject *Object, const WCHAR *Name, const SERVICE_STATUS_PROCESS *Status, BOOL Driver)
{
    CheckBoolean(Object, Name, L"AcceptPause", (Status->dwControlsAccepted & SERVICE_ACCEPT_PAUSE_CONTINUE) != 0);
    CheckBoolean(Object, Name, L"AcceptStop", (Status->dwControlsAccepted & SERVICE_ACCEPT_STOP) != 0);
    CheckNumber(Object, Name, L"ExitCode", Status->dwWin32ExitCode);
    CheckNumber(Object, Name, L"ServiceSpecificExitCode", Status->dwServiceSpecificExitCode);
    CheckBoolean(Object, Name, L"Started", Status->dwCurrentState != SERVICE_STOPPED);
    CheckText(Object, Name, L"State", CIM_STRING, StateText(Status->dwCurrentState));
    if (Driver)
        return;
    CheckNumber(Object, Name, L"CheckPoint", Status->dwCheckPoint);
    CheckNumber(Object, Name, L"ProcessId", Status->dwProcessId);
    CheckNumber(Object, Name, L"WaitHint", Status->dwWaitHint);
}

static
BOOL
ListServices(DWORD Types, SERVICE_LIST *List)
{
    DWORD Size = 0x40000, Needed;
    BOOL Result;

    List->Entries = malloc(Size);
    List->Count = 0;
    Result = EnumServicesStatusExW(Manager, SC_ENUM_PROCESS_INFO, Types, SERVICE_STATE_ALL, (BYTE *)List->Entries, Size,
                                   &Needed, &List->Count, NULL, NULL);
    ok(Result, "EnumServicesStatusExW failed, error %lu\n", GetLastError());
    return Result;
}

static
const ENUM_SERVICE_STATUS_PROCESSW *
FindService(const SERVICE_LIST *List, const WCHAR *Name)
{
    DWORD i;

    for (i = 0; i < List->Count; i++)
    {
        if (!_wcsicmp(List->Entries[i].lpServiceName, Name))
            return &List->Entries[i];
    }
    return NULL;
}

static
void
CheckInstance(IWbemClassObject *Object, const WCHAR *Class, const SERVICE_LIST *Before, const SERVICE_LIST *After)
{
    BOOL Driver = !wcscmp(Class, L"Win32_SystemDriver");
    const ENUM_SERVICE_STATUS_PROCESSW *First, *Last;
    WCHAR Name[256], Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = ARRAYSIZE(Computer);

    ok(WmiGetString(Object, L"Name", Name, ARRAYSIZE(Name)), "%ls without a name\n", Class);
    CheckText(Object, Name, L"CreationClassName", CIM_STRING, Class);
    CheckText(Object, Name, L"InstallDate", CIM_DATETIME, NULL);
    CheckText(Object, Name, L"Status", CIM_STRING, L"OK");
    CheckText(Object, Name, L"SystemCreationClassName", CIM_STRING, L"Win32_ComputerSystem");
    ok(GetComputerNameW(Computer, &Length), "GetComputerNameW failed, error %lu\n", GetLastError());
    CheckText(Object, Name, L"SystemName", CIM_STRING, Computer);
    First = FindService(Before, Name);
    Last = FindService(After, Name);
    if (!First || !Last)
    {
        ok(!First && !Last && !Driver, "%ls: no %ls in the service list\n", Name, Class);
        return;
    }
    if (!memcmp(&First->ServiceStatusProcess, &Last->ServiceStatusProcess, sizeof(First->ServiceStatusProcess)))
        CheckStatus(Object, Name, &First->ServiceStatusProcess, Driver);
    CheckConfig(Object, Name, First->ServiceStatusProcess.dwServiceType);
    if (!Driver)
        return;
    CheckDriverPath(Object, Name);
    CheckMissing(Object, Name, L"CheckPoint");
    CheckMissing(Object, Name, L"DelayedAutoStart");
    CheckMissing(Object, Name, L"ProcessId");
    CheckMissing(Object, Name, L"WaitHint");
}

static
IEnumWbemClassObject *
Query(IWbemServices *Services, const WCHAR *Text)
{
    BSTR Language = SysAllocString(L"WQL"), String = SysAllocString(Text);
    IEnumWbemClassObject *Enum = NULL;
    HRESULT hr;

    hr = IWbemServices_ExecQuery(Services, Language, String, WBEM_FLAG_FORWARD_ONLY, NULL, &Enum);
    ok(hr == S_OK, "%ls: 0x%08lx\n", Text, hr);
    SysFreeString(Language);
    SysFreeString(String);
    return Enum;
}

static
void
TestClass(IWbemServices *Services, const WCHAR *Class, DWORD Types)
{
    SERVICE_LIST Before, After;
    IWbemClassObject **Objects;
    IEnumWbemClassObject *Enum;
    DWORD Count = 0, Found = 0, i;
    ULONG Returned;
    WCHAR Text[64];

    Objects = calloc(1024, sizeof(*Objects));
    _snwprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM %ls", Class);
    ListServices(Types, &Before);
    Enum = Query(Services, Text);
    while (Enum && Count < 1024 &&
           IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Objects[Count], &Returned) == S_OK)
    {
        Count++;
    }
    ListServices(Types, &After);
    ok(Count != 0, "No %ls\n", Class);
    for (i = 0; i < Count; i++)
    {
        WCHAR Name[256];

        if (WmiGetString(Objects[i], L"Name", Name, ARRAYSIZE(Name)) && FindService(&Before, Name))
            Found++;
        CheckInstance(Objects[i], Class, &Before, &After);
        IWbemClassObject_Release(Objects[i]);
    }
    ok(Found == Before.Count, "%lu of %lu %ls\n", Found, Before.Count, Class);
    if (Enum)
        IEnumWbemClassObject_Release(Enum);
    free(Objects);
    free(Before.Entries);
    free(After.Entries);
}

static
void
TestNewService(IWbemServices *Services, const NEW_SERVICE *New)
{
    SERVICE_DESCRIPTIONW Description = { (WCHAR *)New->Description };
    IEnumWbemClassObject *Enum;
    IWbemClassObject *Object = NULL;
    BOOL Delayed = New->Delayed;
    SC_HANDLE Service;
    WCHAR Text[128], Path[MAX_PATH];
    ULONG Returned = 0;

    Service = CreateServiceW(Manager, New->Name, L"Display Name", SERVICE_ALL_ACCESS, New->Type, New->Start, New->Error,
                             New->Path, NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "%ls: CreateServiceW failed, error %lu\n", New->Name, GetLastError());
    if (!Service)
        return;
    if (New->Description)
        ok(ChangeServiceConfig2W(Service, SERVICE_CONFIG_DESCRIPTION, &Description), "Error %lu\n", GetLastError());
    if (Delayed)
        ok(ChangeServiceConfig2W(Service, SERVICE_CONFIG_DELAYED_AUTO_START_INFO, &Delayed), "Error %lu\n",
           GetLastError());
    _snwprintf(Text, ARRAYSIZE(Text), L"SELECT * FROM Win32_Service WHERE Name='%ls'", New->Name);
    Enum = Query(Services, Text);
    if (Enum)
    {
        IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Object, &Returned);
        IEnumWbemClassObject_Release(Enum);
    }
    ok(Returned == 1, "%ls: %lu instances\n", New->Name, Returned);
    if (Object)
    {
        ExpandEnvironmentStringsW(New->Path, Path, ARRAYSIZE(Path));
        CheckText(Object, New->Name, L"Caption", CIM_STRING, L"Display Name");
        CheckText(Object, New->Name, L"DisplayName", CIM_STRING, L"Display Name");
        CheckText(Object, New->Name, L"Description", CIM_STRING,
                  New->Description && *New->Description ? New->Description : NULL);
        CheckText(Object, New->Name, L"PathName", CIM_STRING, Path);
        CheckText(Object, New->Name, L"ServiceType", CIM_STRING, New->TypeText);
        CheckText(Object, New->Name, L"StartMode", CIM_STRING, New->StartText);
        CheckText(Object, New->Name, L"StartName", CIM_STRING, L"LocalSystem");
        CheckText(Object, New->Name, L"ErrorControl", CIM_STRING, New->ErrorText);
        CheckText(Object, New->Name, L"State", CIM_STRING, L"Stopped");
        CheckBoolean(Object, New->Name, L"DelayedAutoStart", New->Delayed);
        CheckBoolean(Object, New->Name, L"DesktopInteract", (New->Type & SERVICE_INTERACTIVE_PROCESS) != 0);
        CheckBoolean(Object, New->Name, L"Started", FALSE);
        CheckNumber(Object, New->Name, L"ExitCode", ERROR_SERVICE_NEVER_STARTED);
        CheckNumber(Object, New->Name, L"ProcessId", 0);
        IWbemClassObject_Release(Object);
    }
    ok(DeleteService(Service), "%ls: DeleteService failed, error %lu\n", New->Name, GetLastError());
    CloseServiceHandle(Service);
}

static
void
TestSelection(IWbemServices *Services)
{
    LONG Count = -1;
    HRESULT hr;

    hr = WmiQuery(Services, L"SELECT * FROM Win32_Service WHERE Name='Null'", &Count);
    ok(SUCCEEDED(hr), "0x%08lx\n", hr);
    ok_long(Count, 0);
    hr = WmiQuery(Services, L"SELECT * FROM Win32_SystemDriver WHERE Name='Null'", &Count);
    ok(SUCCEEDED(hr), "0x%08lx\n", hr);
    ok_long(Count, 1);
    hr = WmiQuery(Services, L"SELECT * FROM Win32_SystemDriver WHERE Name='EventLog'", &Count);
    ok(SUCCEEDED(hr), "0x%08lx\n", hr);
    ok_long(Count, 0);
    hr = WmiQuery(Services, L"SELECT Name FROM Win32_Service WHERE Name='EventLog' AND StartMode='Auto'", &Count);
    ok(SUCCEEDED(hr), "0x%08lx\n", hr);
    ok_long(Count, 1);
}

START_TEST(ServiceProperty)
{
    IWbemServices *Services;
    HRESULT hr;
    ULONG i;

    hr = WmiInitialize();
    ok(SUCCEEDED(hr), "0x%08lx\n", hr);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "0x%08lx\n", hr);
    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    ok(Manager != NULL, "OpenSCManagerW failed, error %lu\n", GetLastError());
    if (Services && Manager)
    {
        TestClass(Services, L"Win32_Service", SERVICE_WIN32);
        TestClass(Services, L"Win32_SystemDriver", DRIVER_TYPES);
        for (i = 0; i < ARRAYSIZE(NewServices); i++)
            TestNewService(Services, &NewServices[i]);
        TestSelection(Services);
    }
    if (Services)
        IWbemServices_Release(Services);
    if (Manager)
        CloseServiceHandle(Manager);
}
