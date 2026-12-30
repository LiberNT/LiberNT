/*
 * PROJECT:     LiberNT system setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation of a network component from the INF file that describes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <rpc.h>
#include <winsvc.h>
#include <strsafe.h>

#define NDEBUG
#include <debug.h>

typedef struct _NETWORK_COMPONENT
{
    HINF Inf;
    DWORD Characteristics;
    WCHAR InfName[MAX_PATH];
    WCHAR InfSection[MAX_INF_SECTION_NAME_LENGTH + 1];
    WCHAR Description[LINE_LEN];
    WCHAR ClassGuid[MAX_GUID_STRING_LEN];
} NETWORK_COMPONENT, *PNETWORK_COMPONENT;

typedef struct _SERVICE_SETTINGS
{
    DWORD Type;
    DWORD Start;
    DWORD ErrorControl;
    WCHAR ImagePath[MAX_PATH];
} SERVICE_SETTINGS, *PSERVICE_SETTINGS;

typedef struct _NAME_LIST
{
    DWORD Length;
    WCHAR Names[MAX_PATH];
} NAME_LIST, *PNAME_LIST;

static
BOOL
SetValue(
    _In_ HKEY Key,
    _In_ PCWSTR Name,
    _In_ DWORD Type,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ DWORD Size)
{
    LONG Error = RegSetValueExW(Key, Name, 0, Type, Data, Size);

    if (Error == ERROR_SUCCESS)
        return TRUE;

    DPRINT1("The value %S was not set (Error %ld)\n", Name, Error);
    SetLastError(Error);
    return FALSE;
}

static
BOOL
SetNumber(
    _In_ HKEY Key,
    _In_ PCWSTR Name,
    _In_ DWORD Number)
{
    return SetValue(Key, Name, REG_DWORD, &Number, sizeof(Number));
}

static
BOOL
SetString(
    _In_ HKEY Key,
    _In_ PCWSTR Name,
    _In_ DWORD Type,
    _In_ PCWSTR String)
{
    return SetValue(Key, Name, Type, String, (DWORD)((wcslen(String) + 1) * sizeof(WCHAR)));
}

static
BOOL
CreateKey(
    _In_ PCWSTR Path,
    _In_ REGSAM Access,
    _Out_ PHKEY Key)
{
    LONG Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_NON_VOLATILE, Access, NULL, Key, NULL);

    if (Error == ERROR_SUCCESS)
        return TRUE;

    DPRINT1("The key %S was not created (Error %ld)\n", Path, Error);
    SetLastError(Error);
    return FALSE;
}

static
BOOL
FormatString(
    _Out_writes_(Size) PWSTR Buffer,
    _In_ SIZE_T Size,
    _In_ PCWSTR Format,
    ...)
{
    va_list Arguments;
    HRESULT Result;

    va_start(Arguments, Format);
    Result = StringCchVPrintfW(Buffer, Size, Format, Arguments);
    va_end(Arguments);
    if (SUCCEEDED(Result))
        return TRUE;

    SetLastError(ERROR_BUFFER_OVERFLOW);
    return FALSE;
}

static
BOOL
GetLineString(
    _In_ HINF Inf,
    _In_ PCWSTR Section,
    _In_ PCWSTR Key,
    _Out_writes_(Size) PWSTR Buffer,
    _In_ DWORD Size)
{
    return SetupGetLineTextW(NULL, Inf, Section, Key, Buffer, Size, NULL) && *Buffer != UNICODE_NULL;
}

static
BOOL
GetLineNumber(
    _In_ HINF Inf,
    _In_ PCWSTR Section,
    _In_ PCWSTR Key,
    _Out_ PDWORD Number)
{
    INFCONTEXT Line;

    return SetupFindFirstLineW(Inf, Section, Key, &Line) && SetupGetIntField(&Line, 1, (PINT)Number);
}

static
BOOL
AppendName(
    _Inout_ PNAME_LIST List,
    _In_ PCWSTR Name)
{
    DWORD Size = (DWORD)wcslen(Name) + 1;

    if (Size >= ARRAYSIZE(List->Names) - List->Length)
    {
        SetLastError(ERROR_BUFFER_OVERFLOW);
        return FALSE;
    }

    CopyMemory(&List->Names[List->Length], Name, Size * sizeof(WCHAR));
    List->Length += Size;
    List->Names[List->Length] = UNICODE_NULL;
    return TRUE;
}

static
BOOL
SetNameList(
    _In_ HKEY Key,
    _In_ PCWSTR Name,
    _In_ const NAME_LIST *List)
{
    return List->Length == 0 || SetValue(Key, Name, REG_MULTI_SZ, List->Names, (List->Length + 1) * sizeof(WCHAR));
}

static
BOOL
WriteServiceDependencies(
    _In_ HKEY ServiceKey,
    _In_ HINF Inf,
    _In_ PCWSTR Section)
{
    NAME_LIST Services, Groups;
    WCHAR Name[MAX_PATH];
    INFCONTEXT Line;
    DWORD Field, FieldCount;
    BOOL Appended;

    if (!SetupFindFirstLineW(Inf, Section, L"Dependencies", &Line))
        return TRUE;

    Services.Length = 0;
    Groups.Length = 0;
    FieldCount = SetupGetFieldCount(&Line);
    for (Field = 1; Field <= FieldCount; Field++)
    {
        if (!SetupGetStringFieldW(&Line, Field, Name, ARRAYSIZE(Name), NULL))
            return FALSE;
        if (*Name == UNICODE_NULL)
            continue;

        if (*Name == SC_GROUP_IDENTIFIERW)
            Appended = AppendName(&Groups, &Name[1]);
        else
            Appended = AppendName(&Services, Name);
        if (!Appended)
            return FALSE;
    }

    return SetNameList(ServiceKey, L"DependOnService", &Services) && SetNameList(ServiceKey, L"DependOnGroup", &Groups);
}

static
BOOL
ReadServiceSettings(
    _In_ HINF Inf,
    _In_ PCWSTR Section,
    _Out_ PSERVICE_SETTINGS Settings)
{
    WCHAR Binary[MAX_PATH], WindowsDirectory[MAX_PATH];
    PCWSTR Root = L"", Rest = Binary;
    DWORD Length;

    if (!GetLineNumber(Inf, Section, L"ServiceType", &Settings->Type) ||
        !GetLineNumber(Inf, Section, L"StartType", &Settings->Start) ||
        !GetLineNumber(Inf, Section, L"ErrorControl", &Settings->ErrorControl) ||
        !SetupGetLineTextW(NULL, Inf, Section, L"ServiceBinary", Binary, ARRAYSIZE(Binary), NULL))
    {
        return FALSE;
    }

    Length = GetWindowsDirectoryW(WindowsDirectory, ARRAYSIZE(WindowsDirectory));
    if (Length != 0 && Length < ARRAYSIZE(WindowsDirectory) &&
        _wcsnicmp(Binary, WindowsDirectory, Length) == 0 && Binary[Length] == L'\\')
    {
        Root = (Settings->Type & SERVICE_WIN32) ? L"%SystemRoot%" : L"\\SystemRoot";
        Rest = &Binary[Length];
    }

    return FormatString(Settings->ImagePath, ARRAYSIZE(Settings->ImagePath), L"%s%s", Root, Rest);
}

static
BOOL
WriteServiceValues(
    _In_ HKEY ServiceKey,
    _In_ HINF Inf,
    _In_ PCWSTR ServiceName,
    _In_ PCWSTR Section,
    _In_ const SERVICE_SETTINGS *Settings)
{
    WCHAR Text[MAX_PATH];
    PCWSTR DisplayName, ObjectName;

    if (!SetNumber(ServiceKey, L"Type", Settings->Type) ||
        !SetNumber(ServiceKey, L"Start", Settings->Start) ||
        !SetNumber(ServiceKey, L"ErrorControl", Settings->ErrorControl) ||
        !SetString(ServiceKey, L"ImagePath", REG_EXPAND_SZ, Settings->ImagePath))
    {
        return FALSE;
    }

    DisplayName = GetLineString(Inf, Section, L"DisplayName", Text, ARRAYSIZE(Text)) ? Text : ServiceName;
    if (!SetString(ServiceKey, L"DisplayName", REG_SZ, DisplayName))
        return FALSE;

    if (GetLineString(Inf, Section, L"Description", Text, ARRAYSIZE(Text)) &&
        !SetString(ServiceKey, L"Description", REG_SZ, Text))
    {
        return FALSE;
    }

    if (GetLineString(Inf, Section, L"LoadOrderGroup", Text, ARRAYSIZE(Text)) &&
        !SetString(ServiceKey, L"Group", REG_SZ, Text))
    {
        return FALSE;
    }

    ObjectName = (Settings->Type & SERVICE_WIN32) ? L"LocalSystem" : NULL;
    if (GetLineString(Inf, Section, L"StartName", Text, ARRAYSIZE(Text)))
        ObjectName = Text;
    if (ObjectName != NULL && !SetString(ServiceKey, L"ObjectName", REG_SZ, ObjectName))
        return FALSE;

    return WriteServiceDependencies(ServiceKey, Inf, Section) &&
           SetupInstallFromInfSectionW(NULL, Inf, Section, SPINST_REGISTRY, ServiceKey, NULL, 0, NULL, NULL, NULL, NULL);
}

static
BOOL
WriteService(
    _In_ HINF Inf,
    _In_ PCWSTR ServiceName,
    _In_ PCWSTR Section)
{
    WCHAR Path[MAX_PATH];
    SERVICE_SETTINGS Settings;
    HKEY ServiceKey;
    BOOL Written;

    if (!ReadServiceSettings(Inf, Section, &Settings) ||
        !FormatString(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Services\\%s", ServiceName) ||
        !CreateKey(Path, KEY_ALL_ACCESS, &ServiceKey))
    {
        return FALSE;
    }

    Written = WriteServiceValues(ServiceKey, Inf, ServiceName, Section, &Settings);
    RegCloseKey(ServiceKey);
    return Written;
}

static
BOOL
WriteServices(
    _In_ HINF Inf,
    _In_ PCWSTR ServicesSection)
{
    WCHAR ServiceName[MAX_PATH], ServiceSection[MAX_INF_SECTION_NAME_LENGTH + 1];
    INFCONTEXT Line;
    BOOL Found;

    if (!SetupFindFirstLineW(Inf, ServicesSection, NULL, &Line))
    {
        SetLastError(ERROR_SECTION_NOT_FOUND);
        return FALSE;
    }

    for (Found = SetupFindFirstLineW(Inf, ServicesSection, L"AddService", &Line);
         Found;
         Found = SetupFindNextMatchLineW(&Line, L"AddService", &Line))
    {
        if (SetupGetStringFieldW(&Line, 1, ServiceName, ARRAYSIZE(ServiceName), NULL) &&
            *ServiceName != UNICODE_NULL &&
            SetupGetStringFieldW(&Line, 3, ServiceSection, ARRAYSIZE(ServiceSection), NULL) &&
            !WriteService(Inf, ServiceName, ServiceSection))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static
BOOL
ReadComponent(
    _In_ HINF Inf,
    _In_ PINFCONTEXT ModelLine,
    _Inout_ PNETWORK_COMPONENT Component)
{
    INFCONTEXT Line;

    if (!SetupGetStringFieldW(ModelLine, 0, Component->Description, ARRAYSIZE(Component->Description), NULL) ||
        !SetupGetStringFieldW(ModelLine, 1, Component->InfSection, ARRAYSIZE(Component->InfSection), NULL))
    {
        return FALSE;
    }

    if (!SetupFindFirstLineW(Inf, L"Version", L"ClassGuid", &Line))
    {
        SetLastError(ERROR_NO_ASSOCIATED_CLASS);
        return FALSE;
    }
    if (!SetupGetStringFieldW(&Line, 1, Component->ClassGuid, ARRAYSIZE(Component->ClassGuid), NULL))
        return FALSE;

    if (!GetLineNumber(Inf, Component->InfSection, L"Characteristics", &Component->Characteristics))
        Component->Characteristics = 0;

    return TRUE;
}

static
BOOL
FindModel(
    _In_ HINF Inf,
    _In_ PCWSTR ComponentId,
    _Out_ PINFCONTEXT ModelLine)
{
    WCHAR Section[MAX_INF_SECTION_NAME_LENGTH + 1], HardwareId[MAX_DEVICE_ID_LEN];
    INFCONTEXT Manufacturer;
    BOOL MoreManufacturers, MoreModels;

    /* TODO: The platform decorations of the Manufacturer, Models and install sections are not used */
    for (MoreManufacturers = SetupFindFirstLineW(Inf, L"Manufacturer", NULL, &Manufacturer);
         MoreManufacturers;
         MoreManufacturers = SetupFindNextLine(&Manufacturer, &Manufacturer))
    {
        if (!SetupGetStringFieldW(&Manufacturer, 1, Section, ARRAYSIZE(Section), NULL))
            continue;

        for (MoreModels = SetupFindFirstLineW(Inf, Section, NULL, ModelLine);
             MoreModels;
             MoreModels = SetupFindNextLine(ModelLine, ModelLine))
        {
            if (SetupGetStringFieldW(ModelLine, 2, HardwareId, ARRAYSIZE(HardwareId), NULL) &&
                _wcsicmp(HardwareId, ComponentId) == 0)
            {
                return TRUE;
            }
        }
    }

    return FALSE;
}

static
BOOL
OpenComponentInf(
    _In_ PCWSTR InfName,
    _In_ PCWSTR ComponentId,
    _Out_ HINF *Inf,
    _Out_ PINFCONTEXT ModelLine)
{
    *Inf = SetupOpenInfFileW(InfName, NULL, INF_STYLE_WIN4, NULL);
    if (*Inf == INVALID_HANDLE_VALUE)
        return FALSE;

    if (FindModel(*Inf, ComponentId, ModelLine))
        return TRUE;

    SetupCloseInfFile(*Inf);
    return FALSE;
}

static
BOOL
FindComponent(
    _In_ PCWSTR ComponentId,
    _Out_ PNETWORK_COMPONENT Component)
{
    WCHAR Pattern[MAX_PATH + ARRAYSIZE(L"\\inf\\*.inf")];
    WIN32_FIND_DATAW FindData;
    INFCONTEXT ModelLine;
    HANDLE Find;
    DWORD Length, Error;
    BOOL Found;

    Length = GetWindowsDirectoryW(Pattern, MAX_PATH);
    if (Length == 0)
        return FALSE;
    if (Length >= MAX_PATH || FAILED(StringCchCatW(Pattern, ARRAYSIZE(Pattern), L"\\inf\\*.inf")))
    {
        SetLastError(ERROR_BUFFER_OVERFLOW);
        return FALSE;
    }

    Find = FindFirstFileW(Pattern, &FindData);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;

    do
    {
        Found = OpenComponentInf(FindData.cFileName, ComponentId, &Component->Inf, &ModelLine);
    } while (!Found && FindNextFileW(Find, &FindData));

    Error = GetLastError();
    FindClose(Find);
    if (!Found)
    {
        SetLastError(Error);
        return FALSE;
    }

    if (SUCCEEDED(StringCchCopyW(Component->InfName, ARRAYSIZE(Component->InfName), FindData.cFileName)) &&
        ReadComponent(Component->Inf, &ModelLine, Component))
    {
        return TRUE;
    }

    Error = GetLastError();
    SetupCloseInfFile(Component->Inf);
    SetLastError(Error);
    return FALSE;
}

static
BOOL
CreateInstanceKey(
    _In_ PCWSTR ComponentId,
    _In_ const NETWORK_COMPONENT *Component,
    _Out_ PHKEY InstanceKey)
{
    WCHAR Path[128];
    RPC_WSTR InstanceId;
    RPC_STATUS Status;
    UUID Uuid;
    BOOL Formatted;

    Status = UuidCreate(&Uuid);
    if (Status == RPC_S_OK || Status == RPC_S_UUID_LOCAL_ONLY)
        Status = UuidToStringW(&Uuid, &InstanceId);
    if (Status != RPC_S_OK)
    {
        DPRINT1("No instance identifier (Status %ld)\n", Status);
        SetLastError(Status);
        return FALSE;
    }

    Formatted = FormatString(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Control\\Network\\%s\\{%s}",
                             Component->ClassGuid, InstanceId);
    RpcStringFreeW(&InstanceId);
    if (!Formatted || !CreateKey(Path, KEY_CREATE_SUB_KEY | KEY_SET_VALUE, InstanceKey))
        return FALSE;

    if (SetNumber(*InstanceKey, L"Characteristics", Component->Characteristics) &&
        SetString(*InstanceKey, L"ComponentId", REG_SZ, ComponentId) &&
        SetString(*InstanceKey, L"Description", REG_SZ, Component->Description) &&
        SetString(*InstanceKey, L"InfPath", REG_SZ, Component->InfName) &&
        SetString(*InstanceKey, L"InfSection", REG_SZ, Component->InfSection))
    {
        return TRUE;
    }

    RegCloseKey(*InstanceKey);
    return FALSE;
}

static
BOOL
InstallSections(
    _In_ const NETWORK_COMPONENT *Component,
    _In_ HKEY InstanceKey,
    _In_ BOOL Offline)
{
    WCHAR ServicesSection[MAX_INF_SECTION_NAME_LENGTH + ARRAYSIZE(L".Services")];
    PVOID QueueContext;
    DWORD Error;
    BOOL Installed;

    QueueContext = SetupInitDefaultQueueCallback(NULL);
    if (QueueContext == NULL)
        return FALSE;

    Installed = SetupInstallFromInfSectionW(NULL, Component->Inf, Component->InfSection, SPINST_ALL, InstanceKey, NULL,
                                            SP_COPY_NEWER, SetupDefaultQueueCallbackW, QueueContext, NULL, NULL);
    Error = GetLastError();
    SetupTermDefaultQueueCallback(QueueContext);
    if (!Installed)
    {
        DPRINT1("The section %S was not installed (Error %lx)\n", Component->InfSection, Error);
        SetLastError(Error);
        return FALSE;
    }

    if (!FormatString(ServicesSection, ARRAYSIZE(ServicesSection), L"%s.Services", Component->InfSection))
        return FALSE;

    return Offline ? WriteServices(Component->Inf, ServicesSection)
                   : SetupInstallServicesFromInfSectionW(Component->Inf, ServicesSection, 0);
}

BOOL
InstallNetworkComponent(
    _In_ PWSTR pszComponentId,
    _In_ BOOL bOffline)
{
    NETWORK_COMPONENT Component;
    HKEY InstanceKey;
    DWORD Error;
    BOOL Installed = FALSE;

    if (!FindComponent(pszComponentId, &Component))
        return FALSE;

    if (CreateInstanceKey(pszComponentId, &Component, &InstanceKey))
    {
        Installed = InstallSections(&Component, InstanceKey, bOffline);
        Error = GetLastError();
        RegCloseKey(InstanceKey);
    }
    else
    {
        Error = GetLastError();
    }

    SetupCloseInfFile(Component.Inf);
    if (!Installed)
        DPRINT1("The network component %S was not installed (Error %lx)\n", pszComponentId, Error);

    SetLastError(Error);
    return Installed;
}
