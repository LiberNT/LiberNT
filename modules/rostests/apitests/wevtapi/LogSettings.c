/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for changing the settings of an event log
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winevt.h>
#include <winreg.h>

#define LOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\Application"
#define FULL_ACCESS L"O:BAG:SYD:(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x3;;;IU)(A;;0x3;;;SU)"
#define DEFAULT_ACCESS \
    L"O:BAG:SYD:(A;;0x2;;;S-1-15-2-1)" \
    L"(A;;0x2;;;S-1-15-3-1024-3153509613-960666767-3724611135-2725662640-12138253-543910227-1950414635-4190290187)" \
    L"(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x7;;;SO)(A;;0x3;;;IU)(A;;0x3;;;SU)(A;;0x3;;;S-1-5-3)(A;;0x3;;;S-1-5-33)" \
    L"(A;;0x1;;;S-1-5-32-573)"

static const PCWSTR Names[] =
{
    L"MaxSize", L"MaxSizeUpper", L"Retention", L"AutoBackupLogFiles", L"CustomSD", L"File", L"Flags"
};

typedef struct _SAVED_VALUE
{
    BOOL Present;
    DWORD Type;
    DWORD Size;
    BYTE Data[1024];
} SAVED_VALUE;

static SAVED_VALUE Saved[ARRAYSIZE(Names)];

static HKEY
OpenKey(REGSAM Access)
{
    HKEY Key = NULL;
    LONG Status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, LOG_KEY, 0, Access, &Key);

    ok(Status == ERROR_SUCCESS, "RegOpenKeyExW failed, error %ld\n", Status);
    return Key;
}

static VOID
SaveValues(VOID)
{
    HKEY Key = OpenKey(KEY_READ);
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Saved[i].Size = sizeof(Saved[i].Data);
        Saved[i].Present = RegQueryValueExW(Key, Names[i], NULL, &Saved[i].Type, Saved[i].Data, &Saved[i].Size) == ERROR_SUCCESS;
    }
    RegCloseKey(Key);
}

static VOID
RestoreValues(VOID)
{
    HKEY Key = OpenKey(KEY_SET_VALUE);
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        if (Saved[i].Present)
            RegSetValueExW(Key, Names[i], 0, Saved[i].Type, Saved[i].Data, Saved[i].Size);
        else
            RegDeleteValueW(Key, Names[i]);
    }
    RegCloseKey(Key);
}

static VOID
ExpectNumber_(ULONG Line, PCWSTR Name, DWORD Expected)
{
    HKEY Key = OpenKey(KEY_READ);
    DWORD Type = 0, Value = 0xdeadbeef, Size = sizeof(Value);
    LONG Status = RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)&Value, &Size);

    ok_(__FILE__, Line)(Status == ERROR_SUCCESS && Type == REG_DWORD, "%ls: error %ld, type %lu\n", Name, Status, Type);
    ok_(__FILE__, Line)(Value == Expected, "%ls is %#lx, expected %#lx\n", Name, Value, Expected);
    RegCloseKey(Key);
}
#define ExpectNumber(Name, Expected) ExpectNumber_(__LINE__, Name, Expected)

static EVT_HANDLE
OpenConfig(VOID)
{
    EVT_HANDLE Config = EvtOpenChannelConfig(NULL, L"Application", 0);

    ok(Config != NULL, "EvtOpenChannelConfig failed, error %lu\n", GetLastError());
    return Config;
}

static VOID
ExpectSetting_(ULONG Line, EVT_HANDLE Config, ULONG Id, DWORD Type, ULONGLONG Expected, PCWSTR Text)
{
    BYTE Buffer[4096];
    PEVT_VARIANT Value = (PEVT_VARIANT)Buffer;
    ULONGLONG Got = 0;
    DWORD Used;

    FillMemory(Buffer, sizeof(Buffer), 0xcc);
    ok_(__FILE__, Line)(EvtGetChannelConfigProperty(Config, Id, 0, sizeof(Buffer), Value, &Used), "%lu: error %lu\n", Id,
                        GetLastError());
    ok_(__FILE__, Line)(Value->Type == Type, "%lu: type %lu, expected %lu\n", Id, Value->Type, Type);
    if (Value->Type != Type)
        return;
    if (Type == EvtVarTypeString)
    {
        ok_(__FILE__, Line)(wcscmp(Value->StringVal, Text) == 0, "%lu: got %ls, expected %ls\n", Id, Value->StringVal, Text);
        return;
    }
    if (Type == EvtVarTypeUInt64)
        Got = Value->UInt64Val;
    else if (Type != EvtVarTypeNull)
        Got = Value->UInt32Val;
    ok_(__FILE__, Line)(Got == Expected, "%lu: got %#I64x, expected %#I64x\n", Id, Got, Expected);
}
#define ExpectSetting(Config, Id, Type, Expected, Text) ExpectSetting_(__LINE__, Config, Id, Type, Expected, Text)

static VOID
Set_(ULONG Line, EVT_HANDLE Config, ULONG Id, DWORD Type, ULONGLONG Number, PCWSTR Text)
{
    EVT_VARIANT Value;

    ZeroMemory(&Value, sizeof(Value));
    Value.Type = Type;
    if (Type == EvtVarTypeString)
        Value.StringVal = Text;
    else
        Value.UInt64Val = Number;
    SetLastError(0xdeadbeef);
    ok_(__FILE__, Line)(EvtSetChannelConfigProperty(Config, Id, 0, &Value) && GetLastError() == ERROR_SUCCESS,
                        "%lu: error %lu\n", Id, GetLastError());
    ExpectSetting_(Line, Config, Id, Type, Number, Text);
}
#define Set(Config, Id, Type, Number, Text) Set_(__LINE__, Config, Id, Type, Number, Text)

static VOID
Save_(ULONG Line, EVT_HANDLE Config, DWORD Flags, DWORD Expected)
{
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = EvtSaveChannelConfig(Config, Flags);
    ok_(__FILE__, Line)(Result == (Expected == ERROR_SUCCESS), "Returned %d\n", Result);
    ok_(__FILE__, Line)(GetLastError() == Expected, "Error %lu, expected %lu\n", GetLastError(), Expected);
}
#define Save(Config, Flags, Expected) Save_(__LINE__, Config, Flags, Expected)

static VOID
Change_(ULONG Line, ULONG Id, DWORD Type, ULONGLONG Number, PCWSTR Text, DWORD Expected, ULONGLONG After, PCWSTR TextAfter)
{
    EVT_HANDLE Config = OpenConfig();

    Set_(Line, Config, Id, Type, Number, Text);
    Save_(Line, Config, 0, Expected);
    EvtClose(Config);
    if (TextAfter == NULL && Type == EvtVarTypeString)
        return;
    Config = OpenConfig();
    ExpectSetting_(Line, Config, Id, Type, After, TextAfter);
    EvtClose(Config);
}
#define ChangeNumber(Id, Type, Number, Expected, After) Change_(__LINE__, Id, Type, Number, NULL, Expected, After, NULL)
#define ChangeText(Id, Text, Expected, After) Change_(__LINE__, Id, EvtVarTypeString, 0, Text, Expected, 0, After)

static VOID
TestDefaults(VOID)
{
    BYTE Buffer[64 * 1024];
    PEVT_VARIANT Value = (PEVT_VARIANT)Buffer;
    EVT_HANDLE Config = OpenConfig();
    DWORD Used, Needed;
    ULONG i;

    ExpectSetting(Config, EvtChannelConfigEnabled, EvtVarTypeBoolean, TRUE, NULL);
    ExpectSetting(Config, EvtChannelConfigIsolation, EvtVarTypeUInt32, EvtChannelIsolationTypeApplication, NULL);
    ExpectSetting(Config, EvtChannelConfigType, EvtVarTypeUInt32, EvtChannelTypeAdmin, NULL);
    ExpectSetting(Config, EvtChannelConfigOwningPublisher, EvtVarTypeString, 0, L"");
    ExpectSetting(Config, EvtChannelConfigClassicEventlog, EvtVarTypeBoolean, TRUE, NULL);
    ExpectSetting(Config, EvtChannelConfigAccess, EvtVarTypeString, 0, DEFAULT_ACCESS);
    ExpectSetting(Config, EvtChannelLoggingConfigRetention, EvtVarTypeBoolean, FALSE, NULL);
    ExpectSetting(Config, EvtChannelLoggingConfigAutoBackup, EvtVarTypeBoolean, FALSE, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigLevel, EvtVarTypeNull, 0, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigKeywords, EvtVarTypeNull, 0, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigControlGuid, EvtVarTypeNull, 0, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigBufferSize, EvtVarTypeUInt32, 64, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigMinBuffers, EvtVarTypeUInt32, 0, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigMaxBuffers, EvtVarTypeUInt32, 64, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigLatency, EvtVarTypeUInt32, 1000, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigClockType, EvtVarTypeUInt32, 0, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigSidType, EvtVarTypeUInt32, 1, NULL);
    ExpectSetting(Config, EvtChannelPublishingConfigFileMax, EvtVarTypeUInt32, 1, NULL);

    ok(EvtGetChannelConfigProperty(Config, EvtChannelPublisherList, 0, sizeof(Buffer), Value, &Used), "Error %lu\n",
       GetLastError());
    ok(Value->Type == (EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY), "Type %lu\n", Value->Type);
    ok(Value->Count != 0, "No publishers\n");
    for (i = 0; i < Value->Count; i++)
    {
        if (_wcsicmp(Value->StringArr[i], L"Application") == 0)
            break;
    }
    ok(i < Value->Count, "Application is not a publisher\n");
    ok(!EvtGetChannelConfigProperty(Config, EvtChannelPublisherList, 0, 0, NULL, &Needed), "No buffer was accepted\n");
    ok(GetLastError() == ERROR_INSUFFICIENT_BUFFER && Needed == Used, "Error %lu, needs %lu, used %lu\n", GetLastError(),
       Needed, Used);
    EvtClose(Config);
}

static VOID
TestSize(VOID)
{
    ChangeNumber(EvtChannelLoggingConfigMaxSize, EvtVarTypeUInt64, 0x234567, ERROR_SUCCESS, 0x234567);
    ExpectNumber(L"MaxSize", 0x234567);
    ExpectNumber(L"MaxSizeUpper", 0);
    ChangeNumber(EvtChannelLoggingConfigMaxSize, EvtVarTypeUInt64, 0, ERROR_SUCCESS, 0x101000);
    ChangeNumber(EvtChannelLoggingConfigMaxSize, EvtVarTypeUInt64, 0x100fff, ERROR_SUCCESS, 0x101000);
    ChangeNumber(EvtChannelLoggingConfigMaxSize, EvtVarTypeUInt64, 0x123456789ULL, ERROR_SUCCESS, 0x123456789ULL);
    ExpectNumber(L"MaxSize", 0x23456789);
    ExpectNumber(L"MaxSizeUpper", 1);
    ChangeNumber(EvtChannelLoggingConfigMaxSize, EvtVarTypeUInt64, 0x1400000, ERROR_SUCCESS, 0x1400000);
    ExpectNumber(L"MaxSizeUpper", 0);
}

static VOID
TestRetention(VOID)
{
    EVT_HANDLE Config;

    ChangeNumber(EvtChannelLoggingConfigAutoBackup, EvtVarTypeBoolean, TRUE, ERROR_INVALID_PARAMETER, FALSE);
    ChangeNumber(EvtChannelLoggingConfigRetention, EvtVarTypeBoolean, TRUE, ERROR_SUCCESS, TRUE);
    ExpectNumber(L"Retention", MAXDWORD);
    ChangeNumber(EvtChannelLoggingConfigAutoBackup, EvtVarTypeBoolean, TRUE, ERROR_SUCCESS, TRUE);
    ExpectNumber(L"AutoBackupLogFiles", 1);
    ChangeNumber(EvtChannelLoggingConfigRetention, EvtVarTypeBoolean, FALSE, ERROR_INVALID_PARAMETER, TRUE);
    ExpectNumber(L"Retention", MAXDWORD);
    Config = OpenConfig();
    Set(Config, EvtChannelLoggingConfigRetention, EvtVarTypeBoolean, FALSE, NULL);
    Set(Config, EvtChannelLoggingConfigAutoBackup, EvtVarTypeBoolean, FALSE, NULL);
    Save(Config, 0, ERROR_SUCCESS);
    EvtClose(Config);
    ExpectNumber(L"Retention", 0);
    ExpectNumber(L"AutoBackupLogFiles", 0);
}

static VOID
TestAccess(VOID)
{
    ChangeText(EvtChannelConfigAccess, L"bad", ERROR_INVALID_PARAMETER, NULL);
    ChangeText(EvtChannelConfigAccess, FULL_ACCESS, ERROR_SUCCESS, FULL_ACCESS);
    ChangeText(EvtChannelConfigAccess, L"", ERROR_SUCCESS, DEFAULT_ACCESS);
}

static VOID
TestTypes(VOID)
{
    static const DWORD Types[] = { EvtVarTypeNull, EvtVarTypeBoolean, EvtVarTypeUInt32, EvtVarTypeUInt64, EvtVarTypeString };
    EVT_HANDLE Config;
    DWORD Expected;
    ULONG Id, i;

    for (Id = 0; Id < EvtChannelConfigPropertyIdEND; Id++)
    {
        if (Id == EvtChannelPublisherList || Id == EvtChannelConfigAccess || Id == EvtChannelLoggingConfigLogFilePath)
            continue;
        for (i = 0; i < ARRAYSIZE(Types); i++)
        {
            Expected = ERROR_INVALID_PARAMETER;
            if (Types[i] == EvtVarTypeNull || Id == EvtChannelConfigOwningPublisher ||
                (Types[i] == EvtVarTypeBoolean &&
                 (Id == EvtChannelLoggingConfigRetention || Id == EvtChannelLoggingConfigAutoBackup)) ||
                (Types[i] == EvtVarTypeUInt64 && Id == EvtChannelLoggingConfigMaxSize))
                Expected = ERROR_SUCCESS;
            Config = OpenConfig();
            Set(Config, Id, Types[i], 0, L"x");
            Save(Config, 0, Expected);
            EvtClose(Config);
        }
    }
}

static VOID
TestArguments(VOID)
{
    EVT_HANDLE Config = OpenConfig(), Query;
    EVT_VARIANT Value;

    ZeroMemory(&Value, sizeof(Value));
    Value.Type = EvtVarTypeUInt64;
    Value.UInt64Val = 0x300000;
    ok(!EvtSetChannelConfigProperty(Config, EvtChannelLoggingConfigMaxSize, 1, &Value) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "Error %lu\n", GetLastError());
    ok(!EvtSetChannelConfigProperty(Config, EvtChannelLoggingConfigMaxSize, 0, NULL) &&
       GetLastError() == ERROR_INVALID_PARAMETER, "Error %lu\n", GetLastError());
    ok(!EvtSetChannelConfigProperty(NULL, EvtChannelLoggingConfigMaxSize, 0, &Value) &&
       GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
    ok(!EvtSetChannelConfigProperty(Config, EvtChannelPublisherList, 0, &Value) &&
       GetLastError() == ERROR_INVALID_OPERATION, "Error %lu\n", GetLastError());
    Save(Config, 1, ERROR_INVALID_PARAMETER);
    Save(NULL, 0, ERROR_INVALID_HANDLE);
    Save(Config, 0, ERROR_SUCCESS);
    EvtClose(Config);

    Query = EvtQuery(NULL, L"Application", L"*", EvtQueryChannelPath);
    ok(Query != NULL, "EvtQuery failed, error %lu\n", GetLastError());
    Save(Query, 0, ERROR_INVALID_HANDLE);
    ok(!EvtSetChannelConfigProperty(Query, EvtChannelLoggingConfigMaxSize, 0, &Value) &&
       GetLastError() == ERROR_INVALID_HANDLE, "Error %lu\n", GetLastError());
    EvtClose(Query);
}

START_TEST(LogSettings)
{
    SaveValues();
    TestDefaults();
    TestSize();
    TestRetention();
    TestAccess();
    TestTypes();
    TestArguments();
    RestoreValues();
}
