/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which program a command names, and what is left of the command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define TOOLS L"C:\\tools\\"
#define SYSTEM L"C:\\Windows\\System32\\"
#define APP_KEY(Root, Name) Root L"\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" Name

struct TEMPLATE_CASE
{
    PCWSTR Template;
    HRESULT Result;
    PCWSTR Program, Line, Rest;
};

static void Check(const TEMPLATE_CASE &Case)
{
    PWSTR Program = (PWSTR)1, Line = (PWSTR)1, Rest = (PWSTR)1;
    const HRESULT hr = SHEvaluateSystemCommandTemplate(Case.Template, &Program, &Line, &Rest);

    HOST_CHECK_MSG(hr == Case.Result, "%s: %#x instead of %#x", (PCSTR)CStringA(Case.Template).Left(80), (UINT)hr, (UINT)Case.Result);
    if (FAILED(hr))
    {
        HOST_CHECK_MSG(!Program && !Line && !Rest, "%s: a text is left", (PCSTR)CStringA(Case.Template).Left(80));
        return;
    }
    if (SUCCEEDED(Case.Result))
    {
        CHECK_TEXT(Program, Case.Program);
        CHECK_TEXT(Line, Case.Line);
        CHECK_TEXT(Rest, Case.Rest);
    }
    CoTaskMemFree(Program);
    CoTaskMemFree(Line);
    CoTaskMemFree(Rest);
}

template <UINT Count> static void CheckAll(const TEMPLATE_CASE (&Cases)[Count])
{
    for (UINT i = 0; i < Count; i++)
        Check(Cases[i]);
}

static void ResetTools()
{
    static const PCWSTR Files[] =
    {
        TOOLS L"tool.exe", TOOLS L"tool two.exe", TOOLS L"other two.exe", TOOLS L"both.com", TOOLS L"both.exe", TOOLS L"script.cmd",
        TOOLS L"shortcut.lnk", TOOLS L"plain", TOOLS L"sub one\\other.exe", SYSTEM L"notepad.exe", L"C:\\Windows\\regedit.exe",
    };

    HostResetWorld();
    HostAdd(TOOLS L"folder.exe", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\Windows\\System32", FILE_ATTRIBUTE_DIRECTORY);
    for (UINT i = 0; i < _countof(Files); i++)
        HostAdd(Files[i]);
}

static void TestFiles()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { TOOLS L"tool.exe", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\" ", L"" },
        { TOOLS L"tool.exe /a  /b ", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\" /a  /b ", L"/a  /b " },
        { TOOLS L"tool.exe  /a", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\"  /a", L" /a" },
        { TOOLS L"tool", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\" ", L"" },
        { TOOLS L"both /a", S_OK, TOOLS L"both.com", L"\"" TOOLS L"both.com\" /a", L"/a" },
        { TOOLS L"script", S_OK, TOOLS L"script.cmd", L"\"" TOOLS L"script.cmd\" ", L"" },
        { TOOLS L"plain", S_OK, TOOLS L"plain", L"\"" TOOLS L"plain\" ", L"" },
        { TOOLS L"shortcut", CO_E_APPNOTFOUND },
        { TOOLS L"folder.exe", CO_E_APPNOTFOUND },
        { TOOLS L"none.exe", CO_E_APPNOTFOUND },
        { TOOLS L"none.exe /a /b", CO_E_APPNOTFOUND },
        { L"\\\\server\\share", CO_E_APPNOTFOUND },
        { L"\"" TOOLS L"tool.exe\"", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\" ", L"" },
        { L"\"" TOOLS L"tool.exe\"/a", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\" /a", L"/a" },
        { L"\"" TOOLS L"tool\"  /a", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\"  /a", L" /a" },
        { L"\"" TOOLS L"tool two.exe\" /a", S_OK, TOOLS L"tool two.exe", L"\"" TOOLS L"tool two.exe\" /a", L"/a" },
        { L"\"" TOOLS L"other\" two.exe", CO_E_APPNOTFOUND },
        { L"\"" TOOLS L"tool.exe /a", E_ACCESSDENIED },
    };

    ResetTools();
    CheckAll(Cases);
}

/* Without quotes the name goes on after a blank until there is such a file */
static void TestBlanks()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { TOOLS L"tool two.exe", S_OK, TOOLS L"tool.exe", L"\"" TOOLS L"tool.exe\" two.exe", L"two.exe" },
        { TOOLS L"other two.exe", S_OK, TOOLS L"other two.exe", L"\"" TOOLS L"other two.exe\" ", L"" },
        { TOOLS L"other two   /a", S_OK, TOOLS L"other two.exe", L"\"" TOOLS L"other two.exe\" /a", L"/a" },
        { TOOLS L"other two %1", S_OK, TOOLS L"other two.exe", L"\"" TOOLS L"other two.exe\" %1", L"%1" },
        { TOOLS L"other two \"%1\"", S_OK, TOOLS L"other two.exe", L"\"" TOOLS L"other two.exe\" \"%1\"", L"\"%1\"" },
        { TOOLS L"sub one\\other /a", S_OK, TOOLS L"sub one\\other.exe", L"\"" TOOLS L"sub one\\other.exe\" /a", L"/a" },
        { TOOLS L"other \"two.exe\"", CO_E_APPNOTFOUND },
        { TOOLS L"other two/a", CO_E_APPNOTFOUND },
        { TOOLS L"other \\\\two two.exe", CO_E_APPNOTFOUND },
        { L" " TOOLS L"tool.exe", CO_E_APPNOTFOUND },
    };

    ResetTools();
    CheckAll(Cases);
}

/* C:\Program.exe does not stand in for a program in the folder of the programs */
static void TestProgramFiles()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"C:\\Program Files\\t\\tool.exe /a", S_OK, L"C:\\Program Files\\t\\tool.exe", L"\"C:\\Program Files\\t\\tool.exe\" /a", L"/a" },
        { L"C:\\Program Files\\t\\none.exe /a", CO_E_APPNOTFOUND },
        { L"C:\\Program", HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) },
        { L"C:\\", HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) },
        { L"C:\\Program.exe /a", S_OK, L"C:\\Program.exe", L"\"C:\\Program.exe\" /a", L"/a" },
        { L"\"C:\\Program\" /a", S_OK, L"C:\\Program.exe", L"\"C:\\Program.exe\" /a", L"/a" },
    };

    ResetTools();
    HostAdd(L"C:\\Program.exe");
    HostAdd(L"C:\\Program Files\\t\\tool.exe");
    CheckAll(Cases);
}

static void TestNames()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"notepad", S_OK, SYSTEM L"notepad.exe", L"\"notepad.exe\" ", L"" },
        { L"notepad.exe /a", S_OK, SYSTEM L"notepad.exe", L"\"notepad.exe\" /a", L"/a" },
        { L"\"notepad\" /a", S_OK, SYSTEM L"notepad.exe", L"\"notepad.exe\" /a", L"/a" },
        { L"notepad.exe\t /a", S_OK, SYSTEM L"notepad.exe", L"\"notepad.exe\" /a", L"/a" },
        { L"regedit /a", S_OK, L"C:\\Windows\\regedit.exe", L"\"regedit.exe\" /a", L"/a" },
        { L"notepad.com", CO_E_APPNOTFOUND },
        { L"system32", CO_E_APPNOTFOUND },
        { L"tool.exe", CO_E_APPNOTFOUND },
        { L"", CO_E_APPNOTFOUND },
        { L" ", CO_E_APPNOTFOUND },
        { L"\"\"", CO_E_APPNOTFOUND },
        { L"C:tool.exe", E_ACCESSDENIED },
        { L"\\tools\\tool.exe", E_ACCESSDENIED },
        { L"tools\\tool.exe", E_ACCESSDENIED },
        { L"%SystemRoot%\\notepad.exe", E_ACCESSDENIED },
        { L"http://none/", E_ACCESSDENIED },
    };

    ResetTools();
    CheckAll(Cases);
    for (int Length = 200; Length < MAX_PATH - 24; Length++)
        Check({ Repeat(L'n', Length), CO_E_APPNOTFOUND });
    for (int Length = MAX_PATH; Length < 300; Length++)
        Check({ Repeat(L'n', Length), HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) });
}

/* A program that is registered has to be there. Its file name goes into the line */
static void TestAppPaths()
{
    static const struct
    {
        PCWSTR Value;
        TEMPLATE_CASE Case;
    } Cases[] =
    {
        { TOOLS L"tool.exe", { L"app /a", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" /a", L"/a" } },
        { TOOLS L"tool.exe", { L"app.exe", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" ", L"" } },
        { TOOLS L"tool.exe", { L"app.com", CO_E_APPNOTFOUND } },
        { TOOLS L"tool", { L"app", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" ", L"" } },
        { L"\"" TOOLS L"other two.exe\"", { L"app", S_OK, TOOLS L"other two.exe", L"\"other two.exe\" ", L"" } },
        { L"  \"" TOOLS L"tool.exe\" ", { L"app", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" ", L"" } },
        { L" " TOOLS L"tool.exe  ", { L"app", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" ", L"" } },
        { TOOLS L"none.exe", { L"app", CO_E_APPNOTFOUND } },
        { TOOLS L"folder.exe", { L"app", CO_E_APPNOTFOUND } },
        { TOOLS L"tool.exe /b", { L"app /a", CO_E_APPNOTFOUND } },
        { L"", { L"app", CO_E_APPNOTFOUND } },
    };

    for (UINT i = 0; i < _countof(Cases); i++)
    {
        ResetTools();
        /* What is in the system folder does not count then */
        HostAdd(SYSTEM L"app.exe");
        HostSet(APP_KEY(L"HKLM", L"app.exe"), L"", Cases[i].Value);
        Check(Cases[i].Case);
    }

    /* A key without a program and a text that is too long for a path */
    ResetTools();
    HostAdd(SYSTEM L"app.exe");
    HostSet(APP_KEY(L"HKLM", L"app.exe"), L"Path", TOOLS);
    Check({ L"app", S_OK, SYSTEM L"app.exe", L"\"app.exe\" ", L"" });
    HostSet(APP_KEY(L"HKLM", L"app.exe"), L"", Repeat(L'n', 300));
    Check({ L"app", S_OK, SYSTEM L"app.exe", L"\"app.exe\" ", L"" });
}

/* What the user registered comes first, but never for a program with the rights of an administrator */
static void TestUserAppPaths()
{
    static const TEMPLATE_CASE Users = { L"app /a", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" /a", L"/a" };
    static const TEMPLATE_CASE Machines = { L"app /a", S_OK, TOOLS L"both.com", L"\"both.com\" /a", L"/a" };
    static const TEMPLATE_CASE Systems = { L"app /a", S_OK, SYSTEM L"app.exe", L"\"app.exe\" /a", L"/a" };
    static const TEMPLATE_CASE None = { L"app /a", CO_E_APPNOTFOUND };
    static const struct
    {
        PCWSTR User, Machine;
        const TEMPLATE_CASE &Limited, &Elevated;
    } Cases[] =
    {
        { TOOLS L"tool.exe", NULL, Users, Systems },
        { NULL, TOOLS L"both.com", Machines, Machines },
        { TOOLS L"tool.exe", TOOLS L"both.com", Users, Machines },
        { TOOLS L"none.exe", TOOLS L"both.com", None, Machines },
        { NULL, NULL, Systems, Systems },
    };

    for (UINT i = 0; i < 2 * _countof(Cases); i++)
    {
        ResetTools();
        HostAdd(SYSTEM L"app.exe");
        HostElevated = i & 1;
        if (Cases[i / 2].User)
            HostSet(APP_KEY(L"HKCU", L"app.exe"), L"", Cases[i / 2].User);
        if (Cases[i / 2].Machine)
            HostSet(APP_KEY(L"HKLM", L"app.exe"), L"", Cases[i / 2].Machine);
        Check(HostElevated ? Cases[i / 2].Elevated : Cases[i / 2].Limited);
    }
}

/* With the policy a name is looked for along the PATH, but what is registered still comes first */
static void TestSearchPath()
{
    static const TEMPLATE_CASE Cases[] =
    {
        { L"found /a", S_OK, L"C:\\searched\\found.exe", L"\"found.exe\" /a", L"/a" },
        { L"found.exe", S_OK, L"C:\\searched\\found.exe", L"\"found.exe\" ", L"" },
        { L"shortcut", S_OK, L"C:\\searched\\shortcut.lnk", L"\"shortcut.lnk\" ", L"" },
        { L"notepad", S_OK, SYSTEM L"notepad.exe", L"\"notepad.exe\" ", L"" },
        { L"app", S_OK, TOOLS L"tool.exe", L"\"tool.exe\" ", L"" },
        { L"none", CO_E_APPNOTFOUND },
    };

    ResetTools();
    HostAdd(L"C:\\searched\\found.exe");
    HostAdd(L"C:\\searched\\shortcut.lnk");
    HostAdd(L"C:\\searched\\app.exe");
    HostSet(APP_KEY(L"HKLM", L"app.exe"), L"", TOOLS L"tool.exe");
    HostSearchPolicy = TRUE;
    CheckAll(Cases);
    HostSearchPolicy = FALSE;
    Check({ L"found", CO_E_APPNOTFOUND });
}

/* The program has to be asked for, the other two texts do not */
static void TestOutputs()
{
    PWSTR Program = NULL, Text = NULL;

    ResetTools();
    HOST_CHECK(SHEvaluateSystemCommandTemplate(L"notepad /a", &Program, NULL, NULL) == S_OK);
    CHECK_TEXT(Program, SYSTEM L"notepad.exe");
    CoTaskMemFree(Program);
    HOST_CHECK(SHEvaluateSystemCommandTemplate(L"notepad /a", &Program, &Text, NULL) == S_OK);
    CHECK_TEXT(Text, L"\"notepad.exe\" /a");
    CoTaskMemFree(Program);
    CoTaskMemFree(Text);
    HOST_CHECK(SHEvaluateSystemCommandTemplate(L"notepad /a", &Program, NULL, &Text) == S_OK);
    CHECK_TEXT(Text, L"/a");
    CoTaskMemFree(Program);
    CoTaskMemFree(Text);
}

/* The two parts that the classes of a file use as well */
static void TestParts()
{
    WCHAR Path[MAX_PATH] = L"notepad", Small[8] = L"notepad";

    ResetTools();
    HOST_CHECK(_PathFindInSystem(Path, _countof(Path)) == S_OK);
    CHECK_TEXT(Path, SYSTEM L"notepad.exe");
    HOST_CHECK(FAILED(_PathFindInSystem(Small, _countof(Small))));
    wcscpy(Path, L"none.dll");
    HOST_CHECK(_PathFindInSystem(Path, _countof(Path)) == CO_E_APPNOTFOUND);
    CHECK_TEXT(Path, L"none.dll");
    HOST_CHECK(_PathCopyExeAndTrimWhiteSpaces(Path, _countof(Path), L" \t a b\t ,c", 7) == S_OK);
    CHECK_TEXT(Path, L"a b");
    HOST_CHECK(_PathCopyExeAndTrimWhiteSpaces(Small, _countof(Small), L"12345678", 8) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "files", TestFiles }, { "blanks", TestBlanks }, { "programfiles", TestProgramFiles }, { "names", TestNames },
        { "apppaths", TestAppPaths }, { "user", TestUserAppPaths }, { "searchpath", TestSearchPath }, { "outputs", TestOutputs },
        { "parts", TestParts },
    };

    return HostRunTests(Tests, Arguments, Values);
}
