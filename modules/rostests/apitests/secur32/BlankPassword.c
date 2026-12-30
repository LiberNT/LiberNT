/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which logons a local account with a blank password gets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <ntsecapi.h>
#include <lm.h>
#include <stdio.h>

#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define CONSOLE_VARIABLE L"BLANK_PASSWORD_CONSOLE_USER"
#define LSA_KEY L"SYSTEM\\CurrentControlSet\\Control\\Lsa"
#define LIMIT L"LimitBlankPasswordUse"

typedef enum _BLANK_CALLER
{
    Untrusted,
    TrustedService,
    TrustedConsole
} BLANK_CALLER;

typedef struct _BLANK_CASE
{
    SECURITY_LOGON_TYPE Type;
    NTSTATUS Expected[3];
} BLANK_CASE;

static const BLANK_CASE Cases[] =
{
    { Interactive, { STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_RESTRICTION } },
    { RemoteInteractive, { STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_RESTRICTION } },
    { NetworkCleartext, { STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_RESTRICTION } },
};

static NTSTATUS
TryLogOn(HANDLE Lsa, ULONG Package, PCWSTR User, SECURITY_LOGON_TYPE Type, NTSTATUS *SubStatus)
{
    BYTE Buffer[sizeof(MSV1_0_INTERACTIVE_LOGON) + 2 * 64 * sizeof(WCHAR)];
    PMSV1_0_INTERACTIVE_LOGON Logon = (PMSV1_0_INTERACTIVE_LOGON)Buffer;
    PWCHAR Next = (PWCHAR)(Logon + 1);
    LSA_STRING Origin = { 13, 14, "BlankPassword" };
    TOKEN_SOURCE Source = { "Test", { 0, 0 } };
    QUOTA_LIMITS Quota;
    PVOID Profile = NULL;
    ULONG ProfileLength = 0;
    LUID LogonId;
    HANDLE Token = NULL;
    NTSTATUS Status;

    ZeroMemory(Buffer, sizeof(Buffer));
    Logon->MessageType = MsV1_0InteractiveLogon;
    Logon->LogonDomainName.Buffer = Next;
    lstrcpyW(Next, L".");
    Logon->LogonDomainName.Length = sizeof(WCHAR);
    Logon->LogonDomainName.MaximumLength = 2 * sizeof(WCHAR);
    Next += 2;
    Logon->UserName.Buffer = Next;
    lstrcpyW(Next, User);
    Logon->UserName.Length = (USHORT)(lstrlenW(User) * sizeof(WCHAR));
    Logon->UserName.MaximumLength = Logon->UserName.Length + sizeof(WCHAR);
    Next += lstrlenW(User) + 1;
    Logon->Password.Buffer = Next;
    Logon->Password.Length = 0;
    Logon->Password.MaximumLength = sizeof(WCHAR);
    *SubStatus = 0;
    Status = LsaLogonUser(Lsa, &Origin, Type, Package, Logon, (ULONG)((PBYTE)(Next + 1) - Buffer), NULL, &Source,
                          &Profile, &ProfileLength, &LogonId, &Token, &Quota, SubStatus);
    if (Profile)
        LsaFreeReturnBuffer(Profile);
    if (Token)
        CloseHandle(Token);
    return Status;
}

static const char *CallerName[] = { "untrusted", "trusted service", "trusted console" };

static VOID
TestCaller(HANDLE Lsa, PCWSTR User, BLANK_CALLER Caller)
{
    LSA_STRING PackageName = { sizeof(MSV1_0_PACKAGE_NAME) - 1, sizeof(MSV1_0_PACKAGE_NAME), MSV1_0_PACKAGE_NAME };
    ULONG Package = 0, Index;
    NTSTATUS Status, SubStatus, Expected;

    Status = LsaLookupAuthenticationPackage(Lsa, &PackageName, &Package);
    ok(Status == STATUS_SUCCESS, "LsaLookupAuthenticationPackage returned 0x%08lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Expected = Cases[Index].Expected[Caller];
        Status = TryLogOn(Lsa, Package, User, Cases[Index].Type, &SubStatus);
        trace("%s caller, logon type %d: 0x%08lx, substatus 0x%08lx\n", CallerName[Caller], Cases[Index].Type, Status,
              SubStatus);
        ok(Status == Expected, "%s caller, logon type %d: 0x%08lx, expected 0x%08lx\n", CallerName[Caller],
           Cases[Index].Type, Status, Expected);
    }
}

static BOOL
AddToRemoteDesktopUsers(PCWSTR User)
{
    SID_IDENTIFIER_AUTHORITY Nt = { SECURITY_NT_AUTHORITY };
    LOCALGROUP_MEMBERS_INFO_3 Member;
    WCHAR Group[GNLEN + 1], Domain[DNLEN + 1];
    DWORD GroupLength = ARRAYSIZE(Group), DomainLength = ARRAYSIZE(Domain);
    SID_NAME_USE Use;
    PSID Sid;
    BOOL Found;

    if (!AllocateAndInitializeSid(&Nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_REMOTE_DESKTOP_USERS, 0, 0, 0,
                                  0, 0, 0, &Sid))
        return FALSE;
    Found = LookupAccountSidW(NULL, Sid, Group, &GroupLength, Domain, &DomainLength, &Use);
    FreeSid(Sid);
    if (!Found)
        return FALSE;
    Member.lgrmi3_domainandname = (LPWSTR)User;
    return NetLocalGroupAddMembers(NULL, Group, 3, (LPBYTE)&Member, 1) == NERR_Success;
}

static BOOL
RegisterLsaCaller(HANDLE *Lsa)
{
    LSA_STRING ProcessName = { 13, 14, "BlankPassword" };
    LSA_OPERATIONAL_MODE Mode;

    return NT_SUCCESS(LsaRegisterLogonProcess(&ProcessName, Lsa, &Mode));
}

static VOID
TestFromConsole(PCWSTR User)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Desktop[] = L"winsta0\\default";
    HANDLE Token, Primary, Output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD Console = WTSGetActiveConsoleSessionId(), Code = 1;
    BOOL Started;

    if (Console == 0xFFFFFFFF)
    {
        skip("No session is attached to the console\n");
        return;
    }
    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Token), "OpenProcessToken %lu\n",
       GetLastError());
    ok(DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Primary),
       "DuplicateTokenEx %lu\n", GetLastError());
    CloseHandle(Token);
    ok(SetTokenInformation(Primary, TokenSessionId, &Console, sizeof(Console)), "TokenSessionId %lu\n", GetLastError());
    SetEnvironmentVariableW(CONSOLE_VARIABLE, User);
    SetHandleInformation(Output, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    Startup.lpDesktop = Desktop;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Startup.hStdError = Output;
    Started = CreateProcessAsUserW(Primary, NULL, GetCommandLineW(), NULL, NULL, TRUE, 0, NULL, NULL, &Startup,
                                   &Process);
    ok(Started, "CreateProcessAsUserW in session %lu failed %lu\n", Console, GetLastError());
    SetEnvironmentVariableW(CONSOLE_VARIABLE, NULL);
    CloseHandle(Primary);
    if (!Started)
        return;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    ok(Code == 0, "The test in the console session had %lu failures\n", Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

static BOOL
SetLimit(HKEY Key, DWORD Value)
{
    return RegSetValueExW(Key, LIMIT, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value)) == ERROR_SUCCESS;
}

START_TEST(BlankPassword)
{
    static WCHAR Blank[] = L"";
    USER_INFO_1 Info = { 0 };
    WCHAR User[16];
    HANDLE Lsa = NULL;
    DWORD Session = 0, Original = 1, Size = sizeof(Original), Type;
    BOOL Present;
    HKEY Key;
    NET_API_STATUS Error;
    NTSTATUS Status;

    if (GetEnvironmentVariableW(CONSOLE_VARIABLE, User, ARRAYSIZE(User)))
    {
        ok(RegisterLsaCaller(&Lsa), "LsaRegisterLogonProcess failed in the console session\n");
        if (Lsa)
        {
            TestCaller(Lsa, User, TrustedConsole);
            LsaDeregisterLogonProcess(Lsa);
        }
        return;
    }

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LSA_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
    {
        skip("Changing %ls needs an administrator\n", LIMIT);
        return;
    }
    _snwprintf(User, ARRAYSIZE(User), L"bp%06lx", GetTickCount() & 0xffffff);
    Info.usri1_name = User;
    Info.usri1_password = Blank;
    Info.usri1_priv = USER_PRIV_USER;
    Info.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD | UF_PASSWD_NOTREQD;
    Error = NetUserAdd(NULL, 1, (LPBYTE)&Info, NULL);
    if (Error != NERR_Success)
    {
        skip("NetUserAdd failed with %lu\n", Error);
        RegCloseKey(Key);
        return;
    }
    Present = RegQueryValueExW(Key, LIMIT, NULL, &Type, (BYTE *)&Original, &Size) == ERROR_SUCCESS && Type == REG_DWORD;
    ok(SetLimit(Key, 1), "cannot limit blank passwords to the console\n");
    ok(AddToRemoteDesktopUsers(User), "Adding %ls to Remote Desktop Users failed\n", User);

    Status = LsaConnectUntrusted(&Lsa);
    ok(Status == STATUS_SUCCESS, "LsaConnectUntrusted returned 0x%08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        TestCaller(Lsa, User, Untrusted);
        LsaDeregisterLogonProcess(Lsa);
    }

    if (RegisterLsaCaller(&Lsa))
    {
        ProcessIdToSessionId(GetCurrentProcessId(), &Session);
        TestCaller(Lsa, User, Session == WTSGetActiveConsoleSessionId() ? TrustedConsole : TrustedService);
        LsaDeregisterLogonProcess(Lsa);
        if (Session != WTSGetActiveConsoleSessionId())
            TestFromConsole(User);
    }
    else
    {
        skip("LsaRegisterLogonProcess failed; run as SYSTEM for the trusted callers\n");
    }

    if (Present)
        SetLimit(Key, Original);
    else
        RegDeleteValueW(Key, LIMIT);
    RegCloseKey(Key);
    NetUserDel(NULL, User);
}
