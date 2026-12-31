/*
 * PROJECT:     LiberNT Windows Firewall console
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Move a firewall rule between its COM object and the rule dialog
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <wchar.h>

#include "model.h"

static void
TakeString(
    _In_ HRESULT Result,
    _In_opt_ BSTR Value,
    _Out_writes_z_(Capacity) PWSTR Text,
    _In_ size_t Capacity)
{
    Text[0] = UNICODE_NULL;
    if (SUCCEEDED(Result) && Value != NULL)
        lstrcpynW(Text, Value, (int)Capacity);
    SysFreeString(Value);
}

#define READ_STRING(Property, Field) \
    Value = NULL; \
    Result = INetFwRule_get_##Property(Rule, &Value); \
    TakeString(Result, Value, Data->Field, ARRAYSIZE(Data->Field))

HRESULT
WfReadRule(
    _In_ INetFwRule *Rule,
    _Out_ WF_RULE *Data)
{
    VARIANT_BOOL Enabled = VARIANT_FALSE;
    HRESULT Result;
    BSTR Value;

    ZeroMemory(Data, sizeof(*Data));
    READ_STRING(Name, Name);
    READ_STRING(Description, Description);
    READ_STRING(ApplicationName, Program);
    READ_STRING(LocalPorts, LocalPorts);
    READ_STRING(RemotePorts, RemotePorts);
    READ_STRING(LocalAddresses, LocalAddresses);
    READ_STRING(RemoteAddresses, RemoteAddresses);

    Result = INetFwRule_get_Protocol(Rule, &Data->Protocol);
    if (SUCCEEDED(Result))
        Result = INetFwRule_get_Profiles(Rule, &Data->Profiles);
    if (SUCCEEDED(Result))
        Result = INetFwRule_get_Enabled(Rule, &Enabled);
    if (SUCCEEDED(Result))
        Result = INetFwRule_get_Action(Rule, &Data->Action);
    if (SUCCEEDED(Result))
        Result = INetFwRule_get_Direction(Rule, &Data->Direction);
    Data->Enabled = Enabled != VARIANT_FALSE;
    return Result;
}

static HRESULT
PutString(
    _In_ INetFwRule *Rule,
    _In_ HRESULT (STDMETHODCALLTYPE *Put)(INetFwRule *, BSTR),
    _In_ PCWSTR Text)
{
    BSTR Value = NULL;
    HRESULT Result;

    if (Text[0] != UNICODE_NULL)
    {
        Value = SysAllocString(Text);
        if (Value == NULL)
            return E_OUTOFMEMORY;
    }
    Result = Put(Rule, Value);
    SysFreeString(Value);
    return Result;
}

static BOOL
HasPorts(
    _In_ LONG Protocol)
{
    return Protocol == NET_FW_IP_PROTOCOL_TCP || Protocol == NET_FW_IP_PROTOCOL_UDP;
}

static BOOL
IsAny(
    _In_ PCWSTR Text)
{
    return Text[0] == UNICODE_NULL || !wcscmp(Text, L"*");
}

#define WRITE_STRING(Property, Field) \
    if (SUCCEEDED(Result) && wcscmp(Old->Field, New->Field) != 0) \
        Result = PutString(Rule, Rule->lpVtbl->put_##Property, New->Field)

HRESULT
WfWriteRule(
    _In_ INetFwRule *Rule,
    _In_ const WF_RULE *Old,
    _In_ const WF_RULE *New)
{
    BOOL ProtocolChanged = Old->Protocol != New->Protocol;
    BOOL DropPorts = ProtocolChanged && !HasPorts(New->Protocol);
    HRESULT Result = S_OK;

    if (SUCCEEDED(Result) && DropPorts && !IsAny(Old->LocalPorts))
        Result = PutString(Rule, Rule->lpVtbl->put_LocalPorts, L"*");
    if (SUCCEEDED(Result) && DropPorts && !IsAny(Old->RemotePorts))
        Result = PutString(Rule, Rule->lpVtbl->put_RemotePorts, L"*");
    if (SUCCEEDED(Result) && ProtocolChanged)
        Result = INetFwRule_put_Protocol(Rule, New->Protocol);
    if (SUCCEEDED(Result) && !(DropPorts && IsAny(New->LocalPorts)) && wcscmp(Old->LocalPorts, New->LocalPorts) != 0)
        Result = PutString(Rule, Rule->lpVtbl->put_LocalPorts, New->LocalPorts);
    if (SUCCEEDED(Result) && !(DropPorts && IsAny(New->RemotePorts)) &&
        wcscmp(Old->RemotePorts, New->RemotePorts) != 0)
        Result = PutString(Rule, Rule->lpVtbl->put_RemotePorts, New->RemotePorts);

    WRITE_STRING(Name, Name);
    WRITE_STRING(Description, Description);
    WRITE_STRING(ApplicationName, Program);
    WRITE_STRING(LocalAddresses, LocalAddresses);
    WRITE_STRING(RemoteAddresses, RemoteAddresses);

    if (SUCCEEDED(Result) && Old->Direction != New->Direction)
        Result = INetFwRule_put_Direction(Rule, New->Direction);
    if (SUCCEEDED(Result) && Old->Action != New->Action)
        Result = INetFwRule_put_Action(Rule, New->Action);
    if (SUCCEEDED(Result) && Old->Profiles != New->Profiles)
        Result = INetFwRule_put_Profiles(Rule, New->Profiles);
    if (SUCCEEDED(Result) && Old->Enabled != New->Enabled)
        Result = INetFwRule_put_Enabled(Rule, New->Enabled ? VARIANT_TRUE : VARIANT_FALSE);
    return Result;
}

HRESULT
WfChangeRule(
    _In_ INetFwRule *Rule,
    _In_ const WF_RULE *Old,
    _In_ const WF_RULE *New)
{
    INetFwRule *Scratch;
    WF_RULE *Empty, *Wanted;
    HRESULT Result;

    Result = CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Scratch);
    if (FAILED(Result))
        return Result;
    Empty = HeapAlloc(GetProcessHeap(), 0, sizeof(*Empty));
    Wanted = HeapAlloc(GetProcessHeap(), 0, sizeof(*Wanted));
    Result = Empty != NULL && Wanted != NULL ? WfReadRule(Scratch, Empty) : E_OUTOFMEMORY;
    if (SUCCEEDED(Result))
    {
        *Wanted = *New;
        if (Old->Protocol != New->Protocol && !HasPorts(New->Protocol))
        {
            if (!wcscmp(Old->LocalPorts, New->LocalPorts))
                Wanted->LocalPorts[0] = UNICODE_NULL;
            if (!wcscmp(Old->RemotePorts, New->RemotePorts))
                Wanted->RemotePorts[0] = UNICODE_NULL;
        }
        Result = WfWriteRule(Scratch, Empty, Wanted);
    }
    if (SUCCEEDED(Result))
        Result = WfWriteRule(Rule, Old, Wanted);
    if (Wanted != NULL)
        HeapFree(GetProcessHeap(), 0, Wanted);
    if (Empty != NULL)
        HeapFree(GetProcessHeap(), 0, Empty);
    INetFwRule_Release(Scratch);
    return Result;
}

HRESULT
WfRemoveRule(
    _In_ INetFwRules *Rules,
    _In_ INetFwRule *Rule)
{
    BSTR Name = NULL, Unique;
    WCHAR Text[64];
    HRESULT Result;
    GUID Id;

    Result = INetFwRule_get_Name(Rule, &Name);
    if (FAILED(Result) || Name == NULL)
        return FAILED(Result) ? Result : E_UNEXPECTED;
    Result = CoCreateGuid(&Id);
    if (SUCCEEDED(Result) && !StringFromGUID2(&Id, Text, ARRAYSIZE(Text)))
        Result = E_UNEXPECTED;
    Unique = SUCCEEDED(Result) ? SysAllocString(Text) : NULL;
    if (SUCCEEDED(Result))
        Result = Unique != NULL ? INetFwRule_put_Name(Rule, Unique) : E_OUTOFMEMORY;
    if (SUCCEEDED(Result))
    {
        Result = INetFwRules_Remove(Rules, Unique);
        if (FAILED(Result))
            INetFwRule_put_Name(Rule, Name);
    }
    SysFreeString(Unique);
    SysFreeString(Name);
    return Result;
}
