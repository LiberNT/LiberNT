/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Methods of Win32_Process that act on one process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wbemcli.h>
#include <sddl.h>
#include <wchar.h>
#include <assert.h>
#include "wbemprox_private.h"

#define WMI_PROCESS_SUCCESS       0
#define WMI_PROCESS_ACCESS_DENIED 2
#define WMI_PROCESS_UNKNOWN       8
#define WMI_PROCESS_NOT_FOUND     9

typedef struct _WMI_PROCESS_OWNER
{
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    WCHAR User[256];
    WCHAR Domain[256];
} WMI_PROCESS_OWNER;

static UINT
WmiProcessStatus(DWORD Error)
{
    switch (Error)
    {
        case ERROR_SUCCESS:
            return WMI_PROCESS_SUCCESS;
        case ERROR_ACCESS_DENIED:
            return WMI_PROCESS_ACCESS_DENIED;
        case ERROR_INVALID_PARAMETER:
            return WMI_PROCESS_NOT_FOUND;
        default:
            return WMI_PROCESS_UNKNOWN;
    }
}

static BOOL
WmiEnableDebugPrivilege(void)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;

    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
    {
        CloseHandle(Token);
        return FALSE;
    }
    if (GetLastError() != ERROR_NO_TOKEN || !ImpersonateSelf(SecurityImpersonation))
        return FALSE;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_ADJUST_PRIVILEGES, TRUE, &Token))
    {
        Privileges.PrivilegeCount = 1;
        Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid))
            AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
        CloseHandle(Token);
    }
    return TRUE;
}

static DWORD
WmiOpenProcess(DWORD Id, ACCESS_MASK Access, HANDLE *Process)
{
    BOOL Impersonating = WmiEnableDebugPrivilege();
    DWORD Error = ERROR_SUCCESS;

    *Process = OpenProcess(Access, FALSE, Id);
    if (!*Process)
        Error = GetLastError();
    if (Impersonating)
        RevertToSelf();
    return Error;
}

static HRESULT
WmiProcessId(IWbemClassObject *Object, DWORD *Id)
{
    VARIANT Handle;
    HRESULT hr;

    VariantInit(&Handle);
    hr = IWbemClassObject_Get(Object, L"Handle", 0, &Handle, NULL, NULL);
    if (SUCCEEDED(hr) && V_VT(&Handle) != VT_BSTR)
        hr = WBEM_E_INVALID_METHOD_PARAMETERS;
    if (SUCCEEDED(hr))
        *Id = wcstoul(V_BSTR(&Handle), NULL, 10);
    VariantClear(&Handle);
    return hr;
}

static HRESULT
WmiPutText(IWbemClassObject *Results, const WCHAR *Name, const WCHAR *Text)
{
    VARIANT Value;
    HRESULT hr;

    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(Text);
    hr = V_BSTR(&Value) ? IWbemClassObject_Put(Results, Name, 0, &Value, CIM_STRING) : WBEM_E_OUT_OF_MEMORY;
    VariantClear(&Value);
    return hr;
}

static HRESULT
WmiCreateResults(const WCHAR *Method, UINT Status, IWbemClassObject **Results)
{
    IWbemClassObject *Signature;
    VARIANT Value;
    HRESULT hr;

    *Results = NULL;
    hr = create_signature(WBEMPROX_NAMESPACE_CIMV2, L"Win32_Process", Method, PARAM_OUT, &Signature);
    if (FAILED(hr))
        return hr;
    hr = IWbemClassObject_SpawnInstance(Signature, 0, Results);
    IWbemClassObject_Release(Signature);
    if (FAILED(hr))
        return hr;
    V_VT(&Value) = VT_UI4;
    V_UI4(&Value) = Status;
    hr = IWbemClassObject_Put(*Results, L"ReturnValue", 0, &Value, CIM_UINT32);
    if (FAILED(hr))
    {
        IWbemClassObject_Release(*Results);
        *Results = NULL;
    }
    return hr;
}

static HRESULT
WmiFinishResults(HRESULT hr, IWbemClassObject *Results, IWbemClassObject **Out)
{
    if (SUCCEEDED(hr) && Out)
        *Out = Results;
    else if (Results)
        IWbemClassObject_Release(Results);
    return hr;
}

HRESULT
process_terminate(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *Arguments, IWbemClassObject **Out)
{
    IWbemClassObject *Results;
    HANDLE Process;
    VARIANT Reason;
    DWORD Id, Error;
    HRESULT hr;

    if (!Arguments)
        return WBEM_E_INVALID_PARAMETER;
    hr = WmiProcessId(Object, &Id);
    if (FAILED(hr))
        return hr;
    VariantInit(&Reason);
    hr = IWbemClassObject_Get(Arguments, L"Reason", 0, &Reason, NULL, NULL);
    if (FAILED(hr))
        return hr;
    Error = WmiOpenProcess(Id, PROCESS_TERMINATE, &Process);
    if (!Error)
    {
        if (!TerminateProcess(Process, V_VT(&Reason) == VT_NULL ? 0 : V_UI4(&Reason)))
            Error = GetLastError();
        CloseHandle(Process);
    }
    VariantClear(&Reason);
    hr = WmiCreateResults(L"Terminate", WmiProcessStatus(Error), &Results);
    return WmiFinishResults(hr, Results, Out);
}

static DWORD
WmiProcessOwner(DWORD Id, WMI_PROCESS_OWNER *Owner)
{
    DWORD UserLength = ARRAYSIZE(Owner->User), DomainLength = ARRAYSIZE(Owner->Domain), Length;
    DWORD Error = ERROR_SUCCESS;
    HANDLE Process, Token;
    SID_NAME_USE Use;
    BOOL Impersonating;

    Error = WmiOpenProcess(Id, PROCESS_QUERY_LIMITED_INFORMATION, &Process);
    if (Error)
        return Error;
    Impersonating = WmiEnableDebugPrivilege();
    if (!OpenProcessToken(Process, TOKEN_QUERY, &Token))
        Error = GetLastError();
    if (Impersonating)
        RevertToSelf();
    CloseHandle(Process);
    if (Error)
        return Error;
    if (!GetTokenInformation(Token, TokenUser, Owner->Buffer, sizeof(Owner->Buffer), &Length) ||
        !LookupAccountSidW(NULL, ((TOKEN_USER *)Owner->Buffer)->User.Sid, Owner->User, &UserLength, Owner->Domain,
                           &DomainLength, &Use))
    {
        Error = GetLastError();
    }
    CloseHandle(Token);
    return Error;
}

HRESULT
process_get_owner(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *Arguments, IWbemClassObject **Out)
{
    IWbemClassObject *Results;
    WMI_PROCESS_OWNER Owner;
    DWORD Id, Error;
    HRESULT hr;

    hr = WmiProcessId(Object, &Id);
    if (FAILED(hr))
        return hr;
    Error = WmiProcessOwner(Id, &Owner);
    hr = WmiCreateResults(L"GetOwner", WmiProcessStatus(Error), &Results);
    if (SUCCEEDED(hr) && !Error)
        hr = WmiPutText(Results, L"User", Owner.User);
    if (SUCCEEDED(hr) && !Error)
        hr = WmiPutText(Results, L"Domain", Owner.Domain);
    return WmiFinishResults(hr, Results, Out);
}

HRESULT
process_get_owner_sid(IWbemClassObject *Object, IWbemContext *Context, IWbemClassObject *Arguments,
                      IWbemClassObject **Out)
{
    IWbemClassObject *Results;
    WMI_PROCESS_OWNER Owner;
    WCHAR *Sid = NULL;
    DWORD Id, Error;
    HRESULT hr;

    hr = WmiProcessId(Object, &Id);
    if (FAILED(hr))
        return hr;
    Error = WmiProcessOwner(Id, &Owner);
    if (!Error && !ConvertSidToStringSidW(((TOKEN_USER *)Owner.Buffer)->User.Sid, &Sid))
        Error = GetLastError();
    hr = WmiCreateResults(L"GetOwnerSid", WmiProcessStatus(Error), &Results);
    if (SUCCEEDED(hr) && !Error)
        hr = WmiPutText(Results, L"Sid", Sid);
    LocalFree(Sid);
    return WmiFinishResults(hr, Results, Out);
}
