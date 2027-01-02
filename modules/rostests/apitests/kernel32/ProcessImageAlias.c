/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the image name of a process whose file was mapped under another name before
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/obfuncs.h>
#include <ndk/psfuncs.h>

static WCHAR Folder[MAX_PATH];

/* Copies this program and gives back both names of the copy */
static BOOL
MakeProgram(PCWSTR Name, PWSTR Long, PWSTR Short)
{
    WCHAR Own[MAX_PATH];

    GetModuleFileNameW(NULL, Own, MAX_PATH);
    StringCchPrintfW(Long, MAX_PATH, L"%s%s", Folder, Name);
    ok(CopyFileW(Own, Long, FALSE), "%S: error %lu\n", Long, GetLastError());
    ok(GetShortPathNameW(Long, Short, MAX_PATH) != 0, "%S: error %lu\n", Long, GetLastError());
    return lstrcmpiW(wcsrchr(Long, L'\\'), wcsrchr(Short, L'\\')) != 0;
}

static HANDLE
MapImage(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_EXECUTE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    HANDLE Section = CreateFileMappingW(File, NULL, PAGE_EXECUTE_READ | SEC_IMAGE, 0, 0, NULL);

    ok(Section != NULL, "%S: error %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Section;
}

static void
CheckName(int Line, HANDLE Process, PCWSTR Path, PCWSTR NativePath)
{
    WCHAR Name[MAX_PATH] = L"", Native[MAX_PATH] = L"";
    DWORD Length = MAX_PATH;
    PCWSTR File = wcsrchr(Path, L'\\') + 1, NativeFile = wcsrchr(NativePath, L'\\') + 1;

    ok_(__FILE__, Line)(QueryFullProcessImageNameW(Process, 0, Name, &Length), "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(wcsrchr(Name, L'\\') && !wcscmp(wcsrchr(Name, L'\\') + 1, File), "name [%S], expected [%S]\n", Name, File);
    Length = MAX_PATH;
    ok_(__FILE__, Line)(QueryFullProcessImageNameW(Process, PROCESS_NAME_NATIVE, Native, &Length), "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(wcsrchr(Native, L'\\') && !wcscmp(wcsrchr(Native, L'\\') + 1, NativeFile), "native name [%S], expected [%S]\n", Native,
                         NativeFile);
}

static void
CheckStart(int Line, PCWSTR Path, PCWSTR ClonePath)
{
    WCHAR Command[] = L"x y";
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Copy = NULL;
    NTSTATUS Status;

    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Process))
    {
        ok_(__FILE__, Line)(0, "%S: error %lu\n", Path, GetLastError());
        return;
    }
    CheckName(Line, Process.hProcess, Path, Path);
    if (ClonePath)
    {
        Status = NtCreateProcessEx(&Copy, PROCESS_ALL_ACCESS, NULL, Process.hProcess, 0, NULL, NULL, NULL, 0);
        ok_(__FILE__, Line)(Status == STATUS_SUCCESS, "clone: status %lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            CheckName(Line, Copy, ClonePath, Path);
            NtTerminateProcess(Copy, 0);
            NtClose(Copy);
        }
    }
    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, INFINITE);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(ProcessImageAlias)
{
    static const PCWSTR Names[] = { L"started by both.exe", L"mapped by alias.exe", L"asked by alias.exe", L"section of alias.exe" };
    WCHAR Long[MAX_PATH], Short[MAX_PATH];
    HANDLE Held, Section, Process = NULL;
    NTSTATUS Status;
    DWORD Type;
    ULONG i;

    GetModuleFileNameW(NULL, Folder, MAX_PATH);
    wcscpy(wcsrchr(Folder, L'\\') + 1, L"k32alias");
    CreateDirectoryW(Folder, NULL);
    wcscat(Folder, L"\\");

    if (!MakeProgram(Names[0], Long, Short))
    {
        skip("The volume has no short names\n");
    }
    else
    {
        CheckStart(__LINE__, Short, NULL);
        CheckStart(__LINE__, Long, NULL);
        CheckStart(__LINE__, Short, NULL);

        /* A copy of the process takes the name of the file that made the image, not that of the process */
        MakeProgram(Names[1], Long, Short);
        Held = MapImage(Short);
        CheckStart(__LINE__, Long, Short);
        CloseHandle(Held);
        CheckStart(__LINE__, Long, Short);

        MakeProgram(Names[2], Long, Short);
        ok(GetBinaryTypeW(Short, &Type), "error %lu\n", GetLastError());
        CheckStart(__LINE__, Long, NULL);

        /* A process made from a section takes the name of the file that made the image */
        MakeProgram(Names[3], Long, Short);
        Held = MapImage(Short);
        Section = MapImage(Long);
        Status = NtCreateProcessEx(&Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(), 0, Section, NULL, NULL, 0);
        ok(Status == STATUS_SUCCESS, "status %lx\n", Status);
        if (NT_SUCCESS(Status))
        {
            CheckName(__LINE__, Process, Short, Short);
            NtTerminateProcess(Process, 0);
            NtClose(Process);
        }
        CloseHandle(Section);
        CloseHandle(Held);
    }

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        StringCchPrintfW(Long, MAX_PATH, L"%s%s", Folder, Names[i]);
        DeleteFileW(Long);
    }
    RemoveDirectoryW(Folder);
}
