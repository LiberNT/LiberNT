/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the adapter descriptions in the captured output of ipconfig
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winsock2.h>
#include <iphlpapi.h>
#include <stdio.h>

/* Fails when ipconfig does, or when its output does not fit */
static
BOOL
CaptureIpconfig(PCHAR Output, DWORD Size)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH];
    HANDLE Read, Write;
    DWORD Total = 0, Count, Length, ExitCode = ERROR_GEN_FAILURE;
    BOOL Ret;

    Length = GetSystemDirectoryW(Command, RTL_NUMBER_OF(Command) - 20);
    if (Length == 0 || Length >= RTL_NUMBER_OF(Command) - 20)
        return FALSE;
    wcscat(Command, L"\\ipconfig.exe /all");

    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return FALSE;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);

    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    CloseHandle(Write);
    if (Ret)
    {
        while (Total < Size - 1 && ReadFile(Read, Output + Total, Size - 1 - Total, &Count, NULL) && Count != 0)
            Total += Count;
        /* A full buffer may miss the end of the output, and closing the pipe ends a child that still writes */
        CloseHandle(Read);
        Read = NULL;
        WaitForSingleObject(Process.hProcess, INFINITE);
        if (!GetExitCodeProcess(Process.hProcess, &ExitCode))
            ExitCode = ERROR_GEN_FAILURE;
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    if (Read != NULL)
        CloseHandle(Read);
    Output[Total] = ANSI_NULL;
    ok(!Ret || ExitCode == 0, "ipconfig returned %lu\n", ExitCode);
    ok(Total < Size - 1, "The output of ipconfig does not fit in %lu bytes\n", Size);
    return Ret && ExitCode == 0 && Total < Size - 1;
}

/* The list can grow between asking for its size and reading it */
static
PIP_ADAPTER_INFO
GetAdapterList(PULONG Error)
{
    PIP_ADAPTER_INFO Adapters = NULL, Larger;
    ULONG Size = 0;

    while ((*Error = GetAdaptersInfo(Adapters, &Size)) == ERROR_BUFFER_OVERFLOW)
    {
        Larger = Adapters ? HeapReAlloc(GetProcessHeap(), 0, Adapters, Size) : HeapAlloc(GetProcessHeap(), 0, Size);
        if (Larger == NULL)
        {
            *Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Adapters = Larger;
    }
    if (*Error != ERROR_SUCCESS && Adapters != NULL)
    {
        HeapFree(GetProcessHeap(), 0, Adapters);
        Adapters = NULL;
    }
    return Adapters;
}

START_TEST(IpconfigOutput)
{
    static CHAR Output[0x10000];
    PIP_ADAPTER_INFO Adapters, Adapter;
    PCHAR Mac, Line, Found;
    CHAR Address[32];
    ULONG Error, Checked = 0;

    Adapters = GetAdapterList(&Error);
    if (Error == ERROR_NO_DATA)
    {
        skip("No network adapter\n");
        return;
    }
    ok_dec(Error, ERROR_SUCCESS);
    if (Adapters == NULL)
        return;
    if (!CaptureIpconfig(Output, sizeof(Output)))
    {
        ok(FALSE, "No complete output from ipconfig\n");
        HeapFree(GetProcessHeap(), 0, Adapters);
        return;
    }

    for (Adapter = Adapters; Adapter != NULL; Adapter = Adapter->Next)
    {
        if (Adapter->AddressLength != 6)
            continue;
        sprintf(Address, "%02X-%02X-%02X-%02X-%02X-%02X", Adapter->Address[0], Adapter->Address[1], Adapter->Address[2],
                Adapter->Address[3], Adapter->Address[4], Adapter->Address[5]);
        Mac = strstr(Output, Address);
        ok(Mac != NULL, "ipconfig does not list %s\n", Address);
        if (Mac == NULL)
            continue;

        /* The description has the line before the physical address */
        for (Line = Mac; Line > Output && Line[-1] != '\n'; Line--);
        if (Line > Output)
            Line--;
        *Line = ANSI_NULL;
        for (; Line > Output && Line[-1] != '\n'; Line--);
        Found = strstr(Line, Adapter->Description);
        ok(Found != NULL, "%s: the line before the address is \"%s\", expected \"%s\"\n", Address, Line, Adapter->Description);
        Line[strlen(Line)] = '\n';
        Checked++;
    }

    if (Checked == 0)
        skip("No Ethernet adapter\n");
    HeapFree(GetProcessHeap(), 0, Adapters);
}
