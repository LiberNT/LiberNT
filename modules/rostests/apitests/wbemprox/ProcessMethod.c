/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the methods of Win32_Process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"
#include <tlhelp32.h>
#include <sddl.h>

static
HRESULT
Call(IWbemServices *Services, const WCHAR *Path, const WCHAR *Method, IWbemClassObject *Arguments,
     IWbemClassObject **Results)
{
    BSTR Object = SysAllocString(Path), Name = SysAllocString(Method);
    HRESULT hr;

    *Results = NULL;
    hr = IWbemServices_ExecMethod(Services, Object, Name, 0, NULL, Arguments, Results, NULL);
    SysFreeString(Object);
    SysFreeString(Name);
    return hr;
}

static
IWbemClassObject *
NewArguments(IWbemServices *Services, const WCHAR *Method)
{
    IWbemClassObject *Class = NULL, *Signature = NULL, *Arguments = NULL;

    ok_hex(WmiGetObject(Services, L"Win32_Process", &Class), S_OK);
    if (!Class)
        return NULL;
    ok_hex(IWbemClassObject_GetMethod(Class, Method, 0, &Signature, NULL), S_OK);
    if (Signature)
    {
        ok_hex(IWbemClassObject_SpawnInstance(Signature, 0, &Arguments), S_OK);
        IWbemClassObject_Release(Signature);
    }
    IWbemClassObject_Release(Class);
    return Arguments;
}

static
BOOL
StartChild(PROCESS_INFORMATION *Child, WCHAR *Path, ULONG Length)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Command[] = L"cmd.exe /c pause";

    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup,
                        Child))
    {
        ok(0, "CreateProcessW failed, error %lu\n", GetLastError());
        return FALSE;
    }
    _snwprintf(Path, Length, L"Win32_Process.Handle=\"%lu\"", Child->dwProcessId);
    return TRUE;
}

static
VOID
CloseChild(PROCESS_INFORMATION *Child)
{
    TerminateProcess(Child->hProcess, 1);
    CloseHandle(Child->hThread);
    CloseHandle(Child->hProcess);
}

static
VOID
TestTerminate(IWbemServices *Services)
{
    IWbemClassObject *Arguments, *Results;
    PROCESS_INFORMATION Child;
    WCHAR Path[64];
    DWORD Code = 0;

    if (!StartChild(&Child, Path, _countof(Path)))
        return;
    ok_hex(Call(Services, Path, L"Terminate", NULL, &Results), WBEM_E_INVALID_PARAMETER);
    ok(!Results, "Results without a reason\n");
    ok_long(WaitForSingleObject(Child.hProcess, 0), WAIT_TIMEOUT);

    Arguments = NewArguments(Services, L"Terminate");
    if (Arguments)
    {
        ok_hex(WmiPutLong(Arguments, L"Reason", 42), S_OK);
        ok_hex(Call(Services, Path, L"Terminate", Arguments, &Results), S_OK);
        ok(Results != NULL, "No results\n");
        IWbemClassObject_Release(Arguments);
        if (Results)
        {
            ok_long(WmiGetLong(Results, L"ReturnValue", -1), 0);
            ok_long(WaitForSingleObject(Child.hProcess, INFINITE), WAIT_OBJECT_0);
            ok(GetExitCodeProcess(Child.hProcess, &Code), "GetExitCodeProcess failed, error %lu\n", GetLastError());
            ok_long(Code, 42);
            IWbemClassObject_Release(Results);
        }
    }
    CloseChild(&Child);
}

static
BOOL
GetText(IWbemClassObject *Object, const WCHAR *Name, WCHAR *Text, ULONG Length)
{
    Text[0] = UNICODE_NULL;
    return WmiGetString(Object, Name, Text, Length);
}

static
VOID
CheckOwner(IWbemServices *Services, const WCHAR *Path, const WCHAR *Domain, const WCHAR *User, const WCHAR *Sid)
{
    IWbemClassObject *Results;
    WCHAR Text[256];

    ok_hex(Call(Services, Path, L"GetOwner", NULL, &Results), S_OK);
    if (Results)
    {
        ok_long(WmiGetLong(Results, L"ReturnValue", -1), 0);
        GetText(Results, L"Domain", Text, _countof(Text));
        ok(!_wcsicmp(Text, Domain), "Domain '%ls', expected '%ls'\n", Text, Domain);
        GetText(Results, L"User", Text, _countof(Text));
        ok(!_wcsicmp(Text, User), "User '%ls', expected '%ls'\n", Text, User);
        IWbemClassObject_Release(Results);
    }
    ok_hex(Call(Services, Path, L"GetOwnerSid", NULL, &Results), S_OK);
    ok(Results != NULL, "No SID\n");
    if (Results)
    {
        ok_long(WmiGetLong(Results, L"ReturnValue", -1), 0);
        GetText(Results, L"Sid", Text, _countof(Text));
        ok_wstr(Text, Sid);
        IWbemClassObject_Release(Results);
    }
}

static
VOID
TestOwnOwner(IWbemServices *Services)
{
    WCHAR User[256], Domain[256], Path[64];
    DWORD UserLength = _countof(User), DomainLength = _countof(Domain), Length;
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    PTOKEN_USER Owner = (PTOKEN_USER)Buffer;
    SID_NAME_USE Use;
    HANDLE Token;
    PWSTR Sid;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token), "OpenProcessToken failed\n");
    ok(GetTokenInformation(Token, TokenUser, Buffer, sizeof(Buffer), &Length), "GetTokenInformation failed\n");
    ok(LookupAccountSidW(NULL, Owner->User.Sid, User, &UserLength, Domain, &DomainLength, &Use), "No account\n");
    ok(ConvertSidToStringSidW(Owner->User.Sid, &Sid), "No SID\n");
    CloseHandle(Token);
    _snwprintf(Path, _countof(Path), L"Win32_Process.Handle=\"%lu\"", GetCurrentProcessId());
    CheckOwner(Services, Path, Domain, User, Sid);
    LocalFree(Sid);
}

static
DWORD
FindProcess(const WCHAR *Name)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD Id = 0;
    BOOL More;

    for (More = Process32FirstW(Snapshot, &Entry); More && !Id; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, Name))
            Id = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Id;
}

static
VOID
TestSystemOwner(IWbemServices *Services)
{
    WCHAR Path[64];
    DWORD Id = FindProcess(L"services.exe");

    ok(Id != 0, "No services.exe\n");
    _snwprintf(Path, _countof(Path), L"Win32_Process.Handle=\"%lu\"", Id);
    CheckOwner(Services, Path, L"NT AUTHORITY", L"SYSTEM", L"S-1-5-18");
}

static
VOID
TestFailures(IWbemServices *Services)
{
    static const WCHAR *const Methods[] = { L"Terminate", L"GetOwner", L"GetOwnerSid" };
    IWbemClassObject *Arguments, *Results;
    ULONG i;

    for (i = 0; i < _countof(Methods); i++)
    {
        winetest_push_context("%ls", Methods[i]);
        ok_hex(Call(Services, L"Win32_Process.Handle=\"4294967000\"", Methods[i], NULL, &Results), WBEM_E_NOT_FOUND);
        ok(!Results, "Results of a missing process\n");
        ok_hex(Call(Services, L"Win32_Process", Methods[i], NULL, &Results), WBEM_E_INVALID_METHOD_PARAMETERS);
        ok(!Results, "Results of the class\n");
        winetest_pop_context();
    }
    Arguments = NewArguments(Services, L"Terminate");
    if (!Arguments)
        return;
    ok_hex(WmiPutLong(Arguments, L"Reason", 1), S_OK);
    ok_hex(Call(Services, L"Win32_Process.Handle=\"4\"", L"Terminate", Arguments, &Results), S_OK);
    if (Results)
    {
        ok_long(WmiGetLong(Results, L"ReturnValue", -1), 2);
        IWbemClassObject_Release(Results);
    }
    IWbemClassObject_Release(Arguments);
}

START_TEST(ProcessMethod)
{
    IWbemServices *Services;
    HRESULT hr;

    ok_hex(WmiInitialize(), S_OK);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok_hex(hr, S_OK);
    if (!Services)
        return;
    TestTerminate(Services);
    TestOwnOwner(Services);
    TestSystemOwner(Services);
    TestFailures(Services);
    IWbemServices_Release(Services);
}
