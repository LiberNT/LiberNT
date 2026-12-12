/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wlanscan scan-status output with the virtual Wi-Fi adapter
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>

#include <winreg.h>
#include <winuser.h>
#include <wlanapi.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>

#include "vwifi.h"

#define WLANSCAN_OUTPUT_SIZE 65536

static DWORD
RunCapture(PCWSTR Executable, PSTR Output, DWORD OutputSize, PDWORD OutputLength)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR CommandLine[MAX_PATH * 2];
    HANDLE Read, Write;
    DWORD Total = 0, Got, ExitCode = MAXDWORD;

    Output[0] = 0;
    *OutputLength = 0;
    if (!CreatePipe(&Read, &Write, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\"", Executable);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Total + 1 < OutputSize && ReadFile(Read, Output + Total, OutputSize - Total - 1, &Got, NULL) && Got)
        Total += Got;
    Output[Total] = 0;
    *OutputLength = Total;
    CloseHandle(Read);
    if (WaitForSingleObject(Process.hProcess, 20000) == WAIT_OBJECT_0)
        GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return ExitCode;
}

static BOOL
FindWlanscan(PWSTR Path, DWORD Count)
{
    PWSTR Slash;
    DWORD Length;

    Length = GetModuleFileNameW(NULL, Path, Count);
    if (Length && Length < Count)
    {
        Slash = wcsrchr(Path, L'\\');
        if (Slash)
        {
            wcscpy(Slash + 1, L"wlanscan.exe");
            if (GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES)
                return TRUE;
        }
    }
    Length = GetSystemDirectoryW(Path, Count);
    if (!Length || Length + sizeof("\\wlanscan.exe") / sizeof(WCHAR) > Count)
        return FALSE;
    wcscat(Path, L"\\wlanscan.exe");
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static DWORD
WirelessInterfaceCount(HANDLE Client)
{
    PWLAN_INTERFACE_INFO_LIST List = NULL;
    DWORD Count = 0;

    if (WlanEnumInterfaces(Client, NULL, &List) == ERROR_SUCCESS && List != NULL)
    {
        Count = List->dwNumberOfItems;
        WlanFreeMemory(List);
    }
    return Count;
}

static BOOL
ContainsText(PCSTR Output, DWORD OutputLength, PCSTR Text)
{
    DWORD Index, Index2;
    DWORD TextLength = (DWORD)strlen(Text);

    for (Index = 0; Index + TextLength <= OutputLength; Index++)
    {
        if (!memcmp(Output + Index, Text, TextLength))
            return TRUE;
    }
    for (Index = 0; Index + TextLength * 2 <= OutputLength; Index++)
    {
        for (Index2 = 0; Index2 < TextLength; Index2++)
        {
            if (Output[Index + Index2 * 2] != Text[Index2] || Output[Index + Index2 * 2 + 1] != 0)
                break;
        }
        if (Index2 == TextLength)
            return TRUE;
    }
    return FALSE;
}

static void
CheckNoInterfaceOutput(PCSTR Output, DWORD OutputLength, DWORD ExitCode)
{
    ok(ExitCode == 0, "wlanscan exit code %lu\n", ExitCode);
    ok(ContainsText(Output, OutputLength, "No wireless interfaces present."),
       "no-interface output missing:\n%s\n", Output);
}

static void
CheckScanOutput(PCSTR Output, DWORD OutputLength, DWORD ExitCode)
{
    ok(ExitCode == 0, "wlanscan exit code %lu\n", ExitCode);
    ok(ContainsText(Output, OutputLength, "Scanning..."), "scan start missing:\n%s\n", Output);
    ok(ContainsText(Output, OutputLength, "Scan status: complete"), "scan completion missing:\n%s\n", Output);
    ok(ContainsText(Output, OutputLength, "Results: fresh scan data"), "fresh-result status missing:\n%s\n", Output);
    ok(ContainsText(Output, OutputLength, "ReactOS-Open"), "open virtual network missing:\n%s\n", Output);
    ok(ContainsText(Output, OutputLength, "ReactOS-WPA2"), "secured virtual network missing:\n%s\n", Output);
}

START_TEST(WlanScanUtility)
{
    WCHAR Wlanscan[MAX_PATH];
    CHAR Output[WLANSCAN_OUTPUT_SIZE];
    SP_DEVINFO_DATA Device;
    HDEVINFO Devices = INVALID_HANDLE_VALUE;
    DWORD NegotiatedVersion;
    DWORD Error, ExitCode, OutputLength;
    HANDLE Client;
    GUID Interface;
    BOOL Installed;

    Error = WlanOpenHandle(WLAN_API_VERSION_2_0, NULL, &NegotiatedVersion, &Client);
    if (Error == ERROR_SERVICE_NOT_ACTIVE)
    {
        skip("WlanSvc is not running\n");
        return;
    }
    ok(Error == ERROR_SUCCESS, "WlanOpenHandle failed: %lu\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    if (!FindWlanscan(Wlanscan, ARRAYSIZE(Wlanscan)))
    {
        skip("wlanscan.exe is missing\n");
        WlanCloseHandle(Client, NULL);
        return;
    }

    Installed = InstallVwifi(&Devices, &Device);
    if (Installed)
    {
        if (!WaitInterface(Client, Devices, &Device, &Interface))
        {
            ok(FALSE, "Wireless interface never appeared for the vwifi adapter\n");
            RemoveVwifi(Devices, &Device);
            WlanCloseHandle(Client, NULL);
            return;
        }
        trace("testing wlanscan with the virtual Wi-Fi adapter\n");
        ExitCode = RunCapture(Wlanscan, Output, sizeof(Output), &OutputLength);
        RemoveVwifi(Devices, &Device);
        CheckScanOutput(Output, OutputLength, ExitCode);
    }
    else if (WirelessInterfaceCount(Client) == 0)
    {
        trace("testing wlanscan without wireless interfaces\n");
        ExitCode = RunCapture(Wlanscan, Output, sizeof(Output), &OutputLength);
        CheckNoInterfaceOutput(Output, OutputLength, ExitCode);
    }
    else
    {
        skip("The virtual Wi-Fi adapter is unavailable and a hardware interface is present\n");
    }

    WlanCloseHandle(Client, NULL);
}
