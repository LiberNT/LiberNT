/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check DISM servicing help and unsupported-command diagnostics
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <strsafe.h>

static CHAR Output[32768];

static DWORD
RunDism(PCWSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR System[MAX_PATH], Temp[MAX_PATH], Path[MAX_PATH], Log[MAX_PATH + 4];
    WCHAR Command[MAX_PATH * 2 + 128];
    HANDLE File;
    DWORD Exit = MAXDWORD, Length, Size;

    Output[0] = 0;
    Size = GetSystemDirectoryW(System, ARRAYSIZE(System));
    if (!Size || Size >= ARRAYSIZE(System))
        return MAXDWORD;
    Size = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Size || Size >= ARRAYSIZE(Temp) || !GetTempFileNameW(Temp, L"dsm", 0, Path))
        return MAXDWORD;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &Security, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Path);
        return MAXDWORD;
    }

    StringCchPrintfW(Log, ARRAYSIZE(Log), L"%ls.log", Path);
    if (is_reactos())
        StringCchPrintfW(Command, ARRAYSIZE(Command),
                         L"\"%ls\\dism.exe\" /English \"/LogPath:%ls\" %ls", System, Log, Arguments);
    else
        StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%ls\\dism.exe\" %ls", System, Arguments);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Startup.hStdError = File;
    if (CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Exit);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
        if (ReadFile(File, Output, sizeof(Output) - 1, &Length, NULL))
            Output[Length] = 0;
    }
    else
    {
        trace("Could not start DISM, error %lu\n", GetLastError());
    }

    CloseHandle(File);
    DeleteFileW(Log);
    return Exit;
}

START_TEST(ServicingHelp)
{
    static const char Unavailable[] = "WINDOWS SERVICING SWITCHES (UNAVAILABLE IN LIBERNT)";
    DWORD Exit = RunDism(L"/?");

    if (Exit == ERROR_ELEVATION_REQUIRED && !is_reactos())
    {
        skip("Windows DISM help requires an elevated token\n");
        return;
    }
    ok(Exit == ERROR_SUCCESS, "general DISM help exited with %lu\n", Exit);
    ok(strstr(Output, "/Online") && strstr(Output, "/Image:"),
       "general help omitted a target switch:\n%s\n", Output);
    if (is_reactos())
    {
        ok(strstr(Output, Unavailable) && strstr(Output, "/Cleanup-Image"),
           "general help omitted the servicing availability section:\n%s\n", Output);

        Exit = RunDism(L"/Cleanup-Image /?");
        ok(Exit == ERROR_SUCCESS && strstr(Output, Unavailable),
           "targeted help exited with %lu:\n%s\n", Exit, Output);

        Exit = RunDism(L"/Quiet /Cleanup-Image");
        ok(Exit == ERROR_NOT_SUPPORTED, "standalone /Cleanup-Image exited with %lu\n", Exit);
        ok(strstr(Output, "The /Cleanup-Image command is unavailable in LiberNT DISM.") != NULL,
           "the quiet diagnostic omitted the command:\n%s\n", Output);
    }

    Exit = RunDism(L"/Get-ImageInfo /?");
    ok(Exit == ERROR_SUCCESS && strstr(Output, "/Get-ImageInfo"),
       "imaging help exited with %lu:\n%s\n", Exit, Output);
    ok(!strstr(Output, Unavailable), "targeted imaging help included the servicing availability section\n");
}
