/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The exported functions around the request
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define DOCUMENT L"C:\\data\\a b.lntx"

static void ResetClasses()
{
    HostResetWorld();
    HostAdd(DOCUMENT);
    HostSet(L"HKCR\\.exe", L"", L"exefile");
    HostSetVerb(L"exefile", L"open", L"\"%1\" %*");
    HostSetVerb(L"exefile", L"runas", L"\"%1\" %*");
    HostSet(L"HKCR\\.lntx", L"", L"lntfile");
    HostSetVerb(L"lntfile", L"open", PROBE L" [%1] [%*]");
    HostSet(L"HKCR\\lnthttp", L"URL Protocol", L"");
    HostSetVerb(L"lnthttp", L"open", PROBE L" <%1>");
}

/* The structure must have its size, and gets nothing back but the instance and the process */
static void TestStructure()
{
    ResetClasses();

    HOST_REQUEST Small(PROBE);
    Small.cbSize--;
    Small.Run(ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED);

    HOST_REQUEST Request(PROBE, SEE_MASK_NOCLOSEPROCESS);
    HostRunDll = TRUE;
    HostMaximize = TRUE;
    const ULONG Mask = Request.fMask;
    Request.Run();
    HOST_CHECK(Request.fMask == Mask && Request.lpFile && !Request.lpVerb && !Request.lpIDList);
    HOST_CHECK(HostWaits == 1 && HostStart.Show == SW_SHOWMAXIMIZED);

    SHELLEXECUTEINFOA Ansi = { sizeof(Ansi), SEE_MASK_FLAG_NO_UI | SEE_MASK_NOCLOSEPROCESS };
    Ansi.lpFile = "C:\\data\\a b.lntx";
    Ansi.lpVerb = "open";
    Ansi.lpParameters = "one \"two\"";
    Ansi.lpDirectory = "C:\\data";
    Ansi.lpClass = (PCSTR)1;
    Ansi.nShow = SW_HIDE;
    HostResetStart();
    HOST_CHECK(ShellExecuteExA(&Ansi) && Ansi.hInstApp == (HINSTANCE)42 && Ansi.hProcess == (HANDLE)0x100);
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] [one \"two\"]");
    CHECK_TEXT(HostStart.Directory, L"C:\\data");
    HOST_CHECK(HostStart.Show == SW_HIDE);
    Ansi.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_CLASSNAME;
    Ansi.lpClass = "lntfile";
    Ansi.lpFile = "C:\\data";
    HostResetStart();
    HOST_CHECK(ShellExecuteExA(&Ansi));
    CHECK_LINE(L"\"" PROBE L"\" [C:\\data] [one \"two\"]");
    Ansi.cbSize++;
    HOST_CHECK(!ShellExecuteExA(&Ansi) && Ansi.hInstApp == (HINSTANCE)SE_ERR_ACCESSDENIED);
}

static void TestShortForms()
{
    ResetClasses();

    HostResetStart();
    HOST_CHECK(ShellExecuteW((HWND)3, NULL, DOCUMENT, L"one", L"C:\\data", SW_SHOWNA) == (HINSTANCE)42);
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] [one]");
    HOST_CHECK(HostStart.Show == SW_SHOWNA);
    HostResetStart();
    HOST_CHECK(ShellExecuteA(NULL, "open", "C:\\data\\a b.lntx", NULL, NULL, SW_SHOWNA) == (HINSTANCE)42);
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] []");
    HOST_CHECK(ShellExecuteW(NULL, NULL, L"C:\\none.exe", NULL, NULL, SW_SHOW) == (HINSTANCE)SE_ERR_FNF && !HostMessages);
    HOST_CHECK(GetLastError() == ERROR_FILE_NOT_FOUND);
}

static UINT StarterResult;
static CStringA StarterLine;

static UINT WINAPI Starter(LPCSTR Line, UINT Show)
{
    StarterLine = Line;
    return StarterResult;
}

/* A caller with its own function to start programs */
static void TestStarter()
{
    static const struct { UINT Result, Instance; } Cases[] = { { 33, 42 }, { 1000, 42 }, { 2, 2 }, { 5, 5 }, { 0, 8 } };

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        StarterResult = Cases[i].Result;
        HostResetStart();
        const UINT Instance = (UINT)(UINT_PTR)WOWShellExecute(NULL, NULL, "C:\\programs\\probe.exe", NULL, NULL, SW_SHOW, (void *)Starter);
        HOST_CHECK_MSG(Instance == Cases[i].Instance, "result %u became %u", Cases[i].Result, Instance);
        HOST_CHECK(!HostStart.Count && StarterLine == "\"C:\\programs\\probe.exe\" ");
    }
}

static void TestLongForms()
{
    HANDLE Process = (HANDLE)1;

    ResetClasses();
    HostResetStart();
    HOST_CHECK(RealShellExecuteW(NULL, L"open", DOCUMENT, L"one", NULL, NULL, L"title", NULL, SW_SHOWNA, &Process) == (HINSTANCE)42);
    HOST_CHECK(Process == (HANDLE)0x100 && HostStart.Show == SW_SHOWNA);
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] [one]");
    CHECK_TEXT(HostStart.Title, L"title");
    HostResetStart();
    HOST_CHECK(RealShellExecuteA(NULL, NULL, "C:\\data\\a b.lntx", "one", NULL, NULL, "title", NULL, SW_SHOWNA, NULL) == (HINSTANCE)42);
    CHECK_LINE(L"\"" PROBE L"\" [" DOCUMENT L"] [one]");
    CHECK_TEXT(HostStart.Title, L"title");
    HostResetStart();
    HOST_CHECK(RealShellExecuteExW(NULL, NULL, PROBE, NULL, NULL, NULL, NULL, NULL, SW_SHOWNA, NULL, 3) == (HINSTANCE)42);
    HOST_CHECK(HostStart.Flags == (CREATE_SEPARATE_WOW_VDM | CREATE_UNICODE_ENVIRONMENT));
    HostResetStart();
    HOST_CHECK(RealShellExecuteExA(NULL, NULL, "C:\\none.exe", NULL, NULL, NULL, NULL, NULL, SW_SHOWNA, &Process, 1) == (HINSTANCE)SE_ERR_FNF);
    HOST_CHECK(!Process && !HostMessages);

    HostResetStart();
    OpenAs_RunDLLW(NULL, NULL, DOCUMENT, SW_SHOW);
    HOST_CHECK(HostChoices == 1);
    CHECK_TEXT(HostChosenFile, DOCUMENT);
    OpenAs_RunDLLA(NULL, NULL, "C:\\data\\a", SW_SHOW);
    CHECK_TEXT(HostChosenFile, L"C:\\data\\a");
}

/* A whole line, as a user types it */
static void TestCommandLine()
{
    static const struct { PCWSTR Command; DWORD Flags; PCWSTR Line; HRESULT Result; UINT Messages; } Cases[] =
    {
        { PROBE, 0, L"\"" PROBE L"\" " },
        { PROBE L" one  \"two\" ", 0, L"\"" PROBE L"\" one  \"two\" " },
        { L"  " PROBE L" one", SECL_NO_UI, NULL, (HRESULT)CO_E_APPNOTFOUND },
        { L"  " PROBE L" one", SECL_NO_UI | SECL_ALLOW_NONEXE, NULL, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) },
        { L"\"" PROBE L"\" one", 0, L"\"" PROBE L"\" one" },
        { L"cmd /c one", 0, L"\"C:\\Windows\\System32\\cmd.exe\" /c one" },
        { L"lnthttp://example.org/a b", 0, L"\"" PROBE L"\" <lnthttp://example.org/a b>" },
        { DOCUMENT, SECL_ALLOW_NONEXE, L"\"" PROBE L"\" [" DOCUMENT L"] []" },
        { L"a b.lntx", SECL_ALLOW_NONEXE, L"\"" PROBE L"\" [" DOCUMENT L"] []" },
        { L"c.lntx one two", SECL_ALLOW_NONEXE, L"\"" PROBE L"\" [C:\\data\\c.lntx] [one two]" },
        { L"%Data%\\c.lntx", SECL_ALLOW_NONEXE, L"\"" PROBE L"\" [C:\\data\\c.lntx] []" },
        { PROBE L" one", SECL_RUNAS | SECL_NO_UI, L"\"" PROBE L"\" one" },
        { L"none one", 0, NULL, (HRESULT)CO_E_APPNOTFOUND },
        { L"none one", SECL_NO_UI, NULL },
        { L"none one", SECL_NO_UI | SECL_ALLOW_NONEXE, NULL, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) },
        { L"none one", SECL_ALLOW_NONEXE, NULL, HRESULT_FROM_WIN32(ERROR_CANCELLED), 1 },
    };

    ResetClasses();
    HostAdd(L"C:\\data\\c.lntx");
    HostElevated = TRUE;
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HRESULT hr;

        HostResetStart();
        hr = ShellExecCmdLine(NULL, Cases[i].Command, L"C:\\data", SW_SHOWNA, NULL, Cases[i].Flags);
        HOST_CHECK_MSG(Cases[i].Line ? hr == S_OK : FAILED(hr) && (!Cases[i].Result || hr == Cases[i].Result), "case %u: %#x", i, hr);
        HOST_CHECK_MSG(HostMessages == Cases[i].Messages, "case %u: %u messages", i, HostMessages);
        if (Cases[i].Line)
        {
            CHECK_LINE(Cases[i].Line);
            CHECK_TEXT(HostStart.Directory, L"C:\\data");
            HOST_CHECK(HostStart.Show == SW_SHOWNA);
        }
        else
        {
            HOST_CHECK(!HostStart.Count);
        }
    }

    const CStringW Long = Repeat(L'l', 20000);
    HostResetStart();
    HOST_CHECK(ShellExecCmdLine(NULL, PROBE L" " + Long, NULL, SW_SHOWNA, NULL, 0) == S_OK);
    CHECK_LINE(L"\"" PROBE L"\" " + Long);
}

/* The path at the start of a command. Quotes, where they are asked for, bring the arguments along */
static void TestCommandPath()
{
    static const struct { PCWSTR Command; DWORD Flags; PCWSTR Result; } Cases[] =
    {
        { PROBE, 0, PROBE },
        { PROBE L" one", 0, PROBE },
        { PROBE L" one", PPCF_ADDARGUMENTS, PROBE L" one" },
        { L"\"" PROBE L"\" one", 0, PROBE },
        { L"\"" PROBE L"\"one", PPCF_ADDARGUMENTS, PROBE L"one" },
        { L"\"" PROBE, 0, PROBE },
        { DOCUMENT L" one", 0, DOCUMENT },
        { DOCUMENT L" one", PPCF_ADDQUOTES, L"\"" DOCUMENT L"\" one" },
        { DOCUMENT L" one", PPCF_ADDARGUMENTS, L"\"" DOCUMENT L"\" one" },
        { PROBE L" one", PPCF_ADDQUOTES, PROBE L" one" },
        { DOCUMENT L" one", PPCF_INCLUDEARGS, DOCUMENT L" one" },
        { L"C:\\data\\x y z", 0, L"C:\\data\\x" },
        { L"C:\\data\\x y z", PPCF_NODIRECTORIES, L"C:\\data\\x y" },
        { L"C:\\data\\x y z", PPCF_LONGESTPOSSIBLE, L"C:\\data\\x y" },
        { L"C:\\data\\x y  z", PPCF_LONGESTPOSSIBLE | PPCF_ADDARGUMENTS, L"\"C:\\data\\x y\"  z" },
        { L"cmd /c", 0, L"C:\\Windows\\System32\\cmd.exe" },
        { L"cmd /c", PPCF_FORCEQUALIFY | PPCF_ADDARGUMENTS, L"C:\\Windows\\System32\\cmd.exe /c" },
        { L"none one", 0, NULL },
        { L"C:\\none", 0, NULL },
        { L"\"none\" one", 0, NULL },
        { L"", 0, NULL },
        { NULL, 0, NULL },
    };
    WCHAR Text[MAX_PATH];

    ResetClasses();
    HostAdd(L"C:\\data\\x", FILE_ATTRIBUTE_DIRECTORY);
    HostAdd(L"C:\\data\\x y");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        const LONG Expected = Cases[i].Result ? (LONG)wcslen(Cases[i].Result) + 1 : -1;

        Text[0] = 0;
        LONG Size = PathProcessCommandW(Cases[i].Command, Text, _countof(Text), Cases[i].Flags);
        HOST_CHECK_MSG(Size == Expected, "case %u: %d instead of %d", i, Size, Expected);
        HOST_CHECK(PathProcessCommandW(Cases[i].Command, NULL, 0, Cases[i].Flags) == Expected);
        if (Expected == -1)
            continue;
        CHECK_TEXT(Text, Cases[i].Result);
        HOST_CHECK(PathProcessCommandW(Cases[i].Command, Text, Expected, Cases[i].Flags) == Expected);
        HOST_CHECK(PathProcessCommandW(Cases[i].Command, Text, Expected - 1, Cases[i].Flags) == -1);
    }

    HOST_CHECK(PathProcessCommandW(Repeat(L'l', 5000), Text, _countof(Text), 0) == -1);
    HOST_CHECK(PathProcessCommandW(L"\"" + Repeat(L'l', 5000) + L"\"", Text, _countof(Text), 0) == -1);
}

/* The code with which the calling program ended */
static UINT RunFailing(PCWSTR Command)
{
    HostResetStart();
    HostStartError = ERROR_BAD_EXE_FORMAT;
    try
    {
        ShellExec_RunDLLW(NULL, NULL, Command, SW_SHOWNA);
    }
    catch (const HOST_EXIT &Exit)
    {
        return Exit.Code;
    }
    return ERROR_SUCCESS;
}

static void TestRunDll()
{
    static const struct { PCWSTR Command, Line; ULONG Waits; } Cases[] =
    {
        { PROBE L" one two", L"\"" PROBE L"\" one two" },
        { L"\"" DOCUMENT L"\" one", L"\"" PROBE L"\" [" DOCUMENT L"] [one]" },
        { DOCUMENT L" one", L"\"" PROBE L"\" [" DOCUMENT L"] [one]" },
        { L"?0x02000000?" PROBE L" one", L"\"" PROBE L"\" one", 1 },
        { L"lnthttp:page", L"\"" PROBE L"\" <lnthttp:page>" },
    };

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HostResetStart();
        ShellExec_RunDLLW(NULL, NULL, Cases[i].Command, SW_SHOWNA);
        CHECK_LINE(Cases[i].Line);
        HOST_CHECK(HostWaits == Cases[i].Waits && HostStart.Show == SW_SHOWNA);
    }
    HostResetStart();
    ShellExec_RunDLLA(NULL, NULL, "C:\\programs\\probe.exe one", SW_SHOWNA);
    CHECK_LINE(L"\"" PROBE L"\" one");

    /* The host program of the function tells the error of the start by its exit code */
    HOST_CHECK(RunFailing(PROBE) == ERROR_SUCCESS && HostMessages == 1);
    HostRunDll = TRUE;
    HOST_CHECK(RunFailing(PROBE) == ERROR_CANCELLED && HostMessages == 1);
    HostResetStart();
    ShellExec_RunDLLW(NULL, NULL, L"", SW_SHOWNA);
    HOST_CHECK(!HostStart.Count);
}

static void TestFindProgram()
{
    static const struct { PCWSTR File, Directory; UINT Instance; PCWSTR Program; } Cases[] =
    {
        { PROBE, NULL, 42, PROBE },
        { L"probe.exe", L"C:\\programs", 42, PROBE },
        { L"cmd", NULL, 42, L"C:\\Windows\\System32\\cmd.exe" },
        { L"\"" DOCUMENT L"\"", NULL, 42, PROBE },
        { L"a b.lntx", L"C:\\data", 42, PROBE },
        { L"a b.lntx", L"C:\\programs", SE_ERR_FNF, L"" },
        { L"C:\\data\\a.txt", NULL, SE_ERR_NOASSOC, L"" },
        { L"C:\\data", NULL, SE_ERR_NOASSOC, L"" },
        { L"", NULL, SE_ERR_NOASSOC, L"" },
        { L"none", NULL, SE_ERR_FNF, L"" },
        { L"http://example.org", NULL, SE_ERR_FNF, L"" },
        { NULL, NULL, SE_ERR_FNF, L"" },
    };
    WCHAR Program[MAX_PATH];
    CHAR Ansi[MAX_PATH];

    ResetClasses();
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        wcscpy(Program, L"old");
        const UINT Instance = (UINT)(UINT_PTR)FindExecutableW(Cases[i].File, Cases[i].Directory, Program);
        HOST_CHECK_MSG(Instance == Cases[i].Instance, "case %u: %u instead of %u", i, Instance, Cases[i].Instance);
        CHECK_TEXT(Program, Cases[i].Program);

        const CStringA File(Cases[i].File), Directory(Cases[i].Directory);
        strcpy(Ansi, "old");
        const UINT Second = (UINT)(UINT_PTR)FindExecutableA(Cases[i].File ? (PCSTR)File : NULL, Cases[i].Directory ? (PCSTR)Directory : NULL, Ansi);
        HOST_CHECK(Second == Instance);
        CHECK_TEXT(CStringW(Ansi), Cases[i].Program);
    }

    HOST_CHECK(FindExecutableW(Repeat(L'l', 5000), NULL, Program) == (HINSTANCE)SE_ERR_FNF);
    HOST_CHECK(FindExecutableW(PROBE, Repeat(L'l', 5000), Program) == (HINSTANCE)SE_ERR_FNF);
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "structure", TestStructure }, { "short", TestShortForms }, { "starter", TestStarter }, { "long", TestLongForms },
        { "line", TestCommandLine }, { "path", TestCommandPath }, { "rundll", TestRunDll }, { "find", TestFindProgram },
    };

    return HostRunTests(Tests, Arguments, Values);
}
