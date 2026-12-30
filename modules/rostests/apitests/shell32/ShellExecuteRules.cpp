/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which program ShellExecuteEx starts, what the program gets, and what a caller hears of a failure
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shelltest.h"
#include <strsafe.h>
#include <shellutils.h>
#include <undocshell.h>

#define CLASSES L"Software\\Classes\\"
#define APP_PATHS L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\"
#define CHILD L"ShellExecuteRules child"
#define RUNNER L"ShellExecuteRules runner "

/* The child sets it when the report is complete, for callers that get no process */
#define DONE_EVENT L"Local\\ShellExecuteRules done"

typedef HRESULT (WINAPI *COMMAND_LINE_FUNCTION)(HWND, LPCWSTR, LPCWSTR, int, LPVOID, DWORD);

/* What the started program saw of itself */
struct CHILD_REPORT
{
    DWORD Length, Flags;
    WORD Show;
    WCHAR Directory[MAX_PATH], Title[MAX_PATH], Path[4096], Line[33000];
};

/* What ShellExecuteEx said in another process */
struct OUTCOME
{
    BOOL Done, Process;
    DWORD Error;
    INT_PTR Instance;
};

static WCHAR Self[MAX_PATH], TestFolder[MAX_PATH], Document[MAX_PATH], ReportFile[MAX_PATH], OutcomeFile[MAX_PATH];
static CHILD_REPORT Report;
static WCHAR Long[40001];

static void WriteFileText(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Done;

    ok(File != INVALID_HANDLE_VALUE, "%S: error %lu\n", Path, GetLastError());
    WriteFile(File, Data, Size, &Done, NULL);
    CloseHandle(File);
}

static BOOL RunAsChild(void)
{
    STARTUPINFOW Info;
    PCWSTR Line = GetCommandLineW();
    HANDLE Done;

    if (!wcsstr(Line, CHILD))
        return FALSE;
    GetStartupInfoW(&Info);
    Report.Length = (DWORD)wcslen(Line);
    Report.Flags = Info.dwFlags;
    Report.Show = Info.wShowWindow;
    GetCurrentDirectoryW(_countof(Report.Directory), Report.Directory);
    StringCchCopyW(Report.Title, _countof(Report.Title), Info.lpTitle ? Info.lpTitle : L"");
    GetEnvironmentVariableW(L"PATH", Report.Path, _countof(Report.Path));
    StringCchCopyW(Report.Line, _countof(Report.Line), Line);
    WriteFileText(ReportFile, &Report, sizeof(Report));
    Done = OpenEventW(EVENT_MODIFY_STATE, FALSE, DONE_EVENT);
    if (Done)
    {
        SetEvent(Done);
        CloseHandle(Done);
    }
    return TRUE;
}

static BOOL ReadResult(PCWSTR Path, void *Data, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Done = 0;

    ZeroMemory(Data, Size);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Data, Size, &Done, NULL);
    CloseHandle(File);
    return Done == Size;
}

static BOOL ReadReport(void)
{
    return ReadResult(ReportFile, &Report, sizeof(Report));
}

static void SetText(PCWSTR Root, PCWSTR Name, PCWSTR SubKey, PCWSTR Value, PCWSTR Text, DWORD Type = REG_SZ,
                    HKEY Hive = HKEY_LOCAL_MACHINE)
{
    WCHAR Key[600];

    StringCchPrintfW(Key, _countof(Key), L"%s%s%s", Root, Name, SubKey);
    ok_long(RegSetKeyValueW(Hive, Key, Value, Type, Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR)), ERROR_SUCCESS);
}

static void Drop(PCWSTR Root, PCWSTR Name, HKEY Hive = HKEY_LOCAL_MACHINE)
{
    WCHAR Key[600];

    StringCchPrintfW(Key, _countof(Key), L"%s%s", Root, Name);
    RegDeleteTreeW(Hive, Key);
}

/* The command that starts this program again */
static void SetCommand(PCWSTR Class, PCWSTR Verb, PCWSTR Arguments)
{
    WCHAR SubKey[300], Command[1000];

    StringCchPrintfW(SubKey, _countof(SubKey), L"\\shell\\%s\\command", Verb);
    StringCchPrintfW(Command, _countof(Command), L"\"%s\" " CHILD L" %s", Self, Arguments);
    SetText(CLASSES, Class, SubKey, NULL, Command);
}

struct REQUEST : SHELLEXECUTEINFOW
{
    REQUEST(PCWSTR File, PCWSTR Verb = NULL, ULONG Mask = 0)
    {
        ZeroMemory(static_cast<SHELLEXECUTEINFOW *>(this), sizeof(SHELLEXECUTEINFOW));
        cbSize = sizeof(SHELLEXECUTEINFOW);
        fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | Mask;
        lpFile = File;
        lpVerb = Verb;
        nShow = SW_SHOWNORMAL;
    }
};

/* The arguments that a start has to bring to the program, after the part that marks a child */
static void ExpectStart(int Line, REQUEST &Request, PCWSTR Arguments)
{
    WCHAR GotStart[200], Expected[200];
    PCWSTR Got;
    BOOL Done;

    DeleteFileW(ReportFile);
    SetLastError(0xdeadbeef);
    Done = ShellExecuteExW(&Request);
    ok_(__FILE__, Line)(Done, "not started, error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Request.hInstApp == (HINSTANCE)42, "hInstApp %Id\n", (INT_PTR)Request.hInstApp);
    ok_(__FILE__, Line)(Request.hProcess != NULL, "no process\n");
    if (!Request.hProcess)
        return;
    WaitForSingleObject(Request.hProcess, 20000);
    CloseHandle(Request.hProcess);
    Request.hProcess = NULL;
    Done = ReadReport();
    ok_(__FILE__, Line)(Done, "no report\n");
    Got = wcsstr(Report.Line, CHILD);
    Got = Got ? Got + wcslen(CHILD) : L"(none)";
    Got += *Got == L' ';
    Done = !wcscmp(Got, Arguments);
    StringCchCopyW(GotStart, _countof(GotStart), Got);
    StringCchCopyW(Expected, _countof(Expected), Arguments);
    ok_(__FILE__, Line)(Done, "arguments %S (%u), not %S (%u)\n", GotStart, (UINT)wcslen(Got), Expected, (UINT)wcslen(Arguments));
}

static void ExpectFailure(int Line, REQUEST &Request, DWORD Error, INT_PTR Instance)
{
    BOOL Done;

    DeleteFileW(ReportFile);
    SetLastError(0xdeadbeef);
    Done = ShellExecuteExW(&Request);
    ok_(__FILE__, Line)(!Done, "started\n");
    ok_(__FILE__, Line)(GetLastError() == Error, "error %lu, not %lu\n", GetLastError(), Error);
    ok_(__FILE__, Line)(Request.hInstApp == (HINSTANCE)Instance, "hInstApp %Id, not %Id\n", (INT_PTR)Request.hInstApp, Instance);
    ok_(__FILE__, Line)(!Request.hProcess, "a process\n");
    if (Request.hProcess)
    {
        WaitForSingleObject(Request.hProcess, 20000);
        CloseHandle(Request.hProcess);
    }
}

/* The other side of RunElsewhere */
static BOOL RunAsRunner(void)
{
    PWSTR File = wcsstr(GetCommandLineW(), RUNNER);
    OUTCOME Outcome;

    if (!File)
        return FALSE;
    CoInitialize(NULL);

    REQUEST Request(NULL);
    Request.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | wcstoul(File + wcslen(RUNNER), &File, 10);
    Request.lpFile = File + 1;
    Request.lpParameters = CHILD L" elsewhere";
    SetLastError(0xdeadbeef);
    Outcome.Done = ShellExecuteExW(&Request);
    Outcome.Error = GetLastError();
    Outcome.Instance = (INT_PTR)Request.hInstApp;
    Outcome.Process = Request.hProcess != NULL;
    if (Request.hProcess)
    {
        WaitForSingleObject(Request.hProcess, 20000);
        CloseHandle(Request.hProcess);
    }
    WriteFileText(OutcomeFile, &Outcome, sizeof(Outcome));
    CoUninitialize();
    return TRUE;
}

/* For a start that may never come back, or that needs another token */
static BOOL RunElsewhere(HANDLE Token, PCWSTR File, ULONG Mask, OUTCOME *Outcome)
{
    STARTUPINFOW Info = { sizeof(Info) };
    PROCESS_INFORMATION Process;
    WCHAR Line[1000];
    DWORD Code = 0;
    BOOL Done;

    DeleteFileW(ReportFile);
    DeleteFileW(OutcomeFile);
    ZeroMemory(Outcome, sizeof(*Outcome));
    StringCchPrintfW(Line, _countof(Line), L"\"%s\" " RUNNER L"%lu %s", Self, Mask, File);
    Done = Token ? CreateProcessAsUserW(Token, Self, Line, NULL, NULL, FALSE, 0, NULL, NULL, &Info, &Process)
                 : CreateProcessW(Self, Line, NULL, NULL, FALSE, 0, NULL, NULL, &Info, &Process);
    ok(Done, "%S: no process, error %lu\n", File, GetLastError());
    if (!Done)
        return FALSE;
    Done = WaitForSingleObject(Process.hProcess, 30000) == WAIT_OBJECT_0;
    ok(Done, "%S, mask %lx: does not end\n", File, Mask);
    if (!Done)
    {
        TerminateProcess(Process.hProcess, 1);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    if (!Done)
        return FALSE;
    Done = ReadResult(OutcomeFile, Outcome, sizeof(*Outcome));
    ok(Done, "%S, mask %lx: ended with %lx\n", File, Mask, Code);
    DeleteFileW(OutcomeFile);
    return Done;
}

#define EXPECT_START(Request, Arguments) ExpectStart(__LINE__, Request, Arguments)
#define EXPECT_FAILURE(Request, Error, Instance) ExpectFailure(__LINE__, Request, Error, Instance)

static PCWSTR Fill(UINT Length)
{
    for (UINT i = 0; i < Length; i++)
        Long[i] = L'A' + i % 26;
    Long[Length] = 0;
    return Long;
}

/* A verb that is not there is an error, however the class is given */
static void TestVerbs(void)
{
    static const PCWSTR Missing[] = { L"none", L"empty", L"novalue", L"nocommand" };
    WCHAR First[MAX_PATH + 20], Second[MAX_PATH + 20];
    HKEY Key = NULL;

    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"[%1] [%*]");
    SetCommand(L"lntrule", L"other", L"other [%1]");
    SetText(CLASSES, L"lntrule", L"\\shell\\empty\\command", NULL, L"");
    SetText(CLASSES, L"lntrule", L"\\shell\\novalue\\command", L"Other", L"cmd.exe");
    SetText(CLASSES, L"lntrule", L"\\shell\\nocommand", NULL, L"No command");
    ok_long(RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASSES L"lntrule", 0, KEY_READ, &Key), ERROR_SUCCESS);
    StringCchPrintfW(First, _countof(First), L"[%s] []", Document);
    StringCchPrintfW(Second, _countof(Second), L"other [%s]", Document);

    for (UINT Way = 0; Way < 3; Way++)
    {
        REQUEST Request(Document, NULL, Way == 1 ? SEE_MASK_CLASSNAME : Way == 2 ? SEE_MASK_CLASSKEY : 0);

        Request.lpClass = Way == 1 ? L"lntrule" : NULL;
        Request.hkeyClass = Key;
        EXPECT_START(Request, First);
        Request.lpVerb = L"";
        EXPECT_START(Request, First);
        Request.lpVerb = L"OPEN";
        EXPECT_START(Request, First);
        Request.lpVerb = L"other";
        EXPECT_START(Request, Second);
        for (UINT i = 0; i < _countof(Missing); i++)
        {
            Request.lpVerb = Missing[i];
            EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        }
        Request.lpVerb = Fill(300);
        EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        Request.lpVerb = Fill(5000);
        EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    }

    /* The default verb: the one the class names, "open", the first one */
    SetText(CLASSES, L"lntrule", L"\\shell", NULL, L"other");
    REQUEST Default(Document);
    EXPECT_START(Default, Second);
    SetText(CLASSES, L"lntrule", L"\\shell", NULL, L"");
    EXPECT_START(Default, First);
    RegCloseKey(Key);
    Drop(CLASSES, L"lntrule");
    SetCommand(L"lntrule", L"zwei", L"zwei");
    SetCommand(L"lntrule", L"drei", L"drei");
    EXPECT_START(Default, L"drei");
    Default.lpVerb = L"open";
    EXPECT_FAILURE(Default, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    Drop(CLASSES, L"lntrule");
}

static void TestClasses(void)
{
    static const UINT Lengths[] = { 5, 255, 256, 1023, 1024, 5000 };
    WCHAR Plain[MAX_PATH + 20], Missing[MAX_PATH], Address[] = L"lntaddress:a b";
    REQUEST Request(Document, NULL, SEE_MASK_CLASSNAME);
    HKEY Key = NULL;

    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetText(CLASSES, L"lntnoshell", L"", NULL, L"No shell key");
    SetCommand(L"lntrule", L"open", L"[%1]");
    StringCchPrintfW(Plain, _countof(Plain), L"[%s]", Document);

    Request.lpClass = L".lntrule";
    EXPECT_START(Request, Plain);
    Request.lpClass = L"lntnoshell";
    EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        Request.lpClass = Fill(Lengths[i]);
        EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    }
    Request.lpClass = L"";
    EXPECT_FAILURE(Request, ERROR_INVALID_PARAMETER, SE_ERR_ACCESSDENIED);
    Request.lpClass = NULL;
    EXPECT_FAILURE(Request, ERROR_INVALID_PARAMETER, SE_ERR_ACCESSDENIED);

    /* The key of an extension is no class */
    ok_long(RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASSES L".lntrule", 0, KEY_READ, &Key), ERROR_SUCCESS);
    Request.fMask |= SEE_MASK_CLASSKEY;
    Request.hkeyClass = Key;
    EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    Request.fMask &= ~(SEE_MASK_CLASSKEY & ~SEE_MASK_CLASSNAME);
    RegCloseKey(Key);

    /* A file has to be there, an address does not */
    Request.lpClass = L"lntrule";
    StringCchPrintfW(Missing, _countof(Missing), L"%s\\none.lntrule", TestFolder);
    Request.lpFile = Missing;
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    Request.lpFile = Address;
    StringCchPrintfW(Plain, _countof(Plain), L"[%s]", Address);
    EXPECT_START(Request, Plain);
    Request.lpFile = L"";
    Request.lpDirectory = TestFolder;
    StringCchPrintfW(Plain, _countof(Plain), L"[%s]", TestFolder);
    EXPECT_START(Request, Plain);
    Request.lpFile = NULL;
    EXPECT_START(Request, Plain);

    /* An extension can have the command itself */
    Drop(CLASSES, L".lntrule");
    SetCommand(L".lntrule", L"open", L"extension [%1]");
    REQUEST Own(Document);
    StringCchPrintfW(Plain, _countof(Plain), L"extension [%s]", Document);
    EXPECT_START(Own, Plain);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
    Drop(CLASSES, L"lntnoshell");
}

static void TestLengths(void)
{
    static const UINT Commands[] = { 200, 255, 256, 257, 1000, 1022, 1023, 1024, 1025, 5000, 32000 };
    static const UINT Parameters[] = { 1000, 1023, 1024, 1025, 2048, 32000 };
    PWSTR Command = new WCHAR[33000];
    HKEY Key = NULL;

    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"%*");
    ok_long(RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASSES L"lntrule", 0, KEY_READ, &Key), ERROR_SUCCESS);
    for (UINT Way = 0; Way < 3; Way++)
    {
        REQUEST Request(Document, NULL, Way == 1 ? SEE_MASK_CLASSNAME : Way == 2 ? SEE_MASK_CLASSKEY : 0);

        Request.lpClass = Way == 1 ? L"lntrule" : NULL;
        Request.hkeyClass = Key;
        SetCommand(L"lntrule", L"open", L"%*");
        for (UINT i = 0; i < _countof(Parameters); i++)
        {
            Request.lpParameters = Fill(Parameters[i]);
            EXPECT_START(Request, Long);
        }
        Request.lpParameters = Fill(33000);
        EXPECT_FAILURE(Request, ERROR_FILENAME_EXCED_RANGE, SE_ERR_ACCESSDENIED);
        Request.lpParameters = NULL;
        for (UINT i = 0; i < _countof(Commands); i++)
        {
            StringCchPrintfW(Command, 33000, L"\"%s\" " CHILD L" ", Self);
            StringCchCatW(Command, 33000, Fill(Commands[i] - (UINT)wcslen(Command)));
            SetText(CLASSES, L"lntrule", L"\\shell\\open\\command", NULL, Command);
            EXPECT_START(Request, Long);
            ok(Report.Length == Commands[i], "way %u: %lu characters, not %u\n", Way, Report.Length, Commands[i]);
        }
    }
    RegCloseKey(Key);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
    delete[] Command;
}

static void TestPlaceholders(void)
{
    static const struct { PCWSTR Template, Parameters, Expected; } Tests[] =
    {
        { L"%% %%%", L"", L"% %" },
        { L"%S %s %H %h", L"", L"7 7 0 0" },
        { L"%a%B%-%:%u%", L"", L"aB-:" },
        { L"%~ %~0 %~1 %~x %~", L"a b", L"%~ %~0 %~1 %~x %~" },
        { L"[%*%*]", L" a  b ", L"[ a  b  a  b ]" },
        { L"[%2|%3|%4|%9] [%~2|%~3|%~4|%~9]", L"a  \"b c\" d", L"[a|b c|d|] [a  \"b c\" d|  \"b c\" d| d|]" },
        { L"[%2|%3|%4] [%~2|%~3|%~4]", L" a\tb", L"[a\tb||] [ a\tb||]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"a\"b c\"d", L"[a|b|c] [b c\"d| c\"d]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"\"a b\"c d", L"[a b|c|d] [c d| d]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"\"a \"\"b\"\"\" c", L"[a \"b\"|c|] [ c|]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"\"\" x\"\" y", L"[|x\"|y] [ x\"\" y| y]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"\"a\\\"b\" c", L"[a\\|b|c] [b\" c| c]" },
        { L"[%2|%3|%4] [%~2|%~3]", L"\"never closed", L"[||] [\"never closed|]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"a \"never closed", L"[a||] [ \"never closed|]" },
        { L"[%9]", L"1 2 3 4 5 6 7 8 9", L"[8]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"\"a b\"\" c d", L"[a b\"||] [|]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"x \"\"\"\" y", L"[x|\"|y] [ \"\"\"\" y| y]" },
        { L"[%2|%3|%4] [%~3|%~4]", L"a\"\"\"b\" c", L"[a\"|b|c] [b\" c| c]" },
    };
    WCHAR Expected[MAX_PATH * 4];
    REQUEST Request(Document);

    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    Request.nShow = SW_SHOWMINNOACTIVE;
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        SetCommand(L"lntrule", L"open", Tests[i].Template);
        Request.lpParameters = Tests[i].Parameters;
        trace("%S\n", Tests[i].Template);
        EXPECT_START(Request, Tests[i].Expected);
    }
    Request.lpDirectory = TestFolder;
    SetCommand(L"lntrule", L"open", L"%1|%0|%L|%l|%D|%d|%V|%v|%W|%w");
    StringCchPrintfW(Expected, _countof(Expected), L"%s|%s|%s|%s|%s|%s|%s|%s|%s|%s", Document, Document, Document, Document,
                     Document, Document, Document, Document, TestFolder, TestFolder);
    EXPECT_START(Request, Expected);

    /* Variables in the parameters stay, with the flag too */
    SetCommand(L"lntrule", L"open", L"%*");
    Request.lpParameters = L"%SystemRoot%";
    EXPECT_START(Request, L"%SystemRoot%");
    Request.fMask |= SEE_MASK_DOENVSUBST;
    EXPECT_START(Request, L"%SystemRoot%");

    /* The item list is shared memory: its handle and the process that has it */
    SetCommand(L"lntrule", L"open", L"%I");
    ShellExecuteExW(&Request);
    WaitForSingleObject(Request.hProcess, 20000);
    CloseHandle(Request.hProcess);
    ok(ReadReport(), "no report\n");
    {
        PCWSTR List = wcsrchr(Report.Line, L' ');
        PCWSTR Owner = List ? wcsrchr(List, L':') : NULL;

        ok(List && List[1] == L':' && wcstol(List + 2, NULL, 10) != 0, "list %S\n", List);
        ok(Owner && wcstoul(Owner + 1, NULL, 10) == GetCurrentProcessId(), "owner %S\n", Owner);
    }
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

static void TestPrograms(void)
{
    WCHAR Text[MAX_PATH + 80], Bad[MAX_PATH];
    HANDLE Locked;

    REQUEST Request(Self);
    Request.lpParameters = CHILD L" one";
    EXPECT_START(Request, L"one");
    ok_long(Report.Flags & STARTF_USESHOWWINDOW, STARTF_USESHOWWINDOW);
    Request.lpVerb = L"open";
    Request.nShow = SW_SHOWMINNOACTIVE;
    EXPECT_START(Request, L"one");
    ok_int(Report.Show, SW_SHOWMINNOACTIVE);
    Request.lpVerb = L"lntnone";
    EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    Request.lpVerb = NULL;
    Request.lpParameters = Fill(33000);
    EXPECT_FAILURE(Request, ERROR_FILENAME_EXCED_RANGE, SE_ERR_ACCESSDENIED);

    /* Arguments are no part of the file name */
    StringCchPrintfW(Text, _countof(Text), L"%s " CHILD, Self);
    REQUEST Arguments(Text);
    EXPECT_FAILURE(Arguments, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    StringCchPrintfW(Text, _countof(Text), L"\"%s\" " CHILD, Self);
    EXPECT_FAILURE(Arguments, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    StringCchPrintfW(Text, _countof(Text), L"\"%s\"", Self);
    Arguments.lpParameters = CHILD L" quoted";
    EXPECT_START(Arguments, L"quoted");
    StringCchPrintfW(Text, _countof(Text), L"%s. ", Self);
    EXPECT_START(Arguments, L"quoted");

    /* No program, and one that nobody may read */
    StringCchPrintfW(Bad, _countof(Bad), L"%s\\bad.exe", TestFolder);
    REQUEST Failure(Bad);
    EXPECT_FAILURE(Failure, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    WriteFileText(Bad, "", 0);
    EXPECT_FAILURE(Failure, ERROR_BAD_EXE_FORMAT, SE_ERR_ACCESSDENIED);
    Locked = CreateFileW(Bad, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    EXPECT_FAILURE(Failure, ERROR_SHARING_VIOLATION, SE_ERR_SHARE);
    CloseHandle(Locked);
    DeleteFileW(Bad);
    StringCchPrintfW(Bad, _countof(Bad), L"%s\\none\\bad.exe", TestFolder);
    EXPECT_FAILURE(Failure, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    for (WCHAR Drive = L'D'; Drive <= L'Z'; Drive++)
    {
        StringCchPrintfW(Bad, _countof(Bad), L"%c:\\", Drive);
        if (GetDriveTypeW(Bad) != DRIVE_NO_ROOT_DIR)
            continue;
        EXPECT_FAILURE(Failure, ERROR_INVALID_DRIVE, SE_ERR_ACCESSDENIED);
        StringCchCatW(Bad, _countof(Bad), L"a.exe");
        EXPECT_FAILURE(Failure, ERROR_INVALID_DRIVE, SE_ERR_ACCESSDENIED);
        break;
    }
    Failure.lpFile = Fill(5000);
    EXPECT_FAILURE(Failure, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
}

static void TestDirectories(void)
{
    WCHAR Old[MAX_PATH], Root[MAX_PATH], Missing[MAX_PATH], Expected[MAX_PATH + 20];
    REQUEST Request(L"a b.lntrule");

    GetCurrentDirectoryW(_countof(Old), Old);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"[%1]");
    StringCchPrintfW(Expected, _countof(Expected), L"[%s]", Document);
    StringCchCopyW(Root, _countof(Root), TestFolder);
    PathStripToRootW(Root);

    /* A name is looked up in the directory of the caller, and only without one in the current directory */
    SetCurrentDirectoryW(Root);
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    Request.lpDirectory = TestFolder;
    EXPECT_START(Request, Expected);
    ok_wstr(Report.Directory, TestFolder);
    SetCurrentDirectoryW(TestFolder);
    Request.lpDirectory = NULL;
    EXPECT_START(Request, Expected);
    ok_wstr(Report.Directory, TestFolder);
    Request.lpDirectory = Root;
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);

    /* A directory that is not there gives way to the root of its drive, one with a variable needs the flag */
    REQUEST Other(Self);
    Other.lpParameters = CHILD;
    Other.lpDirectory = Missing;
    StringCchPrintfW(Missing, _countof(Missing), L"%slntnone\\none", Root);
    EXPECT_START(Other, L"");
    ok_wstr(Report.Directory, Root);
    Other.lpDirectory = L"%SystemRoot%";
    EXPECT_START(Other, L"");
    ok_wstr(Report.Directory, TestFolder);
    Other.fMask |= SEE_MASK_DOENVSUBST;
    EXPECT_START(Other, L"");
    GetWindowsDirectoryW(Missing, _countof(Missing));
    ok(!_wcsicmp(Report.Directory, Missing), "directory %S\n", Report.Directory);

    SetCurrentDirectoryW(Old);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

static void TestAppPaths(void)
{
    WCHAR Text[MAX_PATH + 40], Path[4096];
    REQUEST Request(L"lntapp");

    Request.lpParameters = CHILD L" app";
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    SetText(APP_PATHS, L"lntapp.exe", L"", NULL, Self);
    EXPECT_START(Request, L"app");
    Request.lpFile = L"LNTAPP.EXE";
    EXPECT_START(Request, L"app");
    Request.lpFile = L"sub\\lntapp.exe";
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    Request.lpFile = L"\"lntapp.exe\"";
    EXPECT_START(Request, L"app");
    Request.lpVerb = L"lntnone";
    EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    Request.lpVerb = NULL;
    StringCchPrintfW(Text, _countof(Text), L"\"%s\"", Self);
    SetText(APP_PATHS, L"lntapp.exe", L"", NULL, Text);
    EXPECT_START(Request, L"app");
    SetEnvironmentVariableW(L"LNTSELF", Self);
    SetText(APP_PATHS, L"lntapp.exe", L"", NULL, L"%LNTSELF%", REG_EXPAND_SZ);
    EXPECT_START(Request, L"app");
    SetText(APP_PATHS, L"lntapp.exe", L"", NULL, L"%LNTSELF%");
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
    SetEnvironmentVariableW(L"LNTSELF", NULL);
    Drop(APP_PATHS, L"lntapp.exe");
    Request.lpFile = Fill(5000);
    EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);

    /* The folders that a program names come first in its PATH, whichever way it is started */
    GetEnvironmentVariableW(L"PATH", Path, _countof(Path));
    SetText(APP_PATHS, PathFindFileNameW(Self), L"", L"Path", L"C:\\lnt added;C:\\lnt more");
    Request.lpFile = Self;
    EXPECT_START(Request, L"app");
    ok(!wcsncmp(Report.Path, L"C:\\lnt added;C:\\lnt more;", 25), "PATH %S\n", Report.Path);
    ok(!wcscmp(Report.Path + 25, Path), "PATH ends with %S\n", Report.Path + 25);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"document");
    REQUEST Opened(Document);
    EXPECT_START(Opened, L"document");
    ok(!wcsncmp(Report.Path, L"C:\\lnt added;C:\\lnt more;", 25), "PATH %S\n", Report.Path);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
    Drop(APP_PATHS, PathFindFileNameW(Self));
}

/* An own token without the rights of an administrator */
static HANDLE GetLimitedToken(HANDLE Own)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    SID_AND_ATTRIBUTES Group = {};
    HANDLE Limited = NULL;

    AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Group.Sid);
    ok(CreateRestrictedToken(Own, LUA_TOKEN | DISABLE_MAX_PRIVILEGE, 1, &Group, 0, NULL, 0, NULL, &Limited), "error %lu\n",
       GetLastError());
    FreeSid(Group.Sid);
    return Limited;
}

/* What the user and the machine register, and which of it counts */
struct APP_PATH_CASE
{
    PCWSTR User, Machine, Limited, Elevated;
};

static PCWSTR Register(const APP_PATH_CASE &Case, PCWSTR Name, PCWSTR Value, BOOL Elevated)
{
    if (Case.User)
        SetText(APP_PATHS, Name, L"", Value, Case.User, REG_SZ, HKEY_CURRENT_USER);
    if (Case.Machine)
        SetText(APP_PATHS, Name, L"", Value, Case.Machine);
    return Elevated ? Case.Elevated : Case.Limited;
}

static void Unregister(PCWSTR Name)
{
    Drop(APP_PATHS, Name, HKEY_CURRENT_USER);
    Drop(APP_PATHS, Name);
}

/* What a user registered comes before what the machine has, but never for a program with the rights of an administrator */
static void TestUserAppPaths(HANDLE Token)
{
    WCHAR First[MAX_PATH], Second[MAX_PATH], Path[20];
    const APP_PATH_CASE Programs[] = { { First, NULL, First, NULL }, { NULL, Second, Second, Second }, { First, Second, First, Second } };
    static const APP_PATH_CASE Folders[] =
    {
        { L"C:\\lnt user", NULL, L"C:\\lnt user;", NULL },
        { NULL, L"C:\\lnt all", L"C:\\lnt all;", L"C:\\lnt all;" },
        { L"C:\\lnt user", L"C:\\lnt all", L"C:\\lnt user;", L"C:\\lnt all;" },
    };
    TOKEN_ELEVATION Elevation = {};
    PCWSTR Expected;
    OUTCOME Outcome;
    DWORD Size;

    ok(GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size), "error %lu\n", GetLastError());
    trace("elevated %lu\n", Elevation.TokenIsElevated);
    StringCchPrintfW(First, _countof(First), L"%s\\lntfirst.exe", TestFolder);
    StringCchPrintfW(Second, _countof(Second), L"%s\\lntsecond.exe", TestFolder);
    ok(CopyFileW(Self, First, FALSE), "error %lu\n", GetLastError());
    ok(CopyFileW(Self, Second, FALSE), "error %lu\n", GetLastError());
    ZeroMemory(Path, sizeof(Path));
    if (GetEnvironmentVariableW(L"PATH", Report.Path, _countof(Report.Path)))
        StringCchCopyNW(Path, _countof(Path), Report.Path, _countof(Path) - 1);

    for (UINT i = 0; i < _countof(Programs); i++)
    {
        Expected = Register(Programs[i], L"lntuser.exe", NULL, Elevation.TokenIsElevated);
        if (RunElsewhere(Token, L"lntuser", SEE_MASK_NOCLOSEPROCESS, &Outcome))
        {
            ok(Outcome.Done == (Expected != NULL), "program %u: done %d\n", i, Outcome.Done);
            ok(Outcome.Process == (Expected != NULL), "program %u: process %d\n", i, Outcome.Process);
            ok(Outcome.Instance == (Expected ? 42 : SE_ERR_FNF), "program %u: hInstApp %Id\n", i, Outcome.Instance);
            ok(Expected || Outcome.Error == ERROR_FILE_NOT_FOUND, "program %u: error %lu\n", i, Outcome.Error);
            ok(ReadReport() == (Expected != NULL), "program %u: report\n", i);
            ok(!Expected || wcsstr(Report.Line, PathFindFileNameW(Expected)), "program %u: line %S\n", i, Report.Line);
        }
        Unregister(L"lntuser.exe");
    }
    for (UINT i = 0; i < _countof(Folders); i++)
    {
        Expected = Register(Folders[i], L"lntfirst.exe", L"Path", Elevation.TokenIsElevated);
        Expected = Expected ? Expected : Path;
        if (RunElsewhere(Token, First, SEE_MASK_NOCLOSEPROCESS, &Outcome))
        {
            ok(Outcome.Done, "folders %u: error %lu\n", i, Outcome.Error);
            ok(ReadReport(), "folders %u: no report\n", i);
            Report.Path[50] = 0;
            ok(!wcsncmp(Report.Path, Expected, wcslen(Expected)), "folders %u: PATH %S, not %S\n", i, Report.Path, Expected);
        }
        Unregister(L"lntfirst.exe");
    }

    /* A name without extension means a program, whatever else is registered */
    SetText(APP_PATHS, L"lntplain", L"", NULL, First);
    SetText(APP_PATHS, L"lntplain.dat", L"", NULL, First);
    if (RunElsewhere(Token, L"lntplain", SEE_MASK_NOCLOSEPROCESS, &Outcome))
        ok(!Outcome.Done && Outcome.Error == ERROR_FILE_NOT_FOUND, "done %d, error %lu\n", Outcome.Done, Outcome.Error);
    if (RunElsewhere(Token, L"lntplain.dat", SEE_MASK_NOCLOSEPROCESS, &Outcome))
        ok(Outcome.Done, "error %lu\n", Outcome.Error);
    Unregister(L"lntplain");
    Unregister(L"lntplain.dat");
    DeleteFileW(First);
    DeleteFileW(Second);
}

static void TestUserAppPaths(void)
{
    HANDLE Own, Limited;

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Own), "error %lu\n", GetLastError());
    Limited = GetLimitedToken(Own);
    TestUserAppPaths(Own);
    if (Limited)
    {
        TestUserAppPaths(Limited);
        CloseHandle(Limited);
    }
    CloseHandle(Own);
}

/* A link starts the same way with and without the handle of its program */
static void TestLinks(void)
{
    static const struct { PCWSTR Arguments; PCWSTR Parameters, Expected; } Tests[] =
    {
        { L"plain", NULL, L"plain" },
        { L"plain", L"more \"of it\"", L"plain more \"of it\"" },
        { L"@one two", NULL, L"@one two" },
        { L"@shell32.dll,-4097", NULL, L"@shell32.dll,-4097" },
        { L"@one", L"two", L"@one two" },
        { L"%LNTONE% %LNTNONE% 100%", NULL, L"first %LNTNONE% 100%" },
        { L"@%LNTONE%,-1 %LNTONE", L"LNTONE% %LNTONE%", L"@first,-1 %LNTONE LNTONE% first" },
    };
    static const UINT Lengths[] = { 259, 260, 1039, 1040, 1041, 5000 };
    WCHAR Path[MAX_PATH], Root[MAX_PATH];
    CComPtr<IShellLinkW> Link;
    CComPtr<IPersistFile> File;
    REQUEST Request(Path);

    StringCchPrintfW(Path, _countof(Path), L"%s\\rule.lnk", TestFolder);
    StringCchCopyW(Root, _countof(Root), TestFolder);
    PathStripToRootW(Root);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"%*");
    ok_hr(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link)), S_OK);
    if (!Link || FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))))
        return;
    ok_hr(Link->SetPath(Document), S_OK);
    SetEnvironmentVariableW(L"LNTONE", L"first");
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        ok_hr(Link->SetArguments(Tests[i].Arguments), S_OK);
        ok_hr(File->Save(Path, TRUE), S_OK);
        Request.lpParameters = Tests[i].Parameters;
        EXPECT_START(Request, Tests[i].Expected);
        ok(Report.Flags & STARTF_TITLEISLINKNAME, "flags %lx\n", Report.Flags);
        ok(!_wcsicmp(Report.Title, Path), "title %S\n", Report.Title);
    }
    SetEnvironmentVariableW(L"LNTONE", NULL);
    Request.lpParameters = NULL;
    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        ok_hr(Link->SetArguments(Fill(Lengths[i])), S_OK);
        ok_hr(File->Save(Path, TRUE), S_OK);
        EXPECT_START(Request, Fill(Lengths[i]));
    }

    /* The link has the say about the directory, the caller about a special window */
    ok_hr(Link->SetArguments(L"x"), S_OK);
    ok_hr(Link->SetShowCmd(SW_SHOWMAXIMIZED), S_OK);
    ok_hr(File->Save(Path, TRUE), S_OK);
    Request.lpDirectory = Root;
    EXPECT_START(Request, L"x");
    ok_wstr(Report.Directory, Root);
    ok_int(Report.Show, SW_SHOWMAXIMIZED);
    ok_hr(Link->SetWorkingDirectory(TestFolder), S_OK);
    ok_hr(File->Save(Path, TRUE), S_OK);
    Request.nShow = SW_SHOWMINNOACTIVE;
    EXPECT_START(Request, L"x");
    ok_wstr(Report.Directory, TestFolder);
    ok_int(Report.Show, SW_SHOWMINNOACTIVE);
    ok_hr(Link->SetWorkingDirectory(L"%SystemRoot%\\System32"), S_OK);
    ok_hr(File->Save(Path, TRUE), S_OK);
    EXPECT_START(Request, L"x");
    GetSystemDirectoryW(Root, _countof(Root));
    ok(!_wcsicmp(Report.Directory, Root), "directory %S\n", Report.Directory);

    DeleteFileW(Path);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

/* A stream takes any target, a file does not */
static HRESULT SaveLinkTo(PCWSTR Path, PCWSTR Target, BOOL Raw)
{
    CComPtr<IPersistStream> Persist;
    CComPtr<IPersistFile> File;
    CComPtr<IShellLinkW> Link;
    CComPtr<IStream> Stream;

    ok_hr(CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IShellLinkW, &Link)), S_OK);
    if (!Link || FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistFile, &File))) ||
        FAILED(Link->QueryInterface(IID_PPV_ARG(IPersistStream, &Persist))))
        return E_NOINTERFACE;
    ok_hr(Link->SetPath(Target), S_OK);
    ok_hr(Link->SetArguments(CHILD L" link"), S_OK);
    if (!Raw)
        return File->Save(Path, TRUE);
    ok_hr(SHCreateStreamOnFileW(Path, STGM_CREATE | STGM_WRITE, &Stream), S_OK);
    return Stream ? Persist->Save(Stream, TRUE) : E_FAIL;
}

/* The only thing this link knows is where its target is from its own folder */
static void WriteRelativeLink(PCWSTR Path, PCWSTR Relative)
{
    struct
    {
        SHELL_LINK_HEADER Header;
        WORD Count;
        WCHAR Text[20];
    } Data = {};

    Data.Header.dwSize = sizeof(Data.Header);
    Data.Header.clsid = CLSID_ShellLink;
    Data.Header.nShowCommand = SW_SHOWNORMAL;
    Data.Header.dwFlags = SLDF_HAS_RELPATH | SLDF_UNICODE;
    Data.Count = (WORD)wcslen(Relative);
    StringCchCopyW(Data.Text, _countof(Data.Text), Relative);
    WriteFileText(Path, &Data, sizeof(Data));
}

/* A link leads to no other link, so none can lead to itself */
static void TestLinkToLink(void)
{
    static const ULONG Masks[] =
    {
        0, SEE_MASK_NOCLOSEPROCESS, SEE_MASK_INVOKEIDLIST, SEE_MASK_INVOKEIDLIST | SEE_MASK_NOCLOSEPROCESS,
    };
    WCHAR Link[MAX_PATH], Other[MAX_PATH], Program[MAX_PATH], Named[MAX_PATH];
    const struct { PCWSTR First, Second, Relative; } Tests[] =
    {
        { Link, Self }, { Other, Link }, { Other, Self }, { Self, Self, L".\\rule.lnk" }, { Self, Self, L".\\other.lnk" },
    };
    HANDLE Done = CreateEventW(NULL, FALSE, FALSE, DONE_EVENT);
    OUTCOME Outcome;

    StringCchPrintfW(Link, _countof(Link), L"%s\\rule.lnk", TestFolder);
    StringCchPrintfW(Other, _countof(Other), L"%s\\other.lnk", TestFolder);
    StringCchPrintfW(Program, _countof(Program), L"%s\\program.lnk", TestFolder);
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        /* The files have to be there for the final targets */
        for (UINT Round = 0; Round < 2; Round++)
        {
            ok_hr(SaveLinkTo(Link, Tests[i].First, TRUE), S_OK);
            ok_hr(SaveLinkTo(Other, Tests[i].Second, TRUE), S_OK);
        }
        if (Tests[i].Relative)
            WriteRelativeLink(Link, Tests[i].Relative);
        for (UINT k = 0; k < _countof(Masks); k++)
        {
            trace("case %u, mask %lx\n", i, Masks[k]);
            if (!RunElsewhere(NULL, Link, Masks[k], &Outcome))
                continue;
            ok(!Outcome.Done && !Outcome.Process, "done %d, process %d\n", Outcome.Done, Outcome.Process);
            ok_long(Outcome.Error, ERROR_NO_ASSOCIATION);
            ok(Outcome.Instance == SE_ERR_NOASSOC, "hInstApp %Id\n", Outcome.Instance);
            ok(!ReadReport(), "started %S\n", Report.Line);
        }
        DeleteFileW(Link);
        DeleteFileW(Other);
    }

    /* The file of a link to another link is a copy of that one, if there is one */
    ok_hr(SaveLinkTo(Link, Link, FALSE), E_FAIL);
    ok(!PathFileExistsW(Link), "a link to itself\n");
    ok_hr(SaveLinkTo(Program, Self, FALSE), S_OK);
    ok_hr(SaveLinkTo(Link, Program, FALSE), S_OK);
    ok_hr(SaveLinkTo(Link, Link, FALSE), E_FAIL);
    DeleteFileW(Other);
    StringCchPrintfW(Named, _countof(Named), L"%s\\other.txt", TestFolder);
    ok_hr(SaveLinkTo(Named, Program, FALSE), S_OK);
    ok(!PathFileExistsW(Named) && PathFileExistsW(Other), "the copy has no extension of a link\n");
    DeleteFileW(Other);
    DeleteFileW(Program);
    ok_hr(SaveLinkTo(Link, Program, FALSE), E_FAIL);
    for (UINT k = 0; k < _countof(Masks); k++)
    {
        if (!RunElsewhere(NULL, Link, Masks[k], &Outcome))
            continue;
        ok(Outcome.Done && Outcome.Process == !!(Masks[k] & SEE_MASK_NOCLOSEPROCESS), "done %d, process %d, error %lu\n", Outcome.Done,
           Outcome.Process, Outcome.Error);
        ok_long(WaitForSingleObject(Done, 20000), WAIT_OBJECT_0);
        ok(ReadReport(), "no report\n");
        ok(wcsstr(Report.Line, L"child link") != NULL, "line %S\n", Report.Line);
    }
    DeleteFileW(Link);
    CloseHandle(Done);
}

/* The caller that wants the process gets it, also when the menu of the file starts it */
static void TestProcess(void)
{
    static const ULONG Masks[] =
    {
        0, SEE_MASK_NOCLOSEPROCESS, SEE_MASK_INVOKEIDLIST, SEE_MASK_INVOKEIDLIST | SEE_MASK_NOCLOSEPROCESS,
    };
    WCHAR Files[3][MAX_PATH];
    OUTCOME Outcome;

    GetSystemDirectoryW(Files[0], MAX_PATH);
    StringCchCatW(Files[0], MAX_PATH, L"\\ipconfig.exe");
    StringCchPrintfW(Files[1], MAX_PATH, L"%s\\process.bat", TestFolder);
    WriteFileText(Files[1], "exit 0\r\n", 8);
    StringCchPrintfW(Files[2], MAX_PATH, L"%s\\process.lntrule", TestFolder);
    WriteFileText(Files[2], "", 0);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetText(CLASSES, L"lntrule", L"\\shell\\open\\command", NULL, L"cmd.exe /c exit");
    for (UINT i = 0; i < _countof(Files); i++)
    {
        for (UINT k = 0; k < _countof(Masks); k++)
        {
            if (!RunElsewhere(NULL, Files[i], Masks[k], &Outcome))
                continue;
            ok(Outcome.Done && Outcome.Process == !!(Masks[k] & SEE_MASK_NOCLOSEPROCESS), "%S, mask %lx: done %d, process %d, error %lu\n",
               Files[i], Masks[k], Outcome.Done, Outcome.Process, Outcome.Error);
        }
    }
    DeleteFileW(Files[1]);
    DeleteFileW(Files[2]);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

/* Which class has the verb. Each class says its name, and leaves when it had its turn */
static void TestOrder(void)
{
    static const PCWSTR FileClasses[] = { L"lntrule", L"SystemFileAssociations\\.lntrule", L"SystemFileAssociations\\text", L"*",
                                          L"AllFilesystemObjects" };
    static const PCWSTR UnknownClasses[] = { L"Unknown", L"SystemFileAssociations\\.lntnone", L"*", L"AllFilesystemObjects" };
    static const PCWSTR PlainClasses[] = { L"Unknown", L"*", L"AllFilesystemObjects" };
    static const PCWSTR PictureClasses[] = { L"Unknown", L"SystemFileAssociations\\.emf", L"SystemFileAssociations\\image", L"*", L"AllFilesystemObjects" };
    static const PCWSTR FolderClasses[] = { L"Directory", L"Folder", L"AllFilesystemObjects" };
    static const PCWSTR DriveClasses[] = { L"Drive", L"Folder" };
    WCHAR Unknown[MAX_PATH], Plain[MAX_PATH], Picture[MAX_PATH], Root[MAX_PATH], Name[100];
    HKEY Registered;
    const struct { PCWSTR File; const PCWSTR *Classes; UINT Count; } Tests[] =
    {
        { Document, FileClasses, _countof(FileClasses) },
        { Unknown, UnknownClasses, _countof(UnknownClasses) },
        { Plain, PlainClasses, _countof(PlainClasses) },
        { Picture, PictureClasses, _countof(PictureClasses) },
        { TestFolder, FolderClasses, _countof(FolderClasses) },
        { Root, DriveClasses, _countof(DriveClasses) },
    };

    StringCchPrintfW(Unknown, _countof(Unknown), L"%s\\a.lntnone", TestFolder);
    StringCchCopyW(Root, _countof(Root), TestFolder);
    PathStripToRootW(Root);
    WriteFileText(Unknown, "", 0);
    StringCchPrintfW(Plain, _countof(Plain), L"%s\\plain", TestFolder);
    WriteFileText(Plain, "", 0);
    StringCchPrintfW(Picture, _countof(Picture), L"%s\\a.emf", TestFolder);
    WriteFileText(Picture, "", 0);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetText(CLASSES, L".lntrule", L"", L"PerceivedType", L"text");
    SetText(CLASSES, L"lntrule", L"", NULL, L"Rule");
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        REQUEST Request(Tests[i].File, L"lntverb");

        /* The kind of an extension counts even if nobody has registered it */
        if (Tests[i].File == Picture && RegOpenKeyExW(HKEY_CLASSES_ROOT, L".emf", 0, KEY_READ, &Registered) == ERROR_SUCCESS)
        {
            RegCloseKey(Registered);
            skip(".emf is registered\n");
            continue;
        }
        for (UINT k = 0; k < Tests[i].Count; k++)
            SetCommand(Tests[i].Classes[k], L"lntverb", Tests[i].Classes[k]);
        for (UINT k = 0; k < Tests[i].Count; k++)
        {
            EXPECT_START(Request, Tests[i].Classes[k]);
            StringCchPrintfW(Name, _countof(Name), L"%s\\shell\\lntverb", Tests[i].Classes[k]);
            Drop(CLASSES, Name);
        }
        EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    }

    /* Without a verb the classes of all files do not count */
    REQUEST Default(Document);
    SetCommand(L"*", L"lntverb", L"*");
    for (UINT i = 0; i < 2; i++)
        SetCommand(FileClasses[i], L"open", FileClasses[i]);
    for (UINT i = 0; i < 2; i++)
    {
        EXPECT_START(Default, FileClasses[i]);
        StringCchPrintfW(Name, _countof(Name), L"%s\\shell", FileClasses[i]);
        Drop(CLASSES, Name);
    }
    Drop(CLASSES, L"*\\shell\\lntverb");
    Drop(CLASSES, L"SystemFileAssociations\\.lntrule");
    Drop(CLASSES, L"SystemFileAssociations\\.lntnone");

    /* The kind of a file counts only if the system can show such files itself */
    static const struct { PCWSTR Kind; BOOL Used; } Kinds[] = { { L"TEXT", TRUE }, { L"image", FALSE }, { L"lntkind", FALSE } };

    for (UINT i = 0; i < _countof(Kinds); i++)
    {
        REQUEST Request(Document, L"lntverb");

        SetText(CLASSES, L".lntrule", L"", L"PerceivedType", Kinds[i].Kind);
        StringCchPrintfW(Name, _countof(Name), L"SystemFileAssociations\\%s", Kinds[i].Kind);
        SetCommand(Name, L"lntverb", L"kind");
        if (Kinds[i].Used)
            EXPECT_START(Request, L"kind");
        else
            EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
        StringCchCatW(Name, _countof(Name), L"\\shell\\lntverb");
        Drop(CLASSES, Name);
    }
    Drop(CLASSES, L"SystemFileAssociations\\lntkind");
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
    DeleteFileW(Unknown);
    DeleteFileW(Plain);
    DeleteFileW(Picture);
}

/* The program in the command of a class, in all ways in which it can be written */
static void TestCommands(void)
{
    WCHAR Folder[MAX_PATH], Program[MAX_PATH], System[MAX_PATH], Template[MAX_PATH * 2], Expected[MAX_PATH * 2];
    const struct { PCWSTR Before, Program, After, Started; } Tests[] =
    {
        { L"", Self, L" ", Self },
        { L"\"", Self, L"\" ", Self },
        { L"\"", Self, L"\"", Self },
        { L"", Program, L" ", Program },
        { L"\"", Program, L"\" ", Program },
        { L"", L"lntapp", L" ", PathFindFileNameW(Self) },
        { L"", L"lntapp.exe", L" ", PathFindFileNameW(Self) },
        { L"", L"lntsystem", L" ", L"lntsystem.exe" },
        { L"\"", L"lntsystem.exe", L"\" ", L"lntsystem.exe" },
        { L"  ", Self, L" ", NULL },
        { L"", TestFolder, L" ", NULL },
        { L"", L"lntnone.exe", L" ", NULL },
    };
    REQUEST Request(Document);

    StringCchPrintfW(Folder, _countof(Folder), L"%s\\p q", TestFolder);
    StringCchPrintfW(Program, _countof(Program), L"%s\\lntp.exe", Folder);
    GetSystemDirectoryW(System, _countof(System));
    PathAppendW(System, L"lntsystem.exe");
    CreateDirectoryW(Folder, NULL);
    ok(CopyFileW(Self, Program, FALSE), "error %lu\n", GetLastError());
    ok(CopyFileW(Self, System, FALSE), "error %lu\n", GetLastError());
    SetText(APP_PATHS, L"lntapp.exe", L"", NULL, Self);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        StringCchPrintfW(Template, _countof(Template), L"%s%s%s" CHILD L" %u", Tests[i].Before, Tests[i].Program, Tests[i].After, i);
        SetText(CLASSES, L"lntrule", L"\\shell\\open\\command", NULL, Template);
        trace("%S\n", Template);
        if (!Tests[i].Started)
        {
            EXPECT_FAILURE(Request, (DWORD)CO_E_APPNOTFOUND, SE_ERR_ACCESSDENIED);
            continue;
        }
        StringCchPrintfW(Expected, _countof(Expected), L"%u", i);
        EXPECT_START(Request, Expected);
        StringCchPrintfW(Expected, _countof(Expected), L"\"%s\" " CHILD L" %u", Tests[i].Started, i);
        ok(!_wcsicmp(Report.Line, Expected), "line %S\n", Report.Line);
    }

    /* A quote that is not closed, slashes, and a document in place of the program */
    StringCchPrintfW(Template, _countof(Template), L"\"%s " CHILD, Self);
    SetText(CLASSES, L"lntrule", L"\\shell\\open\\command", NULL, Template);
    EXPECT_FAILURE(Request, ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED);
    StringCchPrintfW(Template, _countof(Template), L"%s " CHILD, Self);
    for (PWSTR Slash = Template; (Slash = wcschr(Slash, L'\\')); )
        *Slash = L'/';
    SetText(CLASSES, L"lntrule", L"\\shell\\open\\command", NULL, Template);
    EXPECT_FAILURE(Request, ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED);
    StringCchPrintfW(Template, _countof(Template), L"\"%s\" " CHILD, Document);
    SetText(CLASSES, L"lntrule", L"\\shell\\open\\command", NULL, Template);
    EXPECT_FAILURE(Request, ERROR_BAD_EXE_FORMAT, SE_ERR_ACCESSDENIED);

    Drop(APP_PATHS, L"lntapp.exe");
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
    DeleteFileW(System);
    DeleteFileW(Program);
    RemoveDirectoryW(Folder);
}

/* A whole line, as a user types it. Without its flag 0x20 the function takes programs and full names of documents only */
static void TestCommandLine(void)
{
    WCHAR Quoted[MAX_PATH + 40], Leading[MAX_PATH + 50], Plain[MAX_PATH + 40], Full[MAX_PATH], Given[MAX_PATH + 40], Missing[MAX_PATH];
    const struct { PCWSTR Line; DWORD Flags; HRESULT Result; PCWSTR Expected; } Tests[] =
    {
        { Quoted, 0, S_OK, L"a  b " },
        { Leading, 0, (HRESULT)CO_E_APPNOTFOUND },
        { Plain, 0, S_OK, L"c" },
        { L"lntapp " CHILD L" d", 0, S_OK, L"d" },
        { Full, 0, S_OK, L"document " },
        { Given, 0, S_OK, L"document one" },
        { L"lntnone x", 0, (HRESULT)CO_E_APPNOTFOUND },
        { Missing, 0, (HRESULT)CO_E_APPNOTFOUND },
        { L"%LNTSELF% " CHILD, 0, (HRESULT)CO_E_APPNOTFOUND },
        { L"", 0, (HRESULT)CO_E_APPNOTFOUND },
        { Quoted, SECL_ALLOW_NONEXE, S_OK, L"a  b " },
        { Leading, SECL_ALLOW_NONEXE, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) },
        { Full, SECL_ALLOW_NONEXE, S_OK, L"document " },
        { L"a b.lntrule", SECL_ALLOW_NONEXE, S_OK, L"document " },
        { L"%LNTSELF% " CHILD L" %LNTSELF%", SECL_ALLOW_NONEXE, S_OK, L"%LNTSELF%" },
        { L"lntnone x", SECL_ALLOW_NONEXE, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) },
        { Missing, SECL_ALLOW_NONEXE, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) },
    };
    COMMAND_LINE_FUNCTION Function = (COMMAND_LINE_FUNCTION)GetProcAddress(GetModuleHandleW(L"shell32"), MAKEINTRESOURCEA(265));
    HANDLE Done = CreateEventW(NULL, FALSE, FALSE, DONE_EVENT);

    if (!Function || !Done)
    {
        skip("no function or no event\n");
        return;
    }
    StringCchPrintfW(Quoted, _countof(Quoted), L"\"%s\" " CHILD L" a  b ", Self);
    StringCchPrintfW(Leading, _countof(Leading), L"  %s", Quoted);
    StringCchPrintfW(Plain, _countof(Plain), L"%s " CHILD L" c", Self);
    StringCchCopyW(Full, _countof(Full), Document);
    StringCchPrintfW(Given, _countof(Given), L"\"%s\" one", Document);
    StringCchPrintfW(Missing, _countof(Missing), L"%s\\none.exe", TestFolder);
    SetEnvironmentVariableW(L"LNTSELF", Self);
    SetText(APP_PATHS, L"lntapp.exe", L"", NULL, Self);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"document %*");
    for (UINT i = 0; i < _countof(Tests); i++)
    {
        HRESULT hr;
        PCWSTR Got;

        ResetEvent(Done);
        DeleteFileW(ReportFile);
        hr = Function(NULL, Tests[i].Line, TestFolder, SW_SHOWMINNOACTIVE, NULL, SECL_NO_UI | Tests[i].Flags);
        ok(hr == Tests[i].Result, "%u: %lx, not %lx\n", i, hr, Tests[i].Result);
        if (hr != S_OK || !Tests[i].Expected)
            continue;
        ok_long(WaitForSingleObject(Done, 20000), WAIT_OBJECT_0);
        ok(ReadReport(), "%u: no report\n", i);
        Got = wcsstr(Report.Line, CHILD);
        Got = Got ? Got + wcslen(CHILD) + 1 : L"(none)";
        ok(!wcscmp(Got, Tests[i].Expected), "%u: %S, not %S\n", i, Got, Tests[i].Expected);
        ok_wstr(Report.Directory, TestFolder);
        ok_int(Report.Show, SW_SHOWMINNOACTIVE);
    }
    SetEnvironmentVariableW(L"LNTSELF", NULL);
    Drop(APP_PATHS, L"lntapp.exe");
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
    CloseHandle(Done);
}

/* A name with blanks in an item list is one name */
static void TestItems(void)
{
    WCHAR Program[MAX_PATH], Plain[MAX_PATH + 20];
    REQUEST Request(NULL, NULL, SEE_MASK_IDLIST);

    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"[%1] [%*]");
    StringCchPrintfW(Program, _countof(Program), L"%s\\a.exe", TestFolder);
    ok(CopyFileW(Self, Program, FALSE), "error %lu\n", GetLastError());
    Request.lpIDList = ILCreateFromPathW(Document);
    StringCchPrintfW(Plain, _countof(Plain), L"[%s] []", Document);
    EXPECT_START(Request, Plain);
    Request.lpParameters = L"p q";
    StringCchPrintfW(Plain, _countof(Plain), L"[%s] [p q]", Document);
    EXPECT_START(Request, Plain);
    Request.lpVerb = L"lntnone";
    EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
    ILFree((PIDLIST_ABSOLUTE)Request.lpIDList);
    DeleteFileW(Program);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

/* A command counts, not whether the file of an item is there */
static void TestMissingItems(void)
{
    static const ULONG Masks[] = { SEE_MASK_IDLIST, SEE_MASK_INVOKEIDLIST };
    WCHAR Missing[MAX_PATH], Arguments[MAX_PATH + 20];

    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"[%1] [%*]");
    for (UINT i = 0; i < _countof(Masks); i++)
    {
        for (UINT k = 0; k < 2; k++)
        {
            REQUEST Request(NULL, NULL, Masks[i]);

            StringCchPrintfW(Missing, _countof(Missing), k ? L"%s\\none\\none.exe" : L"%s\\none.exe", TestFolder);
            Request.lpIDList = SHSimpleIDListFromPath(Missing);
            if (k)
                EXPECT_FAILURE(Request, ERROR_PATH_NOT_FOUND, SE_ERR_PNF);
            else
                EXPECT_FAILURE(Request, ERROR_FILE_NOT_FOUND, SE_ERR_FNF);
            Request.lpVerb = L"lntnone";
            EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
            ILFree((PIDLIST_ABSOLUTE)Request.lpIDList);

            StringCchPrintfW(Missing, _countof(Missing), k ? L"%s\\none\\none.lntrule" : L"%s\\none.lntrule", TestFolder);
            StringCchPrintfW(Arguments, _countof(Arguments), L"[%s] []", Missing);
            Request.lpIDList = SHSimpleIDListFromPath(Missing);
            Request.lpVerb = NULL;
            EXPECT_START(Request, Arguments);
            Request.lpVerb = L"lntnone";
            EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
            ILFree((PIDLIST_ABSOLUTE)Request.lpIDList);
        }
    }
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

static HANDLE MessageWatchReady;
static UINT MessageCount;

static void CALLBACK CloseMessage(HWINEVENTHOOK, DWORD, HWND Window, LONG Object, LONG, DWORD, DWORD)
{
    WCHAR Class[16];

    if (Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)) || wcscmp(Class, L"#32770") ||
        GetAncestor(Window, GA_ROOT) != Window || GetPropW(Window, L"lntrule"))
    {
        return;
    }
    SetPropW(Window, L"lntrule", (HANDLE)1);
    MessageCount++;
    PostMessageW(Window, WM_COMMAND, IDCANCEL, 0);
    PostMessageW(Window, WM_CLOSE, 0, 0);
}

static DWORD WINAPI WatchMessages(LPVOID)
{
    HWINEVENTHOOK Hook;
    MSG Message;

    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, CloseMessage, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "error %lu\n", GetLastError());
    SetEvent(MessageWatchReady);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    UnhookWinEvent(Hook);
    return 0;
}

static HANDLE StartMessageWatch(DWORD &Thread)
{
    HANDLE Watcher;

    MessageWatchReady = CreateEventW(NULL, TRUE, FALSE, NULL);
    Watcher = CreateThread(NULL, 0, WatchMessages, NULL, 0, &Thread);
    ok(Watcher != NULL, "error %lu\n", GetLastError());
    if (Watcher)
        WaitForSingleObject(MessageWatchReady, INFINITE);
    return Watcher;
}

static void StopMessageWatch(HANDLE Watcher, DWORD Thread)
{
    if (Watcher)
    {
        PostThreadMessageW(Thread, WM_QUIT, 0, 0);
        WaitForSingleObject(Watcher, INFINITE);
        CloseHandle(Watcher);
    }
    CloseHandle(MessageWatchReady);
}

/* The user sees one message, which has to be closed before the call returns. After it only the instance has the reason */
static void TestShownErrors(void)
{
    static const ULONG Masks[] = { 0, SEE_MASK_INVOKEIDLIST };
    WCHAR Missing[MAX_PATH], Broken[MAX_PATH];
    const struct { PCWSTR File, Verb, Class; INT_PTR Instance; } Cases[] =
    {
        { Missing, NULL, NULL, SE_ERR_FNF },
        { Missing, L"lntnone", NULL, SE_ERR_FNF },
        { L"lntnone.exe", NULL, NULL, SE_ERR_FNF },
        { Broken, NULL, NULL, SE_ERR_ACCESSDENIED },
        { Broken, L"lntnone", NULL, SE_ERR_NOASSOC },
        { Document, L"lntnone", NULL, SE_ERR_NOASSOC },
        { Missing, NULL, L"lntrule", SE_ERR_FNF },
        { Document, NULL, L"lnkfile", SE_ERR_NOASSOC },
        { Document, NULL, L"lntnone", SE_ERR_NOASSOC },
    };
    HANDLE Watcher;
    DWORD Thread;

    StringCchPrintfW(Missing, _countof(Missing), L"%s\\none.exe", TestFolder);
    StringCchPrintfW(Broken, _countof(Broken), L"%s\\broken.exe", TestFolder);
    WriteFileText(Broken, "", 0);
    SetText(CLASSES, L".lntrule", L"", NULL, L"lntrule");
    SetCommand(L"lntrule", L"open", L"[%1] [%*]");
    Watcher = StartMessageWatch(Thread);
    for (UINT i = 0; Watcher && i < _countof(Cases) * _countof(Masks); i++)
    {
        const UINT Case = i / _countof(Masks);
        REQUEST Request(Cases[Case].File, Cases[Case].Verb, Cases[Case].Class ? SEE_MASK_CLASSNAME : Masks[i % _countof(Masks)]);

        winetest_push_context("%u, mask %lx", Case, Request.fMask);
        Request.fMask &= ~SEE_MASK_FLAG_NO_UI;
        Request.lpClass = Cases[Case].Class;
        MessageCount = 0;
        EXPECT_FAILURE(Request, ERROR_CANCELLED, Cases[Case].Instance);
        ok(MessageCount == 1, "%u messages\n", MessageCount);
        winetest_pop_context();
    }
    StopMessageWatch(Watcher, Thread);
    DeleteFileW(Broken);
    Drop(CLASSES, L".lntrule");
    Drop(CLASSES, L"lntrule");
}

/* A line that names nothing to start gets no message, only a start that fails does */
static void TestShownLines(void)
{
    WCHAR Missing[MAX_PATH + 10], Broken[MAX_PATH];
    const struct { PCWSTR Line; HRESULT Result; UINT Messages; } Tests[] =
    {
        { L"lntnone one", (HRESULT)CO_E_APPNOTFOUND, 0 },
        { Missing, (HRESULT)CO_E_APPNOTFOUND, 0 },
        { Broken, HRESULT_FROM_WIN32(ERROR_CANCELLED), 1 },
    };
    COMMAND_LINE_FUNCTION Function = (COMMAND_LINE_FUNCTION)GetProcAddress(GetModuleHandleW(L"shell32"), MAKEINTRESOURCEA(265));
    HANDLE Watcher;
    DWORD Thread;

    if (!Function)
    {
        skip("no function\n");
        return;
    }
    StringCchPrintfW(Missing, _countof(Missing), L"%s\\none.exe one", TestFolder);
    StringCchPrintfW(Broken, _countof(Broken), L"%s\\broken.exe", TestFolder);
    WriteFileText(Broken, "", 0);
    Watcher = StartMessageWatch(Thread);
    for (UINT i = 0; Watcher && i < _countof(Tests); i++)
    {
        MessageCount = 0;
        ok_hr(Function(NULL, Tests[i].Line, TestFolder, SW_SHOWMINNOACTIVE, NULL, 0), Tests[i].Result);
        ok(MessageCount == Tests[i].Messages, "%u: %u messages\n", i, MessageCount);
    }
    StopMessageWatch(Watcher, Thread);
    DeleteFileW(Broken);
}

/* A caller that names the class gets the commands of the class, also for a link, and never its handlers */
static void TestClassOfLink(void)
{
    WCHAR Link[MAX_PATH], Arguments[MAX_PATH + 20];
    PCWSTR Files[] = { Link, Document };
    HKEY Key;

    StringCchPrintfW(Link, _countof(Link), L"%s\\class.lnk", TestFolder);
    ok_hr(SaveLinkTo(Link, Self, FALSE), S_OK);
    SetCommand(L"lntrule", L"open", L"[%1] [%*]");
    SetText(CLASSES, L"lntrule", L"\\shellex\\ContextMenuHandlers\\{00021401-0000-0000-C000-000000000046}", NULL, L"");
    for (UINT i = 0; i < _countof(Files) * 2; i++)
    {
        const BOOL ByKey = i % 2;
        REQUEST Request(Files[i / 2], NULL, ByKey ? SEE_MASK_CLASSKEY : SEE_MASK_CLASSNAME);

        StringCchPrintfW(Arguments, _countof(Arguments), L"[%s] []", Files[i / 2]);
        for (UINT k = 0; k < 2; k++)
        {
            const PCWSTR Class = k ? L"lnkfile" : L"lntrule";

            Key = NULL;
            ok(!RegOpenKeyExW(HKEY_CLASSES_ROOT, Class, 0, KEY_READ, &Key), "no key of %S\n", Class);
            Request.lpClass = ByKey ? NULL : Class;
            Request.hkeyClass = Key;
            if (k)
                EXPECT_FAILURE(Request, ERROR_NO_ASSOCIATION, SE_ERR_NOASSOC);
            else
                EXPECT_START(Request, Arguments);
            RegCloseKey(Key);
        }
    }
    DeleteFileW(Link);
    Drop(CLASSES, L"lntrule");
}

START_TEST(ShellExecuteRules)
{
    GetTempPathW(_countof(TestFolder), TestFolder);
    PathAppendW(TestFolder, L"lntrule");
    GetLongPathNameW(TestFolder, TestFolder, _countof(TestFolder));
    StringCchPrintfW(ReportFile, _countof(ReportFile), L"%s\\report.bin", TestFolder);
    StringCchPrintfW(OutcomeFile, _countof(OutcomeFile), L"%s\\outcome.bin", TestFolder);
    if (RunAsRunner() || RunAsChild())
        return;
    CreateDirectoryW(TestFolder, NULL);
    GetLongPathNameW(TestFolder, TestFolder, _countof(TestFolder));
    StringCchPrintfW(Document, _countof(Document), L"%s\\a b.lntrule", TestFolder);
    GetModuleFileNameW(NULL, Self, _countof(Self));
    WriteFileText(Document, "", 0);

    ok_hr(CoInitialize(NULL), S_OK);
    TestVerbs();
    TestClasses();
    TestLengths();
    TestPlaceholders();
    TestPrograms();
    TestDirectories();
    TestAppPaths();
    TestUserAppPaths();
    TestLinks();
    TestLinkToLink();
    TestProcess();
    TestOrder();
    TestCommands();
    TestCommandLine();
    TestItems();
    TestMissingItems();
    TestShownErrors();
    TestShownLines();
    TestClassOfLink();
    CoUninitialize();
    DeleteFileW(Document);
    DeleteFileW(ReportFile);
    RemoveDirectoryW(TestFolder);
}
