/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build the Windows Runtime contract assemblies next to an installed Wine Mono
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "libernt.h"
#include "oobe.h"

#define NDEBUG
#include <debug.h>

static const BYTE EcmaPublicKey[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0 };

static const struct
{
    PCWSTR Name;
    PCWSTR Sources[2];
    PCWSTR References[2];
    BOOL Signed;
} Contracts[] =
{
    { L"System.Runtime.WindowsRuntime", { L"WindowsRuntime.cs" }, { NULL }, TRUE },
    { L"Windows.Foundation.FoundationContract", { L"FoundationContract.cs", L"WinRT.cs" }, { NULL }, FALSE },
    { L"Windows.Foundation.UniversalApiContract", { L"UniversalApiContract.cs", L"WinRT.cs" },
      { L"System.Runtime.WindowsRuntime", L"Windows.Foundation.FoundationContract" }, FALSE },
};

static DWORD
RunCompiler(
    _In_ PCWSTR Compiler,
    _Inout_ PWSTR CommandLine)
{
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInfo;
    DWORD ExitCode;

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    if (!CreateProcessW(Compiler, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                        &StartupInfo, &ProcessInfo))
    {
        return GetLastError();
    }

    WaitForSingleObject(ProcessInfo.hProcess, INFINITE);
    if (!GetExitCodeProcess(ProcessInfo.hProcess, &ExitCode))
        ExitCode = GetLastError();
    else if (ExitCode != 0)
        ExitCode = ERROR_INSTALL_FAILURE;
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    return ExitCode;
}

static DWORD
WriteKey(
    _In_ PCWSTR Path)
{
    HANDLE File;
    DWORD Written, Error = ERROR_SUCCESS;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!WriteFile(File, EcmaPublicKey, sizeof(EcmaPublicKey), &Written, NULL))
        Error = GetLastError();
    else if (Written != sizeof(EcmaPublicKey))
        Error = ERROR_WRITE_FAULT;
    CloseHandle(File);
    return Error;
}

DWORD
BuildMonoContracts(
    _In_ PCWSTR MonoLibrary,
    _In_ PCWSTR Sources,
    _In_ PCWSTR Output)
{
    WCHAR Compiler[MAX_PATH], Key[MAX_PATH], CommandLine[4096];
    DWORD Error;
    ULONG i, j;
    PWSTR End;
    size_t Left;

    ASSERT(MonoLibrary && Sources && Output);

    if (FAILED(StringCchPrintfW(Compiler, ARRAYSIZE(Compiler), L"%s\\mcs.exe", MonoLibrary)) ||
        FAILED(StringCchPrintfW(Key, ARRAYSIZE(Key), L"%s\\ecma.pub", Output)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }

    Error = WriteKey(Key);
    for (i = 0; Error == ERROR_SUCCESS && i < ARRAYSIZE(Contracts); i++)
    {
        if (FAILED(StringCchPrintfExW(CommandLine, ARRAYSIZE(CommandLine), &End, &Left, 0,
                                      L"\"%s\" -nologo -noconfig -nostdlib -target:library -optimize+"
                                      L" -r:\"%s\\mscorlib.dll\" -out:\"%s\\%s.dll\"",
                                      Compiler, MonoLibrary, Output, Contracts[i].Name)))
        {
            Error = ERROR_BUFFER_OVERFLOW;
        }
        if (Error == ERROR_SUCCESS && Contracts[i].Signed &&
            FAILED(StringCchPrintfExW(End, Left, &End, &Left, 0, L" -delaysign+ -keyfile:\"%s\"", Key)))
        {
            Error = ERROR_BUFFER_OVERFLOW;
        }
        for (j = 0; Error == ERROR_SUCCESS && j < ARRAYSIZE(Contracts[i].References) && Contracts[i].References[j]; j++)
        {
            if (FAILED(StringCchPrintfExW(End, Left, &End, &Left, 0, L" -r:\"%s\\%s.dll\"",
                                          Output, Contracts[i].References[j])))
            {
                Error = ERROR_BUFFER_OVERFLOW;
            }
        }
        for (j = 0; Error == ERROR_SUCCESS && j < ARRAYSIZE(Contracts[i].Sources) && Contracts[i].Sources[j]; j++)
        {
            if (FAILED(StringCchPrintfExW(End, Left, &End, &Left, 0, L" \"%s\\%s\"", Sources, Contracts[i].Sources[j])))
                Error = ERROR_BUFFER_OVERFLOW;
        }
        if (Error == ERROR_SUCCESS)
            Error = RunCompiler(Compiler, CommandLine);
        if (Error != ERROR_SUCCESS)
            DPRINT1("%S was not built: %lu\n", Contracts[i].Name, Error);
    }

    DeleteFileW(Key);
    return Error;
}

DWORD
InstallMonoContracts(
    _In_ PCWSTR Folder)
{
    WCHAR Library[MAX_PATH], Output[MAX_PATH], Sources[MAX_PATH];
    DWORD Length;
    PWSTR Slash;

    ASSERT(Folder && Folder[0]);

    Length = GetSystemWindowsDirectoryW(Library, ARRAYSIZE(Library));
    if (Length == 0 || Length >= ARRAYSIZE(Library))
        return ERROR_BUFFER_OVERFLOW;
    Length = GetModuleFileNameW(NULL, Sources, ARRAYSIZE(Sources));
    if (Length == 0 || Length >= ARRAYSIZE(Sources))
        return ERROR_BUFFER_OVERFLOW;
    Slash = wcsrchr(Sources, L'\\');
    if (!Slash)
        return ERROR_BAD_PATHNAME;

    if (FAILED(StringCchCatW(Library, ARRAYSIZE(Library), L"\\mono\\mono-2.0\\lib\\mono\\4.5")) ||
        FAILED(StringCchPrintfW(Output, ARRAYSIZE(Output), L"%s\\Facades", Library)) ||
        FAILED(StringCchCopyW(Slash + 1, ARRAYSIZE(Sources) - (Slash + 1 - Sources), Folder)))
    {
        return ERROR_BUFFER_OVERFLOW;
    }

    return BuildMonoContracts(Library, Sources, Output);
}
