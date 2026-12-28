/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Configuration of local classic event log channels
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winbase.h>
#include <winreg.h>
#include <winevt.h>

static void
CheckProperty(EVT_HANDLE Channel, EVT_CHANNEL_CONFIG_PROPERTY_ID Id, DWORD Type, ULONGLONG Expected)
{
    EVT_VARIANT Value;
    DWORD Used, Error;
    BOOL Result;

    winetest_push_context("Property %d", Id);
    Used = 0;
    Result = EvtGetChannelConfigProperty(Channel, Id, 0, 0, NULL, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == sizeof(Value),
       "Probe returned %d, error %lu, size %lu\n", Result, Error, Used);

    memset(&Value, 0x55, sizeof(Value));
    Used = 0;
    Result = EvtGetChannelConfigProperty(Channel, Id, 0, sizeof(Value) - 1, &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == sizeof(Value),
       "Short buffer returned %d, error %lu, size %lu\n", Result, Error, Used);
    ok_hex(Value.Type, 0x55555555);
    ok_hex(Value.UInt32Val, 0x55555555);

    Used = 0;
    Result = EvtGetChannelConfigProperty(Channel, Id, 0, sizeof(Value), &Value, &Used);
    Error = GetLastError();
    ok(Result && Error == ERROR_SUCCESS && Used == sizeof(Value),
       "Read returned %d, error %lu, size %lu\n", Result, Error, Used);
    if (Result)
    {
        ok_int(Value.Type, Type);
        ok_hex(Value.Count, 0x55555555);
        if (Type == EvtVarTypeUInt64)
            ok(Value.UInt64Val == Expected, "Value %I64u instead of %I64u\n", Value.UInt64Val, Expected);
        else
            ok_hex(Value.UInt32Val, (DWORD)Expected);
    }
    winetest_pop_context();
}

static void
CheckChannel(PCWSTR Name, DWORD Isolation)
{
    WCHAR Key[128], File[MAX_PATH];
    EVT_VARIANT Buffer[64];
    EVT_HANDLE Channel;
    DWORD Size, Used, Error, MaxSize, Retention, Backup;
    LSTATUS Status;
    BOOL Result;

    winetest_push_context("%ls", Name);
    Channel = EvtOpenChannelConfig(NULL, Name, 0);
    Error = GetLastError();
    ok(Channel && Error == ERROR_SUCCESS, "Open failed, error %lu\n", Error);
    if (!Channel)
        goto Done;

    CheckProperty(Channel, EvtChannelConfigType, EvtVarTypeUInt32, EvtChannelTypeAdmin);
    CheckProperty(Channel, EvtChannelConfigEnabled, EvtVarTypeBoolean, TRUE);
    CheckProperty(Channel, EvtChannelConfigClassicEventlog, EvtVarTypeBoolean, TRUE);
    CheckProperty(Channel, EvtChannelConfigIsolation, EvtVarTypeUInt32, Isolation);

    wcscpy(Key, L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\");
    wcscat(Key, Name);
    Size = sizeof(MaxSize);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"MaxSize", RRF_RT_REG_DWORD, NULL, &MaxSize, &Size);
    ok_long(Status, ERROR_SUCCESS);
    if (!Status)
        CheckProperty(Channel, EvtChannelLoggingConfigMaxSize, EvtVarTypeUInt64, MaxSize);

    Size = sizeof(Retention);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"Retention", RRF_RT_REG_DWORD, NULL, &Retention, &Size);
    ok_long(Status, ERROR_SUCCESS);
    if (!Status)
        CheckProperty(Channel, EvtChannelLoggingConfigRetention, EvtVarTypeBoolean, !!Retention);

    Size = sizeof(Backup);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"AutoBackupLogFiles", RRF_RT_REG_DWORD, NULL, &Backup, &Size);
    ok(!Status || Status == ERROR_FILE_NOT_FOUND, "AutoBackupLogFiles returned %ld\n", Status);
    CheckProperty(Channel, EvtChannelLoggingConfigAutoBackup, EvtVarTypeBoolean, !Status && Backup);

    memset(Buffer, 0x55, sizeof(Buffer));
    Used = 0;
    Result = EvtGetChannelConfigProperty(Channel, EvtChannelConfigOwningPublisher, 0, sizeof(Buffer), Buffer, &Used);
    ok(Result && Used == sizeof(EVT_VARIANT) + sizeof(WCHAR), "Publisher returned %d, size %lu\n", Result, Used);
    if (Result)
    {
        ok_int(Buffer->Type, EvtVarTypeString);
        ok_ptr(Buffer->StringVal, (PCWSTR)(Buffer + 1));
        ok_int(*(WCHAR *)(Buffer + 1), 0);
    }

    Size = sizeof(File);
    Status = RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"File", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, File, &Size);
    ok_long(Status, ERROR_SUCCESS);
    if (!Status)
    {
        Used = 0;
        Result = EvtGetChannelConfigProperty(Channel, EvtChannelLoggingConfigLogFilePath, 0, 0, NULL, &Used);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER, "File size probe returned %d, error %lu\n", Result, Error);
        ok_int(Used, sizeof(EVT_VARIANT) + Size);
        if (Used > sizeof(EVT_VARIANT) && Used <= sizeof(Buffer))
        {
            memset(Buffer, 0x55, sizeof(Buffer));
            Result = EvtGetChannelConfigProperty(Channel, EvtChannelLoggingConfigLogFilePath, 0, Used - 1, Buffer, &Used);
            Error = GetLastError();
            ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == sizeof(EVT_VARIANT) + Size,
               "Short file buffer returned %d, error %lu, size %lu\n", Result, Error, Used);
            ok_hex(Buffer->Type, 0x55555555);
            ok_hex(*(WCHAR *)(Buffer + 1), 0x5555);
            Result = EvtGetChannelConfigProperty(Channel, EvtChannelLoggingConfigLogFilePath, 0, sizeof(EVT_VARIANT) + Size, Buffer, &Used);
            ok(Result, "File read failed, error %lu\n", GetLastError());
            if (Result)
            {
                ok_int(Buffer->Type, EvtVarTypeString);
                ok_ptr(Buffer->StringVal, (PCWSTR)(Buffer + 1));
                if (Buffer->StringVal == (PCWSTR)(Buffer + 1))
                    ok(!_wcsicmp(Buffer->StringVal, File), "Unexpected file %ls instead of %ls\n", Buffer->StringVal, File);
            }
        }
    }

    ok(EvtClose(Channel), "Could not close configuration\n");
Done:
    winetest_pop_context();
}

START_TEST(ChannelConfig)
{
    static const struct { PCWSTR Name; DWORD Flags, Error; } Invalid[] =
    {
        {L"System", 1, ERROR_INVALID_PARAMETER},
        {NULL, 0, ERROR_INVALID_PARAMETER},
        {L"", 0, ERROR_EVT_INVALID_CHANNEL_PATH},
        {L"Application\\Application Error", 0, ERROR_EVT_INVALID_CHANNEL_PATH},
        {L"ChannelConfig-Test-Nonexistent", 0, ERROR_EVT_CHANNEL_NOT_FOUND}
    };
    EVT_HANDLE First, Second, Enum, Handle;
    WCHAR LongName[513];
    EVT_VARIANT Value;
    DWORD Used, Error;
    BOOL Result;
    UINT i;

    for (i = 0; i < _countof(Invalid); ++i)
    {
        Handle = EvtOpenChannelConfig(NULL, Invalid[i].Name, Invalid[i].Flags);
        Error = GetLastError();
        ok(!Handle && Error == Invalid[i].Error, "Case %u returned %p, error %lu\n", i, Handle, Error);
        if (Handle)
            EvtClose(Handle);
    }
    for (i = 0; i < _countof(LongName) - 1; ++i)
        LongName[i] = 'x';
    LongName[512] = 0;
    Handle = EvtOpenChannelConfig(NULL, LongName, 0);
    Error = GetLastError();
    ok(!Handle && Error == RPC_X_BAD_STUB_DATA, "512 chars returned %p, error %lu\n", Handle, Error);
    if (Handle)
        EvtClose(Handle);
    LongName[256] = 0;
    Handle = EvtOpenChannelConfig(NULL, LongName, 0);
    Error = GetLastError();
    ok(!Handle && Error == ERROR_EVT_INVALID_CHANNEL_PATH, "256 chars returned %p, error %lu\n", Handle, Error);
    if (Handle)
        EvtClose(Handle);

    CheckChannel(L"application", EvtChannelIsolationTypeApplication);
    CheckChannel(L"Security", EvtChannelIsolationTypeCustom);
    CheckChannel(L"System", EvtChannelIsolationTypeSystem);

    First = EvtOpenChannelConfig(NULL, L"System", 0);
    Second = EvtOpenChannelConfig(NULL, L"System", 0);
    Enum = EvtOpenChannelEnum(NULL, 0);
    ok(First && Second && First != Second && Enum && Enum != First && Enum != Second,
       "Unexpected handles %p, %p, %p\n", First, Second, Enum);
    if (!First || !Second || !Enum)
        goto Cleanup;

    Used = 0xdeadbeef;
    Result = EvtGetChannelConfigProperty(First, EvtChannelConfigPropertyIdEND, 0, sizeof(Value), &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && Used == 0xdeadbeef, "Unknown property returned %d, error %lu\n", Result, Error);
    Result = EvtGetChannelConfigProperty(First, EvtChannelConfigType, 1, sizeof(Value), &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && Used == 0xdeadbeef, "Flags returned %d, error %lu\n", Result, Error);
    Result = EvtGetChannelConfigProperty(First, EvtChannelConfigType, 0, sizeof(Value), NULL, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER, "Null buffer returned %d, error %lu\n", Result, Error);
    Result = EvtGetChannelConfigProperty(First, EvtChannelConfigType, 0, sizeof(Value), &Value, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER, "Null size returned %d, error %lu\n", Result, Error);
    Result = EvtGetChannelConfigProperty(Enum, EvtChannelConfigType, 0, sizeof(Value), &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Enumerator returned %d, error %lu\n", Result, Error);
    Result = EvtNextChannelPath(First, 0, NULL, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Configuration returned %d, error %lu\n", Result, Error);

    ok(EvtClose(First), "First close failed\n");
    Result = EvtGetChannelConfigProperty(First, EvtChannelConfigType, 0, sizeof(Value), &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Closed handle returned %d, error %lu\n", Result, Error);
    Result = EvtClose(First);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_HANDLE, "Second close returned %d, error %lu\n", Result, Error);
    First = NULL;
    CheckProperty(Second, EvtChannelConfigType, EvtVarTypeUInt32, EvtChannelTypeAdmin);

Cleanup:
    if (Enum)
        EvtClose(Enum);
    if (First)
        EvtClose(First);
    if (Second)
        EvtClose(Second);
}
