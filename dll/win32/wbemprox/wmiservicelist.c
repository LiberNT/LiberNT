/*
 * PROJECT:     LiberNT WMI provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Configuration and state of services and drivers for Win32_Service and Win32_SystemDriver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS

#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

#include "windef.h"
#include "winbase.h"
#include "winsvc.h"
#include "wbemcli.h"

#include "wbemprox_private.h"

#define WMI_DRIVER_TYPES (SERVICE_KERNEL_DRIVER | SERVICE_FILE_SYSTEM_DRIVER | SERVICE_RECOGNIZER_DRIVER)

static const WCHAR *
WmiServiceTypeName(DWORD Type)
{
    switch (Type & ~SERVICE_INTERACTIVE_PROCESS)
    {
        case SERVICE_KERNEL_DRIVER:
            return L"Kernel Driver";
        case SERVICE_FILE_SYSTEM_DRIVER:
            return L"File System Driver";
        case SERVICE_RECOGNIZER_DRIVER:
            return L"Recognizer Driver";
        case SERVICE_WIN32_OWN_PROCESS:
            return L"Own Process";
        case SERVICE_WIN32_SHARE_PROCESS:
            return L"Share Process";
        default:
            return L"Unknown";
    }
}

static const WCHAR *
WmiServiceName(const WCHAR *const *Names, ULONG Count, DWORD Value)
{
    assert(Names);
    assert(Count);
    return Value < Count ? Names[Value] : L"Unknown";
}

static void *
WmiServiceConfig(SC_HANDLE Service, DWORD Level)
{
    DWORD Size = 0, Available;
    void *Buffer = NULL;
    BOOL Result;

    do
    {
        Available = Size;
        free(Buffer);
        if (!(Buffer = calloc(1, Available + 1)))
            return NULL;
        Result = Level ? QueryServiceConfig2W(Service, Level, Buffer, Available, &Size)
                       : QueryServiceConfigW(Service, Buffer, Available, &Size);
    } while (!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER && Size > Available);
    if (Result)
        return Buffer;
    free(Buffer);
    return NULL;
}

static WCHAR *
WmiExpandText(const WCHAR *Text)
{
    DWORD Length = ExpandEnvironmentStringsW(Text, NULL, 0);
    WCHAR *Expanded;

    if (!Length || !(Expanded = malloc(Length * sizeof(WCHAR))))
        return NULL;
    if (ExpandEnvironmentStringsW(Text, Expanded, Length) <= Length)
        return Expanded;
    free(Expanded);
    return NULL;
}

static WCHAR *
WmiDriverPath(const WCHAR *Name, const WCHAR *Path)
{
    static const WCHAR Root[] = L"\\SystemRoot\\", Device[] = L"\\??\\", Drivers[] = L"system32\\drivers\\";
    WCHAR Windows[MAX_PATH], *Full;
    const WCHAR *Folder = L"", *Suffix = L"";
    SIZE_T Length;

    assert(Name);
    if (Path && !wcsncmp(Path, Device, ARRAY_SIZE(Device) - 1))
        return wcsdup(Path + ARRAY_SIZE(Device) - 1);
    if (Path && Path[0] && Path[1] == ':')
        return wcsdup(Path);
    if (!GetSystemWindowsDirectoryW(Windows, ARRAY_SIZE(Windows)))
        return NULL;
    if (!Path || !Path[0])
    {
        Folder = Drivers;
        Path = Name;
        Suffix = L".sys";
    }
    else if (!_wcsnicmp(Path, Root, ARRAY_SIZE(Root) - 1))
    {
        Path += ARRAY_SIZE(Root) - 1;
    }
    else if (Path[0] == '\\')
    {
        return wcsdup(Path);
    }
    Length = wcslen(Windows) + 1 + wcslen(Folder) + wcslen(Path) + wcslen(Suffix) + 1;
    if ((Full = malloc(Length * sizeof(WCHAR))))
        swprintf(Full, Length, L"%s\\%s%s%s", Windows, Folder, Path, Suffix);
    return Full;
}

static WCHAR *
WmiCopyList(const WCHAR *List)
{
    const WCHAR *End = List;
    SIZE_T Size;
    WCHAR *Copy;

    while (*End)
        End += wcslen(End) + 1;
    Size = (End - List + 1) * sizeof(WCHAR);
    if ((Copy = malloc(Size)))
        memcpy(Copy, List, Size);
    return Copy;
}

static void
WmiFillServiceConfig(SC_HANDLE Manager, BOOL Driver, WMI_SERVICE *Service)
{
    static const WCHAR *const Starts[] = { L"Boot", L"System", L"Auto", L"Manual", L"Disabled" };
    static const WCHAR *const Errors[] = { L"Ignore", L"Normal", L"Severe", L"Critical" };
    SERVICE_DESCRIPTIONW *Description;
    QUERY_SERVICE_CONFIGW *Config;
    const WCHAR *Account;
    SC_HANDLE Handle;
    BOOL *Delayed;

    if (!(Handle = OpenServiceW(Manager, Service->Name, SERVICE_QUERY_CONFIG)))
        return;
    if ((Config = WmiServiceConfig(Handle, 0)))
    {
        Service->Type = WmiServiceTypeName(Config->dwServiceType);
        Service->StartMode = WmiServiceName(Starts, ARRAY_SIZE(Starts), Config->dwStartType);
        Service->ErrorControl = WmiServiceName(Errors, ARRAY_SIZE(Errors), Config->dwErrorControl);
        Service->Interactive = (Config->dwServiceType & SERVICE_INTERACTIVE_PROCESS) != 0;
        Service->TagId = Config->dwTagId;
        if (Config->lpDependencies)
            Service->Dependencies = WmiCopyList(Config->lpDependencies);
        Account = Config->lpServiceStartName;
        if (Driver)
        {
            Service->Path = WmiDriverPath(Service->Name, Config->lpBinaryPathName);
            Service->Account = wcsdup(Account ? Account : L"");
        }
        else
        {
            if (Config->lpBinaryPathName)
                Service->Path = WmiExpandText(Config->lpBinaryPathName);
            if (Account && *Account)
                Service->Account = wcsdup(Account);
        }
        free(Config);
    }
    if (Driver)
    {
        Service->Description = wcsdup(Service->DisplayName);
    }
    else
    {
        if ((Description = WmiServiceConfig(Handle, SERVICE_CONFIG_DESCRIPTION)))
        {
            if (Description->lpDescription && *Description->lpDescription)
                Service->Description = wcsdup(Description->lpDescription);
            free(Description);
        }
        if ((Delayed = WmiServiceConfig(Handle, SERVICE_CONFIG_DELAYED_AUTO_START_INFO)))
        {
            Service->Delayed = *Delayed != FALSE;
            free(Delayed);
        }
    }
    CloseServiceHandle(Handle);
}

static BOOL
WmiFillService(SC_HANDLE Manager, BOOL Driver, const ENUM_SERVICE_STATUS_PROCESSW *Source, WMI_SERVICE *Service)
{
    static const WCHAR *const States[] =
    {
        L"Unknown", L"Stopped", L"Start Pending", L"Stop Pending", L"Running", L"Continue Pending", L"Pause Pending",
        L"Paused"
    };
    const SERVICE_STATUS_PROCESS *Status = &Source->ServiceStatusProcess;

    assert(Source->lpServiceName);
    assert(Source->lpDisplayName);
    Service->Name = wcsdup(Source->lpServiceName);
    Service->DisplayName = wcsdup(Source->lpDisplayName);
    if (!Service->Name || !Service->DisplayName)
        return FALSE;
    Service->State = WmiServiceName(States, ARRAY_SIZE(States), Status->dwCurrentState);
    Service->Started = Status->dwCurrentState != SERVICE_STOPPED;
    Service->AcceptPause = (Status->dwControlsAccepted & SERVICE_ACCEPT_PAUSE_CONTINUE) != 0;
    Service->AcceptStop = (Status->dwControlsAccepted & SERVICE_ACCEPT_STOP) != 0;
    Service->ExitCode = Status->dwWin32ExitCode;
    Service->SpecificExitCode = Status->dwServiceSpecificExitCode;
    Service->CheckPoint = Status->dwCheckPoint;
    Service->WaitHint = Status->dwWaitHint;
    Service->ProcessId = Status->dwProcessId;
    WmiFillServiceConfig(Manager, Driver, Service);
    return TRUE;
}

static ENUM_SERVICE_STATUS_PROCESSW *
WmiEnumServices(SC_HANDLE Manager, DWORD Types, DWORD *Count)
{
    ENUM_SERVICE_STATUS_PROCESSW *Entries;
    DWORD Size = 0x8000, Needed;

    for (;;)
    {
        *Count = 0;
        if (!(Entries = malloc(Size)))
            return NULL;
        if (EnumServicesStatusExW(Manager, SC_ENUM_PROCESS_INFO, Types, SERVICE_STATE_ALL, (BYTE *)Entries, Size,
                                  &Needed, Count, NULL, NULL))
        {
            return Entries;
        }
        free(Entries);
        *Count = 0;
        if (GetLastError() != ERROR_MORE_DATA || Needed > MAXLONG - Size)
            return NULL;
        Size += Needed;
    }
}

void
WmiFreeServices(WMI_SERVICE *Services, ULONG Count)
{
    ULONG Index;

    assert(Services || !Count);
    for (Index = 0; Index < Count; Index++)
    {
        free(Services[Index].Name);
        free(Services[Index].DisplayName);
        free(Services[Index].Description);
        free(Services[Index].Path);
        free(Services[Index].Account);
        free(Services[Index].Dependencies);
    }
    free(Services);
}

WMI_SERVICE *
WmiListServices(BOOL Drivers, ULONG *Count)
{
    ENUM_SERVICE_STATUS_PROCESSW *Entries;
    WMI_SERVICE *Services = NULL;
    SC_HANDLE Manager;
    DWORD Total, Index;

    *Count = 0;
    if (!(Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE)))
        return NULL;
    if ((Entries = WmiEnumServices(Manager, Drivers ? WMI_DRIVER_TYPES : SERVICE_WIN32, &Total)))
    {
        Services = calloc(Total + 1, sizeof(*Services));
        for (Index = 0; Services && Index < Total; Index++)
        {
            if (!WmiFillService(Manager, Drivers, &Entries[Index], &Services[Index]))
            {
                WmiFreeServices(Services, Index + 1);
                Services = NULL;
            }
        }
        if (Services)
            *Count = Total;
        free(Entries);
    }
    CloseServiceHandle(Manager);
    return Services;
}
