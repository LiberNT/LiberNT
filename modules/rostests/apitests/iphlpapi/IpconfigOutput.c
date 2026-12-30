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

/* The output goes to a file, so ipconfig never waits for a reader and the file is complete once it has ended */
static
BOOL
RunIpconfig(HANDLE File)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Length, Wait, ExitCode = 0;
    WCHAR Command[MAX_PATH];
    BOOL Ret;

    Length = GetSystemDirectoryW(Command, RTL_NUMBER_OF(Command) - 20);
    ok(Length != 0 && Length < RTL_NUMBER_OF(Command) - 20, "No system directory, error %lu\n", GetLastError());
    if (Length == 0 || Length >= RTL_NUMBER_OF(Command) - 20)
        return FALSE;
    wcscat(Command, L"\\ipconfig.exe /all");

    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdOutput = File;
    Startup.hStdError = File;
    Ret = CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process);
    ok(Ret, "Could not start ipconfig, error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;

    Wait = WaitForSingleObject(Process.hProcess, 30000);
    ok(Wait == WAIT_OBJECT_0, "ipconfig did not end, wait %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
    {
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
        WaitForSingleObject(Process.hProcess, 5000);
    }
    Ret = GetExitCodeProcess(Process.hProcess, &ExitCode);
    ok(Ret, "No exit code, error %lu\n", GetLastError());
    ok(ExitCode == 0, "ipconfig returned %lu\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Wait == WAIT_OBJECT_0 && Ret && ExitCode == 0;
}

static
BOOL
ReadOutput(HANDLE File, PCHAR Output, DWORD Size)
{
    LARGE_INTEGER Length;
    DWORD Read = 0;
    BOOL Ret;

    Ret = GetFileSizeEx(File, &Length);
    ok(Ret, "No output size, error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;
    ok(Length.QuadPart > 0 && Length.QuadPart < Size, "The output of ipconfig has %I64d bytes\n", Length.QuadPart);
    if (Length.QuadPart <= 0 || Length.QuadPart >= Size)
        return FALSE;
    Ret = SetFilePointer(File, 0, NULL, FILE_BEGIN) == 0 && ReadFile(File, Output, Length.LowPart, &Read, NULL);
    ok(Ret && Read == Length.LowPart, "Read %lu of %lu bytes, error %lu\n", Read, Length.LowPart, GetLastError());
    if (!Ret || Read != Length.LowPart)
        return FALSE;
    Output[Read] = ANSI_NULL;
    return TRUE;
}

static
BOOL
CaptureIpconfig(PCHAR Output, DWORD Size)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    DWORD Length;
    HANDLE File;
    BOOL Ret;

    Length = GetTempPathW(RTL_NUMBER_OF(Directory), Directory);
    Ret = Length != 0 && Length < RTL_NUMBER_OF(Directory) && GetTempFileNameW(Directory, L"ipc", 0, Path) != 0;
    ok(Ret, "No temporary file, error %lu\n", GetLastError());
    if (!Ret)
        return FALSE;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, &Attributes, TRUNCATE_EXISTING, FILE_ATTRIBUTE_TEMPORARY, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Could not open %ls, error %lu\n", Path, GetLastError());
    Ret = FALSE;
    if (File != INVALID_HANDLE_VALUE)
    {
        Ret = RunIpconfig(File) && ReadOutput(File, Output, Size);
        CloseHandle(File);
    }
    ok(DeleteFileW(Path), "Could not delete %ls, error %lu\n", Path, GetLastError());
    return Ret;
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
