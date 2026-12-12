/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     netsh reports a command it does not know when run from the command line
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wlanapi.h>
#include <stdio.h>
#include <string.h>

static DWORD RunNetsh(PCWSTR Arguments, PCSTR Input, PSTR Output, DWORD OutputSize)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[MAX_PATH + 64], System[MAX_PATH];
    HANDLE InputRead = NULL, InputWrite = NULL, OutputRead = NULL, OutputWrite = NULL;
    DWORD InputLength = strlen(Input), Length, Available, ExitCode = MAXDWORD;

    Output[0] = 0;
    if (!CreatePipe(&InputRead, &InputWrite, &Security, 0) ||
        !CreatePipe(&OutputRead, &OutputWrite, &Security, OutputSize))
        goto Cleanup;
    if (!SetHandleInformation(InputWrite, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(OutputRead, HANDLE_FLAG_INHERIT, 0))
        goto Cleanup;
    if (InputLength && (!WriteFile(InputWrite, Input, InputLength, &Length, NULL) || Length != InputLength))
        goto Cleanup;
    CloseHandle(InputWrite);
    InputWrite = NULL;

    GetSystemDirectoryW(System, ARRAYSIZE(System));
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\\netsh.exe\" %ls", System, Arguments);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = InputRead;
    Startup.hStdOutput = Startup.hStdError = OutputWrite;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
        goto Cleanup;
    CloseHandle(OutputWrite);
    OutputWrite = NULL;

    if (WaitForSingleObject(Process.hProcess, 5000) == WAIT_OBJECT_0)
    {
        GetExitCodeProcess(Process.hProcess, &ExitCode);
        if (PeekNamedPipe(OutputRead, NULL, 0, NULL, &Available, NULL) && Available &&
            ReadFile(OutputRead, Output, min(Available, OutputSize - 1), &Length, NULL))
            Output[Length] = 0;
    }
    else
    {
        TerminateProcess(Process.hProcess, 255);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);

Cleanup:
    if (InputRead)
        CloseHandle(InputRead);
    if (InputWrite)
        CloseHandle(InputWrite);
    if (OutputRead)
        CloseHandle(OutputRead);
    if (OutputWrite)
        CloseHandle(OutputWrite);
    return ExitCode;
}

START_TEST(commandline)
{
    CHAR Output[4096];
    DWORD ExitCode;

    ExitCode = RunNetsh(L"", "", Output, sizeof(Output));
    ok(ExitCode == 0, "Empty redirected input returned %lu.\n", ExitCode);
    ok(!strcmp(Output, "netsh>"), "Empty redirected input printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"-c interface", "", Output, sizeof(Output));
    ok(ExitCode == 0, "Empty redirected input in the interface context returned %lu.\n", ExitCode);
    ok(!strcmp(Output, "netsh interface>"), "Interface context printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"", "\r\n \t\r\n", Output, sizeof(Output));
    ok(ExitCode == 0, "Blank redirected input returned %lu.\n", ExitCode);
    ok(!strcmp(Output, "netsh>netsh>netsh>"), "Blank redirected input printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"", "exit", Output, sizeof(Output));
    ok(ExitCode == 0, "Unterminated exit command returned %lu.\n", ExitCode);
    ok(!strncmp(Output, "netsh>", 6) && !strstr(Output + 6, "netsh>"),
       "Unterminated exit command printed \"%s\".\n", Output);

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The message check needs an English user interface\n");
        return;
    }

    ExitCode = RunNetsh(L"", "lntnosuchcommand", Output, sizeof(Output));
    ok(ExitCode == 1, "Unterminated unknown command returned %lu.\n", ExitCode);
    ok(strstr(Output, "The following command was not found: lntnosuchcommand.") &&
       (!strncmp(Output, "netsh>", 6) && strstr(Output + 6, "netsh>")), "Unterminated unknown command printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"", "lntnosuchcommand\r\n\r\nexit\r\n", Output, sizeof(Output));
    ok(ExitCode == 1, "Successful exit after an unknown command returned %lu.\n", ExitCode);
    ok(strstr(Output, "The following command was not found: lntnosuchcommand.") && strstr(Output, "netsh>netsh>"),
       "Unknown command followed by blank input and exit printed \"%s\".\n", Output);

    ExitCode = RunNetsh(L"lntnosuchcommand", "", Output, sizeof(Output));
    ok(ExitCode == 1, "exit code %lu\n", ExitCode);
    ok(strstr(Output, "The following command was not found: lntnosuchcommand.") != NULL, "output \"%s\"\n", Output);

    ExitCode = RunNetsh(L"interface lntnosuchcommand", "", Output, sizeof(Output));
    ok(ExitCode == 1, "exit code %lu\n", ExitCode);
    ok(strstr(Output, "The following command was not found: interface lntnosuchcommand.") != NULL, "output \"%s\"\n",
       Output);
}

static BOOL HelperListHasContext(PCSTR Output, PCSTR Guid, PCSTR Context)
{
    PCSTR Line = strstr(Output, Guid);
    SIZE_T Length, ContextLength = strlen(Context);

    if (!Line)
        return FALSE;
    Length = strcspn(Line, "\r\n");
    return Length > ContextLength + 1 && Line[Length - ContextLength - 1] == ' ' &&
           !strncmp(Line + Length - ContextLength, Context, ContextLength);
}

START_TEST(wlan)
{
    static const char ServiceStopped[] = "The Wireless AutoConfig Service (wlansvc) is not running.";
    static const char NoInterface[] = "There is no wireless interface on the system.";
    static const char NoSuchInterface[] = "There is no such wireless interface on the system.";
    static const WCHAR *const InvalidNetworkArguments[] =
    {
        L"wlan show networks mode=invalid",
        L"wlan show networks mode=bssid mode=ssid",
        L"wlan show networks unknown=yes",
        L"wlan show networks \"lnt nonexistent wireless interface\" bssid"
    };
    PWLAN_INTERFACE_INFO_LIST Interfaces;
    HANDLE Client;
    CHAR Output[4096];
    DWORD Version, Error, State, ExitCode, i;

    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The WLAN output check needs an English user interface\n");
        return;
    }
    if (!LoadLibraryExW(L"wlanapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32))
    {
        skip("The wireless LAN API is not installed\n");
        return;
    }

    ExitCode = RunNetsh(L"show helper", "", Output, sizeof(Output));
    ok(ExitCode == 0 && HelperListHasContext(Output, "{D424E730-1DB7-4287-8C9B-0774F5AD0576}", "wlan"),
       "Helper list returned %lu and printed \"%s\".\n", ExitCode, Output);

    ExitCode = RunNetsh(L"wlan show interfaces /?", "", Output, sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, "Usage:") && strstr(Output, "show interfaces"),
       "Interface help returned %lu and printed \"%s\".\n", ExitCode, Output);
    ExitCode = RunNetsh(L"wlan show profiles /?", "", Output, sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, "Usage:") && strstr(Output, "show profiles"),
       "Profile help returned %lu and printed \"%s\".\n", ExitCode, Output);
    ExitCode = RunNetsh(L"wlan show autoconfig /?", "", Output, sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, "Usage:") && strstr(Output, "show autoconfig"),
       "Autoconfig help returned %lu and printed \"%s\".\n", ExitCode, Output);
    ExitCode = RunNetsh(L"wlan show networks /?", "", Output, sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, "Usage:") && strstr(Output, "show networks") && strstr(Output, "bssid"),
       "Network help returned %lu and printed \"%s\".\n", ExitCode, Output);
    for (i = 0; i < ARRAYSIZE(InvalidNetworkArguments); ++i)
    {
        ExitCode = RunNetsh(InvalidNetworkArguments[i], "", Output, sizeof(Output));
        ok(ExitCode == 1 && strstr(Output, "One or more parameters") && strstr(Output, "show networks"),
           "%ls returned %lu and printed \"%s\".\n", InvalidNetworkArguments[i], ExitCode, Output);
    }
    ExitCode = RunNetsh(L"wlan show autoconfig interface=\"lnt nonexistent wireless interface\"", "", Output, sizeof(Output));
    ok(ExitCode == 1 && strstr(Output, "Usage:") && strstr(Output, "show autoconfig"),
       "Autoconfig with an argument returned %lu and printed \"%s\".\n", ExitCode, Output);
    ExitCode = RunNetsh(L"wlan show lntnosuchcommand", "", Output, sizeof(Output));
    ok(ExitCode == 1 && strstr(Output, "The following command was not found: wlan show lntnosuchcommand."),
       "Unknown WLAN command returned %lu and printed \"%s\".\n", ExitCode, Output);

    State = WlanOpenHandle(WLAN_API_VERSION_2_0, NULL, &Version, &Client);
    if (State == ERROR_SERVICE_NOT_ACTIVE || State == RPC_S_SERVER_UNAVAILABLE)
    {
        ExitCode = RunNetsh(L"wlan show interfaces", "", Output, sizeof(Output));
        ok(ExitCode == 1 && strstr(Output, ServiceStopped),
           "Interfaces with WLAN stopped returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show profiles", "", Output, sizeof(Output));
        ok(ExitCode == 1 && strstr(Output, ServiceStopped),
           "Profiles with WLAN stopped returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show autoconfig", "", Output, sizeof(Output));
        ok(ExitCode == 1 && strstr(Output, ServiceStopped),
           "Autoconfig with WLAN stopped returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show networks bssid", "", Output, sizeof(Output));
        ok(ExitCode == 1 && strstr(Output, ServiceStopped),
           "Detailed networks with WLAN stopped returned %lu and printed \"%s\".\n", ExitCode, Output);
        return;
    }
    if (State != ERROR_SUCCESS)
    {
        skip("WlanOpenHandle returned %lu.\n", State);
        return;
    }
    Error = WlanEnumInterfaces(Client, NULL, &Interfaces);
    WlanCloseHandle(Client, NULL);
    if (Error != ERROR_SUCCESS)
    {
        skip("WlanEnumInterfaces returned %lu.\n", Error);
        return;
    }
    State = Interfaces->dwNumberOfItems;
    WlanFreeMemory(Interfaces);
    if (!State)
    {
        ExitCode = RunNetsh(L"wlan show interfaces", "", Output, sizeof(Output));
        ok(ExitCode == 0 && strstr(Output, NoInterface),
           "Interfaces with no adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show profiles", "", Output, sizeof(Output));
        ok(ExitCode == 0 && strstr(Output, NoInterface),
           "Profiles with no adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show autoconfig", "", Output, sizeof(Output));
        ok(ExitCode == 0 && strstr(Output, "Wireless LAN settings"),
           "Autoconfig with no adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show networks", "", Output, sizeof(Output));
        ok(ExitCode == 0 && strstr(Output, NoInterface),
           "Networks with no adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
        ExitCode = RunNetsh(L"wlan show networks mode=bssid", "", Output, sizeof(Output));
        ok(ExitCode == 0 && strstr(Output, NoInterface),
           "Detailed networks with no adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
    }

    ExitCode = RunNetsh(L"wlan show profiles interface=\"lnt nonexistent wireless interface\"", "", Output, sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, NoSuchInterface),
       "Profiles on an unknown adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
    ExitCode = RunNetsh(L"wlan show networks interface=\"lnt nonexistent wireless interface\" bssid", "", Output,
                       sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, NoSuchInterface),
       "Detailed networks on an unknown adapter returned %lu and printed \"%s\".\n", ExitCode, Output);
    ExitCode = RunNetsh(L"wlan show networks mode=ssid interface=\"lnt nonexistent wireless interface\"", "", Output,
                       sizeof(Output));
    ok(ExitCode == 0 && strstr(Output, NoSuchInterface),
       "Networks with reordered options returned %lu and printed \"%s\".\n", ExitCode, Output);
}
