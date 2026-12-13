/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Programs can add, find, change and remove rules of the firewall
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <ole2.h>
#include <netfw.h>

#define NOT_FOUND HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)

static const WCHAR RulesKey[] =
    L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy\\FirewallRules";

typedef HRESULT (STDMETHODCALLTYPE *GET_STRING)(INetFwRule *, BSTR *);
typedef HRESULT (STDMETHODCALLTYPE *PUT_STRING)(INetFwRule *, BSTR);

static void
CheckString_(ULONG Line, INetFwRule *Rule, GET_STRING Get, PCSTR Name, PCWSTR Expected)
{
    BSTR Value = (BSTR)(ULONG_PTR)0xdeadbeef;
    HRESULT hr;

    hr = Get(Rule, &Value);
    ok_(__FILE__, Line)(hr == S_OK, "%s: got 0x%lx\n", Name, hr);
    if (hr != S_OK)
        return;
    if (Expected)
        ok_(__FILE__, Line)(Value && !lstrcmpW(Value, Expected), "%s: %s, expected %s\n", Name, wine_dbgstr_w(Value), wine_dbgstr_w(Expected));
    else
        ok_(__FILE__, Line)(Value == NULL, "%s: %s, expected none\n", Name, wine_dbgstr_w(Value));
    SysFreeString(Value);
}
#define CheckString(Rule, Property, Expected) CheckString_(__LINE__, Rule, (Rule)->lpVtbl->get_##Property, #Property, Expected)

static void
PutString_(ULONG Line, INetFwRule *Rule, PUT_STRING Put, PCSTR Name, PCWSTR Value, HRESULT Expected)
{
    BSTR String = SysAllocString(Value);
    HRESULT hr;

    hr = Put(Rule, String);
    ok_(__FILE__, Line)(hr == Expected, "%s = %s: got 0x%lx, expected 0x%lx\n", Name, wine_dbgstr_w(Value), hr, Expected);
    SysFreeString(String);
}
#define PutString(Rule, Property, Value, Expected) PutString_(__LINE__, Rule, (Rule)->lpVtbl->put_##Property, #Property, Value, Expected)

static void
CheckNumbers_(ULONG Line, INetFwRule *Rule, LONG Protocol, NET_FW_RULE_DIRECTION Direction, VARIANT_BOOL Enabled,
              LONG Profiles, NET_FW_ACTION Action)
{
    NET_FW_RULE_DIRECTION GotDirection = 0xdead;
    NET_FW_ACTION GotAction = 0xdead;
    LONG GotProtocol = 0xdead, GotProfiles = 0;
    VARIANT_BOOL GotEnabled = 0xdead, Edge = 0xdead;

    ok_(__FILE__, Line)(INetFwRule_get_Protocol(Rule, &GotProtocol) == S_OK && GotProtocol == Protocol, "protocol %ld\n", GotProtocol);
    ok_(__FILE__, Line)(INetFwRule_get_Direction(Rule, &GotDirection) == S_OK && GotDirection == Direction, "direction %d\n", GotDirection);
    ok_(__FILE__, Line)(INetFwRule_get_Enabled(Rule, &GotEnabled) == S_OK && GotEnabled == Enabled, "enabled %d\n", GotEnabled);
    ok_(__FILE__, Line)(INetFwRule_get_Profiles(Rule, &GotProfiles) == S_OK && GotProfiles == Profiles, "profiles 0x%lx\n", GotProfiles);
    ok_(__FILE__, Line)(INetFwRule_get_Action(Rule, &GotAction) == S_OK && GotAction == Action, "action %d\n", GotAction);
    ok_(__FILE__, Line)(INetFwRule_get_EdgeTraversal(Rule, &Edge) == S_OK && Edge == VARIANT_FALSE, "edge traversal %d\n", Edge);
}
#define CheckNumbers(...) CheckNumbers_(__LINE__, __VA_ARGS__)

static INetFwRule *
CreateRule(void)
{
    INetFwRule *Rule = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Rule);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    return SUCCEEDED(hr) ? Rule : NULL;
}

static void
TestNewRule(void)
{
    INetFwRule *Rule = CreateRule();
    VARIANT Interfaces;
    HRESULT hr;

    if (!Rule)
        return;

    CheckString(Rule, Name, NULL);
    CheckString(Rule, Description, NULL);
    CheckString(Rule, ApplicationName, NULL);
    CheckString(Rule, ServiceName, NULL);
    CheckString(Rule, LocalPorts, NULL);
    CheckString(Rule, RemotePorts, NULL);
    CheckString(Rule, LocalAddresses, L"*");
    CheckString(Rule, RemoteAddresses, L"*");
    CheckString(Rule, IcmpTypesAndCodes, NULL);
    CheckString(Rule, InterfaceTypes, L"All");
    CheckString(Rule, Grouping, NULL);
    CheckNumbers(Rule, NET_FW_IP_PROTOCOL_ANY, NET_FW_RULE_DIR_IN, VARIANT_FALSE, NET_FW_PROFILE2_ALL, NET_FW_ACTION_ALLOW);
    VariantInit(&Interfaces);
    hr = INetFwRule_get_Interfaces(Rule, &Interfaces);
    ok(hr == S_OK, "got 0x%lx\n", hr);
    ok(V_VT(&Interfaces) == VT_EMPTY, "type %u\n", V_VT(&Interfaces));
    VariantClear(&Interfaces);

    ok(INetFwRule_get_Name(Rule, NULL) == E_POINTER, "a name without a place to store it\n");
    ok(INetFwRule_get_Protocol(Rule, NULL) == E_POINTER, "a protocol without a place to store it\n");

    /* Ports belong to TCP and UDP only */
    PutString(Rule, LocalPorts, L"80", E_INVALIDARG);
    ok(INetFwRule_put_Protocol(Rule, 257) == E_INVALIDARG, "protocol 257 was accepted\n");
    hr = INetFwRule_put_Protocol(Rule, NET_FW_IP_PROTOCOL_TCP);
    ok(hr == S_OK, "got 0x%lx\n", hr);
    CheckString(Rule, LocalPorts, L"*");
    CheckString(Rule, RemotePorts, L"*");
    PutString(Rule, LocalPorts, L"80,443,5000-5010", S_OK);
    CheckString(Rule, LocalPorts, L"80,443,5000-5010");
    PutString(Rule, LocalPorts, L"70000", HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    PutString(Rule, LocalPorts, L"90-80", E_INVALIDARG);
    PutString(Rule, LocalPorts, L"web", HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
    CheckString(Rule, LocalPorts, L"80,443,5000-5010");
    PutString(Rule, RemotePorts, L"*", S_OK);
    CheckString(Rule, RemotePorts, L"*");

    PutString(Rule, RemoteAddresses, L"LocalSubnet", S_OK);
    CheckString(Rule, RemoteAddresses, L"LocalSubnet");
    PutString(Rule, RemoteAddresses, L"10.1.2.3", S_OK);
    CheckString(Rule, RemoteAddresses, L"10.1.2.3/255.255.255.255");
    PutString(Rule, RemoteAddresses, L"10.1.0.0/16", S_OK);
    CheckString(Rule, RemoteAddresses, L"10.1.0.0/255.255.0.0");
    PutString(Rule, RemoteAddresses, L"10.1.2.3-10.1.2.9", S_OK);
    CheckString(Rule, RemoteAddresses, L"10.1.2.3-10.1.2.9");
    PutString(Rule, RemoteAddresses, L"fe80::1", S_OK);
    CheckString(Rule, RemoteAddresses, L"fe80::1-fe80::1");
    PutString(Rule, RemoteAddresses, L"10.0.0.0/255.255.0.0,dns", S_OK);
    CheckString(Rule, RemoteAddresses, L"DNS,10.0.0.0/255.255.0.0");
    PutString(Rule, RemoteAddresses, L"nowhere", E_INVALIDARG);
    PutString(Rule, RemoteAddresses, L"*", S_OK);
    CheckString(Rule, RemoteAddresses, L"*");

    PutString(Rule, InterfaceTypes, L"Lan,Wireless", S_OK);
    CheckString(Rule, InterfaceTypes, L"Lan,Wireless");
    PutString(Rule, InterfaceTypes, L"remoteaccess,Lan", S_OK);
    CheckString(Rule, InterfaceTypes, L"Lan,RemoteAccess");
    PutString(Rule, InterfaceTypes, L"Radio", E_INVALIDARG);
    PutString(Rule, InterfaceTypes, L"All", S_OK);
    CheckString(Rule, InterfaceTypes, L"All");

    PutString(Rule, Name, L"Name", S_OK);
    CheckString(Rule, Name, L"Name");
    PutString(Rule, Name, NULL, S_OK);
    CheckString(Rule, Name, NULL);

    ok(INetFwRule_put_Direction(Rule, 3) == E_INVALIDARG, "direction 3 was accepted\n");
    ok(INetFwRule_put_Action(Rule, NET_FW_ACTION_MAX) == E_INVALIDARG, "action 2 was accepted\n");
    ok(INetFwRule_put_Profiles(Rule, NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_PUBLIC) == S_OK, "no profiles\n");
    CheckNumbers(Rule, NET_FW_IP_PROTOCOL_TCP, NET_FW_RULE_DIR_IN, VARIANT_FALSE, 6, NET_FW_ACTION_ALLOW);

    /* A protocol without ports is refused as long as there are some */
    hr = INetFwRule_put_Protocol(Rule, 47);
    ok(hr == E_INVALIDARG, "protocol 47 with ports: got 0x%lx\n", hr);
    CheckNumbers(Rule, NET_FW_IP_PROTOCOL_TCP, NET_FW_RULE_DIR_IN, VARIANT_FALSE, 6, NET_FW_ACTION_ALLOW);
    PutString(Rule, LocalPorts, L"*", S_OK);
    hr = INetFwRule_put_Protocol(Rule, 47);
    ok(hr == S_OK, "protocol 47: got 0x%lx\n", hr);
    CheckString(Rule, LocalPorts, NULL);

    INetFwRule_Release(Rule);
}

static LONG
CountRules(INetFwRules *Rules)
{
    LONG Count = -1;
    HRESULT hr;

    hr = INetFwRules_get_Count(Rules, &Count);
    ok(hr == S_OK, "get_Count returned 0x%lx\n", hr);
    return Count;
}

static INetFwRule *
FindRule_(ULONG Line, INetFwRules *Rules, PCWSTR Name, HRESULT Expected)
{
    INetFwRule *Rule = (INetFwRule *)(ULONG_PTR)0xdeadbeef;
    BSTR String = SysAllocString(Name);
    HRESULT hr;

    hr = INetFwRules_Item(Rules, String, &Rule);
    ok_(__FILE__, Line)(hr == Expected, "Item returned 0x%lx, expected 0x%lx\n", hr, Expected);
    SysFreeString(String);
    return hr == S_OK ? Rule : NULL;
}
#define FindRule(...) FindRule_(__LINE__, __VA_ARGS__)

static void
RemoveRule_(ULONG Line, INetFwRules *Rules, PCWSTR Name, HRESULT Expected)
{
    BSTR String = SysAllocString(Name);
    HRESULT hr;

    hr = INetFwRules_Remove(Rules, String);
    ok_(__FILE__, Line)(hr == Expected, "Remove returned 0x%lx, expected 0x%lx\n", hr, Expected);
    SysFreeString(String);
}
#define RemoveRule(...) RemoveRule_(__LINE__, __VA_ARGS__)

static ULONG
CountEnumerated(INetFwRules *Rules, PCWSTR Name)
{
    IEnumVARIANT *Enum = NULL;
    IUnknown *Unknown = NULL;
    INetFwRule *Rule;
    ULONG Fetched, Found = 0;
    VARIANT Item;
    BSTR Text;
    HRESULT hr;

    hr = INetFwRules_get__NewEnum(Rules, &Unknown);
    ok(hr == S_OK, "get__NewEnum returned 0x%lx\n", hr);
    if (hr != S_OK)
        return 0;
    hr = IUnknown_QueryInterface(Unknown, &IID_IEnumVARIANT, (void **)&Enum);
    IUnknown_Release(Unknown);
    ok(hr == S_OK, "no IEnumVARIANT: 0x%lx\n", hr);
    if (hr != S_OK)
        return 0;

    VariantInit(&Item);
    while (IEnumVARIANT_Next(Enum, 1, &Item, &Fetched) == S_OK)
    {
        if (Fetched != 1 || V_VT(&Item) != VT_DISPATCH)
        {
            ok(FALSE, "fetched %lu, type %u\n", Fetched, V_VT(&Item));
            VariantClear(&Item);
            break;
        }
        hr = IDispatch_QueryInterface(V_DISPATCH(&Item), &IID_INetFwRule, (void **)&Rule);
        VariantClear(&Item);
        if (FAILED(hr))
        {
            ok(FALSE, "an item is no rule: 0x%lx\n", hr);
            break;
        }
        Text = NULL;
        if (INetFwRule_get_Name(Rule, &Text) == S_OK && Text && !lstrcmpW(Text, Name))
            Found++;
        SysFreeString(Text);
        INetFwRule_Release(Rule);
    }
    IEnumVARIANT_Release(Enum);
    return Found;
}

static void
CheckCounts_(ULONG Line, INetFwRules *Rules, LONG Expected, PCWSTR Name, ULONG ExpectedNamed)
{
    LONG Count = CountRules(Rules);
    ULONG Named = CountEnumerated(Rules, Name);

    ok_(__FILE__, Line)(Count == Expected, "%ld rules, expected %ld\n", Count, Expected);
    ok_(__FILE__, Line)(Named == ExpectedNamed, "%lu rules have the name, expected %lu\n", Named, ExpectedNamed);
}
#define CheckCounts(...) CheckCounts_(__LINE__, __VA_ARGS__)

/* Finds the text the service reads for a rule */
static BOOL
ReadStoredRule(PCWSTR Name, PWSTR Text, ULONG Length)
{
    WCHAR ValueName[256], Needle[128];
    DWORD Index, NameLength, Size, Type;
    BOOL Found = FALSE;
    HKEY Key;

    _snwprintf(Needle, RTL_NUMBER_OF(Needle), L"|Name=%ls|", Name);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, RulesKey, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        NameLength = RTL_NUMBER_OF(ValueName);
        Size = (Length - 1) * sizeof(WCHAR);
        if (RegEnumValueW(Key, Index, ValueName, &NameLength, NULL, &Type, (BYTE *)Text, &Size) != ERROR_SUCCESS)
            break;
        Text[Size / sizeof(WCHAR)] = UNICODE_NULL;
        Found = Type == REG_SZ && wcsstr(Text, Needle);
    }
    RegCloseKey(Key);
    if (Found)
    {
        ok(ValueName[0] == L'{' && lstrlenW(ValueName) == 38, "the rule is stored as %s\n", wine_dbgstr_w(ValueName));
        ok(Text[0] == L'v' && Text[1] == L'2' && Text[2] == L'.', "no version: %s\n", wine_dbgstr_w(Text));
    }
    return Found;
}

static void
EnableGroup_(ULONG Line, INetFwPolicy2 *Policy, PCWSTR Name, VARIANT_BOOL Enable, HRESULT Expected)
{
    BSTR Group = SysAllocString(Name);
    HRESULT hr;

    hr = INetFwPolicy2_EnableRuleGroup(Policy, NET_FW_PROFILE2_ALL, Group, Enable);
    ok_(__FILE__, Line)(hr == Expected, "EnableRuleGroup returned 0x%lx, expected 0x%lx\n", hr, Expected);
    SysFreeString(Group);
}
#define EnableGroup(...) EnableGroup_(__LINE__, __VA_ARGS__)

static void
CheckGroup_(ULONG Line, INetFwPolicy2 *Policy, PCWSTR Name, HRESULT Expected, VARIANT_BOOL ExpectedEnabled)
{
    BSTR Group = SysAllocString(Name);
    VARIANT_BOOL Enabled = 0xdead;
    HRESULT hr;

    hr = INetFwPolicy2_IsRuleGroupEnabled(Policy, NET_FW_PROFILE2_ALL, Group, &Enabled);
    ok_(__FILE__, Line)(hr == Expected, "IsRuleGroupEnabled returned 0x%lx, expected 0x%lx\n", hr, Expected);
    ok_(__FILE__, Line)(Enabled == ExpectedEnabled, "enabled %d, expected %d\n", Enabled, ExpectedEnabled);
    SysFreeString(Group);
}
#define CheckGroup(...) CheckGroup_(__LINE__, __VA_ARGS__)

static void
TestStore(INetFwPolicy2 *Policy)
{
    WCHAR Name[64], Other[64], Text[2048];
    INetFwRules *Rules = NULL;
    INetFwRule *Rule, *Stored;
    LONG Count;
    BOOL Found;
    GUID Id;
    HRESULT hr;

    hr = INetFwPolicy2_get_Rules(Policy, &Rules);
    ok(hr == S_OK, "get_Rules returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    hr = CoCreateGuid(&Id);
    ok(hr == S_OK, "CoCreateGuid returned 0x%lx\n", hr);
    StringFromGUID2(&Id, Name, RTL_NUMBER_OF(Name));
    lstrcpyW(Other, Name);
    lstrcatW(Other, L"2");

    FindRule(Rules, Name, NOT_FOUND);
    RemoveRule(Rules, Name, S_OK);
    Count = CountRules(Rules);

    Rule = CreateRule();
    if (!Rule)
    {
        INetFwRules_Release(Rules);
        return;
    }
    PutString(Rule, Name, Name, S_OK);
    PutString(Rule, Description, L"A test", S_OK);
    PutString(Rule, ApplicationName, L"C:\\Test\\LntFirewallRule.exe", S_OK);
    ok(INetFwRule_put_Protocol(Rule, NET_FW_IP_PROTOCOL_TCP) == S_OK, "no protocol\n");
    PutString(Rule, LocalPorts, L"4000,5000-5010", S_OK);
    PutString(Rule, Grouping, L"LntFirewallGroup", S_OK);
    ok(INetFwRule_put_Direction(Rule, NET_FW_RULE_DIR_IN) == S_OK, "no direction\n");
    ok(INetFwRule_put_Profiles(Rule, NET_FW_PROFILE2_ALL) == S_OK, "no profiles\n");
    ok(INetFwRule_put_Action(Rule, NET_FW_ACTION_ALLOW) == S_OK, "no action\n");
    ok(INetFwRule_put_Enabled(Rule, VARIANT_TRUE) == S_OK, "not enabled\n");

    hr = INetFwRules_Add(Rules, Rule);
    ok(hr == S_OK, "Add returned 0x%lx\n", hr);
    CheckCounts(Rules, Count + 1, Name, 1);
    Found = ReadStoredRule(Name, Text, RTL_NUMBER_OF(Text));
    ok(Found, "the service has no such rule\n");
    ok(wcsstr(Text, L"|Action=Allow|Active=TRUE|Dir=In|Protocol=6|LPort=4000|LPort2_10=5000-5010|"
                    L"App=C:\\Test\\LntFirewallRule.exe|Name=") != NULL, "stored as %s\n", wine_dbgstr_w(Text));

    Stored = FindRule(Rules, Name, S_OK);
    if (Stored)
    {
        ok(Stored != Rule, "the same object came back\n");
        CheckString(Stored, Name, Name);
        CheckString(Stored, Description, L"A test");
        CheckString(Stored, ApplicationName, L"C:\\Test\\LntFirewallRule.exe");
        CheckString(Stored, ServiceName, NULL);
        CheckString(Stored, LocalPorts, L"4000,5000-5010");
        CheckString(Stored, RemotePorts, L"*");
        CheckString(Stored, LocalAddresses, L"*");
        CheckString(Stored, RemoteAddresses, L"*");
        CheckString(Stored, InterfaceTypes, L"All");
        CheckString(Stored, Grouping, L"LntFirewallGroup");
        CheckNumbers(Stored, NET_FW_IP_PROTOCOL_TCP, NET_FW_RULE_DIR_IN, VARIANT_TRUE, NET_FW_PROFILE2_ALL, NET_FW_ACTION_ALLOW);

        /* A rule from the list changes in the store, the object that was added does not */
        ok(INetFwRule_put_Action(Stored, NET_FW_ACTION_BLOCK) == S_OK, "no action\n");
        ok(INetFwRule_put_Action(Rule, NET_FW_ACTION_ALLOW) == S_OK, "no action\n");
        PutString(Stored, Name, Other, S_OK);
        FindRule(Rules, Name, NOT_FOUND);
        PutString(Stored, Name, Name, S_OK);
        INetFwRule_Release(Stored);
    }

    CheckGroup(Policy, L"LntFirewallGroup", S_OK, VARIANT_TRUE);
    EnableGroup(Policy, L"LntFirewallGroup", VARIANT_FALSE, S_OK);
    CheckGroup(Policy, L"LntFirewallGroup", S_OK, VARIANT_FALSE);
    CheckGroup(Policy, Name, S_FALSE, VARIANT_FALSE);
    EnableGroup(Policy, Name, VARIANT_TRUE, S_FALSE);
    Stored = FindRule(Rules, Name, S_OK);
    if (Stored)
    {
        CheckNumbers(Stored, NET_FW_IP_PROTOCOL_TCP, NET_FW_RULE_DIR_IN, VARIANT_FALSE, NET_FW_PROFILE2_ALL, NET_FW_ACTION_BLOCK);
        INetFwRule_Release(Stored);
    }

    /* An object that was added cannot be added again. Another one with the same name can. */
    hr = INetFwRules_Add(Rules, Rule);
    ok(hr == E_UNEXPECTED, "Add returned 0x%lx\n", hr);
    CheckCounts(Rules, Count + 1, Name, 1);
    Stored = CreateRule();
    if (Stored)
    {
        PutString(Stored, Name, Name, S_OK);
        hr = INetFwRules_Add(Rules, Stored);
        ok(hr == S_OK, "Add returned 0x%lx\n", hr);
        CheckCounts(Rules, Count + 2, Name, 2);
        INetFwRule_Release(Stored);
    }
    RemoveRule(Rules, Name, S_OK);
    CheckCounts(Rules, Count + 1, Name, 1);
    RemoveRule(Rules, Name, S_OK);
    CheckCounts(Rules, Count, Name, 0);
    FindRule(Rules, Name, NOT_FOUND);

    /* A rule needs a name that can be stored */
    Stored = CreateRule();
    if (Stored)
    {
        hr = INetFwRules_Add(Rules, Stored);
        ok(hr == E_UNEXPECTED, "a rule without a name: 0x%lx\n", hr);
        INetFwRule_Release(Stored);
    }
    Stored = CreateRule();
    if (Stored)
    {
        PutString(Stored, Name, L"a|b", S_OK);
        hr = INetFwRules_Add(Rules, Stored);
        ok(hr == E_INVALIDARG, "a name with a separator: 0x%lx\n", hr);
        INetFwRule_Release(Stored);
    }
    CheckCounts(Rules, Count, L"a|b", 0);

    INetFwRule_Release(Rule);
    INetFwRules_Release(Rules);
}

/* Every condition of a rule comes back from the store as it was set */
static void
TestConditions(INetFwPolicy2 *Policy)
{
    WCHAR Name[64], Lower[64], Text[2048];
    INetFwRules *Rules = NULL;
    INetFwRule *Rule, *Stored;
    ULONG Index;
    BOOL Found;
    GUID Id;
    HRESULT hr;

    hr = INetFwPolicy2_get_Rules(Policy, &Rules);
    ok(hr == S_OK, "get_Rules returned 0x%lx\n", hr);
    if (hr != S_OK)
        return;
    hr = CoCreateGuid(&Id);
    ok(hr == S_OK, "CoCreateGuid returned 0x%lx\n", hr);
    Id.Data1 |= 0xA0000000;
    StringFromGUID2(&Id, Name, RTL_NUMBER_OF(Name));
    for (Index = 0; Name[Index]; Index++)
        Lower[Index] = Name[Index] >= L'A' && Name[Index] <= L'Z' ? Name[Index] + (L'a' - L'A') : Name[Index];
    Lower[Index] = UNICODE_NULL;

    Rule = CreateRule();
    if (Rule)
    {
        PutString(Rule, Name, Name, S_OK);
        PutString(Rule, ServiceName, L"LntTestService", S_OK);
        ok(INetFwRule_put_Protocol(Rule, NET_FW_IP_PROTOCOL_UDP) == S_OK, "no protocol\n");
        PutString(Rule, LocalPorts, L"5000-5010,80", S_OK);
        PutString(Rule, RemotePorts, L"53", S_OK);
        PutString(Rule, LocalAddresses, L"10.1.0.0/16", S_OK);
        PutString(Rule, RemoteAddresses, L"fe80::/64,LocalSubnet,10.1.2.3,10.2.0.1-10.2.0.9", S_OK);
        CheckString(Rule, RemoteAddresses, L"LocalSubnet,10.1.2.3/255.255.255.255,10.2.0.1-10.2.0.9,fe80::/64");
        PutString(Rule, InterfaceTypes, L"Wireless,Lan", S_OK);
        CheckString(Rule, InterfaceTypes, L"Lan,Wireless");
        ok(INetFwRule_put_Direction(Rule, NET_FW_RULE_DIR_OUT) == S_OK, "no direction\n");
        ok(INetFwRule_put_Profiles(Rule, NET_FW_PROFILE2_PRIVATE | NET_FW_PROFILE2_DOMAIN) == S_OK, "no profiles\n");
        ok(INetFwRule_put_Action(Rule, NET_FW_ACTION_BLOCK) == S_OK, "no action\n");
        hr = INetFwRules_Add(Rules, Rule);
        ok(hr == S_OK, "Add returned 0x%lx\n", hr);
        INetFwRule_Release(Rule);

        Found = ReadStoredRule(Name, Text, RTL_NUMBER_OF(Text));
        ok(Found, "the service has no such rule\n");
        ok(wcsstr(Text, L"|Action=Block|Active=FALSE|Dir=Out|Protocol=17|Profile=Domain|Profile=Private|LPort2_10=5000-5010|LPort=80|RPort=53|"
                        L"LA4=10.1.0.0/255.255.0.0|RA4=LocalSubnet|RA6=LocalSubnet|RA4=10.1.2.3|RA4=10.2.0.1-10.2.0.9|RA6=fe80::/64|"
                        L"IFType=Lan|IFType=Wireless|Svc=LntTestService|Name=") != NULL, "stored as %s\n", wine_dbgstr_w(Text));

        Stored = FindRule(Rules, Lower, S_OK);
        if (Stored)
        {
            CheckString(Stored, Name, Name);
            CheckString(Stored, Description, NULL);
            CheckString(Stored, ApplicationName, NULL);
            CheckString(Stored, ServiceName, L"LntTestService");
            CheckString(Stored, LocalPorts, L"5000-5010,80");
            CheckString(Stored, RemotePorts, L"53");
            CheckString(Stored, LocalAddresses, L"10.1.0.0/255.255.0.0");
            CheckString(Stored, RemoteAddresses, L"LocalSubnet,10.1.2.3/255.255.255.255,10.2.0.1-10.2.0.9,fe80::/64");
            CheckString(Stored, InterfaceTypes, L"Lan,Wireless");
            CheckNumbers(Stored, NET_FW_IP_PROTOCOL_UDP, NET_FW_RULE_DIR_OUT, VARIANT_FALSE, 3, NET_FW_ACTION_BLOCK);
            INetFwRule_Release(Stored);
        }
        RemoveRule(Rules, Lower, S_OK);
        FindRule(Rules, Name, NOT_FOUND);
    }

    Rule = CreateRule();
    if (Rule)
    {
        PutString(Rule, Name, Name, S_OK);
        PutString(Rule, IcmpTypesAndCodes, L"8:0", E_INVALIDARG);
        ok(INetFwRule_put_Protocol(Rule, 1) == S_OK, "no protocol\n");
        CheckString(Rule, IcmpTypesAndCodes, L"*");
        PutString(Rule, IcmpTypesAndCodes, L"8:0,3:*", S_OK);
        CheckString(Rule, IcmpTypesAndCodes, L"8:0,3:*");
        PutString(Rule, IcmpTypesAndCodes, L"300:0", HRESULT_FROM_WIN32(ERROR_INVALID_DATA));
        hr = INetFwRules_Add(Rules, Rule);
        ok(hr == S_OK, "Add returned 0x%lx\n", hr);
        INetFwRule_Release(Rule);
        Found = ReadStoredRule(Name, Text, RTL_NUMBER_OF(Text));
        ok(Found, "the service has no such rule\n");
        ok(wcsstr(Text, L"|Action=Allow|Active=FALSE|Dir=In|Protocol=1|ICMP4=8:0|ICMP4=3:*|Name=") != NULL, "stored as %s\n", wine_dbgstr_w(Text));
        Stored = FindRule(Rules, Name, S_OK);
        if (Stored)
        {
            CheckString(Stored, IcmpTypesAndCodes, L"8:0,3:*");
            CheckString(Stored, LocalPorts, NULL);
            INetFwRule_Release(Stored);
        }
        RemoveRule(Rules, Name, S_OK);
        FindRule(Rules, Name, NOT_FOUND);
    }
    INetFwRules_Release(Rules);
}

static void
TestPolicy(INetFwPolicy2 *Policy)
{
    static const NET_FW_PROFILE_TYPE2 Profiles[] = { NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC };
    NET_FW_ACTION Action;
    VARIANT_BOOL Value;
    LONG Types = 0;
    ULONG Index;
    HRESULT hr;

    hr = INetFwPolicy2_get_CurrentProfileTypes(Policy, &Types);
    ok(hr == S_OK, "get_CurrentProfileTypes returned 0x%lx\n", hr);
    ok(Types != 0 && !(Types & ~7), "the current profiles are 0x%lx\n", Types);

    for (Index = 0; Index < RTL_NUMBER_OF(Profiles); Index++)
    {
        Value = 0xdead;
        hr = INetFwPolicy2_get_FirewallEnabled(Policy, Profiles[Index], &Value);
        ok(hr == S_OK && (Value == VARIANT_TRUE || Value == VARIANT_FALSE), "profile %d: 0x%lx, enabled %d\n", Profiles[Index], hr, Value);
        Value = 0xdead;
        hr = INetFwPolicy2_get_BlockAllInboundTraffic(Policy, Profiles[Index], &Value);
        ok(hr == S_OK && Value == VARIANT_FALSE, "profile %d: 0x%lx, block all %d\n", Profiles[Index], hr, Value);
        Value = 0xdead;
        hr = INetFwPolicy2_get_NotificationsDisabled(Policy, Profiles[Index], &Value);
        ok(hr == S_OK && (Value == VARIANT_TRUE || Value == VARIANT_FALSE), "profile %d: 0x%lx, notifications %d\n", Profiles[Index], hr, Value);
        Action = 0xdead;
        hr = INetFwPolicy2_get_DefaultInboundAction(Policy, Profiles[Index], &Action);
        ok(hr == S_OK && (Action == NET_FW_ACTION_BLOCK || Action == NET_FW_ACTION_ALLOW), "profile %d: 0x%lx, inbound %d\n", Profiles[Index], hr, Action);
        Action = 0xdead;
        hr = INetFwPolicy2_get_DefaultOutboundAction(Policy, Profiles[Index], &Action);
        ok(hr == S_OK && Action == NET_FW_ACTION_ALLOW, "profile %d: 0x%lx, outbound %d\n", Profiles[Index], hr, Action);
    }

    hr = INetFwPolicy2_get_FirewallEnabled(Policy, 3, &Value);
    ok(hr == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED), "two profiles at once: 0x%lx\n", hr);
}

START_TEST(FirewallRules)
{
    INetFwPolicy2 *Policy = NULL;
    LSTATUS Error;
    HRESULT hr;
    HKEY Key;

    /* The service can only watch a key that is there when it starts */
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, RulesKey, 0, KEY_QUERY_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "opening the rules returned %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    TestNewRule();
    hr = CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwPolicy2, (void **)&Policy);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (hr == S_OK)
    {
        TestPolicy(Policy);
        TestStore(Policy);
        TestConditions(Policy);
        INetFwPolicy2_Release(Policy);
    }
    CoUninitialize();
}
