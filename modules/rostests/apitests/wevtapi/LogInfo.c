/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reading information about a local event log channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winbase.h>
#include <winevt.h>

static void
CheckLogProperties(EVT_HANDLE Log, HANDLE Classic)
{
    static const DWORD Types[] =
    {
        EvtVarTypeFileTime, EvtVarTypeFileTime, EvtVarTypeFileTime, EvtVarTypeUInt64,
        EvtVarTypeUInt32, EvtVarTypeUInt64, EvtVarTypeUInt64, EvtVarTypeBoolean
    };
    DWORD Id, Used, Error, Before, After, Needed;
    EVENTLOG_FULL_INFORMATION Info;
    EVT_VARIANT Values[2];
    BOOL Result;

    for (Id = 0; Id < _countof(Types); ++Id)
    {
        winetest_push_context("Property %lu", Id);
        Used = 0;
        Result = EvtGetLogInfo(Log, Id, 0, NULL, &Used);
        Error = GetLastError();
        ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == sizeof(Values[0]),
           "Size probe returned %d, error %lu, used %lu\n", Result, Error, Used);

        Before = MAXDWORD;
        if (Id == EvtLogNumberOfLogRecords)
            ok(GetNumberOfEventLogRecords(Classic, &Before), "Record count failed, error %lu\n", GetLastError());
        if (Id == EvtLogOldestRecordNumber)
            ok(GetOldestEventLogRecord(Classic, &Before), "Oldest record failed, error %lu\n", GetLastError());

        memset(Values, 0x55, sizeof(Values));
        Used = 0;
        Result = EvtGetLogInfo(Log, Id, sizeof(Values), Values, &Used);
        Error = GetLastError();
        ok(Result && Error == ERROR_SUCCESS && Used == sizeof(Values[0]),
           "Read returned %d, error %lu, used %lu\n", Result, Error, Used);
        if (Result)
        {
            ok_int(Values->Type, Types[Id]);
            ok_hex(Values->Count, MAXDWORD);
            ok_hex(Values[1].Type, 0);
            ok_hex(Values[1].UInt32Val, 0);
            switch ((EVT_LOG_PROPERTY_ID)Id)
            {
                case EvtLogCreationTime:
                case EvtLogLastAccessTime:
                case EvtLogLastWriteTime:
                    ok(Values->FileTimeVal != 0, "Missing file time\n");
                    break;
                case EvtLogFileSize:
                    ok(Values->UInt64Val > 0, "Empty file\n");
                    break;
                case EvtLogAttributes:
                    ok(!(Values->UInt32Val & FILE_ATTRIBUTE_DIRECTORY), "Log is a directory\n");
                    break;
                case EvtLogNumberOfLogRecords:
                case EvtLogOldestRecordNumber:
                    if (Id == EvtLogNumberOfLogRecords)
                        Result = GetNumberOfEventLogRecords(Classic, &After);
                    else
                        Result = GetOldestEventLogRecord(Classic, &After);
                    ok(Result, "Classic read failed, error %lu\n", GetLastError());
                    if (Result && Before == After)
                    {
                        if (Id == EvtLogNumberOfLogRecords)
                            ok(Values->UInt64Val == After, "Value %I64u instead of %lu\n", Values->UInt64Val, After);
                        else
                            ok(!!Values->UInt64Val == !!After, "Oldest record %I64u, classic %lu\n", Values->UInt64Val, After);
                    }
                    break;
                case EvtLogFull:
                    Result = GetEventLogInformation(Classic, EVENTLOG_FULL_INFO, &Info, sizeof(Info), &Needed);
                    ok(Result, "Full status failed, error %lu\n", GetLastError());
                    if (Result)
                        ok_int(Values->BooleanVal, !!Info.dwFull);
                    break;
            }
        }
        winetest_pop_context();
    }
}

static void
CheckLogBuffers(EVT_HANDLE Log)
{
    EVT_VARIANT Value;
    DWORD Used, Error;
    BOOL Result;

    memset(&Value, 0x55, sizeof(Value));
    Used = 0;
    Result = EvtGetLogInfo(Log, EvtLogNumberOfLogRecords, sizeof(Value) - 1, &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INSUFFICIENT_BUFFER && Used == sizeof(Value),
       "Short read returned %d, error %lu, used %lu\n", Result, Error, Used);
    ok_hex(Value.UInt32Val, 0);
    ok_hex(Value.Type, 0x55000000);

    Used = 0xdeadbeef;
    Result = EvtGetLogInfo(Log, EvtLogFileSize, sizeof(Value), NULL, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && Used == 0xdeadbeef, "Null buffer returned %d, error %lu\n", Result, Error);
    Result = EvtGetLogInfo(Log, EvtLogFileSize, 0, &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && Used == 0xdeadbeef, "Zero size returned %d, error %lu\n", Result, Error);
    Result = EvtGetLogInfo(Log, EvtLogFileSize, sizeof(Value), &Value, NULL);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER, "Null size returned %d, error %lu\n", Result, Error);
    Result = EvtGetLogInfo(Log, EvtLogFull + 1, sizeof(Value), &Value, &Used);
    Error = GetLastError();
    ok(!Result && Error == ERROR_INVALID_PARAMETER && !Used, "Bad property returned %d, error %lu, used %lu\n", Result, Error, Used);
    ok_hex(Value.Type, 0);
}

START_TEST(LogInfo)
{
    static const struct { PCWSTR Name; DWORD Flags, Error; } Invalid[] =
    {
        {L"Application", 0, ERROR_INVALID_PARAMETER},
        {L"Application", EvtOpenChannelPath | EvtOpenFilePath, ERROR_INVALID_PARAMETER},
        {NULL, EvtOpenChannelPath, ERROR_INVALID_PARAMETER},
        {L"", EvtOpenChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH},
        {L"Test*Channel", EvtOpenChannelPath, ERROR_EVT_INVALID_CHANNEL_PATH},
        {L"LogInfo-Test-Nonexistent", EvtOpenChannelPath, ERROR_EVT_CHANNEL_NOT_FOUND}
    };
    static const PCWSTR Names[] = { L"application", L"System", L"Security" };
    EVT_HANDLE Log, Config;
    HANDLE Classic;
    EVT_VARIANT Value;
    DWORD Used, Error;
    BOOL Result;
    UINT i;

    for (i = 0; i < _countof(Invalid); ++i)
    {
        Log = EvtOpenLog(NULL, Invalid[i].Name, Invalid[i].Flags);
        Error = GetLastError();
        ok(!Log && Error == Invalid[i].Error, "Case %u returned %p, error %lu\n", i, Log, Error);
        if (Log)
            EvtClose(Log);
    }

    for (i = 0; i < _countof(Names); ++i)
    {
        winetest_push_context("%ls", Names[i]);
        Log = EvtOpenLog(NULL, Names[i], EvtOpenChannelPath);
        Error = GetLastError();
        ok(Log && Error == ERROR_SUCCESS, "Open failed, error %lu\n", Error);
        if (Log)
        {
            Classic = OpenEventLogW(NULL, Names[i]);
            ok(Classic != NULL, "Classic open failed, error %lu\n", GetLastError());
            if (Classic)
            {
                CheckLogProperties(Log, Classic);
                ok(CloseEventLog(Classic), "Classic close failed\n");
            }
            CheckLogBuffers(Log);
            Config = EvtOpenChannelConfig(NULL, Names[i], 0);
            ok(Config && Config != Log, "Unexpected configuration %p, log %p\n", Config, Log);
            if (Config)
            {
                Used = 0xdeadbeef;
                Result = EvtGetLogInfo(Config, EvtLogFileSize, sizeof(Value), &Value, &Used);
                Error = GetLastError();
                ok(!Result && Error == ERROR_INVALID_HANDLE && Used == 0xdeadbeef, "Wrong type returned %d, error %lu\n", Result, Error);
                ok(EvtClose(Config), "Could not close configuration\n");
            }
            ok(EvtClose(Log), "Could not close log\n");
            Used = 0xdeadbeef;
            Result = EvtGetLogInfo(Log, EvtLogFileSize, sizeof(Value), &Value, &Used);
            Error = GetLastError();
            ok(!Result && Error == ERROR_INVALID_HANDLE && Used == 0xdeadbeef, "Closed handle returned %d, error %lu\n", Result, Error);
        }
        winetest_pop_context();
    }
}
