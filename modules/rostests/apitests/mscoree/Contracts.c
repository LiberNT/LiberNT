/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Wine Mono programs get the Windows Runtime contracts when nothing else provides them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <windef.h>
#include <winbase.h>
#include <strsafe.h>

#define LOAD_FAILED     1
#define FROM_SYSTEM     10
#define FROM_APP        11

#define RUNTIME "System.Runtime.WindowsRuntime, Version=4.0.0.0, Culture=neutral, PublicKeyToken="

static const char Probe[] =
    "using System;\n"
    "using System.IO;\n"
    "using System.Reflection;\n"
    "class P {\n"
    "  static int Main(string[] a) {\n"
    "    try {\n"
    "      Assembly r = Assembly.Load(a[0]);\n"
    "      r.GetTypes();\n"
    "      return Path.GetDirectoryName(r.Location).Equals(AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\\\'),\n"
    "                 StringComparison.OrdinalIgnoreCase) ? 11 : 10;\n"
    "    } catch (Exception) { return 1; }\n"
    "  }\n"
    "}\n";

static const char Own[] = "public class Own {}\n";

static WCHAR Folder[MAX_PATH], Compiler[MAX_PATH];

static VOID MakePath(PWSTR Path, PCWSTR Name)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Folder, Name);
}

static BOOL WriteText(PCWSTR Name, const char *Text)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written;
    BOOL Ret;

    MakePath(Path, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    CloseHandle(File);
    return Ret;
}

static DWORD Run(PCWSTR Program, PCWSTR Arguments)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[1024];
    DWORD Code = MAXDWORD;

    StringCchPrintfW(CommandLine, RTL_NUMBER_OF(CommandLine), L"\"%s\" %s", Program, Arguments);
    if (!CreateProcessW(Program, CommandLine, NULL, NULL, FALSE, 0, NULL, Folder, &Startup, &Process))
        return MAXDWORD;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

static VOID Check(PCWSTR Program, const char *Name, DWORD Expected, int Line)
{
    WCHAR Path[MAX_PATH], Arguments[512];
    DWORD Code;

    MakePath(Path, Program);
    StringCchPrintfW(Arguments, RTL_NUMBER_OF(Arguments), L"\"%S\"", Name);
    Code = Run(Path, Arguments);
    ok_(__FILE__, Line)(Code == Expected, "%s: got %lu, expected %lu\n", Name, Code, Expected);
}

#define CHECK(Program, Name, Expected) Check(Program, Name, Expected, __LINE__)

START_TEST(Contracts)
{
    static const PCWSTR Files[] =
    {
        L"probe.cs", L"own.cs", L"probe.exe",
        L"own\\probe.exe", L"own\\Windows.Foundation.UniversalApiContract.dll",
    };
    WCHAR Temp[MAX_PATH], Path[MAX_PATH], Copy[MAX_PATH];
    ULONG i;

    GetWindowsDirectoryW(Compiler, RTL_NUMBER_OF(Compiler));
    StringCchCatW(Compiler, RTL_NUMBER_OF(Compiler), L"\\mono\\mono-2.0\\lib\\mono\\4.5\\mcs.exe");
    if (GetFileAttributesW(Compiler) == INVALID_FILE_ATTRIBUTES)
    {
        skip("Wine Mono is not installed\n");
        return;
    }

    GetTempPathW(RTL_NUMBER_OF(Temp), Temp);
    GetTempFileNameW(Temp, L"wrt", 0, Folder);
    DeleteFileW(Folder);
    ok(CreateDirectoryW(Folder, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());
    MakePath(Path, L"own");
    ok(CreateDirectoryW(Path, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());

    ok(WriteText(L"probe.cs", Probe), "probe.cs was not written\n");
    ok(WriteText(L"own.cs", Own), "own.cs was not written\n");
    ok(Run(Compiler, L"-nologo -out:probe.exe probe.cs") == 0, "probe.exe was not compiled\n");
    ok(Run(Compiler, L"-nologo -target:library -out:own\\Windows.Foundation.UniversalApiContract.dll own.cs") == 0,
       "The application's own assembly was not compiled\n");
    MakePath(Path, L"probe.exe");
    MakePath(Copy, L"own\\probe.exe");
    ok(CopyFileW(Path, Copy, FALSE), "CopyFileW failed with %lu\n", GetLastError());

    CHECK(L"probe.exe", "System.Runtime.WindowsRuntime", FROM_SYSTEM);
    CHECK(L"probe.exe", "Windows.Foundation.FoundationContract", FROM_SYSTEM);
    CHECK(L"probe.exe", "Windows.Foundation.UniversalApiContract", FROM_SYSTEM);
    CHECK(L"probe.exe", RUNTIME "b77a5c561934e089", FROM_SYSTEM);
    CHECK(L"probe.exe", RUNTIME "0123456789abcdef", LOAD_FAILED);
    CHECK(L"probe.exe", "Windows.Foundation.OtherContract", LOAD_FAILED);
    CHECK(L"own\\probe.exe", "Windows.Foundation.UniversalApiContract", FROM_APP);

    for (i = 0; i < RTL_NUMBER_OF(Files); i++)
    {
        MakePath(Path, Files[i]);
        DeleteFileW(Path);
    }
    MakePath(Path, L"own");
    RemoveDirectoryW(Path);
    RemoveDirectoryW(Folder);
}
