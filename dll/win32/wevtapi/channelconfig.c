/*
 * PROJECT:     LiberNT Windows Event Log API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and change the settings of event logs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <sddl.h>
#include "wevtapi_private.h"

#define NDEBUG
#include <libernt/debug.h>

#define MINIMUM_LOG_SIZE 0x101000
#define SETTING_COUNT EvtChannelConfigPropertyIdEND

#define APPLICATION_ACCESS \
    L"O:BAG:SYD:(A;;0x2;;;S-1-15-2-1)" \
    L"(A;;0x2;;;S-1-15-3-1024-3153509613-960666767-3724611135-2725662640-12138253-543910227-1950414635-4190290187)" \
    L"(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x7;;;SO)(A;;0x3;;;IU)(A;;0x3;;;SU)(A;;0x3;;;S-1-5-3)(A;;0x3;;;S-1-5-33)" \
    L"(A;;0x1;;;S-1-5-32-573)"
#define SYSTEM_ACCESS \
    L"O:BAG:SYD:(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x3;;;BO)(A;;0x5;;;SO)(A;;0x1;;;IU)(A;;0x3;;;SU)(A;;0x1;;;S-1-5-3)" \
    L"(A;;0x2;;;S-1-5-33)(A;;0x1;;;S-1-5-32-573)"
#define SECURITY_ACCESS L"O:BAG:SYD:(A;;0xf0005;;;SY)(A;;0x5;;;BA)(A;;0x1;;;S-1-5-32-573)"

struct _CHANNEL_SETTINGS
{
    SRWLOCK Lock;
    PWSTR Name;
    PWSTR Access;
    PWSTR Publishers;
    ULONG PublisherCount;
    DWORD PublisherLength;
    ULONGLONG MaxSize;
    DWORD Isolation;
    BOOL Retention;
    BOOL AutoBackup;
    BOOL Changed[SETTING_COUNT];
    EVT_VARIANT Changes[SETTING_COUNT];
};

static DWORD
ReadNumber(HKEY Key, PCWSTR Name, DWORD Fallback, PDWORD Value)
{
    DWORD Size = sizeof(*Value), Error;

    Error = RegGetValueW(Key, NULL, Name, RRF_RT_REG_DWORD, NULL, Value, &Size);
    if (Error != ERROR_FILE_NOT_FOUND)
        return Error;
    *Value = Fallback;
    return ERROR_SUCCESS;
}

static DWORD
ReadAccess(HKEY Key, PCHANNEL_SETTINGS Settings)
{
    DWORD Size = 0, Error;
    PCWSTR Default;

    Error = RegGetValueW(Key, NULL, L"CustomSD", RRF_RT_REG_SZ, NULL, NULL, &Size);
    if (Error == ERROR_SUCCESS && Size > sizeof(WCHAR))
    {
        Settings->Access = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
        if (Settings->Access == NULL)
            return ERROR_OUTOFMEMORY;
        return RegGetValueW(Key, NULL, L"CustomSD", RRF_RT_REG_SZ, NULL, Settings->Access, &Size);
    }
    if (Settings->Isolation == EvtChannelIsolationTypeCustom)
        Default = SECURITY_ACCESS;
    else if (Settings->Isolation == EvtChannelIsolationTypeSystem)
        Default = SYSTEM_ACCESS;
    else
        Default = APPLICATION_ACCESS;
    Settings->Access = CopyText(Default);
    return Settings->Access != NULL ? ERROR_SUCCESS : ERROR_OUTOFMEMORY;
}

static DWORD
ReadPublishers(HKEY Key, PCHANNEL_SETTINGS Settings)
{
    DWORD Count, Longest, Index, Length, Error;
    PWSTR Next;

    Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, &Count, &Longest, NULL, NULL, NULL, NULL, NULL, NULL);
    if (Error != ERROR_SUCCESS || Count == 0)
        return Error;
    if (Longest >= MAXDWORD / sizeof(WCHAR) / Count - 1)
        return ERROR_INVALID_DATA;
    Settings->Publishers = HeapAlloc(GetProcessHeap(), 0, Count * (Longest + 1) * sizeof(WCHAR));
    if (Settings->Publishers == NULL)
        return ERROR_OUTOFMEMORY;
    Next = Settings->Publishers;
    for (Index = 0; Index < Count; Index++)
    {
        Length = Longest + 1;
        Error = RegEnumKeyExW(Key, Index, Next, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS || Error == ERROR_MORE_DATA)
            break;
        if (Error != ERROR_SUCCESS)
            return Error;
        ASSERT(Length <= Longest);
        Next += Length + 1;
        Settings->PublisherCount++;
    }
    Settings->PublisherLength = Next - Settings->Publishers;
    return ERROR_SUCCESS;
}

DWORD
ReadChannelSettings(
    _In_ HKEY Key,
    _In_ PCWSTR Name,
    _Inout_ struct channel_handle *Channel)
{
    DWORD Low, High, Retention, AutoBackup, Error;
    PCHANNEL_SETTINGS Settings;

    ASSERT(Channel->settings == NULL);

    Settings = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Settings));
    if (Settings == NULL)
        return ERROR_OUTOFMEMORY;
    Channel->settings = Settings;
    InitializeSRWLock(&Settings->Lock);
    Settings->Name = CopyText(Name);
    if (Settings->Name == NULL)
        return ERROR_OUTOFMEMORY;
    if (_wcsicmp(Name, L"Security") == 0)
        Settings->Isolation = EvtChannelIsolationTypeCustom;
    else if (_wcsicmp(Name, L"System") == 0)
        Settings->Isolation = EvtChannelIsolationTypeSystem;
    else
        Settings->Isolation = EvtChannelIsolationTypeApplication;

    Error = ReadNumber(Key, L"MaxSize", 512 * 1024, &Low);
    if (Error == ERROR_SUCCESS)
        Error = ReadNumber(Key, L"MaxSizeUpper", 0, &High);
    if (Error == ERROR_SUCCESS)
        Error = ReadNumber(Key, L"Retention", 0, &Retention);
    if (Error == ERROR_SUCCESS)
        Error = ReadNumber(Key, L"AutoBackupLogFiles", 0, &AutoBackup);
    if (Error == ERROR_SUCCESS)
        Error = ReadAccess(Key, Settings);
    if (Error == ERROR_SUCCESS)
        Error = ReadPublishers(Key, Settings);
    if (Error != ERROR_SUCCESS)
        return Error;
    Settings->MaxSize = ((ULONGLONG)High << 32) | Low;
    Settings->Retention = Retention != 0;
    Settings->AutoBackup = AutoBackup != 0;
    return ERROR_SUCCESS;
}

static VOID
FreeChange(PCHANNEL_SETTINGS Settings, ULONG Id)
{
    if (Settings->Changed[Id] && Settings->Changes[Id].Type == EvtVarTypeString && Settings->Changes[Id].StringVal != NULL)
        HeapFree(GetProcessHeap(), 0, (PVOID)Settings->Changes[Id].StringVal);
    Settings->Changed[Id] = FALSE;
}

VOID
FreeChannelSettings(
    _In_opt_ PCHANNEL_SETTINGS Settings)
{
    ULONG Id;

    if (Settings == NULL)
        return;
    for (Id = 0; Id < SETTING_COUNT; Id++)
        FreeChange(Settings, Id);
    if (Settings->Publishers != NULL)
        HeapFree(GetProcessHeap(), 0, Settings->Publishers);
    if (Settings->Access != NULL)
        HeapFree(GetProcessHeap(), 0, Settings->Access);
    if (Settings->Name != NULL)
        HeapFree(GetProcessHeap(), 0, Settings->Name);
    HeapFree(GetProcessHeap(), 0, Settings);
}

static VOID
GetStoredSetting(const struct channel_handle *Channel, ULONG Id, PEVT_VARIANT Value)
{
    const CHANNEL_SETTINGS *Settings = Channel->settings;
    const BOOL Application = Settings->Isolation == EvtChannelIsolationTypeApplication;

    ZeroMemory(Value, sizeof(*Value));
    Value->Type = EvtVarTypeUInt32;
    switch (Id)
    {
        case EvtChannelConfigEnabled:
        case EvtChannelConfigClassicEventlog:
            Value->Type = EvtVarTypeBoolean;
            Value->BooleanVal = TRUE;
            break;
        case EvtChannelConfigIsolation:
            Value->UInt32Val = Settings->Isolation;
            break;
        case EvtChannelConfigType:
            Value->UInt32Val = EvtChannelTypeAdmin;
            break;
        case EvtChannelConfigOwningPublisher:
            Value->Type = EvtVarTypeString;
            Value->StringVal = L"";
            break;
        case EvtChannelConfigAccess:
            Value->Type = EvtVarTypeString;
            Value->StringVal = Settings->Access;
            break;
        case EvtChannelLoggingConfigRetention:
            Value->Type = EvtVarTypeBoolean;
            Value->BooleanVal = Settings->Retention;
            break;
        case EvtChannelLoggingConfigAutoBackup:
            Value->Type = EvtVarTypeBoolean;
            Value->BooleanVal = Settings->AutoBackup;
            break;
        case EvtChannelLoggingConfigMaxSize:
            Value->Type = EvtVarTypeUInt64;
            Value->UInt64Val = Settings->MaxSize;
            break;
        case EvtChannelLoggingConfigLogFilePath:
            Value->Type = EvtVarTypeString;
            Value->StringVal = Channel->config->file;
            break;
        case EvtChannelPublishingConfigBufferSize:
            Value->UInt32Val = 64;
            break;
        case EvtChannelPublishingConfigMinBuffers:
        case EvtChannelPublishingConfigClockType:
            break;
        case EvtChannelPublishingConfigMaxBuffers:
            Value->UInt32Val = Application ? 64 : 16;
            break;
        case EvtChannelPublishingConfigLatency:
            Value->UInt32Val = 1000;
            break;
        case EvtChannelPublishingConfigSidType:
        case EvtChannelPublishingConfigFileMax:
            Value->UInt32Val = 1;
            break;
        default:
            ASSERT(Id == EvtChannelPublishingConfigLevel || Id == EvtChannelPublishingConfigKeywords ||
                   Id == EvtChannelPublishingConfigControlGuid);
            Value->Type = EvtVarTypeNull;
            break;
    }
}

static DWORD
CopyPublishers(const CHANNEL_SETTINGS *Settings, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    const DWORD Pointers = Settings->PublisherCount * sizeof(PWSTR);
    PWSTR *Array, Text;
    ULONG i;

    *Used = sizeof(*Buffer) + Pointers + Settings->PublisherLength * sizeof(WCHAR);
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    ZeroMemory(Buffer, sizeof(*Buffer));
    Array = (PWSTR *)(Buffer + 1);
    Text = (PWSTR)(Array + Settings->PublisherCount);
    CopyMemory(Text, Settings->Publishers, Settings->PublisherLength * sizeof(WCHAR));
    for (i = 0; i < Settings->PublisherCount; i++)
    {
        Array[i] = Text;
        Text += wcslen(Text) + 1;
    }
    Buffer->Type = EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY;
    Buffer->Count = Settings->PublisherCount;
    Buffer->StringArr = Array;
    return ERROR_SUCCESS;
}

static DWORD
CopySetting(const EVT_VARIANT *Value, DWORD Size, PEVT_VARIANT Buffer, PDWORD Used)
{
    const BOOL Text = Value->Type == EvtVarTypeString && Value->StringVal != NULL;
    const DWORD Length = Text ? (DWORD)(wcslen(Value->StringVal) + 1) * sizeof(WCHAR) : 0;

    *Used = sizeof(*Buffer) + Length;
    if (Size < *Used)
        return ERROR_INSUFFICIENT_BUFFER;
    Buffer->UInt64Val = Value->UInt64Val;
    Buffer->Type = Value->Type;
    if (Text)
    {
        CopyMemory(Buffer + 1, Value->StringVal, Length);
        Buffer->StringVal = (PCWSTR)(Buffer + 1);
    }
    return ERROR_SUCCESS;
}

BOOL
WINAPI
EvtGetChannelConfigProperty(
    _In_ EVT_HANDLE ChannelConfig,
    _In_ EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
    _In_ DWORD Flags,
    _In_ DWORD PropertyValueBufferSize,
    _Out_writes_bytes_to_opt_(PropertyValueBufferSize, *PropertyValueBufferUsed) PEVT_VARIANT PropertyValueBuffer,
    _Out_ PDWORD PropertyValueBufferUsed)
{
    struct channel_handle *Channel;
    PCHANNEL_SETTINGS Settings;
    EVT_VARIANT Value;
    DWORD Error;

    if (Flags != 0 || (ULONG)PropertyId >= SETTING_COUNT || PropertyValueBufferUsed == NULL ||
        (PropertyValueBufferSize != 0 && PropertyValueBuffer == NULL))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Channel = acquire_channel(ChannelConfig, CHANNEL_CONFIG);
    if (Channel == NULL)
        return FALSE;
    Settings = Channel->settings;
    ASSERT(Settings != NULL);
    AcquireSRWLockShared(&Settings->Lock);
    if (PropertyId == EvtChannelPublisherList)
        Error = CopyPublishers(Settings, PropertyValueBufferSize, PropertyValueBuffer, PropertyValueBufferUsed);
    else
    {
        if (Settings->Changed[PropertyId])
            Value = Settings->Changes[PropertyId];
        else
            GetStoredSetting(Channel, PropertyId, &Value);
        Error = CopySetting(&Value, PropertyValueBufferSize, PropertyValueBuffer, PropertyValueBufferUsed);
    }
    ReleaseSRWLockShared(&Settings->Lock);
    release_channel(Channel);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static BOOL
IsPlainValue(const EVT_VARIANT *Value)
{
    switch (Value->Type)
    {
        case EvtVarTypeAnsiString:
        case EvtVarTypeBinary:
        case EvtVarTypeGuid:
        case EvtVarTypeSid:
            return FALSE;
        default:
            return Value->Type <= EvtVarTypeHexInt64;
    }
}

BOOL
WINAPI
EvtSetChannelConfigProperty(
    _In_ EVT_HANDLE ChannelConfig,
    _In_ EVT_CHANNEL_CONFIG_PROPERTY_ID PropertyId,
    _In_ DWORD Flags,
    _In_ PEVT_VARIANT PropertyValue)
{
    struct channel_handle *Channel;
    PCHANNEL_SETTINGS Settings;
    EVT_VARIANT Copy;
    DWORD Error = ERROR_SUCCESS;

    if (Flags != 0 || PropertyValue == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Channel = acquire_channel(ChannelConfig, CHANNEL_CONFIG);
    if (Channel == NULL)
        return FALSE;
    Settings = Channel->settings;
    ASSERT(Settings != NULL);
    Copy = *PropertyValue;
    if (PropertyId == EvtChannelPublisherList)
        Error = ERROR_INVALID_OPERATION;
    else if ((ULONG)PropertyId >= SETTING_COUNT || !IsPlainValue(PropertyValue))
        Error = ERROR_INVALID_PARAMETER;
    else if (Copy.Type == EvtVarTypeString && Copy.StringVal != NULL)
    {
        Copy.StringVal = CopyText(Copy.StringVal);
        if (Copy.StringVal == NULL)
            Error = ERROR_OUTOFMEMORY;
    }
    if (Error == ERROR_SUCCESS)
    {
        AcquireSRWLockExclusive(&Settings->Lock);
        FreeChange(Settings, PropertyId);
        Settings->Changes[PropertyId] = Copy;
        Settings->Changed[PropertyId] = TRUE;
        ReleaseSRWLockExclusive(&Settings->Lock);
    }
    release_channel(Channel);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}

static const EVT_VARIANT *
GetChange(const CHANNEL_SETTINGS *Settings, ULONG Id)
{
    const EVT_VARIANT *Change = &Settings->Changes[Id];

    if (!Settings->Changed[Id] || Change->Type == EvtVarTypeNull)
        return NULL;
    if (Change->Type == EvtVarTypeString && Change->StringVal == NULL)
        return NULL;
    return Change;
}

static BOOL
CheckAccess(PCWSTR Access)
{
    PSECURITY_DESCRIPTOR Descriptor;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(Access, SDDL_REVISION_1, &Descriptor, NULL))
        return FALSE;
    LocalFree(Descriptor);
    return TRUE;
}

static BOOL
CheckChanges(const CHANNEL_SETTINGS *Settings)
{
    BOOL Retention = Settings->Retention, AutoBackup = Settings->AutoBackup;
    const EVT_VARIANT *Change;
    ULONG Id;

    for (Id = 0; Id < SETTING_COUNT; Id++)
    {
        Change = GetChange(Settings, Id);
        if (Change == NULL || Id == EvtChannelConfigOwningPublisher)
            continue;
        if (Id == EvtChannelLoggingConfigRetention && Change->Type == EvtVarTypeBoolean)
            Retention = Change->BooleanVal;
        else if (Id == EvtChannelLoggingConfigAutoBackup && Change->Type == EvtVarTypeBoolean)
            AutoBackup = Change->BooleanVal;
        else if (Id == EvtChannelConfigAccess && Change->Type == EvtVarTypeString)
        {
            if (*Change->StringVal != UNICODE_NULL && !CheckAccess(Change->StringVal))
                return FALSE;
        }
        else if (!(Id == EvtChannelLoggingConfigMaxSize && Change->Type == EvtVarTypeUInt64) &&
                 !(Id == EvtChannelLoggingConfigLogFilePath && Change->Type == EvtVarTypeString &&
                   *Change->StringVal != UNICODE_NULL))
            return FALSE;
    }
    return !AutoBackup || Retention;
}

static DWORD
WriteNumber(HKEY Key, PCWSTR Name, DWORD Value)
{
    return RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
}

static DWORD
WriteText(HKEY Key, PCWSTR Name, DWORD Type, PCWSTR Text)
{
    return RegSetValueExW(Key, Name, 0, Type, (const BYTE *)Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));
}

static DWORD
WriteChange(HKEY Key, ULONG Id, const EVT_VARIANT *Change)
{
    ULONGLONG Size;
    DWORD Error;

    switch (Id)
    {
        case EvtChannelConfigAccess:
            if (*Change->StringVal == UNICODE_NULL)
            {
                Error = RegDeleteValueW(Key, L"CustomSD");
                return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
            }
            return WriteText(Key, L"CustomSD", REG_SZ, Change->StringVal);
        case EvtChannelLoggingConfigRetention:
            return WriteNumber(Key, L"Retention", Change->BooleanVal ? MAXDWORD : 0);
        case EvtChannelLoggingConfigAutoBackup:
            return WriteNumber(Key, L"AutoBackupLogFiles", Change->BooleanVal ? 1 : 0);
        case EvtChannelLoggingConfigMaxSize:
            Size = max(Change->UInt64Val, MINIMUM_LOG_SIZE);
            Error = WriteNumber(Key, L"MaxSize", (DWORD)Size);
            return Error == ERROR_SUCCESS ? WriteNumber(Key, L"MaxSizeUpper", (DWORD)(Size >> 32)) : Error;
        case EvtChannelLoggingConfigLogFilePath:
            Error = WriteText(Key, L"File", REG_EXPAND_SZ, Change->StringVal);
            return Error == ERROR_SUCCESS ? WriteNumber(Key, L"Flags", 1) : Error;
        default:
            ASSERT(Id == EvtChannelConfigOwningPublisher);
            return ERROR_SUCCESS;
    }
}

/* TODO: tell the event log service, which reads these settings only when it starts */
static DWORD
SaveChanges(const CHANNEL_SETTINGS *Settings)
{
    const EVT_VARIANT *Change;
    HKEY Logs, Key;
    DWORD Error;
    ULONG Id;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, EVENT_LOG_KEY, 0, KEY_ENUMERATE_SUB_KEYS, &Logs);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegOpenKeyExW(Logs, Settings->Name, 0, KEY_SET_VALUE, &Key);
    RegCloseKey(Logs);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_EVT_CHANNEL_NOT_FOUND : Error;
    for (Id = 0; Error == ERROR_SUCCESS && Id < SETTING_COUNT; Id++)
    {
        Change = GetChange(Settings, Id);
        if (Change != NULL)
            Error = WriteChange(Key, Id, Change);
    }
    RegCloseKey(Key);
    return Error;
}

BOOL
WINAPI
EvtSaveChannelConfig(
    _In_ EVT_HANDLE ChannelConfig,
    _In_ DWORD Flags)
{
    struct channel_handle *Channel;
    PCHANNEL_SETTINGS Settings;
    DWORD Error;

    if (Flags != 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Channel = acquire_channel(ChannelConfig, CHANNEL_CONFIG);
    if (Channel == NULL)
        return FALSE;
    Settings = Channel->settings;
    ASSERT(Settings != NULL);
    AcquireSRWLockShared(&Settings->Lock);
    Error = CheckChanges(Settings) ? SaveChanges(Settings) : ERROR_INVALID_PARAMETER;
    ReleaseSRWLockShared(&Settings->Lock);
    release_channel(Channel);
    SetLastError(Error);
    return Error == ERROR_SUCCESS;
}
