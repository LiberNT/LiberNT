/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the firewall console changes a rule
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>

#include "model.h"

static WF_RULE Old, New, Read;

static void
Change(INetFwRule *Rule)
{
    HRESULT Result;

    Result = WfChangeRule(Rule, &Old, &New);
    ok(Result == S_OK, "WfChangeRule returned %#lx\n", Result);
    Result = WfReadRule(Rule, &Read);
    ok(Result == S_OK, "WfReadRule returned %#lx\n", Result);
    Old = Read;
}

static void
TestRemove(void)
{
    static const WCHAR Name[] = L"LiberNT wf duplicate";
    INetFwPolicy2 *Policy;
    INetFwRules *Rules;
    INetFwRule *First, *Second;
    BSTR Text = SysAllocString(Name), Value = NULL;
    HRESULT Result;
    LONG Before = 0, After = 0;

    if (FAILED(CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwPolicy2,
                                (void **)&Policy)) ||
        FAILED(INetFwPolicy2_get_Rules(Policy, &Rules)))
    {
        ok(0, "no firewall policy\n");
        return;
    }
    CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&First);
    CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Second);
    INetFwRule_put_Name(First, Text);
    INetFwRule_put_Name(Second, Text);
    INetFwRule_put_Description(First, Text);
    INetFwRules_get_Count(Rules, &Before);
    Result = INetFwRules_Add(Rules, First);
    if (Result == E_ACCESSDENIED)
    {
        skip("Adding a rule needs an elevated run\n");
        goto Exit;
    }
    ok(Result == S_OK, "Add returned %#lx\n", Result);
    {
        static const WCHAR Changed[] = L"changed after Add";
        BSTR Description = SysAllocString(Changed), Stored = NULL;
        INetFwRule *Found;

        Result = INetFwRule_put_Description(First, Description);
        ok(Result == S_OK, "put_Description returned %#lx\n", Result);
        Result = INetFwRules_Item(Rules, Text, &Found);
        ok(Result == S_OK, "Item returned %#lx\n", Result);
        if (Result == S_OK)
        {
            INetFwRule_get_Description(Found, &Stored);
            INetFwRule_Release(Found);
        }
        ok(Stored != NULL && !wcscmp(Stored, Changed), "stored description %ls\n", Stored);
        SysFreeString(Stored);
        SysFreeString(Description);
        INetFwRule_put_Description(First, Text);
    }
    Result = INetFwRules_Add(Rules, Second);
    ok(Result == S_OK, "Add returned %#lx\n", Result);

    Result = WfRemoveRule(Rules, Second);
    ok(Result == S_OK, "WfRemoveRule returned %#lx\n", Result);
    INetFwRules_get_Count(Rules, &After);
    ok(After == Before + 1, "%ld rules, expected %ld\n", After, Before + 1);
    INetFwRule_Release(Second);
    Result = INetFwRules_Item(Rules, Text, &Second);
    ok(Result == S_OK, "the other rule is gone: %#lx\n", Result);
    if (Result == S_OK)
    {
        INetFwRule_get_Description(Second, &Value);
        ok(Value != NULL && !wcscmp(Value, Name), "the wrong rule was removed\n");
        SysFreeString(Value);
    }
    INetFwRules_Remove(Rules, Text);
Exit:
    if (Result == S_OK)
        INetFwRule_Release(Second);
    INetFwRule_Release(First);
    INetFwRules_Release(Rules);
    INetFwPolicy2_Release(Policy);
    SysFreeString(Text);
}

START_TEST(wf_model)
{
    INetFwRule *Rule;
    HRESULT Result;

    CoInitialize(NULL);
    Result = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Rule);
    ok(Result == S_OK, "CoCreateInstance returned %#lx\n", Result);
    if (Result != S_OK)
        return;
    WfReadRule(Rule, &Old);
    New = Old;

    lstrcpyW(New.Name, L"console test");
    lstrcpyW(New.Program, L"C:\\Tools\\server.exe");
    New.Protocol = NET_FW_IP_PROTOCOL_TCP;
    lstrcpyW(New.LocalPorts, L"80,443");
    lstrcpyW(New.RemoteAddresses, L"10.0.0.0/255.0.0.0");
    New.Profiles = NET_FW_PROFILE2_PRIVATE;
    New.Enabled = TRUE;
    New.Action = NET_FW_ACTION_BLOCK;
    Change(Rule);
    ok(!wcscmp(Read.Name, L"console test"), "name %ls\n", Read.Name);
    ok(!wcscmp(Read.Program, L"C:\\Tools\\server.exe"), "program %ls\n", Read.Program);
    ok(Read.Protocol == NET_FW_IP_PROTOCOL_TCP, "protocol %ld\n", Read.Protocol);
    ok(!wcscmp(Read.LocalPorts, L"80,443"), "ports %ls\n", Read.LocalPorts);
    ok(!wcscmp(Read.RemoteAddresses, L"10.0.0.0/255.0.0.0"), "addresses %ls\n", Read.RemoteAddresses);
    ok(Read.Profiles == NET_FW_PROFILE2_PRIVATE, "profiles %#lx\n", Read.Profiles);
    ok(Read.Enabled && Read.Action == NET_FW_ACTION_BLOCK, "enabled %d action %d\n", Read.Enabled, Read.Action);

    New = Old;
    New.Protocol = NET_FW_IP_PROTOCOL_ANY;
    Change(Rule);
    ok(Read.Protocol == NET_FW_IP_PROTOCOL_ANY, "protocol %ld\n", Read.Protocol);
    ok(!Read.LocalPorts[0] || !wcscmp(Read.LocalPorts, L"*"), "ports %ls\n", Read.LocalPorts);

    New = Old;
    lstrcpyW(New.Name, L"renamed");
    New.Protocol = NET_FW_IP_PROTOCOL_UDP;
    lstrcpyW(New.LocalPorts, L"not a port");
    Result = WfChangeRule(Rule, &Old, &New);
    ok(FAILED(Result), "a bad port was accepted: %#lx\n", Result);
    WfReadRule(Rule, &Read);
    ok(!wcscmp(Read.Name, L"console test"), "a refused change renamed the rule to %ls\n", Read.Name);
    ok(Read.Protocol == NET_FW_IP_PROTOCOL_ANY, "a refused change set protocol %ld\n", Read.Protocol);

    New = Old;
    lstrcpyW(New.LocalPorts, L"8080");
    Result = WfChangeRule(Rule, &Old, &New);
    ok(FAILED(Result), "a port without TCP or UDP was accepted: %#lx\n", Result);

    New = Old;
    New.Protocol = NET_FW_IP_PROTOCOL_UDP;
    lstrcpyW(New.LocalPorts, L"53");
    Change(Rule);
    ok(Read.Protocol == NET_FW_IP_PROTOCOL_UDP && !wcscmp(Read.LocalPorts, L"53"), "protocol %ld ports %ls\n",
       Read.Protocol, Read.LocalPorts);

    INetFwRule_Release(Rule);
    TestRemove();
    CoUninitialize();
}
