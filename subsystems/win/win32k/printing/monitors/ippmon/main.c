/*
 * PROJECT:     LiberNT Internet Printing Port Monitor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MONITOR2 entry points and monitor lifetime
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static MONITOR2 IppMonitor2 =
{
    sizeof(MONITOR2),
    IppMonEnumPorts,
    IppMonOpenPort,
    NULL,
    IppMonStartDocPort,
    IppMonWritePort,
    IppMonReadPort,
    IppMonEndDocPort,
    IppMonClosePort,
    IppMonAddPort,
    IppMonAddPortEx,
    IppMonConfigurePort,
    IppMonDeletePort,
    IppMonGetPrinterDataFromPort,
    IppMonSetPortTimeOuts,
    IppMonXcvOpenPort,
    IppMonXcvDataPort,
    IppMonXcvClosePort,
    IppMonShutdown,
#if (NTDDI_VERSION >= NTDDI_WINXP)
    NULL,
#endif
#if (NTDDI_VERSION >= NTDDI_WIN7)
    NULL,
    NULL,
#endif
#if (NTDDI_VERSION >= NTDDI_WIN8)
    NULL
#endif
};

static DWORD
IppMonCreateTempDirectory(PWSTR Path, DWORD PathChars)
{
    DWORD Length;
    DWORD Error;

    Length = GetSystemDirectoryW(Path, PathChars);
    if (!Length || Length + 15 >= PathChars)
        return ERROR_INSUFFICIENT_BUFFER;

    CopyMemory(Path + Length, L"\\spool", sizeof(L"\\spool"));
    if (!CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return GetLastError();

    CopyMemory(Path + Length, L"\\spool\\ippmon", sizeof(L"\\spool\\ippmon"));
    Error = CreateDirectoryW(Path, NULL) ? ERROR_SUCCESS : GetLastError();
    if (Error == ERROR_ALREADY_EXISTS)
        Error = ERROR_SUCCESS;

    return Error;
}

LPMONITOR2 WINAPI
InitializePrintMonitor2(PMONITORINIT pMonitorInit, PHANDLE phMonitor)
{
    DWORD Error;
    PIPPMON_HANDLE Monitor;

    if (!pMonitorInit || !phMonitor || pMonitorInit->cbSize < sizeof(MONITORINIT) ||
        !pMonitorInit->hckRegistryRoot || !pMonitorInit->pMonitorReg)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Monitor = DllAllocSplMem(sizeof(*Monitor));
    if (!Monitor)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    ZeroMemory(Monitor, sizeof(*Monitor));

    InitializeCriticalSection(&Monitor->Section);
    InitializeListHead(&Monitor->Endpoints);
    InitializeListHead(&Monitor->LivePorts);
    InitializeListHead(&Monitor->XcvHandles);
    Monitor->RegistryRoot = pMonitorInit->hckRegistryRoot;
    Monitor->Spooler = pMonitorInit->hSpooler;
    Monitor->MonitorReg = pMonitorInit->pMonitorReg;

    Error = IppMonCreateTempDirectory(Monitor->TempDirectory, ARRAYSIZE(Monitor->TempDirectory));
    if (Error != ERROR_SUCCESS)
        goto Failure;

    Monitor->HttpSession = WinHttpOpen(L"LiberNT IPP Port Monitor", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS,
                                       WINHTTP_FLAG_ASYNC);
    if (!Monitor->HttpSession)
    {
        Error = GetLastError();
        goto Failure;
    }

    WinHttpSetTimeouts(Monitor->HttpSession, IPPMON_PROBE_TIMEOUT_MS, IPPMON_PROBE_TIMEOUT_MS,
                       IPPMON_PROBE_TIMEOUT_MS, IPPMON_PROBE_TIMEOUT_MS);

    Error = Monitor->MonitorReg->fpCreateKey(Monitor->RegistryRoot, IPPMONITOR_PORTS_KEY_W, 0,
                                             KEY_READ | KEY_WRITE, NULL, (PHANDLE)&Monitor->PortsKey,
                                             NULL, Monitor->Spooler);
    if (Error != ERROR_SUCCESS)
        goto Failure;

    Error = IppMonLoadEndpoints(Monitor);
    if (Error != ERROR_SUCCESS)
        goto Failure;

    *phMonitor = Monitor;
    SetLastError(ERROR_SUCCESS);
    return &IppMonitor2;

Failure:
    while (!IsListEmpty(&Monitor->Endpoints))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&Monitor->Endpoints);
        IppMonFreeEndpoint(CONTAINING_RECORD(Entry, IPPMON_ENDPOINT, Entry));
    }
    if (Monitor->PortsKey)
        Monitor->MonitorReg->fpCloseKey(Monitor->PortsKey, Monitor->Spooler);
    if (Monitor->HttpSession)
        WinHttpCloseHandle(Monitor->HttpSession);
    DeleteCriticalSection(&Monitor->Section);
    DllFreeSplMem(Monitor);
    SetLastError(Error);
    return NULL;
}

VOID WINAPI
IppMonShutdown(HANDLE hMonitor)
{
    PLIST_ENTRY Entry;
    PIPPMON_HANDLE Monitor = hMonitor;

    if (!Monitor)
        return;

    while (!IsListEmpty(&Monitor->LivePorts))
        IppMonClosePort(CONTAINING_RECORD(Monitor->LivePorts.Flink, IPPMON_PORT, Entry));

    while (!IsListEmpty(&Monitor->XcvHandles))
        IppMonXcvClosePort(CONTAINING_RECORD(Monitor->XcvHandles.Flink, IPPMON_XCV, Entry));

    while (!IsListEmpty(&Monitor->Endpoints))
    {
        Entry = RemoveHeadList(&Monitor->Endpoints);
        IppMonFreeEndpoint(CONTAINING_RECORD(Entry, IPPMON_ENDPOINT, Entry));
    }

    if (Monitor->PortsKey)
        Monitor->MonitorReg->fpCloseKey(Monitor->PortsKey, Monitor->Spooler);
    if (Monitor->HttpSession)
        WinHttpCloseHandle(Monitor->HttpSession);

    DeleteCriticalSection(&Monitor->Section);
    DllFreeSplMem(Monitor);
}

BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, PVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
