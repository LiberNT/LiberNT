/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List, show, change and clear logs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "wevtutil.h"
#include "xml.h"

static const PCWSTR Isolations[] = { L"Application", L"System", L"Custom" };

typedef enum _SETTING_KIND
{
    SettingBoolean,
    SettingNumber,
    SettingLevel,
    SettingText,
    SettingIsolation
} SETTING_KIND;

typedef struct _SETTING
{
    OPTION_ID Option;
    EVT_CHANNEL_CONFIG_PROPERTY_ID Property;
    SETTING_KIND Kind;
    PCWSTR Name;
    PCWSTR Path;
} SETTING;

static const SETTING Settings[] =
{
    { OptionEnabled, EvtChannelConfigEnabled, SettingBoolean, L"Enabled", L"@enabled" },
    { OptionIsolation, EvtChannelConfigIsolation, SettingIsolation, L"Isolation", L"@isolation" },
    { OptionChannelAccess, EvtChannelConfigAccess, SettingText, L"ChannelAccess", L"@channelAccess" },
    { OptionLogFileName, EvtChannelLoggingConfigLogFilePath, SettingText, L"LogFileName", L"c:logging/c:logFileName" },
    { OptionRetention, EvtChannelLoggingConfigRetention, SettingBoolean, L"Retention", L"c:logging/c:retention" },
    { OptionAutoBackup, EvtChannelLoggingConfigAutoBackup, SettingBoolean, L"AutoBackup", L"c:logging/c:autoBackup" },
    { OptionMaxSize, EvtChannelLoggingConfigMaxSize, SettingNumber, L"MaxSize", L"c:logging/c:maxSize" },
    { OptionLevel, EvtChannelPublishingConfigLevel, SettingLevel, L"Level", L"c:publishing/c:level" },
    { OptionKeywords, EvtChannelPublishingConfigKeywords, SettingNumber, L"Keywords", L"c:publishing/c:keywords" },
    { OptionFileMax, EvtChannelPublishingConfigFileMax, SettingLevel, L"FileMax", L"c:publishing/c:fileMax" },
};

DWORD
ListChannels(const COMMAND_LINE *Line)
{
    WCHAR Name[1024];
    EVT_HANDLE Channels;
    DWORD Used, Error;

    Channels = EvtOpenChannelEnum(Line->Session, 0);
    if (Channels == NULL)
        return Report(GetLastError(), IDS_LIST_CHANNELS, NULL);
    while (EvtNextChannelPath(Channels, ARRAYSIZE(Name), Name, &Used))
        Print(L"%ls\r\n", Name);
    Error = GetLastError();
    EvtClose(Channels);
    return Error == ERROR_NO_MORE_ITEMS ? ERROR_SUCCESS : Report(Error, IDS_LIST_CHANNELS, NULL);
}

static PEVT_VARIANT
GetSetting(EVT_HANDLE Channel, EVT_CHANNEL_CONFIG_PROPERTY_ID Property)
{
    DWORD Used = 0;
    PEVT_VARIANT Value;

    if (EvtGetChannelConfigProperty(Channel, Property, 0, 0, NULL, &Used) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER)
        return NULL;
    Value = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Used);
    if (Value == NULL)
        return NULL;
    if (EvtGetChannelConfigProperty(Channel, Property, 0, Used, Value, &Used))
        return Value;
    HeapFree(GetProcessHeap(), 0, Value);
    return NULL;
}

static VOID
PrintValue(BOOL Xml, PCWSTR Name, PCWSTR Indent, PCWSTR Text)
{
    if (!Xml)
    {
        Print(L"%ls%ls: %ls\r\n", Indent, Name, Text);
        return;
    }
    Print(L"%ls  <%ls>", Indent, Name);
    PrintXml(Text);
    Print(L"</%ls>\r\n", Name);
}

static VOID
PrintAttribute(BOOL Xml, PCWSTR Name, PCWSTR Text)
{
    if (!Xml)
    {
        Print(L"%ls: %ls\r\n", Name, Text);
        return;
    }
    Print(L" %ls=\"", Name);
    PrintXml(Text);
    Print(L"\"");
}

static VOID
GetValueText(const EVT_VARIANT *Value, const PCWSTR *Names, ULONG Count, WCHAR Number[32], PCWSTR *Text)
{
    *Text = Number;
    Number[0] = UNICODE_NULL;
    if (Value == NULL)
        return;
    if (Value->Type == EvtVarTypeString)
        *Text = Value->StringVal != NULL ? Value->StringVal : L"";
    else if (Value->Type == EvtVarTypeBoolean)
        *Text = Value->BooleanVal ? L"true" : L"false";
    else if (Value->Type == EvtVarTypeUInt64)
        _snwprintf(Number, 32, L"%I64u", Value->UInt64Val);
    else if (Value->Type == EvtVarTypeUInt32 && Names != NULL && Value->UInt32Val < Count)
        *Text = Names[Value->UInt32Val];
    else if (Value->Type == EvtVarTypeUInt32)
        _snwprintf(Number, 32, L"%lu", (ULONG)Value->UInt32Val);
}

static VOID
PrintSetting(EVT_HANDLE Channel, BOOL Xml, BOOL Attribute, PCWSTR Name, EVT_CHANNEL_CONFIG_PROPERTY_ID Property,
             const PCWSTR *Names, ULONG Count)
{
    const PEVT_VARIANT Value = GetSetting(Channel, Property);
    WCHAR Number[32];
    PCWSTR Text;

    GetValueText(Value, Names, Count, Number, &Text);
    if (Attribute)
        PrintAttribute(Xml, Name, Text);
    else if (Value != NULL && Value->Type != EvtVarTypeNull)
        PrintValue(Xml, Name, L"  ", Text);
    if (Value != NULL)
        HeapFree(GetProcessHeap(), 0, Value);
}

DWORD
ShowChannel(const COMMAND_LINE *Line)
{
    static const PCWSTR Formats[] = { L"Text", L"XML" };
    static const PCWSTR Types[] = { L"Admin", L"Operational", L"Analytic", L"Debug" };
    const PCWSTR Name = Line->Arguments[0];
    EVT_HANDLE Channel;
    ULONG Xml;
    DWORD Error;

    Error = GetFormatOption(Line, Formats, ARRAYSIZE(Formats), &Xml);
    if (Error != ERROR_SUCCESS)
        return Error;
    Channel = EvtOpenChannelConfig(Line->Session, Name, 0);
    if (Channel == NULL)
        return Report(GetLastError(), IDS_READ_CONFIG, Name);
    if (Xml)
        Print(L"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<channel");
    PrintAttribute(Xml, L"name", Name);
    PrintSetting(Channel, Xml, TRUE, L"enabled", EvtChannelConfigEnabled, NULL, 0);
    PrintSetting(Channel, Xml, TRUE, L"type", EvtChannelConfigType, Types, ARRAYSIZE(Types));
    PrintSetting(Channel, Xml, TRUE, L"owningPublisher", EvtChannelConfigOwningPublisher, NULL, 0);
    PrintSetting(Channel, Xml, TRUE, L"isolation", EvtChannelConfigIsolation, Isolations, ARRAYSIZE(Isolations));
    PrintSetting(Channel, Xml, TRUE, L"channelAccess", EvtChannelConfigAccess, NULL, 0);
    if (Xml)
        Print(L" xmlns=\"http://schemas.microsoft.com/win/2004/08/events\">\r\n");
    Print(Xml ? L"  <logging>\r\n" : L"logging:\r\n");
    PrintSetting(Channel, Xml, FALSE, L"logFileName", EvtChannelLoggingConfigLogFilePath, NULL, 0);
    PrintSetting(Channel, Xml, FALSE, L"retention", EvtChannelLoggingConfigRetention, NULL, 0);
    PrintSetting(Channel, Xml, FALSE, L"autoBackup", EvtChannelLoggingConfigAutoBackup, NULL, 0);
    PrintSetting(Channel, Xml, FALSE, L"maxSize", EvtChannelLoggingConfigMaxSize, NULL, 0);
    Print(Xml ? L"  </logging>\r\n  <publishing>\r\n" : L"publishing:\r\n");
    PrintSetting(Channel, Xml, FALSE, L"level", EvtChannelPublishingConfigLevel, NULL, 0);
    PrintSetting(Channel, Xml, FALSE, L"keywords", EvtChannelPublishingConfigKeywords, NULL, 0);
    PrintSetting(Channel, Xml, FALSE, L"fileMax", EvtChannelPublishingConfigFileMax, NULL, 0);
    if (Xml)
        Print(L"  </publishing>\r\n</channel>\r\n");
    EvtClose(Channel);
    return ERROR_SUCCESS;
}

static BOOL
ConfirmEnable(const COMMAND_LINE *Line, EVT_HANDLE Channel)
{
    const PEVT_VARIANT Type = GetSetting(Channel, EvtChannelConfigType);
    BOOL Ask, Quiet;
    WCHAR Answer;

    Ask = Type != NULL && (Type->UInt32Val == EvtChannelTypeAnalytic || Type->UInt32Val == EvtChannelTypeDebug);
    if (Type != NULL)
        HeapFree(GetProcessHeap(), 0, Type);
    if (!Ask)
        return TRUE;
    if (GetBooleanOption(Line, OptionQuiet, &Quiet) == ERROR_SUCCESS && Quiet)
        return TRUE;
    PrintResource(IDS_CONFIRM_ENABLE);
    Answer = getwchar();
    Print(L"\r\n");
    return Answer == L'y' || Answer == L'Y';
}

static DWORD
ReadSetting(const SETTING *Setting, PCWSTR Text, PEVT_VARIANT Value)
{
    PWSTR End = NULL;
    ULONG i;

    if (Setting->Kind == SettingText)
    {
        Value->Type = EvtVarTypeString;
        Value->StringVal = Text;
        return ERROR_SUCCESS;
    }
    if (Setting->Kind == SettingIsolation)
    {
        for (i = 0; i < ARRAYSIZE(Isolations); i++)
        {
            if (_wcsicmp(Text, Isolations[i]) != 0)
                continue;
            Value->Type = EvtVarTypeUInt32;
            Value->UInt32Val = i;
            return ERROR_SUCCESS;
        }
        return Report(ERROR_INVALID_PARAMETER, IDS_ISOLATION_VALUE, Text);
    }
    if (Setting->Kind == SettingBoolean)
    {
        Value->Type = EvtVarTypeBoolean;
        Value->BooleanVal = _wcsicmp(Text, L"true") == 0;
        return ERROR_SUCCESS;
    }
    Value->Type = Setting->Kind == SettingLevel ? EvtVarTypeUInt32 : EvtVarTypeUInt64;
    Value->UInt64Val = _wcstoui64(Text, &End, 0);
    return End != Text ? ERROR_SUCCESS : Report(ERROR_INVALID_PARAMETER, IDS_PROPERTY_VALUE, Setting->Name);
}

static DWORD
ApplySetting(const COMMAND_LINE *Line, EVT_HANDLE Channel, const SETTING *Setting, PCWSTR Text)
{
    EVT_VARIANT Value = { { 0 } };
    DWORD Error;

    Error = ReadSetting(Setting, Text, &Value);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (Setting->Option == OptionEnabled && Value.BooleanVal && !ConfirmEnable(Line, Channel))
        return Report(ERROR_NO_WORK_DONE, IDS_SET_PROPERTY, Setting->Name);
    if (!EvtSetChannelConfigProperty(Channel, Setting->Property, 0, &Value))
        return Report(GetLastError(), IDS_SET_PROPERTY, Setting->Name);
    return ERROR_SUCCESS;
}

static DWORD
ApplySettings(const COMMAND_LINE *Line, PCWSTR Name, IXMLDOMNode *Root)
{
    EVT_HANDLE Channel;
    DWORD Error = ERROR_SUCCESS;
    PCWSTR Text;
    BSTR Stored;
    ULONG i;

    Channel = EvtOpenChannelConfig(Line->Session, Name, 0);
    if (Channel == NULL)
        return Report(GetLastError(), IDS_READ_CONFIG, Name);
    for (i = 0; Error == ERROR_SUCCESS && i < ARRAYSIZE(Settings); i++)
    {
        Text = Line->Values[Settings[i].Option];
        Stored = Text == NULL && Root != NULL ? SelectText(Root, Settings[i].Path) : NULL;
        if (Stored != NULL)
            Text = Stored;
        if (Text != NULL)
            Error = ApplySetting(Line, Channel, &Settings[i], Text);
        SysFreeString(Stored);
    }
    if (Error == ERROR_SUCCESS && !EvtSaveChannelConfig(Channel, 0))
        Error = Report(GetLastError(), IDS_SAVE_CONFIG, Name);
    EvtClose(Channel);
    return Error;
}

DWORD
ChangeChannel(const COMMAND_LINE *Line)
{
    IXMLDOMDocument2 *Document = NULL;
    IXMLDOMNode *Root;
    BSTR Name;
    DWORD Error;

    if (Line->Values[OptionConfig] == NULL)
        return ApplySettings(Line, Line->Arguments[0], NULL);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Error = OpenXml(Line->Values[OptionConfig], &Document);
    if (Error == ERROR_SUCCESS)
    {
        Root = SelectNode((IXMLDOMNode *)Document, L"/c:channel");
        if (Root == NULL)
            Error = Report(ERROR_INVALID_DATA, IDS_LOAD_XML, Line->Values[OptionConfig]);
    }
    if (Error == ERROR_SUCCESS)
    {
        Name = SelectText(Root, L"@name");
        Error = ApplySettings(Line, Name != NULL ? Name : L"", Root);
        SysFreeString(Name);
        IXMLDOMNode_Release(Root);
    }
    if (Document != NULL)
        IXMLDOMDocument2_Release(Document);
    CoUninitialize();
    return Error;
}

static DWORD
PrintStatus(EVT_HANDLE Log, PCWSTR Name, EVT_LOG_PROPERTY_ID Property)
{
    EVT_VARIANT Value;
    ULARGE_INTEGER Time;
    SYSTEMTIME System;
    FILETIME File;
    DWORD Used;

    if (!EvtGetLogInfo(Log, Property, sizeof(Value), &Value, &Used))
        return GetLastError();
    if (Value.Type == EvtVarTypeFileTime)
    {
        Time.QuadPart = Value.FileTimeVal;
        File.dwLowDateTime = Time.LowPart;
        File.dwHighDateTime = Time.HighPart;
        FileTimeToSystemTime(&File, &System);
        Print(L"%ls: %04u-%02u-%02uT%02u:%02u:%02u.%07luZ\r\n", Name, System.wYear, System.wMonth, System.wDay,
              System.wHour, System.wMinute, System.wSecond, (ULONG)(Time.QuadPart % 10000000));
    }
    else if (Value.Type == EvtVarTypeUInt32)
        Print(L"%ls: %lu\r\n", Name, (ULONG)Value.UInt32Val);
    else if (Value.Type == EvtVarTypeUInt64)
        Print(L"%ls: %I64u\r\n", Name, Value.UInt64Val);
    else
        Print(L"%ls: 0\r\n", Name);
    return ERROR_SUCCESS;
}

DWORD
ShowLogStatus(const COMMAND_LINE *Line)
{
    static const struct
    {
        PCWSTR Name;
        EVT_LOG_PROPERTY_ID Property;
    } Properties[] =
    {
        { L"creationTime", EvtLogCreationTime },
        { L"lastAccessTime", EvtLogLastAccessTime },
        { L"lastWriteTime", EvtLogLastWriteTime },
        { L"fileSize", EvtLogFileSize },
        { L"attributes", EvtLogAttributes },
        { L"numberOfLogRecords", EvtLogNumberOfLogRecords },
        { L"oldestRecordNumber", EvtLogOldestRecordNumber },
    };
    const PCWSTR Name = Line->Arguments[0];
    DWORD Error = ERROR_SUCCESS;
    EVT_HANDLE Log;
    BOOL File;
    ULONG i;

    GetBooleanOption(Line, OptionLogFile, &File);
    Log = EvtOpenLog(Line->Session, Name, File ? EvtOpenFilePath : EvtOpenChannelPath);
    if (Log == NULL)
        return Report(GetLastError(), IDS_READ_STATUS, Name);
    for (i = 0; Error == ERROR_SUCCESS && i < ARRAYSIZE(Properties); i++)
        Error = PrintStatus(Log, Properties[i].Name, Properties[i].Property);
    EvtClose(Log);
    return Error == ERROR_SUCCESS ? ERROR_SUCCESS : Report(Error, IDS_READ_STATUS, Name);
}

DWORD
ClearLog(const COMMAND_LINE *Line)
{
    PCWSTR Backup = Line->Values[OptionBackup];

    if (Backup != NULL && *Backup == UNICODE_NULL)
        Backup = NULL;
    if (EvtClearLog(Line->Session, Line->Arguments[0], Backup, 0))
        return ERROR_SUCCESS;
    return Report(GetLastError(), IDS_CLEAR_LOG, Line->Arguments[0]);
}
