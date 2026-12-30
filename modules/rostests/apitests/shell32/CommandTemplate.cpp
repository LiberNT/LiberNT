/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which program SHEvaluateSystemCommandTemplate finds for a command, and what it makes of the rest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <shellapi.h>
#include <strsafe.h>

#define APP_PATHS L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\"
#define POLICIES L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer"
#define POLICY L"UsePathEnvVarForCommandTemplates"
#define NOT_FOUND CO_E_APPNOTFOUND
#define NO_PATH HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)

namespace
{

/* In all texts # is the folder of the test, $ the system folder, @ the Windows folder and ! the system drive */
struct TEMPLATE_CASE
{
    PCWSTR Template;
    HRESULT Result;
    PCWSTR Program, Line, Rest;
};

WCHAR Drive[3], Windows[MAX_PATH], System[MAX_PATH], TestFolder[MAX_PATH], ProgramFiles[MAX_PATH], Self[MAX_PATH];

struct FULL_TEXT
{
    WCHAR Text[2 * MAX_PATH];

    explicit FULL_TEXT(PCWSTR Short)
    {
        WCHAR One[2] = {};

        Text[0] = 0;
        for (; Short && *Short; Short++)
        {
            One[0] = *Short;
            StringCchCatW(Text, _countof(Text), *Short == L'#' ? TestFolder : *Short == L'$' ? System : *Short == L'@' ? Windows
                                                : *Short == L'!' ? Drive : One);
        }
    }
};

void CheckText(PCWSTR What, PCWSTR Template, PCWSTR Found, PCWSTR Expected)
{
    const FULL_TEXT Full(Expected);

    if (Expected)
        ok(Found && !_wcsicmp(Found, Full.Text), "%S: %S is <%S>, not <%S>\n", Template, What, Found, Full.Text);
    else
        ok(!Found, "%S: %S is left\n", Template, What);
}

void Check(const TEMPLATE_CASE &Case)
{
    const FULL_TEXT Template(Case.Template);
    PWSTR Program = (PWSTR)1, Line = (PWSTR)1, Rest = (PWSTR)1;
    HRESULT hr;

    hr = SHEvaluateSystemCommandTemplate(Template.Text, &Program, &Line, &Rest);
    ok(hr == Case.Result, "%S: %#lx, not %#lx\n", Case.Template, hr, Case.Result);
    if (SUCCEEDED(hr) != SUCCEEDED(Case.Result))
    {
        if (SUCCEEDED(hr))
            trace("%S: <%S> <%S> <%S>\n", Case.Template, Program, Line, Rest);
        return;
    }
    CheckText(L"program", Case.Template, Program, Case.Program);
    CheckText(L"line", Case.Template, Line, Case.Line);
    CheckText(L"rest", Case.Template, Rest, Case.Rest);
    CoTaskMemFree(Program);
    CoTaskMemFree(Line);
    CoTaskMemFree(Rest);
}

template <UINT Count> void CheckAll(const TEMPLATE_CASE (&Cases)[Count])
{
    for (UINT i = 0; i < Count; i++)
        Check(Cases[i]);
}

void MakeFile(PCWSTR Name)
{
    HANDLE File = CreateFileW(FULL_TEXT(Name).Text, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Name, GetLastError());
    CloseHandle(File);
}

/* The key is only ours if it was not there */
BOOL Register(HKEY Root, PCWSTR Name, PCWSTR Value, DWORD Type = REG_SZ)
{
    const FULL_TEXT Full(Value);
    WCHAR Path[MAX_PATH];
    DWORD Disposition;
    LSTATUS Error;
    HKEY Key;

    StringCchPrintfW(Path, _countof(Path), APP_PATHS L"%s", Name);
    Error = RegCreateKeyExW(Root, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, &Disposition);
    ok(!Error, "%S: error %ld\n", Name, Error);
    if (Error)
        return FALSE;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        skip("%S is registered\n", Name);
        RegCloseKey(Key);
        return FALSE;
    }
    if (Value)
        RegSetValueExW(Key, NULL, 0, Type, (const BYTE *)Full.Text, Type == REG_DWORD ? sizeof(DWORD) : (DWORD)(wcslen(Full.Text) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    return TRUE;
}

void Unregister(HKEY Root, PCWSTR Name)
{
    WCHAR Path[MAX_PATH];

    StringCchPrintfW(Path, _countof(Path), APP_PATHS L"%s", Name);
    RegDeleteKeyW(Root, Path);
}

/* A file with a drive or a server */
void TestFiles()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"#\\tool.exe", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" ", L"" },
        { L"#\\tool.exe ", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" ", L"" },
        { L"#\\tool.exe /a  /b ", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" /a  /b ", L"/a  /b " },
        { L"#\\tool.exe  /a", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\"  /a", L" /a" },
        { L"#\\tool", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" ", L"" },
        { L"#\\both /a", S_OK, L"#\\both.com", L"\"#\\both.com\" /a", L"/a" },
        { L"#\\script", S_OK, L"#\\script.cmd", L"\"#\\script.cmd\" ", L"" },
        { L"#\\text.txt", S_OK, L"#\\text.txt", L"\"#\\text.txt\" ", L"" },
        { L"#\\shortcut", NOT_FOUND },
        { L"#\\plain", S_OK, L"#\\plain", L"\"#\\plain\" ", L"" },
        { L"#\\folder.exe", NOT_FOUND },
        { L"#", NOT_FOUND },
        { L"#\\none.exe", NOT_FOUND },
        { L"#\\none.exe /a /b", NOT_FOUND },
        { L"#\\none.exe \"/a\"", NOT_FOUND },
        { L"#\\none.exe %1", NOT_FOUND },
        { L"\\\\server\\share", NOT_FOUND },
        { L"\"\\\\server\\share\" /a", NOT_FOUND },
    };

    CheckAll(Cases);
}

/* A quoted name is taken as it is */
void TestQuotes()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"\"#\\tool.exe\"", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" ", L"" },
        { L"\"#\\tool\" /a", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" /a", L"/a" },
        { L"\"#\\tool.exe\"/a", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" /a", L"/a" },
        { L"\"#\\tool.exe\"  /a", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\"  /a", L" /a" },
        { L"\"#\\tool two.exe\" /a", S_OK, L"#\\tool two.exe", L"\"#\\tool two.exe\" /a", L"/a" },
        { L"\"#\\none.exe\" /a", NOT_FOUND },
        { L"\"#\\tool\" two.exe", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" two.exe", L"two.exe" },
        { L"\"#\\tool.exe /a", E_ACCESSDENIED },
        { L"\"\"", NOT_FOUND },
        { L"\"notepad\" /a", S_OK, L"$\\notepad.exe", L"\"notepad.exe\" /a", L"/a" },
        { L"\" #\\tool.exe \" /a", E_ACCESSDENIED },
    };

    CheckAll(Cases);
}

/* Without quotes the name goes on after a blank until there is such a file */
void TestBlanks()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"#\\tool two.exe", S_OK, L"#\\tool.exe", L"\"#\\tool.exe\" two.exe", L"two.exe" },
        { L"#\\other two.exe", S_OK, L"#\\other two.exe", L"\"#\\other two.exe\" ", L"" },
        { L"#\\other two /a", S_OK, L"#\\other two.exe", L"\"#\\other two.exe\" /a", L"/a" },
        { L"#\\other two   /a", S_OK, L"#\\other two.exe", L"\"#\\other two.exe\" /a", L"/a" },
        { L"#\\other two %1", S_OK, L"#\\other two.exe", L"\"#\\other two.exe\" %1", L"%1" },
        { L"#\\other two \"%1\"", S_OK, L"#\\other two.exe", L"\"#\\other two.exe\" \"%1\"", L"\"%1\"" },
        { L"#\\sub one\\other /a", S_OK, L"#\\sub one\\other.exe", L"\"#\\sub one\\other.exe\" /a", L"/a" },
        { L"#\\other \"two.exe\"", NOT_FOUND },
        { L"#\\other two/a", NOT_FOUND },
        { L"#\\other \\\\two two.exe", NOT_FOUND },
        { L" #\\tool.exe", NOT_FOUND },
    };

    CheckAll(Cases);
}

/* !\Program.exe does not stand in for a program in the folder of the programs */
void TestProgramFiles()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"!\\Program Files\\lnttemplate\\tool.exe /a", S_OK, L"!\\Program Files\\lnttemplate\\tool.exe",
          L"\"!\\Program Files\\lnttemplate\\tool.exe\" /a", L"/a" },
        { L"!\\Program Files\\lnttemplate\\none.exe /a", NOT_FOUND },
        { L"!\\Program", NO_PATH },
        { L"!\\Pro", NO_PATH },
        { L"!\\", NO_PATH },
        { L"!\\Program.exe /a", S_OK, L"!\\Program.exe", L"\"!\\Program.exe\" /a", L"/a" },
        { L"\"!\\Program\" /a", S_OK, L"!\\Program.exe", L"\"!\\Program.exe\" /a", L"/a" },
    };
    const FULL_TEXT Trap(L"!\\Program.exe"), Programs(L"!\\Program Files\\lnttemplate");

    if (_wcsicmp(ProgramFiles, FULL_TEXT(L"!\\Program Files").Text) || GetFileAttributesW(Trap.Text) != INVALID_FILE_ATTRIBUTES)
    {
        skip("the programs are in %S\n", ProgramFiles);
        return;
    }
    CreateDirectoryW(ProgramFiles, NULL);
    CreateDirectoryW(Programs.Text, NULL);
    MakeFile(L"!\\Program Files\\lnttemplate\\tool.exe");
    MakeFile(Trap.Text);
    CheckAll(Cases);
    DeleteFileW(Trap.Text);
    DeleteFileW(FULL_TEXT(L"!\\Program Files\\lnttemplate\\tool.exe").Text);
    RemoveDirectoryW(Programs.Text);
}

/* A name alone is a program of the system */
void TestNames()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"notepad", S_OK, L"$\\notepad.exe", L"\"notepad.exe\" ", L"" },
        { L"notepad.exe /a", S_OK, L"$\\notepad.exe", L"\"notepad.exe\" /a", L"/a" },
        { L"regedit /a", S_OK, L"@\\regedit.exe", L"\"regedit.exe\" /a", L"/a" },
        { L"notepad.exe\t/a", NOT_FOUND },
        { L"notepad.exe\t /a", S_OK, L"$\\notepad.exe", L"\"notepad.exe\" /a", L"/a" },
        { L"notepad.com", NOT_FOUND },
        { L"kernel32.dll", S_OK, L"$\\kernel32.dll", L"\"kernel32.dll\" ", L"" },
        { L"system32", NOT_FOUND },
        { L"lntnone.exe", NOT_FOUND },
        { L"tool.exe", NOT_FOUND },
        { L"", NOT_FOUND },
        { L" ", NOT_FOUND },
        { L"!tool.exe", E_ACCESSDENIED },
        { L"!", E_ACCESSDENIED },
        { L"\\lnttemplate\\tool.exe", E_ACCESSDENIED },
        { L"lnttemplate\\tool.exe", E_ACCESSDENIED },
        { L"..\\notepad.exe", E_ACCESSDENIED },
        { L"%SystemRoot%\\notepad.exe", E_ACCESSDENIED },
        { L"http://lntnone/", E_ACCESSDENIED },
        { L"mailto:lntnone", E_ACCESSDENIED },
    };

    CheckAll(Cases);
}

void TestLongNames()
{
    WCHAR Text[2 * MAX_PATH];
    PWSTR Program;
    HRESULT hr;

    for (UINT i = 0; i < _countof(Text); i++)
        Text[i] = L'a';
    for (UINT Length = 200; Length < 300; Length++)
    {
        Text[Length] = 0;
        Program = (PWSTR)1;
        hr = SHEvaluateSystemCommandTemplate(Text, &Program, NULL, NULL);
        if (Length + wcslen(System) + 6 < MAX_PATH)
            ok(hr == NOT_FOUND, "%u characters: %#lx\n", Length, hr);
        else if (Length >= MAX_PATH)
            ok(hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "%u characters: %#lx\n", Length, hr);
        else
            ok(FAILED(hr), "%u characters: %#lx\n", Length, hr);
        ok(!Program, "%u characters: a program is left\n", Length);
        Text[Length] = L'a';
    }
}

/* The name of the file that is registered goes into the line */
void TestAppPaths()
{
    static const struct
    {
        PCWSTR Value;
        DWORD Type;
        TEMPLATE_CASE Case;
    } Cases[] =
    {
        { L"#\\tool.exe", REG_SZ, { L"lnttemplate /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" } },
        { L"#\\tool.exe", REG_SZ, { L"lnttemplate.exe", S_OK, L"#\\tool.exe", L"\"tool.exe\" ", L"" } },
        { L"#\\tool.exe", REG_SZ, { L"lnttemplate.com", NOT_FOUND } },
        { L"#\\tool", REG_SZ, { L"lnttemplate", S_OK, L"#\\tool.exe", L"\"tool.exe\" ", L"" } },
        { L"#\\other two.exe", REG_SZ, { L"lnttemplate /a", S_OK, L"#\\other two.exe", L"\"other two.exe\" /a", L"/a" } },
        { L"\"#\\other two.exe\"", REG_SZ, { L"lnttemplate /a", S_OK, L"#\\other two.exe", L"\"other two.exe\" /a", L"/a" } },
        { L"  \"#\\tool.exe\"  ", REG_SZ, { L"lnttemplate /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" } },
        { L"  #\\tool.exe ", REG_SZ, { L"lnttemplate /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" } },
        { L"#\\none.exe", REG_SZ, { L"lnttemplate", NOT_FOUND } },
        { L"#", REG_SZ, { L"lnttemplate", NOT_FOUND } },
        { L"%SystemRoot%\\System32\\notepad.exe", REG_EXPAND_SZ,
          { L"lnttemplate", S_OK, L"$\\notepad.exe", L"\"notepad.exe\" ", L"" } },
        { L"%SystemRoot%\\System32\\notepad.exe", REG_SZ, { L"lnttemplate", NOT_FOUND } },
        { L"notepad.exe", REG_SZ, { L"lnttemplate", NOT_FOUND } },
        { L"#\\tool.exe /b", REG_SZ, { L"lnttemplate /a", NOT_FOUND } },
        /* What is registered under the name of a program of the system */
        { L"#\\tool.exe", REG_SZ, { L"reg", S_OK, L"#\\tool.exe", L"\"tool.exe\" ", L"" } },
        { L"#\\none.exe", REG_SZ, { L"reg", NOT_FOUND } },
        { L"", REG_SZ, { L"reg", NOT_FOUND } },
        { NULL, REG_SZ, { L"reg", S_OK, L"$\\reg.exe", L"\"reg.exe\" ", L"" } },
        { L"ab", REG_DWORD, { L"reg", S_OK, L"$\\reg.exe", L"\"reg.exe\" ", L"" } },
    };
    WCHAR Long[MAX_PATH + 41], Name[MAX_PATH];
    PCWSTR Key;

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        Key = !wcsncmp(Cases[i].Case.Template, L"reg", 3) ? L"reg.exe" : L"lnttemplate.exe";
        if (Register(HKEY_LOCAL_MACHINE, Key, Cases[i].Value, Cases[i].Type))
        {
            Check(Cases[i].Case);
            Unregister(HKEY_LOCAL_MACHINE, Key);
        }
    }

    /* A text without room is not used */
    for (UINT i = 0; i < _countof(Long); i++)
        Long[i] = i + 1 < _countof(Long) ? L'a' : 0;
    if (Register(HKEY_LOCAL_MACHINE, L"reg.exe", Long))
    {
        Check({ L"reg", S_OK, L"$\\reg.exe", L"\"reg.exe\" ", L"" });
        Unregister(HKEY_LOCAL_MACHINE, L"reg.exe");
    }

    /* Another extension is part of the name */
    StringCchCopyW(Name, _countof(Name), L"lnttemplate.dat");
    if (Register(HKEY_LOCAL_MACHINE, Name, L"#\\tool.exe"))
    {
        Check({ L"lnttemplate.dat /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" });
        Check({ L"lnttemplate /a", NOT_FOUND });
        Unregister(HKEY_LOCAL_MACHINE, Name);
    }
}

/* What the user registered comes first, but never for a program with the rights of an administrator */
void CheckUserAppPaths()
{
    static const TEMPLATE_CASE Users = { L"lnttemplate /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" };
    static const TEMPLATE_CASE Machines = { L"lnttemplate /a", S_OK, L"#\\both.com", L"\"both.com\" /a", L"/a" };
    static const TEMPLATE_CASE Own = { L"reg /a", S_OK, L"$\\reg.exe", L"\"reg.exe\" /a", L"/a" };
    static const TEMPLATE_CASE Gone = { L"reg /a", NOT_FOUND };
    TOKEN_ELEVATION Elevation = {};
    BOOL Elevated;
    HANDLE Token;
    DWORD Size;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token), "error %lu\n", GetLastError());
    ok(GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size), "error %lu\n", GetLastError());
    CloseHandle(Token);
    Elevated = Elevation.TokenIsElevated != 0;
    trace("elevated %d\n", Elevated);

    /* lnttemplate.exe: user and machine, lntuser.exe: user, reg.exe: a user's file that does not exist */
    Check(Elevated ? Machines : Users);
    Check(Elevated ? TEMPLATE_CASE{ L"lntuser /a", NOT_FOUND } : TEMPLATE_CASE{ L"lntuser /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" });
    Check(Elevated ? Own : Gone);
    /* The user's key has no program */
    Check({ L"lntempty /a", S_OK, L"#\\both.com", L"\"both.com\" /a", L"/a" });
}

/* With the policy a name is looked for along the PATH, but what is registered still comes first */
void CheckSearchPath()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"tool /a", S_OK, L"#\\tool.exe", L"\"tool.exe\" /a", L"/a" },
        { L"both", S_OK, L"#\\both.com", L"\"both.com\" ", L"" },
        { L"notepad.exe", S_OK, L"$\\notepad.exe", L"\"notepad.exe\" ", L"" },
        { L"lnttemplate /a", S_OK, L"#\\both.com", L"\"both.com\" /a", L"/a" },
        { L"lntnone /a", NOT_FOUND },
        { L"shortcut", S_OK, L"#\\shortcut.lnk", L"\"shortcut.lnk\" ", L"" },
        { L"plain", S_OK, L"#\\plain", L"\"plain\" ", L"" },
        { L"#\\none.exe", NOT_FOUND },
    };

    CheckAll(Cases);
}

/* The policy and the rights belong to a process. The child reports its failures */
void RunChild(HANDLE Token, PCWSTR Mode)
{
    WCHAR Line[2 * MAX_PATH];
    STARTUPINFOW Start = { sizeof(Start) };
    PROCESS_INFORMATION Process;
    DWORD Code = 0;
    BOOL Started;

    StringCchPrintfW(Line, _countof(Line), L"\"%s\" CommandTemplate %s", Self, Mode);
    Start.dwFlags = STARTF_USESTDHANDLES;
    Start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    fflush(stdout);
    if (Token)
        Started = CreateProcessAsUserW(Token, Self, Line, NULL, NULL, TRUE, 0, NULL, NULL, &Start, &Process);
    else
        Started = CreateProcessW(Self, Line, NULL, NULL, TRUE, 0, NULL, NULL, &Start, &Process);
    ok(Started, "%S: error %lu\n", Mode, GetLastError());
    if (!Started)
        return;
    ok(WaitForSingleObject(Process.hProcess, 60000) == WAIT_OBJECT_0, "%S: no end\n", Mode);
    ok(GetExitCodeProcess(Process.hProcess, &Code) && !Code, "%S: %lu failures\n", Mode, Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

HANDLE GetLimitedToken()
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    SID_AND_ATTRIBUTES Group = {};
    HANDLE Own, Limited = NULL;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Own), "error %lu\n", GetLastError());
    AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Group.Sid);
    ok(CreateRestrictedToken(Own, LUA_TOKEN | DISABLE_MAX_PRIVILEGE, 1, &Group, 0, NULL, 0, NULL, &Limited), "error %lu\n",
       GetLastError());
    FreeSid(Group.Sid);
    CloseHandle(Own);
    return Limited;
}

void TestUserAppPaths()
{
    HANDLE Limited = GetLimitedToken();

    if (Register(HKEY_CURRENT_USER, L"lnttemplate.exe", L"#\\tool.exe") && Register(HKEY_LOCAL_MACHINE, L"lnttemplate.exe", L"#\\both.com") &&
        Register(HKEY_CURRENT_USER, L"lntuser.exe", L"#\\tool.exe") && Register(HKEY_CURRENT_USER, L"reg.exe", L"#\\none.exe") &&
        Register(HKEY_CURRENT_USER, L"lntempty.exe", NULL) && Register(HKEY_LOCAL_MACHINE, L"lntempty.exe", L"#\\both.com"))
    {
        RunChild(NULL, L"user");
        RunChild(Limited, L"user");
    }
    Unregister(HKEY_CURRENT_USER, L"lnttemplate.exe");
    Unregister(HKEY_LOCAL_MACHINE, L"lnttemplate.exe");
    Unregister(HKEY_CURRENT_USER, L"lntuser.exe");
    Unregister(HKEY_CURRENT_USER, L"reg.exe");
    Unregister(HKEY_CURRENT_USER, L"lntempty.exe");
    Unregister(HKEY_LOCAL_MACHINE, L"lntempty.exe");
    CloseHandle(Limited);
}

void TestSearchPath()
{
    static WCHAR Path[8192], Longer[8192 + MAX_PATH];
    const DWORD On = 1;
    LSTATUS Error;

    if (SHGetValueW(HKEY_LOCAL_MACHINE, POLICIES, POLICY, NULL, NULL, NULL) != ERROR_FILE_NOT_FOUND)
    {
        skip("the policy is set\n");
        return;
    }
    Path[0] = 0;
    GetEnvironmentVariableW(L"PATH", Path, _countof(Path));
    StringCchPrintfW(Longer, _countof(Longer), L"%s;%s", Path, TestFolder);
    SetEnvironmentVariableW(L"PATH", Longer);
    Error = SHSetValueW(HKEY_LOCAL_MACHINE, POLICIES, POLICY, REG_DWORD, &On, sizeof(On));
    ok(!Error, "error %ld\n", Error);
    if (Register(HKEY_LOCAL_MACHINE, L"lnttemplate.exe", L"#\\both.com"))
        RunChild(NULL, L"path");
    Unregister(HKEY_LOCAL_MACHINE, L"lnttemplate.exe");
    SHDeleteValueW(HKEY_LOCAL_MACHINE, POLICIES, POLICY);
    SetEnvironmentVariableW(L"PATH", Path);
}

/* Only the program has to be asked for */
void TestOutputs()
{
    PWSTR Program = NULL, Text = NULL;

    ok(SHEvaluateSystemCommandTemplate(L"notepad /a", &Program, NULL, NULL) == S_OK, "no program\n");
    CoTaskMemFree(Program);
    ok(SHEvaluateSystemCommandTemplate(L"notepad /a", &Program, &Text, NULL) == S_OK, "no line\n");
    CheckText(L"line", L"notepad /a", Text, L"\"notepad.exe\" /a");
    CoTaskMemFree(Program);
    CoTaskMemFree(Text);
    ok(SHEvaluateSystemCommandTemplate(L"notepad /a", &Program, NULL, &Text) == S_OK, "no rest\n");
    CheckText(L"rest", L"notepad /a", Text, L"/a");
    CoTaskMemFree(Program);
    CoTaskMemFree(Text);
}

}

START_TEST(CommandTemplate)
{
    static const PCWSTR Files[] =
    {
        L"#\\tool.exe", L"#\\tool two.exe", L"#\\other two.exe", L"#\\both.com", L"#\\both.exe", L"#\\script.cmd", L"#\\text.txt",
        L"#\\shortcut.lnk", L"#\\plain", L"#\\sub one\\other.exe",
    };
    char **Values;
    int Count = winetest_get_mainargs(&Values);

    GetModuleFileNameW(NULL, Self, _countof(Self));
    GetSystemDirectoryW(System, _countof(System));
    GetSystemWindowsDirectoryW(Windows, _countof(Windows));
    StringCchCopyNW(Drive, _countof(Drive), Windows, 2);
    StringCchPrintfW(TestFolder, _countof(TestFolder), L"%s\\lnttemplate", Drive);
    SHGetFolderPathW(NULL, CSIDL_PROGRAM_FILES, NULL, 0, ProgramFiles);
    if (Count > 2)
    {
        if (!strcmp(Values[2], "user"))
            CheckUserAppPaths();
        else
            CheckSearchPath();
        return;
    }

    ok(CreateDirectoryW(TestFolder, NULL), "error %lu\n", GetLastError());
    CreateDirectoryW(FULL_TEXT(L"#\\folder.exe").Text, NULL);
    CreateDirectoryW(FULL_TEXT(L"#\\sub one").Text, NULL);
    for (UINT i = 0; i < _countof(Files); i++)
        MakeFile(Files[i]);
    TestFiles();
    TestQuotes();
    TestBlanks();
    TestProgramFiles();
    TestNames();
    TestLongNames();
    TestOutputs();
    TestAppPaths();
    TestUserAppPaths();
    TestSearchPath();
    for (UINT i = 0; i < _countof(Files); i++)
        DeleteFileW(FULL_TEXT(Files[i]).Text);
    RemoveDirectoryW(FULL_TEXT(L"#\\sub one").Text);
    RemoveDirectoryW(FULL_TEXT(L"#\\folder.exe").Text);
    RemoveDirectoryW(TestFolder);
}
