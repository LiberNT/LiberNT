/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation and removal of a network component, and start of its services
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <strsafe.h>
#include <netinst.h>

static
VOID
StartComponentService(
    _In_ SC_HANDLE Manager,
    _In_ PCWSTR ServiceName)
{
    SC_HANDLE Service = OpenServiceW(Manager, ServiceName, SERVICE_START);

    if (Service == NULL)
    {
        ERR("The service %S was not opened (Error %lu)\n", ServiceName, GetLastError());
        return;
    }

    if (!StartServiceW(Service, 0, NULL) && GetLastError() != ERROR_SERVICE_ALREADY_RUNNING)
        ERR("The service %S was not started (Error %lu)\n", ServiceName, GetLastError());

    CloseServiceHandle(Service);
}

static
VOID
StartServices(
    _In_ PCWSTR ServiceNames)
{
    SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    PCWSTR Name;

    if (Manager == NULL)
    {
        ERR("The service manager was not opened (Error %lu)\n", GetLastError());
        return;
    }

    for (Name = ServiceNames; *Name != UNICODE_NULL; Name += wcslen(Name) + 1)
        StartComponentService(Manager, Name);

    CloseServiceHandle(Manager);
}

static
VOID
StartComponentServices(
    _In_ HKEY InstanceKey)
{
    PWSTR ServiceNames;
    DWORD Size = 0;

    if (RegGetValueW(InstanceKey, L"Ndi", L"CoServices", RRF_RT_REG_MULTI_SZ, NULL, NULL, &Size) != ERROR_SUCCESS)
        return;

    ServiceNames = HeapAlloc(GetProcessHeap(), 0, Size);
    if (ServiceNames == NULL)
        return;

    if (RegGetValueW(InstanceKey, L"Ndi", L"CoServices", RRF_RT_REG_MULTI_SZ, NULL, ServiceNames, &Size) == ERROR_SUCCESS)
        StartServices(ServiceNames);

    HeapFree(GetProcessHeap(), 0, ServiceNames);
}

BOOL
InstallNetworkComponent(
    _In_ PCWSTR pszComponentId)
{
    HKEY InstanceKey;

    if (!InstallComponentFromInf(pszComponentId, FALSE, &InstanceKey))
        return FALSE;

    /* FIXME: The services must start when INetCfg::Apply is called */
    StartComponentServices(InstanceKey);
    RegCloseKey(InstanceKey);
    return TRUE;
}

static
DWORD
OpenInstanceInf(
    _In_ HKEY InstanceKey,
    _Out_writes_(SectionLength) PWSTR Section,
    _In_ DWORD SectionLength,
    _Out_ HINF *Inf)
{
    WCHAR InfName[MAX_PATH];
    DWORD Size = sizeof(InfName), Error;

    *Inf = INVALID_HANDLE_VALUE;
    Error = RegGetValueW(InstanceKey, NULL, L"InfPath", RRF_RT_REG_SZ, NULL, InfName, &Size);
    if (Error != ERROR_SUCCESS)
        return Error;

    Size = SectionLength * sizeof(WCHAR);
    Error = RegGetValueW(InstanceKey, NULL, L"InfSection", RRF_RT_REG_SZ, NULL, Section, &Size);
    if (Error != ERROR_SUCCESS)
        return Error;

    *Inf = SetupOpenInfFileW(InfName, NULL, INF_STYLE_WIN4, NULL);
    return *Inf != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError();
}

/* Both sections may be missing, then there is nothing to take back */
static
DWORD
RunRemoveSections(
    _In_ HINF Inf,
    _In_ PCWSTR Section,
    _In_ HKEY InstanceKey)
{
    WCHAR Name[MAX_INF_SECTION_NAME_LENGTH + ARRAYSIZE(L".Remove.Services")];
    INFCONTEXT Line;

    if (FAILED(StringCchPrintfW(Name, ARRAYSIZE(Name), L"%s.Remove", Section)))
        return ERROR_BUFFER_OVERFLOW;
    if (SetupFindFirstLineW(Inf, Name, NULL, &Line) &&
        !SetupInstallFromInfSectionW(NULL, Inf, Name, SPINST_REGISTRY, InstanceKey, NULL, 0, NULL, NULL, NULL, NULL))
    {
        return GetLastError();
    }

    if (FAILED(StringCchCatW(Name, ARRAYSIZE(Name), L".Services")))
        return ERROR_BUFFER_OVERFLOW;
    if (SetupFindFirstLineW(Inf, Name, NULL, &Line) && !SetupInstallServicesFromInfSectionW(Inf, Name, 0))
        return GetLastError();
    return ERROR_SUCCESS;
}

static
DWORD
RemoveInstance(
    _In_ HKEY ClassKey,
    _In_ PCWSTR InstanceName)
{
    WCHAR Section[MAX_INF_SECTION_NAME_LENGTH + 1];
    HKEY InstanceKey;
    DWORD Error;
    HINF Inf;

    Error = RegOpenKeyExW(ClassKey, InstanceName, 0, KEY_ALL_ACCESS, &InstanceKey);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = OpenInstanceInf(InstanceKey, Section, ARRAYSIZE(Section), &Inf);
    if (Error == ERROR_SUCCESS)
    {
        Error = RunRemoveSections(Inf, Section, InstanceKey);
        SetupCloseInfFile(Inf);
    }
    RegCloseKey(InstanceKey);
    return Error == ERROR_SUCCESS ? (DWORD)RegDeleteTreeW(ClassKey, InstanceName) : Error;
}

BOOL
RemoveNetworkComponent(
    _In_ const COMPONENT *Component)
{
    WCHAR ClassName[40], Path[128];
    HKEY ClassKey;
    DWORD Error;

    if (!StringFromGUID2(&Component->ClassGuid, ClassName, ARRAYSIZE(ClassName)) ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Control\\Network\\%s", ClassName)))
    {
        SetLastError(ERROR_BUFFER_OVERFLOW);
        return FALSE;
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_ALL_ACCESS, &ClassKey);
    if (Error == ERROR_SUCCESS)
    {
        Error = RemoveInstance(ClassKey, Component->Texts[TextInstance]);
        RegCloseKey(ClassKey);
    }
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}
