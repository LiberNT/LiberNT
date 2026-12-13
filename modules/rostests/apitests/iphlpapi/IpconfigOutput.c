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

static
BOOL
CaptureIpconfig(PCHAR Output, DWORD Size)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Command[MAX_PATH];
    HANDLE Read, Write;
    DWORD Total = 0, Count;
    BOOL Ret;

    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return FALSE;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);

    GetSystemDirectoryW(Command, RTL_NUMBER_OF(Command) - 20);
    wcscat(Command, L"\\ipconfig.exe /all");
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    CloseHandle(Write);
    if (Ret)
    {
        while (Total < Size - 1 && ReadFile(Read, Output + Total, Size - 1 - Total, &Count, NULL) && Count != 0)
            Total += Count;
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Read);
    Output[Total] = ANSI_NULL;
    return Ret;
}

START_TEST(IpconfigOutput)
{
    static CHAR Output[0x10000];
    PIP_ADAPTER_INFO Adapters, Adapter;
    PCHAR Mac, Line, Found;
    CHAR Address[32];
    ULONG Size = 0, Checked = 0;

    if (GetAdaptersInfo(NULL, &Size) != ERROR_BUFFER_OVERFLOW)
    {
        skip("No network adapter\n");
        return;
    }
    Adapters = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Adapters != NULL, "No memory\n");
    if (Adapters == NULL)
        return;
    ok_dec(GetAdaptersInfo(Adapters, &Size), ERROR_SUCCESS);
    ok(CaptureIpconfig(Output, sizeof(Output)), "ipconfig did not start, error %lu\n", GetLastError());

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
