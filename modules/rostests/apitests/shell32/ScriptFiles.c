/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that opening a script file runs it with the script host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <winuser.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <strsafe.h>

#define SCRIPT_EXIT_CODE 42

static const struct
{
    PCWSTR Extension;
    PCSTR Text;
} Scripts[] =
{
    { L".js", "var total = 0;\r\nfor (var i = 0; i < 2; i++) total += 21;\r\nWScript.Quit(total);\r\n" },
    { L".vbs", "Dim total\r\ntotal = 21 * 2\r\nWScript.Quit total\r\n" },
    { L".wsf", "<job><script language=\"JScript\">WScript.Quit(21 * 2);</script></job>\r\n" },
};

static const struct
{
    PCWSTR Verb;
    PCWSTR Command;
} Verbs[] =
{
    { NULL, L"wscript.exe \"%1\" %*" },
    { L"open", L"wscript.exe \"%1\" %*" },
    { L"open2", L"cscript.exe \"%1\" %*" },
    { L"edit", L"notepad.exe %1" },
    { L"print", L"notepad.exe /p %1" },
};

static void TestOpen(PCWSTR Extension, PCSTR Text)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info) };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    DWORD Written = 0, ExitCode = 0;
    HANDLE File;
    BOOL Result;

    GetTempPathW(_countof(Directory), Directory);
    StringCbPrintfW(Path, sizeof(Path), L"%lsscript files %lu%ls", Directory, GetCurrentProcessId(), Extension);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "%ls: CreateFileW: %lu\n", Extension, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Result = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    ok(Result && Written == strlen(Text), "%ls: WriteFile: %lu\n", Extension, GetLastError());
    CloseHandle(File);

    Info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    Info.lpFile = Path;
    Info.nShow = SW_SHOWNORMAL;
    SetLastError(0xdeadbeef);
    Result = ShellExecuteExW(&Info);
    ok(Result, "%ls: ShellExecuteExW: %lu\n", Extension, GetLastError());
    ok(Info.hProcess != NULL, "%ls: no process\n", Extension);
    if (Info.hProcess)
    {
        WaitForSingleObject(Info.hProcess, INFINITE);
        GetExitCodeProcess(Info.hProcess, &ExitCode);
        ok(ExitCode == SCRIPT_EXIT_CODE, "%ls: exit code %lu\n", Extension, ExitCode);
        CloseHandle(Info.hProcess);
    }
    DeleteFileW(Path);
}

static void TestVerb(PCWSTR Extension, PCWSTR Verb, PCWSTR Command)
{
    WCHAR Actual[MAX_PATH * 2] = L"", Root[MAX_PATH], Expected[MAX_PATH * 2];
    DWORD Length = _countof(Actual);
    HRESULT Result;

    GetWindowsDirectoryW(Root, _countof(Root));
    StringCbPrintfW(Expected, sizeof(Expected), L"%ls\\system32\\%ls", Root, Command);
    Result = AssocQueryStringW(ASSOCF_NOTRUNCATE, ASSOCSTR_COMMAND, Extension, Verb, Actual, &Length);
    ok(Result == S_OK, "%ls %ls: AssocQueryStringW: 0x%lx\n", Extension, Verb ? Verb : L"(default)", Result);
    ok(!_wcsicmp(Actual, Expected), "%ls %ls: got %ls, expected %ls\n", Extension, Verb ? Verb : L"(default)", Actual,
       Expected);
}

START_TEST(ScriptFiles)
{
    UINT i;

    for (i = 0; i < _countof(Scripts); i++)
        TestOpen(Scripts[i].Extension, Scripts[i].Text);
    for (i = 0; i < _countof(Verbs); i++)
        TestVerb(L".js", Verbs[i].Verb, Verbs[i].Command);
}
