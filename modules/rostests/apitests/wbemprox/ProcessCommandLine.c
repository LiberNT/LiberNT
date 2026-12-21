/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that Win32_Process reports the command line of other processes
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "wmitest.h"

static
void
CheckCommandLine(IWbemServices *Services, DWORD ProcessId, const WCHAR *Expected)
{
    IWbemClassObject *Object = NULL;
    WCHAR Path[64];
    VARIANT Value;
    HRESULT hr;

    swprintf(Path, ARRAYSIZE(Path), L"Win32_Process.Handle=\"%lu\"", ProcessId);
    hr = WmiGetObject(Services, Path, &Object);
    ok(hr == S_OK, "GetObject(%ls) returned 0x%08lx\n", Path, hr);
    if (FAILED(hr))
        return;

    VariantInit(&Value);
    hr = IWbemClassObject_Get(Object, L"CommandLine", 0, &Value, NULL, NULL);
    ok(hr == S_OK, "Get(CommandLine) returned 0x%08lx\n", hr);
    ok(V_VT(&Value) == VT_BSTR, "process %lu: CommandLine has type %u\n", ProcessId, V_VT(&Value));
    if (V_VT(&Value) == VT_BSTR)
        ok(!wcscmp(V_BSTR(&Value), Expected), "process %lu: CommandLine %ls, expected %ls\n", ProcessId, V_BSTR(&Value), Expected);
    VariantClear(&Value);
    IWbemClassObject_Release(Object);
}

START_TEST(ProcessCommandLine)
{
    WCHAR CommandLine[MAX_PATH + 64], Expected[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process = { 0 };
    IWbemServices *Services;
    HRESULT hr;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"ROOT\\CIMV2", &hr);
    ok(Services != NULL, "Connecting to ROOT\\CIMV2 failed with 0x%08lx\n", hr);
    if (!Services)
        return;

    CheckCommandLine(Services, GetCurrentProcessId(), GetCommandLineW());

    GetSystemDirectoryW(CommandLine, MAX_PATH);
    wcscat(CommandLine, L"\\cmd.exe /d /c \"rem  wmi command line\" x");
    wcscpy(Expected, CommandLine);
    ok(CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL,
                      &Startup, &Process),
       "CreateProcessW failed with %lu\n", GetLastError());
    if (Process.hProcess)
    {
        CheckCommandLine(Services, Process.dwProcessId, Expected);
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }

    IWbemServices_Release(Services);
    CoUninitialize();
}
