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

static DWORD RunAs(HANDLE Token, PCWSTR Program, PCWSTR Arguments)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[1024];
    DWORD Code = MAXDWORD;

    StringCchPrintfW(CommandLine, RTL_NUMBER_OF(CommandLine), L"\"%s\" %s", Program, Arguments);
    if (Token ? !CreateProcessAsUserW(Token, Program, CommandLine, NULL, NULL, FALSE, 0, NULL, Folder,
                                      &Startup, &Process)
              : !CreateProcessW(Program, CommandLine, NULL, NULL, FALSE, 0, NULL, Folder, &Startup, &Process))
        return MAXDWORD;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

static DWORD Run(PCWSTR Program, PCWSTR Arguments)
{
    return RunAs(NULL, Program, Arguments);
}

static VOID RemoveBuilds(PCWSTR Base)
{
    static const PCWSTR Names[] =
    {
        L"System.Runtime.WindowsRuntime.dll",
        L"Windows.Foundation.FoundationContract.dll",
        L"Windows.Foundation.UniversalApiContract.dll",
        L"build.sum",
    };
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    ULONG i;

    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\*", Base);
    Find = FindFirstFileW(Path, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || Data.cFileName[0] == L'.' ||
            !_wcsicmp(Data.cFileName, L"Source"))
            continue;
        for (i = 0; i < RTL_NUMBER_OF(Names); i++)
        {
            StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s\\%s", Base, Data.cFileName, Names[i]);
            DeleteFileW(Path);
        }
        StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\%s", Base, Data.cFileName);
        RemoveDirectoryW(Path);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}

static VOID RemoveAllBuilds(VOID)
{
    WCHAR Path[MAX_PATH];

    GetWindowsDirectoryW(Path, RTL_NUMBER_OF(Path));
    StringCchCatW(Path, RTL_NUMBER_OF(Path), L"\\Microsoft.NET\\LiberNT");
    RemoveBuilds(Path);
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", Path, RTL_NUMBER_OF(Path)))
    {
        StringCchCatW(Path, RTL_NUMBER_OF(Path), L"\\LiberNT\\Contracts");
        RemoveBuilds(Path);
    }
}

static BOOL FindBuild(PCWSTR Base, PWSTR Directory)
{
    WCHAR Pattern[MAX_PATH];
    WIN32_FIND_DATAW Data;
    BOOL Found = FALSE;
    HANDLE Find;

    StringCchPrintfW(Pattern, RTL_NUMBER_OF(Pattern), L"%s\\*", Base);
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && Data.cFileName[0] != L'.' &&
            _wcsicmp(Data.cFileName, L"Source"))
        {
            StringCchPrintfW(Directory, MAX_PATH, L"%s\\%s", Base, Data.cFileName);
            Found = TRUE;
        }
    } while (!Found && FindNextFileW(Find, &Data));
    FindClose(Find);
    return Found;
}

static VOID CheckLimitedUser(PCWSTR Program, const char *Name)
{
    SID_IDENTIFIER_AUTHORITY Authority = { SECURITY_NT_AUTHORITY };
    WCHAR Path[MAX_PATH], Arguments[512];
    SID_AND_ATTRIBUTES Administrators = { 0 };
    HANDLE Token, Limited;
    BOOL Created;
    DWORD Code;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token))
    {
        ok(FALSE, "OpenProcessToken failed with %lu\n", GetLastError());
        return;
    }
    if (!AllocateAndInitializeSid(&Authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &Administrators.Sid))
    {
        ok(FALSE, "AllocateAndInitializeSid failed with %lu\n", GetLastError());
        CloseHandle(Token);
        return;
    }
    Created = CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 1, &Administrators, 0, NULL, 0, NULL,
                                    &Limited);
    FreeSid(Administrators.Sid);
    if (!Created)
    {
        ok(FALSE, "CreateRestrictedToken failed with %lu\n", GetLastError());
        CloseHandle(Token);
        return;
    }
    MakePath(Path, Program);
    StringCchPrintfW(Arguments, RTL_NUMBER_OF(Arguments), L"\"%S\"", Name);
    Code = RunAs(Limited, Path, Arguments);
    ok(Code == FROM_SYSTEM, "%s without administrator rights: got %lu\n", Name, Code);
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", Path, RTL_NUMBER_OF(Path)))
    {
        WCHAR Build[MAX_PATH];

        StringCchCatW(Path, RTL_NUMBER_OF(Path), L"\\LiberNT\\Contracts");
        ok(FindBuild(Path, Build), "Nothing was built in the user's profile\n");
    }
    CloseHandle(Limited);
    CloseHandle(Token);
}

typedef enum _DAMAGE
{
    DamageMissing,
    DamageEmpty,
    DamageOverwritten,
    DamageCount
} DAMAGE;

static BOOL Damage(PCWSTR Path, DAMAGE Kind)
{
    BYTE Garbage[512];
    DWORD Size, Chunk, Written;
    BOOL Success = TRUE;
    HANDLE File;

    if (Kind == DamageMissing)
        return DeleteFileW(Path);

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Size = GetFileSize(File, NULL);
    if (Kind == DamageEmpty)
    {
        Success = SetEndOfFile(File);
    }
    else
    {
        FillMemory(Garbage, sizeof(Garbage), 0xa5);
        while (Success && Size)
        {
            Chunk = min(Size, sizeof(Garbage));
            Success = WriteFile(File, Garbage, Chunk, &Written, NULL) && Written == Chunk;
            Size -= Chunk;
        }
    }
    CloseHandle(File);
    return Success;
}

static VOID CheckRebuild(VOID)
{
    WCHAR Base[MAX_PATH], Build[MAX_PATH], Probe[MAX_PATH], Path[MAX_PATH];
    DWORD Code;
    int Kind;

    GetWindowsDirectoryW(Base, RTL_NUMBER_OF(Base));
    StringCchCatW(Base, RTL_NUMBER_OF(Base), L"\\Microsoft.NET\\LiberNT");
    MakePath(Probe, L"probe.exe");
    for (Kind = DamageMissing; Kind < DamageCount; Kind++)
    {
        RemoveAllBuilds();
        Code = Run(Probe, L"\"Windows.Foundation.FoundationContract\"");
        ok(Code == FROM_SYSTEM, "Damage %d: no build: got %lu\n", Kind, Code);
        if (!FindBuild(Base, Build))
        {
            ok(FALSE, "Damage %d: no build to damage\n", Kind);
            continue;
        }
        StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s\\Windows.Foundation.FoundationContract.dll", Build);
        ok(Damage(Path, Kind), "Damage %d failed with %lu\n", Kind, GetLastError());
        Code = Run(Probe, L"\"Windows.Foundation.FoundationContract\"");
        ok(Code == FROM_SYSTEM, "Damage %d was not repaired: got %lu\n", Kind, Code);
    }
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

    RemoveAllBuilds();
    CheckLimitedUser(L"probe.exe", "Windows.Foundation.UniversalApiContract");
    RemoveAllBuilds();

    CHECK(L"probe.exe", "System.Runtime.WindowsRuntime", FROM_SYSTEM);
    CheckRebuild();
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
