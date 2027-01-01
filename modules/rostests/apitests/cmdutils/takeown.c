/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the takeown command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#include <aclapi.h>
#include <sddl.h>

#define HINT "Type \"TAKEOWN /?\" for usage.\r\n"

static BYTE UserBuffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
static PSID User;
static BYTE Administrators[SECURITY_MAX_SID_SIZE];
static CHAR UserName[512];
static WCHAR Folder[MAX_PATH];

static PCWSTR
TestPath(PCWSTR Name)
{
    static WCHAR Path[MAX_PATH];

    _snwprintf(Path, ARRAYSIZE(Path), L"%ls%ls%ls", Folder, *Name ? L"\\" : L"", Name);
    return Path;
}

static VOID
SetSecurity(PCWSTR Name, PCWSTR Text)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PSID Owner;
    PACL Acl;
    BOOL Present, Defaulted;
    DWORD Error;

    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(Text, SDDL_REVISION_1, &Descriptor, NULL), "got %lu\n", GetLastError());
    GetSecurityDescriptorOwner(Descriptor, &Owner, &Defaulted);
    GetSecurityDescriptorDacl(Descriptor, &Present, &Acl, &Defaulted);
    Error = SetNamedSecurityInfoW((PWSTR)TestPath(Name), SE_FILE_OBJECT,
                                  OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                  Owner, NULL, Acl, NULL);
    ok(Error == ERROR_SUCCESS, "'%ls' cannot be given away: %lu\n", Name, Error);
    LocalFree(Descriptor);
}

static VOID
CheckOwner(PCWSTR Name, PSID Expected)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PWSTR Text = NULL;
    PSID Owner = NULL;
    DWORD Error;

    Error = GetNamedSecurityInfoW((PWSTR)TestPath(Name), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &Owner, NULL, NULL, NULL, &Descriptor);
    ok(Error == ERROR_SUCCESS, "'%ls' gave %lu\n", Name, Error);
    if (Error != ERROR_SUCCESS)
        return;
    ConvertSidToStringSidW(Owner, &Text);
    ok(EqualSid(Owner, Expected), "'%ls' is owned by %ls\n", Name, Text);
    LocalFree(Text);
    LocalFree(Descriptor);
}

/* Names ends with an empty string */
static VOID
CheckReport(PCWSTR Arguments, DWORD ExpectedResult, BOOL Group, PCWSTR Names)
{
    static CHAR Expected[16 * 1024];
    DWORD Result;

    Expected[0] = 0;
    for (; Names && *Names; Names += wcslen(Names) + 1)
    {
        if (Group)
            sprintf(Expected + strlen(Expected), "\r\nSUCCESS: The file (or folder): \"%ls\" now owned by the administrators group.\r\n", TestPath(Names));
        else
            sprintf(Expected + strlen(Expected), "\r\nSUCCESS: The file (or folder): \"%ls\" now owned by user \"%s\".\r\n", TestPath(Names), UserName);
    }
    Result = RunTool(L"takeown", Arguments, NULL);
    ok(Result == ExpectedResult, "%ls returned %ld\n", Arguments, Result);
    if (IsEnglish())
        ok(!strcmp(Output, Expected), "%ls wrote '%s', expected '%s'\n", Arguments, Output, Expected);
    ok(!Errors[0], "%ls reported '%s'\n", Arguments, Errors);
}

static BOOL
ReadIdentity(VOID)
{
    static const PCWSTR Names[] = { L"SeRestorePrivilege", L"SeTakeOwnershipPrivilege" };
    CHAR Name[256], Domain[256];
    DWORD Size, NameSize = sizeof(Name), DomainSize = sizeof(Domain);
    TOKEN_PRIVILEGES Privileges;
    SID_NAME_USE Use;
    HANDLE Token;
    ULONG Index;
    BOOL Success = TRUE;

    OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_PRIVILEGES, &Token);
    GetTokenInformation(Token, TokenUser, UserBuffer, sizeof(UserBuffer), &Size);
    User = ((PTOKEN_USER)UserBuffer)->User.Sid;
    LookupAccountSidA(NULL, User, Name, &NameSize, Domain, &DomainSize, &Use);
    sprintf(UserName, "%s\\%s", Domain, Name);
    Size = sizeof(Administrators);
    CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Administrators, &Size);
    for (Index = 0; Index < ARRAYSIZE(Names); ++Index)
    {
        Privileges.PrivilegeCount = 1;
        Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        LookupPrivilegeValueW(NULL, Names[Index], &Privileges.Privileges[0].Luid);
        Success = Success && AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(Token);
    return Success;
}

static VOID
TestDenied(VOID)
{
    static const WCHAR Skipped[] = L"d\0d\\e\0d\\top.txt\0";
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    DWORD Result;

    CreateTestFile(Folder, L"d", NULL);
    CreateTestFile(Folder, L"d\\e", NULL);
    CreateTestFile(Folder, L"d\\top.txt", "t");
    SetSecurity(L"d\\e", L"O:WDD:P");

    CheckReport(L"/f d /r /d n", 0, FALSE, Skipped);
    CheckOwner(L"d\\e", User);
    SetSecurity(L"d\\e", L"O:WDD:P");

    Result = RunTool(L"takeown", L"/f d /r", "");
    ok(Result == 0, "got %ld\n", Result);
    ok(strstr(Output, "d\\top.txt") != NULL, "got '%s'\n", Output);
    CheckOwner(L"d\\e", User);
    SetSecurity(L"d\\e", L"O:WDD:P");

    Find = FindFirstFileW(TestPath(L"d\\e\\*"), &Data);
    ok(Find == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED, "got %p, error %lu\n", Find, GetLastError());

    CheckReport(L"/f d\\e /r /d y", 0, FALSE, L"d\\e\0");
    CheckOwner(L"d\\e", User);
    Find = FindFirstFileW(TestPath(L"d\\e\\*"), &Data);
    ok(Find != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    FindClose(Find);
}

START_TEST(takeown)
{
    static const TOOL_TEST Tests[] =
    {
        { L"", 1, "", "ERROR: Invalid syntax.\r\n" HINT },
        { L"/r", 1, "", "ERROR: Invalid syntax.\r\n" HINT },
        { L"/f", 1, "", "ERROR: Invalid syntax. Value expected for '/f'.\r\n" HINT },
        { L"/f \"\"", 1, "", "ERROR: Value for '/f' option cannot be empty.\r\n" HINT },
        { L"/f a /F b", 1, "", "ERROR: Invalid syntax. '/F' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"/z", 1, "", "ERROR: Invalid argument/option - '/z'.\r\n" HINT },
        { L"extra /f t", 1, "", "ERROR: Invalid argument/option - 'extra'.\r\n" HINT },
        { L"/f t /d y", 1, "", "ERROR: /D should be specified only with /R.\r\n" },
        { L"/f t /r /d z", 1, "", "ERROR: Invalid syntax. 'z' value is not allowed for '/d' option.\r\n" HINT },
        { L"/f t /r /d", 1, "", "ERROR: Invalid syntax. Value expected for '/d'.\r\n" HINT },
        { L"/u me /f t", 1, "", "ERROR: Invalid syntax. /U can be specified only when /S is specified.\r\n" HINT },
        { L"/p x /f t", 1, "", "ERROR: Invalid syntax. /P can be specified only when /U is specified.\r\n" HINT },
        { L"/f t /?", 1, "", "ERROR: Invalid syntax.\r\n" HINT },
        { L"/f none", 1, "", "ERROR: The system cannot find the file specified.\r\r\n" },
        { L"/f none\\x", 1, "", "ERROR: The system cannot find the path specified.\r\r\n" },
        { L"/f none\\*", 1, "", "ERROR: The system cannot find the path specified.\r\r\n" },
        { L"/f t\\a?txt", 1, "", "ERROR: File or Directory not found.\r\n" },
        { L"/f \"t\\\"", 1, "", "ERROR: File or Directory not found.\r\n" },
        { L"/f t\\*.zzz", 1, "\r\nINFO: There are no files (or folders) found with the specified pattern.\r\n", "" },
        { L"/f t\\a.txt /r", 1, "", "ERROR: The specified path is not a valid directory path.\r\n" },
    };
    WCHAR Arguments[2 * MAX_PATH], Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Result, Size = ARRAYSIZE(Computer);

    if (!ReadIdentity())
    {
        skip("the test needs an administrator\n");
        return;
    }
    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"t", NULL);
    CreateTestFile(Folder, L"t\\a.txt", "a");
    CreateTestFile(Folder, L"t\\b", NULL);
    CreateTestFile(Folder, L"t\\b\\c.txt", "c");
    CreateTestFile(Folder, L"t\\b\\n.log", "n");
    EnterTestFolder(Folder);
    CheckTool(L"takeown", Tests, ARRAYSIZE(Tests));

    SetSecurity(L"t\\a.txt", L"O:WDD:P");
    CheckReport(L"/f t\\a.txt", 0, FALSE, L"t\\a.txt\0");
    CheckOwner(L"t\\a.txt", User);
    CheckReport(L"/f t\\a.txt /a", 0, TRUE, L"t\\a.txt\0");
    CheckOwner(L"t\\a.txt", Administrators);

    SetSecurity(L"t\\b\\c.txt", L"O:WDD:P");
    SetSecurity(L"t\\b\\n.log", L"O:WDD:P(A;;FA;;;WD)");
    CheckReport(L"/f t", 0, FALSE, L"t\0");
    CheckReport(L"/f t\\", 0, FALSE, L"t\\\0");
    CheckReport(L"/f t\\*", 0, FALSE, L"t\\a.txt\0t\\b\0");
    CheckReport(L"/f t\\*.txt /r", 0, FALSE, L"t\\a.txt\0t\\b\\c.txt\0");
    CheckOwner(L"t\\b\\c.txt", User);
    CheckReport(L"/f t /r /d y", 0, FALSE, L"t\0t\\a.txt\0t\\b\0t\\b\\c.txt\0t\\b\\n.log\0");
    CheckReport(L"/f t /r /skipsl /a", 0, TRUE, L"t\0t\\a.txt\0t\\b\0t\\b\\c.txt\0t\\b\\n.log\0");
    CheckOwner(L"t\\b\\n.log", Administrators);

    GetComputerNameW(Computer, &Size);
    _snwprintf(Arguments, ARRAYSIZE(Arguments), L"/s %ls /f \"%ls\"", Computer, TestPath(L"t\\a.txt"));
    CheckReport(Arguments, 0, FALSE, L"t\\a.txt\0");
    TestDenied();
    SetSecurity(L"t\\a.txt", L"O:BAD:P(A;;FA;;;WD)");
    SetSecurity(L"t\\b\\c.txt", L"O:BAD:P(A;;FA;;;WD)");

    Result = RunTool(L"takeown", L"/?", NULL);
    ok(Result == 0, "got %ld\n", Result);
    ok(strstr(Output, "TAKEOWN [/S ") != NULL, "got '%.60s'\n", Output);
    ok(!Errors[0], "got '%s'\n", Errors);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
