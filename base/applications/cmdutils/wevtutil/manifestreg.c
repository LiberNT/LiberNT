/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Store the publishers and logs of a manifest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "manifest.h"
#include <winreg.h>

#define WINEVT_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WINEVT\\"
#define PUBLISHERS_KEY WINEVT_KEY L"Publishers"
#define CHANNELS_KEY WINEVT_KEY L"Channels"
#define EVENT_LOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog"
#define REFERENCE_IMPORTED 1

static DWORD
OpenRoot(PCWSTR Path, REGSAM Access, PHKEY Key)
{
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access | KEY_WOW64_64KEY, Key);
}

static DWORD
CreateKey(HKEY Parent, PCWSTR Name, PHKEY Key)
{
    return RegCreateKeyExW(Parent, Name, 0, NULL, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, NULL, Key, NULL);
}

static BOOL
HasValue(HKEY Key, PCWSTR Name)
{
    return RegQueryValueExW(Key, Name, NULL, NULL, NULL, NULL) == ERROR_SUCCESS;
}

static DWORD
WriteText(HKEY Key, PCWSTR Name, DWORD Type, PCWSTR Text)
{
    if (Text == NULL || HasValue(Key, Name))
        return ERROR_SUCCESS;
    return RegSetValueExW(Key, Name, 0, Type, (const BYTE *)Text, (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR));
}

static DWORD
WriteNumber(HKEY Key, PCWSTR Name, DWORD Value)
{
    if (HasValue(Key, Name))
        return ERROR_SUCCESS;
    return RegSetValueExW(Key, Name, 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
}

static BOOL
KeyExists(PCWSTR Parent, PCWSTR Name)
{
    HKEY Root, Key;
    DWORD Error;

    if (OpenRoot(Parent, KEY_READ, &Root) != ERROR_SUCCESS)
        return FALSE;
    Error = RegOpenKeyExW(Root, Name, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &Key);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Key);
    RegCloseKey(Root);
    return Error == ERROR_SUCCESS;
}

static BOOL
ReadValue(PCWSTR Root, PCWSTR Name, PCWSTR Value, PWSTR Text, DWORD Size)
{
    DWORD Error;
    HKEY Key;

    if (OpenRoot(Root, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    Error = RegGetValueW(Key, Name, Value, RRF_RT_REG_SZ, NULL, Text, &Size);
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS;
}

BOOL
IsInstalled(PCWSTR Guid)
{
    return KeyExists(PUBLISHERS_KEY, Guid);
}

VOID
GetProviderName(PCWSTR Guid, WCHAR Name[256])
{
    if (!ReadValue(PUBLISHERS_KEY, Guid, NULL, Name, 256 * sizeof(WCHAR)))
        Name[0] = UNICODE_NULL;
}

BOOL
FindOtherOwner(PCWSTR Channel, PCWSTR Guid, WCHAR Other[39])
{
    return ReadValue(CHANNELS_KEY, Channel, L"OwningPublisher", Other, 39 * sizeof(WCHAR)) && _wcsicmp(Other, Guid) != 0 &&
           IsInstalled(Other);
}

BOOL
FindOtherProvider(PCWSTR Name, PCWSTR Guid, WCHAR Other[39])
{
    WCHAR Found[256];
    DWORD Index, Length;
    BOOL Same = FALSE;
    HKEY Key;

    if (OpenRoot(PUBLISHERS_KEY, KEY_READ, &Key) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; !Same; Index++)
    {
        Length = 39;
        if (RegEnumKeyExW(Key, Index, Other, &Length, NULL, NULL, NULL, NULL) == ERROR_NO_MORE_ITEMS)
            break;
        if (Length != 38 || _wcsicmp(Other, Guid) == 0)
            continue;
        Length = sizeof(Found);
        Same = RegGetValueW(Key, Other, NULL, RRF_RT_REG_SZ, NULL, Found, &Length) == ERROR_SUCCESS &&
               _wcsicmp(Found, Name) == 0;
    }
    RegCloseKey(Key);
    return Same;
}

DWORD
FindChannel(PCWSTR Name)
{
    if (KeyExists(EVENT_LOG_KEY, Name) || KeyExists(CHANNELS_KEY, Name))
        return ERROR_SUCCESS;
    return ERROR_EVT_CHANNEL_NOT_FOUND;
}

static DWORD
WriteNumbers(HKEY Key, const CHANNEL *Channel)
{
    static const struct
    {
        CHANNEL_NUMBER Number;
        PCWSTR Low;
        PCWSTR High;
    } Names[] =
    {
        { NumberMaxSize, L"MaxSize", L"MaxSizeUpper" },
        { NumberBufferSize, L"BufferSize", NULL },
        { NumberMinBuffers, L"MinBuffers", NULL },
        { NumberMaxBuffers, L"MaxBuffers", NULL },
        { NumberLatency, L"Latency", NULL },
        { NumberFileMax, L"FileMax", NULL },
        { NumberLevel, L"Level", NULL },
        { NumberKeywords, L"KeywordsLower", L"KeywordsUpper" },
    };
    DWORD Error = ERROR_SUCCESS;
    ULONGLONG Value;
    ULONG i;

    for (i = 0; Error == ERROR_SUCCESS && i < ARRAYSIZE(Names); i++)
    {
        if (!Channel->HasNumber[Names[i].Number])
            continue;
        Value = Channel->Numbers[Names[i].Number];
        Error = WriteNumber(Key, Names[i].Low, (DWORD)Value);
        if (Error == ERROR_SUCCESS && Names[i].High != NULL)
            Error = WriteNumber(Key, Names[i].High, (DWORD)(Value >> 32));
    }
    return Error;
}

static DWORD
WriteChannelValues(HKEY Key, const MANIFEST_PROVIDER *Provider, const CHANNEL *Channel)
{
    DWORD Error;

    Error = WriteText(Key, L"OwningPublisher", REG_SZ, Provider->Guid);
    if (Error == ERROR_SUCCESS)
        Error = WriteNumber(Key, L"Enabled", Channel->Enabled);
    if (Error == ERROR_SUCCESS)
        Error = WriteNumber(Key, L"Isolation", Channel->Isolation);
    if (Error == ERROR_SUCCESS)
        Error = WriteText(Key, L"ChannelAccess", REG_SZ, Channel->Access);
    if (Error == ERROR_SUCCESS)
        Error = WriteNumber(Key, L"Type", Channel->Type);
    if (Error == ERROR_SUCCESS && Channel->HasRetention)
        Error = WriteNumber(Key, L"Retention", Channel->Retention ? MAXDWORD : 0);
    if (Error == ERROR_SUCCESS && Channel->HasAutoBackup)
        Error = WriteNumber(Key, L"AutoBackupLogFiles", Channel->AutoBackup);
    if (Error == ERROR_SUCCESS && Channel->HasClock)
        Error = WriteNumber(Key, L"ClockType", Channel->Clock);
    return Error == ERROR_SUCCESS ? WriteNumbers(Key, Channel) : Error;
}

static DWORD
RegisterChannel(const MANIFEST_PROVIDER *Provider, const CHANNEL *Channel)
{
    HKEY Channels, Key;
    DWORD Error;

    Error = CreateKey(HKEY_LOCAL_MACHINE, CHANNELS_KEY, &Channels);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = CreateKey(Channels, Channel->Name, &Key);
    RegCloseKey(Channels);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = WriteChannelValues(Key, Provider, Channel);
    RegCloseKey(Key);
    return Error;
}

static DWORD
RegisterSource(const MANIFEST_PROVIDER *Provider, PCWSTR Log)
{
    HKEY Logs, LogKey, Key;
    DWORD Error;

    Error = OpenRoot(EVENT_LOG_KEY, KEY_READ, &Logs);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegOpenKeyExW(Logs, Log, 0, KEY_READ | KEY_WRITE, &LogKey);
    RegCloseKey(Logs);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : Error;
    Error = CreateKey(LogKey, Provider->Name, &Key);
    RegCloseKey(LogKey);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = WriteText(Key, L"ProviderGuid", REG_SZ, Provider->Guid);
    if (Error == ERROR_SUCCESS)
        Error = WriteText(Key, L"EventMessageFile", REG_EXPAND_SZ, Provider->MessageFile);
    RegCloseKey(Key);
    return Error;
}

static DWORD
WriteReference(HKEY List, ULONG Index, const CHANNEL *Channel)
{
    WCHAR Name[16];
    DWORD Error;
    HKEY Key;

    _snwprintf(Name, ARRAYSIZE(Name), L"%lu", Index);
    Error = CreateKey(List, Name, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = WriteText(Key, NULL, REG_SZ, Channel->Name);
    if (Error == ERROR_SUCCESS)
        Error = WriteNumber(Key, L"Id", Channel->Id);
    if (Error == ERROR_SUCCESS)
        Error = WriteNumber(Key, L"Flags", Channel->Imported ? REFERENCE_IMPORTED : 0);
    RegCloseKey(Key);
    return Error;
}

static DWORD
WriteReferences(HKEY Publisher, const MANIFEST_PROVIDER *Provider)
{
    DWORD Error;
    HKEY List;
    ULONG i;

    if (Provider->ChannelCount == 0)
        return ERROR_SUCCESS;
    Error = CreateKey(Publisher, L"ChannelReferences", &List);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = WriteNumber(List, L"Count", Provider->ChannelCount);
    for (i = 0; Error == ERROR_SUCCESS && i < Provider->ChannelCount; i++)
        Error = WriteReference(List, i, &Provider->Channels[i]);
    RegCloseKey(List);
    return Error;
}

static DWORD
WritePublisher(const MANIFEST_PROVIDER *Provider)
{
    HKEY Publishers, Key;
    DWORD Error;

    Error = CreateKey(HKEY_LOCAL_MACHINE, PUBLISHERS_KEY, &Publishers);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = CreateKey(Publishers, Provider->Guid, &Key);
    RegCloseKey(Publishers);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = WriteText(Key, NULL, REG_SZ, Provider->Name);
    if (Error == ERROR_SUCCESS)
        Error = WriteText(Key, L"ResourceFileName", REG_EXPAND_SZ, Provider->ResourceFile);
    if (Error == ERROR_SUCCESS)
        Error = WriteText(Key, L"MessageFileName", REG_EXPAND_SZ, Provider->MessageFile);
    if (Error == ERROR_SUCCESS)
        Error = WriteText(Key, L"ParameterFileName", REG_EXPAND_SZ, Provider->ParameterFile);
    if (Error == ERROR_SUCCESS)
        Error = WriteText(Key, L"HelpLink", REG_SZ, Provider->HelpLink);
    if (Error == ERROR_SUCCESS)
        Error = WriteNumber(Key, L"Enabled", 1);
    if (Error == ERROR_SUCCESS)
        Error = WriteReferences(Key, Provider);
    RegCloseKey(Key);
    return Error;
}

static BOOL
HasOwner(HKEY Parent, PCWSTR Name, PCWSTR Value, PCWSTR Guid)
{
    WCHAR Text[64];
    DWORD Size = sizeof(Text);

    return RegGetValueW(Parent, Name, Value, RRF_RT_REG_SZ, NULL, Text, &Size) == ERROR_SUCCESS && _wcsicmp(Text, Guid) == 0;
}

static BOOL
Declares(const MANIFEST_PROVIDER *Provider, PCWSTR Channel)
{
    ULONG i;

    for (i = 0; Provider != NULL && i < Provider->ChannelCount; i++)
    {
        if (!Provider->Channels[i].Imported && _wcsicmp(Provider->Channels[i].Name, Channel) == 0)
            return TRUE;
    }
    return FALSE;
}

static DWORD
DeleteOwned(HKEY Parent, PCWSTR OwnerValue, PCWSTR Guid, const MANIFEST_PROVIDER *Kept)
{
    DWORD Index = 0, Length, Error;
    WCHAR Name[256];

    for (;;)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(Parent, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_NO_MORE_ITEMS)
            return ERROR_SUCCESS;
        if (Error != ERROR_SUCCESS)
            return Error;
        if (!HasOwner(Parent, Name, OwnerValue, Guid) || Declares(Kept, Name))
        {
            Index++;
            continue;
        }
        Error = RegDeleteTreeW(Parent, Name);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
}

static DWORD
DeleteSources(PCWSTR Guid)
{
    DWORD Index, Length, Error;
    WCHAR Name[256];
    HKEY Logs, Log;

    Error = OpenRoot(EVENT_LOG_KEY, KEY_READ, &Logs);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Error == ERROR_SUCCESS; Index++)
    {
        Length = ARRAYSIZE(Name);
        Error = RegEnumKeyExW(Logs, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Error != ERROR_SUCCESS)
            break;
        if (RegOpenKeyExW(Logs, Name, 0, KEY_ALL_ACCESS, &Log) != ERROR_SUCCESS)
            continue;
        Error = DeleteOwned(Log, L"ProviderGuid", Guid, NULL);
        RegCloseKey(Log);
    }
    RegCloseKey(Logs);
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Error;
}

static DWORD
RemoveProvider(PCWSTR Guid, const MANIFEST_PROVIDER *Kept)
{
    DWORD Error;
    HKEY Key;

    Error = OpenRoot(CHANNELS_KEY, KEY_ALL_ACCESS, &Key);
    if (Error == ERROR_SUCCESS)
    {
        Error = DeleteOwned(Key, L"OwningPublisher", Guid, Kept);
        RegCloseKey(Key);
    }
    if (Error != ERROR_SUCCESS && Error != ERROR_FILE_NOT_FOUND)
        return Error;
    if (!KeyExists(PUBLISHERS_KEY, Guid))
        return ERROR_SUCCESS;
    Error = DeleteSources(Guid);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = OpenRoot(PUBLISHERS_KEY, KEY_ALL_ACCESS, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegDeleteTreeW(Key, Guid);
    RegCloseKey(Key);
    return Error;
}

DWORD
UnregisterProvider(PCWSTR Guid)
{
    return RemoveProvider(Guid, NULL);
}

/* TODO: start a trace session for the enabled logs, the event log service has none yet */
DWORD
RegisterProvider(const MANIFEST_PROVIDER *Provider)
{
    const CHANNEL *Channel;
    DWORD Error;
    ULONG i;

    Error = RemoveProvider(Provider->Guid, Provider);
    for (i = 0; Error == ERROR_SUCCESS && i < Provider->ChannelCount; i++)
    {
        Channel = &Provider->Channels[i];
        Error = Channel->Imported ? RegisterSource(Provider, Channel->Name) : RegisterChannel(Provider, Channel);
    }
    if (Error == ERROR_SUCCESS)
        Error = WritePublisher(Provider);
    if (Error != ERROR_SUCCESS)
        UnregisterProvider(Provider->Guid);
    return Error;
}
