/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests services that run under their virtual account, NT SERVICE\<service name>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winuser.h>
#include <sddl.h>
#include <ntsecapi.h>
#include <userenv.h>
#include <ndk/setypes.h>

typedef struct _REPORT
{
    DWORD TokenError;
    WCHAR User[200];
    WCHAR Owner[200];
    WCHAR PrimaryGroup[200];
    DWORD IntegrityRid;
    DWORD AllServices;
    DWORD Users;
    DWORD Service;
    DWORD AuthenticatedUsers;
    DWORD Everyone;
    DWORD Local;
    DWORD Administrators;
    DWORD LogonSids;
    DWORD ChangeNotify;
    DWORD Impersonate;
    DWORD Debug;
    DWORD Tcb;
    TOKEN_TYPE Type;
    DWORD SessionId;
    LUID LogonId;
    NTSTATUS SessionStatus;
    ULONG LogonType;
    WCHAR SessionUser[80];
    WCHAR SessionDomain[80];
    WCHAR SessionSid[200];
    WCHAR Profile[MAX_PATH];
    WCHAR ProfileVariable[MAX_PATH];
    LONG UserKeyError;
    DWORD LogonErrors[4];
} REPORT, *PREPORT;

static const PCWSTR LogonPasswords[] = { NULL, L"", L"x" };
static DWORD ServiceType = SERVICE_WIN32_OWN_PROCESS;

static PVOID
QueryToken(HANDLE Token, TOKEN_INFORMATION_CLASS Class)
{
    DWORD Size = 0;
    PVOID Buffer;

    GetTokenInformation(Token, Class, NULL, 0, &Size);
    Buffer = Size ? HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size) : NULL;
    if (Buffer && !GetTokenInformation(Token, Class, Buffer, Size, &Size))
    {
        HeapFree(GetProcessHeap(), 0, Buffer);
        Buffer = NULL;
    }
    return Buffer;
}

static VOID
CopySidString(PWSTR Buffer, SIZE_T Count, PSID Sid)
{
    PWSTR String;

    if (Sid && ConvertSidToStringSidW(Sid, &String))
    {
        StringCchCopyW(Buffer, Count, String);
        LocalFree(String);
    }
}

static VOID
CopyLsaString(PWSTR Buffer, SIZE_T Count, const LSA_UNICODE_STRING *String)
{
    if (String->Buffer)
        StringCchCopyNW(Buffer, Count, String->Buffer, String->Length / sizeof(WCHAR));
}

static VOID
ReportGroups(PREPORT Report, const TOKEN_GROUPS *Groups)
{
    static const struct { PCWSTR Sid; SIZE_T Offset; } Known[] =
    {
        { L"S-1-5-80-0", FIELD_OFFSET(REPORT, AllServices) },
        { L"S-1-5-32-545", FIELD_OFFSET(REPORT, Users) },
        { L"S-1-5-6", FIELD_OFFSET(REPORT, Service) },
        { L"S-1-5-11", FIELD_OFFSET(REPORT, AuthenticatedUsers) },
        { L"S-1-1-0", FIELD_OFFSET(REPORT, Everyone) },
        { L"S-1-2-0", FIELD_OFFSET(REPORT, Local) },
        { L"S-1-5-32-544", FIELD_OFFSET(REPORT, Administrators) },
    };
    PWSTR String;
    DWORD i, j;

    for (i = 0; i < Groups->GroupCount; i++)
    {
        if ((Groups->Groups[i].Attributes & SE_GROUP_LOGON_ID) == SE_GROUP_LOGON_ID)
            Report->LogonSids++;
        if (!ConvertSidToStringSidW(Groups->Groups[i].Sid, &String))
            continue;
        for (j = 0; j < ARRAYSIZE(Known); j++)
        {
            if (!wcscmp(String, Known[j].Sid))
                *(PDWORD)((PBYTE)Report + Known[j].Offset) = Groups->Groups[i].Attributes;
        }
        LocalFree(String);
    }
}

static DWORD
PrivilegeAttributes(const TOKEN_PRIVILEGES *Privileges, PCSTR Name)
{
    LUID Luid;
    DWORD i;

    if (!LookupPrivilegeValueA(NULL, Name, &Luid))
        return MAXDWORD;
    for (i = 0; i < Privileges->PrivilegeCount; i++)
    {
        if (RtlEqualLuid(&Privileges->Privileges[i].Luid, &Luid))
            return Privileges->Privileges[i].Attributes;
    }
    return MAXDWORD;
}

static DWORD
TryLogon(PCWSTR Name, PCWSTR Password, DWORD Type)
{
    HANDLE Token = NULL;

    SetLastError(0xdeadbeef);
    if (!LogonUserW(Name, L"NT SERVICE", Password, Type, LOGON32_PROVIDER_DEFAULT, &Token))
        return GetLastError();
    CloseHandle(Token);
    return ERROR_SUCCESS;
}

static VOID
FillReport(PREPORT Report, PCWSTR LogonName)
{
    PSECURITY_LOGON_SESSION_DATA Session = NULL;
    PTOKEN_MANDATORY_LABEL Label;
    PTOKEN_STATISTICS Statistics;
    PTOKEN_PRIMARY_GROUP Primary;
    PTOKEN_PRIVILEGES Privileges;
    PTOKEN_GROUPS Groups;
    PTOKEN_OWNER Owner;
    PTOKEN_USER User;
    PDWORD SessionId;
    WCHAR Password[100];
    HANDLE Token;
    DWORD Size, i;
    HKEY Key;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        Report->TokenError = GetLastError();
        return;
    }
    User = QueryToken(Token, TokenUser);
    Owner = QueryToken(Token, TokenOwner);
    Primary = QueryToken(Token, TokenPrimaryGroup);
    Groups = QueryToken(Token, TokenGroups);
    Privileges = QueryToken(Token, TokenPrivileges);
    Label = QueryToken(Token, TokenIntegrityLevel);
    Statistics = QueryToken(Token, TokenStatistics);
    SessionId = QueryToken(Token, TokenSessionId);
    if (User && Owner && Primary && Groups && Privileges && Label && Statistics && SessionId)
    {
        CopySidString(Report->User, ARRAYSIZE(Report->User), User->User.Sid);
        CopySidString(Report->Owner, ARRAYSIZE(Report->Owner), Owner->Owner);
        CopySidString(Report->PrimaryGroup, ARRAYSIZE(Report->PrimaryGroup), Primary->PrimaryGroup);
        ReportGroups(Report, Groups);
        Report->ChangeNotify = PrivilegeAttributes(Privileges, SE_CHANGE_NOTIFY_NAME);
        Report->Impersonate = PrivilegeAttributes(Privileges, SE_IMPERSONATE_NAME);
        Report->Debug = PrivilegeAttributes(Privileges, SE_DEBUG_NAME);
        Report->Tcb = PrivilegeAttributes(Privileges, SE_TCB_NAME);
        Report->IntegrityRid = *GetSidSubAuthority(Label->Label.Sid, 0);
        Report->Type = Statistics->TokenType;
        Report->SessionId = *SessionId;
        Report->LogonId = Statistics->AuthenticationId;

        Report->SessionStatus = LsaGetLogonSessionData(&Statistics->AuthenticationId, &Session);
        if (Report->SessionStatus == STATUS_SUCCESS)
        {
            Report->LogonType = Session->LogonType;
            CopyLsaString(Report->SessionUser, ARRAYSIZE(Report->SessionUser), &Session->UserName);
            CopyLsaString(Report->SessionDomain, ARRAYSIZE(Report->SessionDomain), &Session->LogonDomain);
            CopySidString(Report->SessionSid, ARRAYSIZE(Report->SessionSid), Session->Sid);
            LsaFreeReturnBuffer(Session);
        }
    }
    else
    {
        Report->TokenError = ERROR_GEN_FAILURE;
    }

    Size = ARRAYSIZE(Report->Profile);
    if (!GetUserProfileDirectoryW(Token, Report->Profile, &Size))
        Report->Profile[0] = UNICODE_NULL;
    GetEnvironmentVariableW(L"USERPROFILE", Report->ProfileVariable, ARRAYSIZE(Report->ProfileVariable));
    Report->UserKeyError = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software", 0, KEY_READ | KEY_WRITE, &Key);
    if (Report->UserKeyError == ERROR_SUCCESS)
        RegCloseKey(Key);

    for (i = 0; i < ARRAYSIZE(LogonPasswords); i++)
        Report->LogonErrors[i] = TryLogon(LogonName, LogonPasswords[i], LOGON32_LOGON_SERVICE);
    StringCchPrintfW(Password, ARRAYSIZE(Password), L"_SC_%s", LogonName);
    Report->LogonErrors[i] = TryLogon(LogonName, Password, LOGON32_LOGON_SERVICE);

    CloseHandle(Token);
}

static DWORD WINAPI
HandleControl(DWORD Control, DWORD EventType, PVOID EventData, PVOID Context)
{
    return Control == SERVICE_CONTROL_INTERROGATE ? NO_ERROR : ERROR_CALL_NOT_IMPLEMENTED;
}

static VOID WINAPI
ServiceMain(DWORD Argc, PWSTR *Argv)
{
    SERVICE_STATUS Status = { ServiceType, SERVICE_RUNNING };
    SERVICE_STATUS_HANDLE Handle;
    WCHAR Name[100];
    HANDLE Mapping, Ready, Release;
    PREPORT Report = NULL;

    Handle = RegisterServiceCtrlHandlerExW(Argv[0], HandleControl, NULL);
    if (Argc != 3)
    {
        Status.dwCurrentState = SERVICE_STOPPED;
        SetServiceStatus(Handle, &Status);
        return;
    }
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"Global\\%sMapping", Argv[1]);
    Mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, Name);
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"Global\\%sReady", Argv[1]);
    Ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, Name);
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"Global\\%sRelease", Argv[1]);
    Release = OpenEventW(SYNCHRONIZE, FALSE, Name);
    if (Mapping)
        Report = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Report));

    SetServiceStatus(Handle, &Status);
    if (Report && Ready && Release)
    {
        FillReport(Report, Argv[2]);
        SetEvent(Ready);
        WaitForSingleObject(Release, INFINITE);
    }
    Status.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(Handle, &Status);
}

static BOOL
SetAccount(PCWSTR Service, PCWSTR Account)
{
    WCHAR Path[MAX_PATH];
    LONG Error;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%s", Service);
    Error = RegSetKeyValueW(HKEY_LOCAL_MACHINE, Path, L"ObjectName", REG_SZ, Account,
                            (DWORD)((wcslen(Account) + 1) * sizeof(WCHAR)));
    ok(Error == ERROR_SUCCESS, "Cannot set the account of %s: %ld\n", wine_dbgstr_w(Service), Error);
    return Error == ERROR_SUCCESS;
}

static VOID
CheckRefusedStart(SC_HANDLE Service, PCSTR Case)
{
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = StartServiceW(Service, 0, NULL);
    ok(!Ret, "%s: the service started\n", Case);
    ok(GetLastError() == ERROR_SERVICE_LOGON_FAILED, "%s: error %lu\n", Case, GetLastError());
}

static BOOL
RunService(SC_HANDLE Service, PCWSTR Tag, PCWSTR LogonName, PREPORT Result, SC_HANDLE Refused)
{
    static const PCWSTR Suffixes[] = { L"Ready", L"Release" };
    SERVICE_STATUS_PROCESS Status;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    HANDLE Mapping, Events[2], Waits[2];
    PCWSTR Args[] = { Tag, LogonName };
    PREPORT Report = NULL;
    BOOL Ret = FALSE;
    WCHAR Name[100];
    DWORD Size, i;

    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;WD)", SDDL_REVISION_1,
                                                            &Attributes.lpSecurityDescriptor, NULL),
       "Cannot make a security descriptor: %lu\n", GetLastError());
    StringCchPrintfW(Name, ARRAYSIZE(Name), L"Global\\%sMapping", Tag);
    Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &Attributes, PAGE_READWRITE, 0, sizeof(*Report), Name);
    ok(Mapping != NULL, "CreateFileMappingW failed: %lu\n", GetLastError());
    if (Mapping)
        Report = MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, sizeof(*Report));
    ok(Report != NULL, "MapViewOfFile failed: %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Events); i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"Global\\%s%s", Tag, Suffixes[i]);
        Events[i] = CreateEventW(&Attributes, TRUE, FALSE, Name);
        ok(Events[i] != NULL, "CreateEventW failed: %lu\n", GetLastError());
    }

    if (Report && Events[0] && Events[1])
    {
        Ret = StartServiceW(Service, ARRAYSIZE(Args), Args);
        ok(Ret, "StartServiceW failed: %lu\n", GetLastError());
    }
    if (Ret)
    {
        Ret = QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (PBYTE)&Status, sizeof(Status), &Size);
        ok(Ret, "QueryServiceStatusEx failed: %lu\n", GetLastError());
        Waits[0] = Events[0];
        Waits[1] = Ret ? OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId) : NULL;
        ok(Waits[1] != NULL, "Cannot open the service process: %lu\n", GetLastError());
        Ret = Waits[1] && WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, INFINITE) == WAIT_OBJECT_0;
        ok(Ret, "The service ended without a report\n");
        if (Ret)
            CopyMemory(Result, Report, sizeof(*Result));
        if (Ret && Refused)
            CheckRefusedStart(Refused, "account of the other service of the process");
        SetEvent(Events[1]);
        if (Waits[1])
        {
            WaitForSingleObject(Waits[1], INFINITE);
            CloseHandle(Waits[1]);
        }
    }

    for (i = 0; i < ARRAYSIZE(Events); i++)
    {
        if (Events[i])
            CloseHandle(Events[i]);
    }
    if (Report)
        UnmapViewOfFile(Report);
    if (Mapping)
        CloseHandle(Mapping);
    LocalFree(Attributes.lpSecurityDescriptor);
    return Ret;
}

static VOID
CheckReport(const REPORT *Report, PCWSTR AccountName, PCWSTR ExpectedSid)
{
    static const DWORD Enabled = SE_GROUP_MANDATORY | SE_GROUP_ENABLED_BY_DEFAULT | SE_GROUP_ENABLED;
    static const DWORD Usable = SE_PRIVILEGE_ENABLED | SE_PRIVILEGE_ENABLED_BY_DEFAULT;
    WCHAR Profile[MAX_PATH], RawProfile[MAX_PATH], Listed[MAX_PATH], Path[300];
    DWORD Size = sizeof(Listed);
    LONG Error;

    ok(Report->TokenError == ERROR_SUCCESS, "The token cannot be read: %lu\n", Report->TokenError);
    ok(!wcscmp(Report->User, ExpectedSid), "user is %s\n", wine_dbgstr_w(Report->User));
    ok(!wcscmp(Report->Owner, ExpectedSid), "owner is %s\n", wine_dbgstr_w(Report->Owner));
    ok(!wcscmp(Report->PrimaryGroup, ExpectedSid), "primary group is %s\n", wine_dbgstr_w(Report->PrimaryGroup));
    ok(Report->AllServices == Enabled, "ALL SERVICES attributes %#lx\n", Report->AllServices);
    ok(Report->Users == Enabled, "Users attributes %#lx\n", Report->Users);
    ok(Report->Service == Enabled, "SERVICE attributes %#lx\n", Report->Service);
    ok(Report->AuthenticatedUsers == Enabled, "Authenticated Users attributes %#lx\n", Report->AuthenticatedUsers);
    ok(Report->Everyone == Enabled, "Everyone attributes %#lx\n", Report->Everyone);
    ok(Report->Local == Enabled, "LOCAL attributes %#lx\n", Report->Local);
    ok(Report->Administrators == 0, "Administrators attributes %#lx\n", Report->Administrators);
    ok(Report->LogonSids == 1, "%lu logon SIDs\n", Report->LogonSids);
    ok(Report->IntegrityRid == SECURITY_MANDATORY_HIGH_RID, "integrity %#lx\n", Report->IntegrityRid);
    ok(Report->ChangeNotify == Usable, "SeChangeNotifyPrivilege attributes %#lx\n", Report->ChangeNotify);
    ok(Report->Impersonate == Usable, "SeImpersonatePrivilege attributes %#lx\n", Report->Impersonate);
    ok(Report->Debug == MAXDWORD, "SeDebugPrivilege attributes %#lx\n", Report->Debug);
    ok(Report->Tcb == MAXDWORD, "SeTcbPrivilege attributes %#lx\n", Report->Tcb);
    ok(Report->Type == TokenPrimary, "token type %d\n", Report->Type);
    ok(Report->SessionId == 0, "session %lu\n", Report->SessionId);
    ok(Report->LogonId.HighPart != 0 || Report->LogonId.LowPart > 0x3e7, "logon session %lx:%lx\n",
       Report->LogonId.HighPart, Report->LogonId.LowPart);

    ok(Report->SessionStatus == STATUS_SUCCESS, "LsaGetLogonSessionData returned %#lx\n", Report->SessionStatus);
    ok(Report->LogonType == Service, "logon type %lu\n", Report->LogonType);
    ok(!wcscmp(Report->SessionUser, AccountName), "logon session user %s\n", wine_dbgstr_w(Report->SessionUser));
    ok(!wcscmp(Report->SessionDomain, L"NT SERVICE"), "logon session domain %s\n", wine_dbgstr_w(Report->SessionDomain));
    ok(!wcscmp(Report->SessionSid, ExpectedSid), "logon session SID %s\n", wine_dbgstr_w(Report->SessionSid));

    StringCchPrintfW(RawProfile, ARRAYSIZE(RawProfile), L"%%SystemRoot%%\\ServiceProfiles\\%s", AccountName);
    ExpandEnvironmentStringsW(RawProfile, Profile, ARRAYSIZE(Profile));
    ok(!_wcsicmp(Report->Profile, Profile), "profile %s\n", wine_dbgstr_w(Report->Profile));
    ok(!_wcsicmp(Report->ProfileVariable, Profile), "USERPROFILE %s\n", wine_dbgstr_w(Report->ProfileVariable));
    ok(GetFileAttributesW(Profile) != INVALID_FILE_ATTRIBUTES, "%s is missing\n", wine_dbgstr_w(Profile));
    ok(Report->UserKeyError == ERROR_SUCCESS, "HKEY_CURRENT_USER cannot be used: %ld\n", Report->UserKeyError);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\%s", ExpectedSid);
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"ProfileImagePath", RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                         NULL, Listed, &Size);
    ok(Error == ERROR_SUCCESS && !_wcsicmp(Listed, RawProfile), "ProfileImagePath: error %ld, %s\n", Error,
       Error == ERROR_SUCCESS ? wine_dbgstr_w(Listed) : "(none)");
}

static VOID
CheckLogonErrors(const DWORD *Errors, PCSTR Caller, BOOL Privileged)
{
    DWORD i;

    for (i = 0; i < ARRAYSIZE(LogonPasswords); i++)
        ok(Errors[i] == ERROR_LOGON_FAILURE, "%s, password %lu: error %lu\n", Caller, i, Errors[i]);
    /* Windows 11 looks this password up as an LSA secret for a caller with SeTcbPrivilege */
    ok(Privileged ? Errors[i] != ERROR_SUCCESS : Errors[i] == ERROR_LOGON_FAILURE,
       "%s, service password: error %lu\n", Caller, Errors[i]);
}

static BOOL
GetServiceSid(PCWSTR Name, PWSTR String, SIZE_T Count)
{
    NTSTATUS (NTAPI *pRtlCreateServiceSid)(PUNICODE_STRING, PSID, PULONG);
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    ULONG Size = sizeof(Sid);
    UNICODE_STRING NameString;
    NTSTATUS Status = STATUS_PROCEDURE_NOT_FOUND;

    pRtlCreateServiceSid = (PVOID)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlCreateServiceSid");
    RtlInitUnicodeString(&NameString, Name);
    if (pRtlCreateServiceSid)
        Status = pRtlCreateServiceSid(&NameString, Sid, &Size);
    ok(Status == STATUS_SUCCESS, "RtlCreateServiceSid returned %#lx\n", Status);
    String[0] = UNICODE_NULL;
    if (Status == STATUS_SUCCESS)
        CopySidString(String, Count, Sid);
    return String[0] != UNICODE_NULL;
}

static VOID
TestRefusedAccount(SC_HANDLE Service, PCWSTR Name, PCWSTR Account)
{
    if (SetAccount(Name, Account))
        CheckRefusedStart(Service, wine_dbgstr_w(Account));
}

static VOID
RemoveProfile(PCWSTR Name)
{
    WCHAR Sid[200];

    if (GetServiceSid(Name, Sid, ARRAYSIZE(Sid)) && !DeleteProfileW(Sid, NULL, NULL))
        trace("The profile of %s stays: error %lu\n", wine_dbgstr_w(Name), GetLastError());
}

static VOID
TestSharedProcess(SC_HANDLE Manager, PCWSTR Command)
{
    WCHAR Names[2][64], Account[100], SharedCommand[MAX_PATH + 200], Sid[200];
    SC_HANDLE Services[2];
    REPORT Report;
    DWORD i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
        StringCchPrintfW(Names[i], ARRAYSIZE(Names[i]), L"LntVirtualShared%lu_%lu", GetCurrentProcessId(), i);
    StringCchPrintfW(SharedCommand, ARRAYSIZE(SharedCommand), L"%s %s %s", Command, Names[0], Names[1]);
    StringCchPrintfW(Account, ARRAYSIZE(Account), L"NT SERVICE\\%s", Names[0]);
    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        Services[i] = CreateServiceW(Manager, Names[i], NULL, SERVICE_START | SERVICE_QUERY_STATUS | DELETE,
                                     SERVICE_WIN32_SHARE_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                                     SharedCommand, NULL, NULL, NULL, NULL, NULL);
        ok(Services[i] != NULL, "CreateServiceW(%lu) failed: %lu\n", i, GetLastError());
    }

    ZeroMemory(&Report, sizeof(Report));
    if (Services[0] && Services[1] && SetAccount(Names[0], Account) && SetAccount(Names[1], Account) &&
        GetServiceSid(Names[0], Sid, ARRAYSIZE(Sid)) &&
        RunService(Services[0], Names[0], Names[0], &Report, Services[1]))
    {
        ok(!wcscmp(Report.User, Sid), "shared process: user is %s\n", wine_dbgstr_w(Report.User));
        RemoveProfile(Names[0]);
    }

    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        if (Services[i])
        {
            ok(DeleteService(Services[i]), "DeleteService(%lu) failed: %lu\n", i, GetLastError());
            CloseServiceHandle(Services[i]);
        }
    }
}

static VOID
TestUnusableNames(SC_HANDLE Manager, PCWSTR Command)
{
    WCHAR Name[257], Account[300];
    SC_HANDLE Service;
    DWORD i, j;

    for (i = 0; i < 2; i++)
    {
        StringCchPrintfW(Name, ARRAYSIZE(Name), L"LntVirtual%lu/", GetCurrentProcessId());
        if (i == 1)
        {
            for (j = 0; j < ARRAYSIZE(Name) - 1; j++)
                Name[j] = L'n';
            Name[ARRAYSIZE(Name) - 1] = UNICODE_NULL;
        }
        StringCchPrintfW(Account, ARRAYSIZE(Account), L"NT SERVICE\\%s", Name);
        SetLastError(0xdeadbeef);
        Service = CreateServiceW(Manager, Name, NULL, SERVICE_START | DELETE, SERVICE_WIN32_OWN_PROCESS,
                                 SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, Command, NULL, NULL, NULL, Account, NULL);
        if (!Service)
        {
            ok(i == 0 && GetLastError() == ERROR_INVALID_NAME, "CreateServiceW(%lu) failed: %lu\n", i, GetLastError());
            continue;
        }
        CheckRefusedStart(Service, i == 0 ? "name with a slash" : "name of 256 characters");
        ok(DeleteService(Service), "DeleteService failed: %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
}

static VOID
TestServices(SC_HANDLE Manager, PCWSTR Command)
{
    static const DWORD Types[] = { LOGON32_LOGON_INTERACTIVE, LOGON32_LOGON_NETWORK, LOGON32_LOGON_BATCH };
    WCHAR Names[2][64], Account[100], Sid[200], Lower[64], Password[100];
    SC_HANDLE Services[2] = { NULL, NULL };
    REPORT First, Second;
    BOOL HasProfile[2] = { FALSE, FALSE };
    DWORD Errors[4], i;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        StringCchPrintfW(Names[i], ARRAYSIZE(Names[i]), L"LntVirtualAccount%lu_%lu", GetCurrentProcessId(), i);
        StringCchPrintfW(Account, ARRAYSIZE(Account), L"NT SERVICE\\%s", Names[i]);
        Services[i] = CreateServiceW(Manager, Names[i], NULL, SERVICE_START | SERVICE_QUERY_STATUS | DELETE,
                                     SERVICE_WIN32_OWN_PROCESS, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
                                     Command, NULL, NULL, NULL, i == 0 ? Account : NULL, NULL);
        ok(Services[i] != NULL, "CreateServiceW(%lu) failed: %lu\n", i, GetLastError());
    }
    if (!Services[0] || !Services[1] || !GetServiceSid(Names[0], Sid, ARRAYSIZE(Sid)))
        goto Cleanup;

    ZeroMemory(&First, sizeof(First));
    ZeroMemory(&Second, sizeof(Second));
    if (RunService(Services[0], Names[0], Names[0], &First, NULL))
    {
        HasProfile[0] = TRUE;
        CheckReport(&First, Names[0], Sid);
        CheckLogonErrors(First.LogonErrors, "virtual account", FALSE);
        if (RunService(Services[0], Names[0], Names[0], &Second, NULL))
        {
            CheckReport(&Second, Names[0], Sid);
            ok(!RtlEqualLuid(&First.LogonId, &Second.LogonId), "Both starts used the logon session %lx:%lx\n",
               First.LogonId.HighPart, First.LogonId.LowPart);
        }
    }

    ZeroMemory(&First, sizeof(First));
    if (RunService(Services[1], Names[1], Names[0], &First, NULL))
    {
        ok(!wcscmp(First.User, L"S-1-5-18"), "The LocalSystem service runs as %s\n", wine_dbgstr_w(First.User));
        CheckLogonErrors(First.LogonErrors, "LocalSystem", TRUE);
    }

    for (i = 0; i < ARRAYSIZE(LogonPasswords); i++)
        Errors[i] = TryLogon(Names[0], LogonPasswords[i], LOGON32_LOGON_SERVICE);
    StringCchPrintfW(Password, ARRAYSIZE(Password), L"_SC_%s", Names[0]);
    Errors[i] = TryLogon(Names[0], Password, LOGON32_LOGON_SERVICE);
    CheckLogonErrors(Errors, "administrator", FALSE);
    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        Errors[0] = TryLogon(Names[0], Password, Types[i]);
        ok(Errors[0] == ERROR_LOGON_FAILURE, "logon type %lu: error %lu\n", Types[i], Errors[0]);
    }

    StringCchPrintfW(Account, ARRAYSIZE(Account), L"NT SERVICE\\%s", Names[1]);
    TestRefusedAccount(Services[0], Names[0], Account);
    StringCchCatW(Account, ARRAYSIZE(Account), L"Missing");
    TestRefusedAccount(Services[0], Names[0], Account);
    TestRefusedAccount(Services[0], Names[0], L"NT SERVICE\\ALL SERVICES");
    TestRefusedAccount(Services[0], Names[0], L"NT SERVICE\\");

    StringCchCopyW(Lower, ARRAYSIZE(Lower), Names[1]);
    _wcslwr(Lower);
    StringCchPrintfW(Account, ARRAYSIZE(Account), L"nt service\\%s", Lower);
    ZeroMemory(&Second, sizeof(Second));
    if (GetServiceSid(Names[1], Sid, ARRAYSIZE(Sid)) && SetAccount(Names[1], Account) &&
        RunService(Services[1], Names[1], Names[0], &Second, NULL))
    {
        HasProfile[1] = TRUE;
        ok(!wcscmp(Second.User, Sid), "%s: user is %s\n", wine_dbgstr_w(Account), wine_dbgstr_w(Second.User));
        ok(Second.IntegrityRid == SECURITY_MANDATORY_HIGH_RID, "integrity %#lx\n", Second.IntegrityRid);
    }

Cleanup:
    for (i = 0; i < ARRAYSIZE(Services); i++)
    {
        if (!Services[i])
            continue;
        Ret = DeleteService(Services[i]);
        ok(Ret, "DeleteService(%lu) failed: %lu\n", i, GetLastError());
        CloseServiceHandle(Services[i]);
        if (HasProfile[i])
            RemoveProfile(Names[i]);
    }
}

START_TEST(ServiceVirtualAccount)
{
    WCHAR Names[2][64] = { L"", L"" };
    SERVICE_TABLE_ENTRYW Table[] = { { Names[0], ServiceMain }, { NULL, NULL }, { NULL, NULL } };
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 40];
    BOOLEAN DebugEnabled;
    NTSTATUS Status;
    SC_HANDLE Manager;
    DWORD Length;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 3 && !strcmp(Argv[2], "service"))
    {
        if (Argc == 5)
        {
            StringCchPrintfW(Names[0], ARRAYSIZE(Names[0]), L"%hs", Argv[3]);
            StringCchPrintfW(Names[1], ARRAYSIZE(Names[1]), L"%hs", Argv[4]);
            Table[1].lpServiceName = Names[1];
            Table[1].lpServiceProc = ServiceMain;
            ServiceType = SERVICE_WIN32_SHARE_PROCESS;
        }
        StartServiceCtrlDispatcherW(Table);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (!Manager)
    {
        skip("Cannot create test services: %lu\n", GetLastError());
        return;
    }
    Status = RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, TRUE, FALSE, &DebugEnabled);
    ok(Status == STATUS_SUCCESS, "Cannot enable SeDebugPrivilege: %#lx\n", Status);
    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    ok(Length && Length < ARRAYSIZE(Path), "Cannot get the test executable path: %lu\n", GetLastError());
    if (Length && Length < ARRAYSIZE(Path))
    {
        StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%s\" ServiceVirtualAccount service", Path);
        TestServices(Manager, Command);
        TestSharedProcess(Manager, Command);
        TestUnusableNames(Manager, Command);
    }
    if (Status == STATUS_SUCCESS)
        RtlAdjustPrivilege(SE_DEBUG_PRIVILEGE, DebugEnabled, FALSE, &DebugEnabled);
    CloseServiceHandle(Manager);
}
