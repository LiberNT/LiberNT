/*
 * PROJECT:     LiberNT network component library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installation of a network component from the INF file that describes it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <winsvc.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <rpc.h>
#include <objbase.h>
#include <netcfgx.h>
#include <strsafe.h>
#include "netinst.h"

#define NDEBUG
#include <debug.h>

typedef struct _NETWORK_COMPONENT
{
    HINF Inf;
    DWORD Characteristics;
    DWORD DriverDate;
    DWORDLONG DriverVersion;
    WCHAR InfName[MAX_PATH];
    WCHAR InfSection[MAX_INF_SECTION_NAME_LENGTH + 1];
    WCHAR Description[LINE_LEN];
    WCHAR ClassGuid[MAX_GUID_STRING_LEN];
    WCHAR InstanceId[MAX_GUID_STRING_LEN];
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
    _Out_ PHKEY Key,
    _Out_opt_ PDWORD Disposition)
{
    LONG Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, REG_OPTION_NON_VOLATILE, Access, NULL, Key, Disposition);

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
        !CreateKey(Path, KEY_ALL_ACCESS, &ServiceKey, NULL))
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
FormatGuid(
    _In_ const GUID *Guid,
    _Out_writes_(MAX_GUID_STRING_LEN) PWSTR Text)
{
    RPC_WSTR Digits;
    RPC_STATUS Status = UuidToStringW((UUID *)Guid, &Digits);
    BOOL Formatted;

    if (Status != RPC_S_OK)
    {
        SetLastError(Status);
        return FALSE;
    }

    Formatted = FormatString(Text, MAX_GUID_STRING_LEN, L"{%s}", Digits);
    RpcStringFreeW(&Digits);
    return Formatted;
}

static
BOOL
ReadClassGuid(
    _In_ HINF Inf,
    _Out_writes_(MAX_GUID_STRING_LEN) PWSTR ClassGuid)
{
    WCHAR ClassName[MAX_CLASS_NAME_LEN];
    DWORD Count;
    GUID Guid;

    if (GetLineString(Inf, L"Version", L"ClassGuid", ClassGuid, MAX_GUID_STRING_LEN))
        return TRUE;

    if (GetLineString(Inf, L"Version", L"Class", ClassName, ARRAYSIZE(ClassName)) &&
        SetupDiClassGuidsFromNameW(ClassName, &Guid, 1, &Count) && Count != 0)
    {
        return FormatGuid(&Guid, ClassGuid);
    }

    SetLastError(ERROR_NO_ASSOCIATED_CLASS);
    return FALSE;
}

/* Numbers with one character between them, what is missing counts as 0 */
static
VOID
ReadNumbers(
    _In_ PINFCONTEXT Line,
    _In_ DWORD Field,
    _Out_writes_(Count) PDWORD Numbers,
    _In_ DWORD Count)
{
    WCHAR Text[LINE_LEN];
    PWSTR Next = Text;
    DWORD Index;

    ZeroMemory(Numbers, Count * sizeof(*Numbers));
    if (!SetupGetStringFieldW(Line, Field, Text, ARRAYSIZE(Text), NULL))
        return;

    for (Index = 0; Index < Count && *Next != UNICODE_NULL; Index++)
    {
        Numbers[Index] = wcstoul(Next, &Next, 10);
        if (*Next != UNICODE_NULL)
            Next++;
    }
}

/* DriverVer = mm/dd/yyyy,w.x.y.z */
static
VOID
ReadDriverVersion(
    _In_ HINF Inf,
    _Inout_ PNETWORK_COMPONENT Component)
{
    DWORD Date[3], Version[4];
    INFCONTEXT Line;

    Component->DriverDate = 0;
    Component->DriverVersion = 0;
    if (!SetupFindFirstLineW(Inf, L"Version", L"DriverVer", &Line))
        return;

    ReadNumbers(&Line, 1, Date, ARRAYSIZE(Date));
    ReadNumbers(&Line, 2, Version, ARRAYSIZE(Version));
    Component->DriverDate = MAKELONG(MAKEWORD(Date[1], Date[0]), Date[2]);
    Component->DriverVersion = (DWORDLONG)MAKELONG(Version[1], Version[0]) << 32 | (DWORD)MAKELONG(Version[3], Version[2]);
}

static
BOOL
IsNewer(
    _In_ const NETWORK_COMPONENT *Component,
    _In_ const NETWORK_COMPONENT *Other)
{
    if (Component->DriverDate != Other->DriverDate)
        return Component->DriverDate > Other->DriverDate;
    return Component->DriverVersion > Other->DriverVersion;
}

static
BOOL
ReadComponent(
    _In_ PCWSTR InfName,
    _In_ PINFCONTEXT ModelLine,
    _Inout_ PNETWORK_COMPONENT Component)
{
    WCHAR Section[MAX_INF_SECTION_NAME_LENGTH + 1];

    if (FAILED(StringCchCopyW(Component->InfName, ARRAYSIZE(Component->InfName), InfName)))
    {
        SetLastError(ERROR_BUFFER_OVERFLOW);
        return FALSE;
    }

    if (!SetupGetStringFieldW(ModelLine, 0, Component->Description, ARRAYSIZE(Component->Description), NULL) ||
        !SetupGetStringFieldW(ModelLine, 1, Section, ARRAYSIZE(Section), NULL) ||
        !SetupDiGetActualSectionToInstallW(Component->Inf, Section, Component->InfSection,
                                           ARRAYSIZE(Component->InfSection), NULL, NULL) ||
        !ReadClassGuid(Component->Inf, Component->ClassGuid))
    {
        return FALSE;
    }

    ReadDriverVersion(Component->Inf, Component);
    if (!GetLineNumber(Component->Inf, Component->InfSection, L"Characteristics", &Component->Characteristics))
        Component->Characteristics = 0;

    /* Only a lightweight filter has the identifier of its instance in the INF file */
    if (!(Component->Characteristics & NCF_LW_FILTER) ||
        !GetLineString(Component->Inf, Component->InfSection, L"NetCfgInstanceId", Component->InstanceId,
                       ARRAYSIZE(Component->InstanceId)))
    {
        *Component->InstanceId = UNICODE_NULL;
    }
    return TRUE;
}

static
BOOL
GetModelsSection(
    _In_ PINFCONTEXT Manufacturer,
    _Out_writes_(Size) PWSTR Section,
    _In_ DWORD Size)
{
#ifndef _WIN64
    /* Models for no platform in particular are for 32-bit x86 only */
    if (SetupGetFieldCount(Manufacturer) == 1)
        return SetupGetStringFieldW(Manufacturer, 1, Section, Size, NULL);
#endif
    return SetupDiGetActualModelsSectionW(Manufacturer, NULL, Section, Size, NULL, NULL);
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

    for (MoreManufacturers = SetupFindFirstLineW(Inf, L"Manufacturer", NULL, &Manufacturer);
         MoreManufacturers;
         MoreManufacturers = SetupFindNextLine(&Manufacturer, &Manufacturer))
    {
        if (!GetModelsSection(&Manufacturer, Section, ARRAYSIZE(Section)))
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

    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

/* ERROR_NO_MORE_FILES if the file has no such component */
static
DWORD
OpenComponent(
    _In_ PCWSTR InfName,
    _In_ PCWSTR ComponentId,
    _Out_ PNETWORK_COMPONENT Component)
{
    INFCONTEXT ModelLine;
    DWORD Error;

    Component->Inf = SetupOpenInfFileW(InfName, NULL, INF_STYLE_WIN4, NULL);
    if (Component->Inf == INVALID_HANDLE_VALUE)
        return ERROR_NO_MORE_FILES;

    if (FindModel(Component->Inf, ComponentId, &ModelLine) && ReadComponent(InfName, &ModelLine, Component))
        return ERROR_SUCCESS;

    Error = GetLastError();
    SetupCloseInfFile(Component->Inf);
    Component->Inf = INVALID_HANDLE_VALUE;
    return Error;
}

/* The newest driver wins, and the first file of those with the same version */
static
VOID
TakeNewer(
    _Inout_ PNETWORK_COMPONENT Component,
    _In_ const NETWORK_COMPONENT *Candidate)
{
    if (Component->Inf != INVALID_HANDLE_VALUE)
    {
        if (!IsNewer(Candidate, Component))
        {
            SetupCloseInfFile(Candidate->Inf);
            return;
        }
        SetupCloseInfFile(Component->Inf);
    }
    *Component = *Candidate;
}

static
BOOL
FindComponent(
    _In_ PCWSTR ComponentId,
    _Out_ PNETWORK_COMPONENT Component)
{
    WCHAR Pattern[MAX_PATH + ARRAYSIZE(L"\\inf\\*.inf")];
    NETWORK_COMPONENT Candidate;
    WIN32_FIND_DATAW FindData;
    HANDLE Find;
    DWORD Length, Error, Reason = ERROR_NO_MORE_FILES;

    Component->Inf = INVALID_HANDLE_VALUE;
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
        Error = OpenComponent(FindData.cFileName, ComponentId, &Candidate);
        if (Error == ERROR_SUCCESS)
            TakeNewer(Component, &Candidate);
        else if (Error != ERROR_NO_MORE_FILES)
            Reason = Error;
    } while (FindNextFileW(Find, &FindData));
    FindClose(Find);

    SetLastError(Reason);
    return Component->Inf != INVALID_HANDLE_VALUE;
}

static
BOOL
CreateInstanceId(
    _Inout_ PNETWORK_COMPONENT Component)
{
    RPC_STATUS Status;
    UUID Uuid;

    if (*Component->InstanceId != UNICODE_NULL)
        return TRUE;

    Status = UuidCreate(&Uuid);
    if (Status == RPC_S_OK || Status == RPC_S_UUID_LOCAL_ONLY)
        return FormatGuid(&Uuid, Component->InstanceId);

    DPRINT1("No instance identifier (Status %ld)\n", Status);
    SetLastError(Status);
    return FALSE;
}

static
BOOL
WriteInstanceValues(
    _In_ HKEY InstanceKey,
    _In_ PCWSTR ComponentId,
    _In_ const NETWORK_COMPONENT *Component)
{
    return SetNumber(InstanceKey, L"Characteristics", Component->Characteristics) &&
           SetString(InstanceKey, L"ComponentId", REG_SZ, ComponentId) &&
           SetString(InstanceKey, L"Description", REG_SZ, Component->Description) &&
           SetString(InstanceKey, L"InfPath", REG_SZ, Component->InfName) &&
           SetString(InstanceKey, L"InfSection", REG_SZ, Component->InfSection);
}

/* Files that a driver package brought along are in its folder of the driver store */
static
PCWSTR
GetSourceRoot(
    _In_ PCWSTR InfName,
    _Out_writes_(MAX_PATH) PWSTR Root)
{
    WCHAR WindowsDirectory[MAX_PATH], Path[MAX_PATH];
    DWORD Length = GetWindowsDirectoryW(WindowsDirectory, ARRAYSIZE(WindowsDirectory));
    PWSTR Name;

    if (Length == 0 || Length >= ARRAYSIZE(WindowsDirectory) ||
        !FormatString(Path, ARRAYSIZE(Path), L"%s\\inf\\%s", WindowsDirectory, InfName) ||
        !SetupGetInfDriverStoreLocationW(Path, NULL, NULL, Root, MAX_PATH, NULL))
    {
        return NULL;
    }

    Name = wcsrchr(Root, L'\\');
    if (Name == NULL)
        return NULL;
    *Name = UNICODE_NULL;
    return Root;
}

static
BOOL
InstallSections(
    _In_ const NETWORK_COMPONENT *Component,
    _In_ HKEY InstanceKey,
    _In_ BOOL Offline)
{
    WCHAR ServicesSection[MAX_INF_SECTION_NAME_LENGTH + ARRAYSIZE(L".Services")], SourceRoot[MAX_PATH];
    INFCONTEXT ServiceLine;
    PVOID QueueContext;
    DWORD Error;
    BOOL Installed;

    QueueContext = SetupInitDefaultQueueCallback(NULL);
    if (QueueContext == NULL)
        return FALSE;

    Installed = SetupInstallFromInfSectionW(NULL, Component->Inf, Component->InfSection, SPINST_ALL, InstanceKey,
                                            GetSourceRoot(Component->InfName, SourceRoot), SP_COPY_NEWER,
                                            SetupDefaultQueueCallbackW, QueueContext, NULL, NULL);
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
    if (!SetupFindFirstLineW(Component->Inf, ServicesSection, NULL, &ServiceLine))
        return TRUE;

    return Offline ? WriteServices(Component->Inf, ServicesSection)
                   : SetupInstallServicesFromInfSectionW(Component->Inf, ServicesSection, 0);
}

/* Takes back what was written when it fails, but leaves a key that was there before */
static
BOOL
InstallInstance(
    _In_ PCWSTR ComponentId,
    _Inout_ PNETWORK_COMPONENT Component,
    _In_ BOOL Offline,
    _Out_ PHKEY InstanceKey)
{
    WCHAR Path[128];
    DWORD Disposition, Error;

    if (!CreateInstanceId(Component) ||
        !FormatString(Path, ARRAYSIZE(Path), L"SYSTEM\\CurrentControlSet\\Control\\Network\\%s\\%s", Component->ClassGuid,
                      Component->InstanceId) ||
        !CreateKey(Path, KEY_CREATE_SUB_KEY | KEY_SET_VALUE, InstanceKey, &Disposition))
    {
        return FALSE;
    }

    if (WriteInstanceValues(*InstanceKey, ComponentId, Component) && InstallSections(Component, *InstanceKey, Offline))
        return TRUE;

    Error = GetLastError();
    RegCloseKey(*InstanceKey);
    if (Disposition == REG_CREATED_NEW_KEY)
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, Path);
    SetLastError(Error);
    return FALSE;
}

BOOL
InstallComponentFromInf(
    _In_ PCWSTR ComponentId,
    _In_ BOOL Offline,
    _Out_opt_ PHKEY InstanceKey)
{
    NETWORK_COMPONENT Component;
    HKEY Key;
    DWORD Error;
    BOOL Installed;

    if (InstanceKey != NULL)
        *InstanceKey = NULL;

    if (!FindComponent(ComponentId, &Component))
        return FALSE;

    Installed = InstallInstance(ComponentId, &Component, Offline, &Key);
    Error = GetLastError();
    SetupCloseInfFile(Component.Inf);
    if (!Installed)
        DPRINT1("The network component %S was not installed (Error %lx)\n", ComponentId, Error);
    else if (InstanceKey != NULL)
        *InstanceKey = Key;
    else
        RegCloseKey(Key);

    SetLastError(Error);
    return Installed;
}
