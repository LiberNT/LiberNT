/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An administrator changes the firewall through an object activated as administrator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <ole2.h>
#include <netfw.h>
#include <tlhelp32.h>

#define POLICY_CLASS L"{E2B3C97F-6AE1-41AC-817A-F6F92166D7DD}"
#define RULE_NAME L"LntElevationTest"
#define RULE_PORTS L"47611,47700-47710"
#define RULE_PROGRAM L"C:\\LntElevationTest\\program.exe"
#define NOT_FOUND HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)

static BOOL
IsProxy(IUnknown *Object)
{
    IUnknown *Proxy;

    if (FAILED(IUnknown_QueryInterface(Object, &IID_IClientSecurity, (void **)&Proxy)))
        return FALSE;
    IUnknown_Release(Proxy);
    return TRUE;
}

static HRESULT
Activate(PCWSTR Name, DWORD Size, DWORD ClassContext, REFIID Id, void **Object)
{
    BIND_OPTS3 Options = {Size};

    Options.dwClassContext = ClassContext;
    Options.hwnd = GetDesktopWindow();
    *Object = (void *)(ULONG_PTR)0xdeadbeef;
    return CoGetObject(Name, (BIND_OPTS *)&Options, Id, Object);
}

static void
TestActivation(void)
{
    static const struct
    {
        PCWSTR Name;
        DWORD Size;
        DWORD ClassContext;
        HRESULT Result;
        BOOL Proxy;
        BOOL Loaded;
    } Cases[] =
    {
        {L"Elevation:Administrator!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, S_OK, TRUE},
        {L"Elevation:Highest!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, S_OK, TRUE},
        {L"Elevation:Administrator!new:HNetCfg.FwPolicy2", sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, S_OK, TRUE},
        {L"Elevation:Administrator!new:" POLICY_CLASS, sizeof(BIND_OPTS2), CLSCTX_LOCAL_SERVER, S_OK, TRUE},
        {L"new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, S_OK, TRUE},
        {L"Elevation:Administrator!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_INPROC_SERVER, CO_E_ELEVATION_DISABLED},
        {L"Elevation:Highest!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, CO_E_ELEVATION_DISABLED},
        {L"new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_INPROC_SERVER, S_OK, FALSE},
        {L"Elevation:Administrator!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_INPROC_SERVER, S_OK, FALSE, TRUE},
        {L"Elevation:Highest!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER, S_OK, FALSE, TRUE},
        {L"Elevation:Administrator!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, S_OK, TRUE, TRUE},
    };
    IUnknown *Object, *Loaded = NULL;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        if (Cases[Index].Loaded && !Loaded)
        {
            hr = CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Loaded);
            ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
        }
        hr = Activate(Cases[Index].Name, Cases[Index].Size, Cases[Index].ClassContext, &IID_INetFwPolicy2, (void **)&Object);
        ok(hr == Cases[Index].Result, "%lu: CoGetObject returned 0x%lx\n", Index, hr);
        if (FAILED(hr))
            continue;
        ok(IsProxy(Object) == Cases[Index].Proxy, "%lu: proxy %d\n", Index, !Cases[Index].Proxy);
        IUnknown_Release(Object);
    }

    if (Loaded)
        IUnknown_Release(Loaded);

    hr = Activate(L"Elevation:Administrator!clsid:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, &IID_IClassFactory, (void **)&Object);
    ok(hr == S_OK, "CoGetObject returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    ok(IsProxy(Object), "the class object is not in another process\n");
    IUnknown_Release(Object);
}

static INetFwRule *
CreateRule(void)
{
    INetFwRule *Rule;
    BSTR Name = SysAllocString(RULE_NAME), Ports = SysAllocString(RULE_PORTS), Program = SysAllocString(RULE_PROGRAM);
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Rule);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(INetFwRule_put_Name(Rule, Name) == S_OK, "the name of the rule was not set\n");
        ok(INetFwRule_put_Enabled(Rule, VARIANT_FALSE) == S_OK, "the rule was not disabled\n");
        ok(INetFwRule_put_Protocol(Rule, NET_FW_IP_PROTOCOL_UDP) == S_OK, "the protocol was not set\n");
        ok(INetFwRule_put_LocalPorts(Rule, Ports) == S_OK, "the ports were not set\n");
        ok(INetFwRule_put_ApplicationName(Rule, Program) == S_OK, "the program was not set\n");
        ok(INetFwRule_put_Grouping(Rule, Name) == S_OK, "the group was not set\n");
        ok(INetFwRule_put_Direction(Rule, NET_FW_RULE_DIR_OUT) == S_OK, "the direction was not set\n");
        ok(INetFwRule_put_Profiles(Rule, NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_PUBLIC) == S_OK, "the profiles were not set\n");
        ok(INetFwRule_put_Action(Rule, NET_FW_ACTION_BLOCK) == S_OK, "the action was not set\n");
    }
    SysFreeString(Program);
    SysFreeString(Ports);
    SysFreeString(Name);
    return SUCCEEDED(hr) ? Rule : NULL;
}

static void
TestStoredRule(INetFwRule *Rule)
{
    NET_FW_RULE_DIRECTION Direction = 0xdead;
    NET_FW_ACTION Action = 0xdead;
    VARIANT_BOOL Enabled = 0xdead;
    LONG Protocol = 0, Profiles = 0;
    BSTR Value = NULL;

    ok(INetFwRule_get_Name(Rule, &Value) == S_OK && Value && !lstrcmpW(Value, RULE_NAME), "name %s\n", wine_dbgstr_w(Value));
    SysFreeString(Value);
    Value = NULL;
    ok(INetFwRule_get_LocalPorts(Rule, &Value) == S_OK && Value && !lstrcmpW(Value, RULE_PORTS), "ports %s\n", wine_dbgstr_w(Value));
    SysFreeString(Value);
    Value = NULL;
    ok(INetFwRule_get_RemotePorts(Rule, &Value) == S_OK && Value && !lstrcmpW(Value, L"*"), "remote ports %s\n", wine_dbgstr_w(Value));
    SysFreeString(Value);
    Value = NULL;
    ok(INetFwRule_get_ApplicationName(Rule, &Value) == S_OK && Value && !lstrcmpW(Value, RULE_PROGRAM), "program %s\n", wine_dbgstr_w(Value));
    SysFreeString(Value);
    Value = NULL;
    ok(INetFwRule_get_Grouping(Rule, &Value) == S_OK && Value && !lstrcmpW(Value, RULE_NAME), "group %s\n", wine_dbgstr_w(Value));
    SysFreeString(Value);
    Value = NULL;
    ok(INetFwRule_get_Description(Rule, &Value) == S_OK && !Value, "description %s\n", wine_dbgstr_w(Value));
    SysFreeString(Value);
    ok(INetFwRule_get_Protocol(Rule, &Protocol) == S_OK && Protocol == NET_FW_IP_PROTOCOL_UDP, "protocol %ld\n", Protocol);
    ok(INetFwRule_get_Profiles(Rule, &Profiles) == S_OK && Profiles == (NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_PUBLIC), "profiles 0x%lx\n", Profiles);
    ok(INetFwRule_get_Direction(Rule, &Direction) == S_OK && Direction == NET_FW_RULE_DIR_OUT, "direction %d\n", Direction);
    ok(INetFwRule_get_Action(Rule, &Action) == S_OK && Action == NET_FW_ACTION_BLOCK, "action %d\n", Action);
    ok(INetFwRule_get_Enabled(Rule, &Enabled) == S_OK && Enabled == VARIANT_FALSE, "enabled %d\n", Enabled);
}

static void
TestRules(INetFwPolicy2 *Policy)
{
    INetFwRules *Rules, *LocalRules;
    INetFwPolicy2 *LocalPolicy;
    INetFwRule *Rule, *Found;
    BSTR Name = SysAllocString(RULE_NAME);
    IEnumVARIANT *Enum;
    IUnknown *Unknown;
    VARIANT Value;
    LONG Before = -1, After = -1;
    ULONG Fetched = 0;
    HRESULT hr;

    hr = INetFwPolicy2_get_Rules(Policy, &Rules);
    ok(hr == S_OK, "get_Rules returned 0x%lx\n", hr);
    Rule = SUCCEEDED(hr) ? CreateRule() : NULL;
    if (!Rule)
    {
        SysFreeString(Name);
        return;
    }
    INetFwRules_Remove(Rules, Name);
    hr = INetFwRules_get_Count(Rules, &Before);
    ok(hr == S_OK && Before >= 0, "get_Count returned 0x%lx, %ld rules\n", hr, Before);

    hr = INetFwRules_Add(Rules, Rule);
    ok(hr == S_OK, "Add returned 0x%lx\n", hr);
    hr = INetFwRules_get_Count(Rules, &After);
    ok(hr == S_OK && After == Before + 1, "get_Count returned 0x%lx, %ld rules after %ld\n", hr, After, Before);
    hr = INetFwRules_Item(Rules, Name, &Found);
    ok(hr == S_OK, "Item returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IsProxy((IUnknown *)Found), "the rule is not in another process\n");
        TestStoredRule(Found);
        INetFwRule_Release(Found);
    }

    hr = INetFwRules_get__NewEnum(Rules, &Unknown);
    ok(hr == S_OK, "get__NewEnum returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IUnknown_QueryInterface(Unknown, &IID_IEnumVARIANT, (void **)&Enum);
        ok(hr == S_OK, "QueryInterface returned 0x%lx\n", hr);
        IUnknown_Release(Unknown);
        if (SUCCEEDED(hr))
        {
            VariantInit(&Value);
            hr = IEnumVARIANT_Next(Enum, 1, &Value, &Fetched);
            ok(hr == S_OK && Fetched == 1 && V_VT(&Value) == VT_DISPATCH, "Next returned 0x%lx, %lu values of type %u\n", hr, Fetched, V_VT(&Value));
            VariantClear(&Value);
            IEnumVARIANT_Release(Enum);
        }
    }

    hr = CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwPolicy2, (void **)&LocalPolicy);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = INetFwPolicy2_get_Rules(LocalPolicy, &LocalRules);
        ok(hr == S_OK, "get_Rules returned 0x%lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = INetFwRules_Item(LocalRules, Name, &Found);
            ok(hr == S_OK, "this process does not see the rule: 0x%lx\n", hr);
            if (SUCCEEDED(hr))
                INetFwRule_Release(Found);
            INetFwRules_Release(LocalRules);
        }
        INetFwPolicy2_Release(LocalPolicy);
    }

    hr = INetFwRules_Remove(Rules, Name);
    ok(hr == S_OK, "Remove returned 0x%lx\n", hr);
    hr = INetFwRules_Item(Rules, Name, &Found);
    ok(hr == NOT_FOUND, "Item returned 0x%lx\n", hr);
    INetFwRule_Release(Rule);
    INetFwRules_Release(Rules);
    SysFreeString(Name);
}

static ULONG
FindHosts(DWORD *Hosts, ULONG Capacity)
{
    PROCESSENTRY32W Entry = {sizeof(Entry)};
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    ULONG Count = 0;
    BOOL More;

    ok(Snapshot != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed with %lu\n", GetLastError());
    for (More = Process32FirstW(Snapshot, &Entry); More && Count < Capacity; More = Process32NextW(Snapshot, &Entry))
        if (!lstrcmpiW(Entry.szExeFile, L"dllhost.exe"))
            Hosts[Count++] = Entry.th32ProcessID;
    CloseHandle(Snapshot);
    ok(Count < Capacity, "more than %lu hosts\n", Capacity);
    return Count;
}

static BOOL
IsElevated(HANDLE Token)
{
    TOKEN_ELEVATION Elevation = {0xdead};
    DWORD Size;

    ok(GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size), "TokenElevation failed with %lu\n", GetLastError());
    return Elevation.TokenIsElevated != 0;
}

static HANDLE
CreateLimitedToken(void)
{
    SID Medium = {SID_REVISION, 1, {SECURITY_MANDATORY_LABEL_AUTHORITY}, {SECURITY_MANDATORY_MEDIUM_RID}};
    TOKEN_MANDATORY_LABEL Label = {{&Medium, SE_GROUP_INTEGRITY}};
    HANDLE Token, Limited = NULL;
    BOOL Success;

    Success = OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token);
    ok(Success, "OpenProcessToken failed with %lu\n", GetLastError());
    if (!Success)
        return NULL;
    if (!IsElevated(Token))
        skip("no administrator rights to give up\n");
    else
    {
        Success = CreateRestrictedToken(Token, LUA_TOKEN, 0, NULL, 0, NULL, 0, NULL, &Limited);
        ok(Success, "CreateRestrictedToken failed with %lu\n", GetLastError());
    }
    CloseHandle(Token);
    if (!Limited)
        return NULL;
    Success = SetTokenInformation(Limited, TokenIntegrityLevel, &Label, sizeof(Label));
    ok(Success, "TokenIntegrityLevel failed with %lu\n", GetLastError());
    ok(!IsElevated(Limited), "the limited token is elevated\n");
    return Limited;
}

static void
LimitedCaller(HANDLE Ready, HANDLE Done)
{
    INetFwPolicy2 *Policy;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    hr = CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_LOCAL_SERVER, &IID_INetFwPolicy2, (void **)&Policy);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    SetEvent(Ready);
    WaitForSingleObject(Done, INFINITE);
    if (SUCCEEDED(hr))
        INetFwPolicy2_Release(Policy);
    CoUninitialize();
}

/* The caller holds an object of a host with administrator rights during the whole test */
static void
TestLimitedCaller(void)
{
    SECURITY_ATTRIBUTES Inherit = {sizeof(Inherit), NULL, TRUE};
    STARTUPINFOW Startup = {sizeof(Startup)};
    DWORD Before[64], After[64];
    WCHAR Command[MAX_PATH + 80], Program[MAX_PATH];
    HANDLE Token = CreateLimitedToken(), Wait[2], Done, Process, HostToken;
    PROCESS_INFORMATION Child;
    ULONG Count, Total, I, J, New = 0;
    BOOL Success;

    if (!Token)
        return;
    Count = FindHosts(Before, ARRAYSIZE(Before));
    ok(Count != 0, "no host is running\n");
    Wait[0] = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    Done = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    GetModuleFileNameW(NULL, Program, ARRAYSIZE(Program));
    wsprintfW(Command, L"\"%s\" FirewallElevation %Iu %Iu", Program, (ULONG_PTR)Wait[0], (ULONG_PTR)Done);
    Success = CreateProcessAsUserW(Token, Program, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Child);
    ok(Success, "CreateProcessAsUserW failed with %lu\n", GetLastError());
    if (Success)
    {
        Wait[1] = Child.hProcess;
        ok(WaitForMultipleObjects(ARRAYSIZE(Wait), Wait, FALSE, INFINITE) == WAIT_OBJECT_0, "the child ended early\n");
        Total = FindHosts(After, ARRAYSIZE(After));
        for (I = 0; I < Total; ++I)
        {
            for (J = 0; J < Count && Before[J] != After[I]; ++J);
            if (J != Count)
                continue;
            ++New;
            Process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, After[I]);
            ok(Process != NULL, "OpenProcess failed with %lu\n", GetLastError());
            Success = Process && OpenProcessToken(Process, TOKEN_QUERY, &HostToken);
            ok(Success, "OpenProcessToken failed with %lu\n", GetLastError());
            if (Success)
            {
                ok(!IsElevated(HostToken), "the host of the limited caller has administrator rights\n");
                CloseHandle(HostToken);
            }
            if (Process)
                CloseHandle(Process);
        }
        ok(New == 1, "%lu new hosts\n", New);
        SetEvent(Done);
        winetest_wait_child_process(Child.hProcess);
        CloseHandle(Child.hThread);
        CloseHandle(Child.hProcess);
    }
    CloseHandle(Done);
    CloseHandle(Wait[0]);
    CloseHandle(Token);
}

START_TEST(FirewallElevation)
{
    NET_FW_MODIFY_STATE State = 0xdead;
    VARIANT_BOOL Enabled = 0xdead;
    INetFwPolicy2 *Policy;
    LONG Profiles = 0;
    char **Arguments;
    HRESULT hr;

    if (winetest_get_mainargs(&Arguments) == 4)
    {
        LimitedCaller((HANDLE)(ULONG_PTR)_strtoui64(Arguments[2], NULL, 10), (HANDLE)(ULONG_PTR)_strtoui64(Arguments[3], NULL, 10));
        return;
    }
    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    TestActivation();
    hr = Activate(L"Elevation:Administrator!new:" POLICY_CLASS, sizeof(BIND_OPTS3), CLSCTX_LOCAL_SERVER, &IID_INetFwPolicy2, (void **)&Policy);
    ok(hr == S_OK, "CoGetObject returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = INetFwPolicy2_get_CurrentProfileTypes(Policy, &Profiles);
        ok(hr == S_OK && Profiles, "get_CurrentProfileTypes returned 0x%lx, 0x%lx\n", hr, Profiles);
        hr = INetFwPolicy2_get_FirewallEnabled(Policy, NET_FW_PROFILE2_PRIVATE, &Enabled);
        ok(hr == S_OK && (Enabled == VARIANT_TRUE || Enabled == VARIANT_FALSE), "get_FirewallEnabled returned 0x%lx, %d\n", hr, Enabled);
        hr = INetFwPolicy2_get_LocalPolicyModifyState(Policy, &State);
        ok(hr == S_OK && State == NET_FW_MODIFY_STATE_OK, "get_LocalPolicyModifyState returned 0x%lx, %d\n", hr, State);
        TestRules(Policy);
        TestLimitedCaller();
        INetFwPolicy2_Release(Policy);
    }
    CoUninitialize();
}
