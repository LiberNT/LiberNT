/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and exit codes of the wevtutil command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>
#include <winsvc.h>

#define LOG_KEY L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\Application"
#define SOURCE_NAME L"LntWevtutil"
#define SOURCE_QUERY L"\"/q:*[System[Provider[@Name='LntWevtutil']]]\""
#define ACCESS "O:BAG:SYD:(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x3;;;IU)(A;;0x3;;;SU)"

static const struct
{
    PCWSTR Arguments;
    PCSTR Error;
} ArgumentTests[] =
{
    { L"foo /?", "Command foo is not supported." },
    { L"gl Application /f xml", "Too many arguments are specified." },
    { L"gl Application /f:", "Invalid value for option f." },
    { L"gl Application /f", "Invalid option f. Option value is not specified." },
    { L"gl Application /f:bad", "Invalid value for option f." },
    { L"gl Application extra", "Too many arguments are specified." },
    { L"gl Application /f:xml /f:text", "Invalid option f. Option is specified more than once." },
    { L"gl Application /uni:x", "Invalid option uni. Option is not Boolean." },
    { L"gl Application /u:x", "Option username is not available if option remote is not specified." },
    { L"gli Application /f:xml", "Invalid option f. Option is not supported." },
    { L"gli Application /zz", "Invalid option zz. Option is not supported." },
    { L"gp Application /f:bad", "Invalid value for option f." },
    { L"gp", "Required argument(s) is/are not specified." },
    { L"gp LntWt /ge:x", "Invalid option ge. Option is not Boolean." },
    { L"el /f:xml", "Invalid option f. Option is not supported." },
    { L"ep x", "Too many arguments are specified." },
    { L"ep /zz:1", "Invalid option zz. Option is not supported." },
    { L"qe Application /c:-1", "Invalid value for property count." },
    { L"qe Application /c:", "Invalid option c. Option is specified more than once." },
    { L"qe Application /f:bad", "Invalid value for option f." },
    { L"qe Application extra", "Too many arguments are specified." },
    { L"epl", "Required argument(s) is/are not specified." },
    { L"epl Application", "Required argument(s) is/are not specified." },
    { L"epl Application a.evtx extra", "Too many arguments are specified." },
    { L"al", "Required argument(s) is/are not specified." },
    { L"sl", "Required argument(s) is/are not specified." },
    { L"sl Application /ms:x", "Invalid value for property MaxSize." },
    { L"sl Application /e:x", "Invalid option e. Option is not Boolean." },
    { L"sl Application /zz:1", "Invalid option zz. Option is not supported." },
    { L"sl Application /e:false", "Failed to save configuration or activate log Application." },
    { L"sl Application /rt:x", "Invalid option rt. Option is not Boolean." },
    { L"sl Application /ab:true", "Failed to save configuration or activate log Application." },
    { L"sl Application /ca:bad", "Failed to save configuration or activate log Application." },
    { L"im", "Required argument(s) is/are not specified." },
    { L"um", "Required argument(s) is/are not specified." },
    { L"cl Application extra", "Too many arguments are specified." },
    { L"cl Application /bu", "Invalid option bu. Option value is not specified." },
    { L"sl Application /ms:", "Invalid option ms. Option is specified more than once." },
    { L"sl Application /ms:20971520 /ms:3", "Invalid option ms. Option is specified more than once." },
    { L"sl Application /i:system", "Failed to save configuration or activate log Application." },
    { L"sl Application /i:bad", "value \"bad\" is invalid for isolation option." },
    { L"sl Application /i:application", "Failed to save configuration or activate log Application." },
    { L"sl Application /fm:2", "Failed to save configuration or activate log Application." },
    { L"sl Application /e:true", "Failed to save configuration or activate log Application." },
    { L"gl Application /f:xml /u:a /p:b", "Option username is not available if option remote is not specified." },
    { L"gl Application /p:b", "Option password is not available if option username is not specified." },
    { L"gl /", "Invalid option /. Option name is not specified." },
    { L"gl Application /:x", "Invalid option /:x. Option name is not specified." },
    { L"gl Application -", "Invalid option -. Option name is not specified." },
    { L"gl Application //f:xml", "Invalid option /f. Option is not supported." },
    { L"gl Application f:xml", "Too many arguments are specified." },
    { L"gl Application /f=xml", "Invalid option f=xml. Option is not supported." },
    { L"el /uni:x", "Invalid option uni. Option is not Boolean." },
    { L"\"\"", "Command  is not supported." },
    { L"el \"\"", "Too many arguments are specified." },
    { L"help", "Command help is not supported." },
    { L"enum-logs x", "Too many arguments are specified." },
    { L"enum-publishers x", "Too many arguments are specified." },
    { L"get-publisher", "Required argument(s) is/are not specified." },
    { L"install-manifest", "Required argument(s) is/are not specified." },
    { L"uninstall-manifest", "Required argument(s) is/are not specified." },
    { L"query-events", "Required argument(s) is/are not specified." },
    { L"get-log-info", "Command get-log-info is not supported." },
    { L"get-loginfo", "Required argument(s) is/are not specified." },
    { L"export-log", "Required argument(s) is/are not specified." },
    { L"archive-log", "Required argument(s) is/are not specified." },
    { L"clear-log", "Required argument(s) is/are not specified." },
    { L"qe Application /c:1 /c:2", "Invalid option c. Option is specified more than once." },
    { L"qe Application /query:* /count:0", "Invalid value for property count." },
    { L"qe Application /q /c:1", "Invalid option q. Option value is not specified." },
    { L"qe Application /logfile:true /structuredquery:true", "Options structuredquery and logfile cannot be specified at the same time." },
    { L"qe Application /lf:true /sq:true", "Options structuredquery and logfile cannot be specified at the same time." },
    { L"epl Application x1.evtx /overwrite:x", "Invalid option overwrite. Option is not Boolean." },
    { L"epl Application x1.evtx /sq:true /lf:true", "Options structuredquery and logfile cannot be specified at the same time." },
    { L"epl Application x1.evtx /q:* /l:x", "Invalid option l. Option is not supported." },
    { L"gp LntWt /getevents:x", "Invalid option getevents. Option is not Boolean." },
    { L"sl Application /enabled:x", "Invalid option enabled. Option is not Boolean." },
    { L"sl Application /retention:x", "Invalid option retention. Option is not Boolean." },
    { L"sl Application /autobackup:x", "Invalid option autobackup. Option is not Boolean." },
    { L"sl Application /maxsize:x", "Invalid value for property MaxSize." },
    { L"sl Application /level:x", "Invalid value for property Level." },
    { L"sl Application /keywords:x", "Invalid value for property Keywords." },
    { L"sl Application /channelaccess:x", "Failed to save configuration or activate log Application." },
    { L"sl Application /isolation:x", "value \"x\" is invalid for isolation option." },
    { L"sl Application /config:x", "Too many arguments are specified." },
    { L"sl Application /filemax:x", "Invalid value for property FileMax." },
    { L"im a b", "Too many arguments are specified." },
    { L"um a b", "Too many arguments are specified." },
    { L"al a /locale:x b", "Too many arguments are specified." },
};

static const PCWSTR ValueNames[] = { L"MaxSize", L"MaxSizeUpper", L"Retention", L"AutoBackupLogFiles", L"CustomSD" };

static struct
{
    BOOL Present;
    DWORD Type;
    DWORD Size;
    BYTE Data[1024];
} Values[ARRAYSIZE(ValueNames)];

static VOID
SaveSettings(VOID)
{
    HKEY Key;
    ULONG i;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LOG_KEY, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return;
    for (i = 0; i < ARRAYSIZE(ValueNames); i++)
    {
        Values[i].Size = sizeof(Values[i].Data);
        Values[i].Present = RegQueryValueExW(Key, ValueNames[i], NULL, &Values[i].Type, Values[i].Data, &Values[i].Size) ==
                            ERROR_SUCCESS;
    }
    RegCloseKey(Key);
}

static VOID
RestoreSettings(VOID)
{
    HKEY Key;
    ULONG i;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, LOG_KEY, 0, KEY_SET_VALUE, &Key) != ERROR_SUCCESS)
        return;
    for (i = 0; i < ARRAYSIZE(ValueNames); i++)
    {
        if (Values[i].Present)
            RegSetValueExW(Key, ValueNames[i], 0, Values[i].Type, Values[i].Data, Values[i].Size);
        else
            RegDeleteValueW(Key, ValueNames[i]);
    }
    RegCloseKey(Key);
}

static DWORD
Run(PCWSTR Arguments)
{
    const DWORD Result = RunTool(L"wevtutil", Arguments, NULL);
    DWORD Read, Write = 0;

    for (Read = 0; Read < OutputLength; Read++)
    {
        if (Output[Read] != 0)
            Output[Write++] = Output[Read];
    }
    Output[Write] = 0;
    return Result;
}

static VOID
Check_(ULONG Line, PCWSTR Arguments, DWORD Expected, PCSTR Text, PCSTR Error)
{
    const DWORD Result = Run(Arguments);

    ok_(__FILE__, Line)(Result == Expected, "wevtutil %ls returned %lu, expected %lu\n", Arguments, Result, Expected);
    if (!IsEnglish())
        return;
    if (Text != NULL)
        ok_(__FILE__, Line)(strcmp(Output, Text) == 0, "wevtutil %ls wrote '%s', expected '%s'\n", Arguments, Output, Text);
    ok_(__FILE__, Line)(strcmp(Errors, Error) == 0, "wevtutil %ls reported '%s', expected '%s'\n", Arguments, Errors, Error);
}
#define Check(Arguments, Expected, Text, Error) Check_(__LINE__, Arguments, Expected, Text, Error)

static VOID
TestArguments(VOID)
{
    CHAR Expected[512];
    ULONG i;

    for (i = 0; i < ARRAYSIZE(ArgumentTests); i++)
    {
        _snprintf(Expected, sizeof(Expected), "%s\r\nThe parameter is incorrect.\r\n", ArgumentTests[i].Error);
        Check(ArgumentTests[i].Arguments, ERROR_INVALID_PARAMETER, "", Expected);
    }
}

static VOID
TestHelp(VOID)
{
    static const PCWSTR Tests[] =
    {
        L"/?", L"-?", L"gli /?", L"get-loginfo /?", L"gl /?", L"sl /?", L"ep /?", L"gp /?", L"qe /?", L"epl /?", L"al /?",
        L"cl /?", L"im /?", L"um /?"
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        ok(Run(Tests[i]) == 0, "wevtutil %ls failed\n", Tests[i]);
        ok(Errors[0] == 0, "wevtutil %ls reported '%s'\n", Tests[i], Errors);
        ok(strstr(Output, "wevtutil ") != NULL, "wevtutil %ls wrote '%.80s'\n", Tests[i], Output);
    }
}

static VOID
TestLists(VOID)
{
    ok(Run(L"el") == 0, "el failed\n");
    ok(strstr(Output, "\r\nApplication\r\n") || strncmp(Output, "Application\r\n", 13) == 0, "Application is missing\n");
    ok(strstr(Output, "\r\nSystem\r\n") != NULL, "System is missing\n");
    ok(Run(L"enum-publishers") == 0, "ep failed\n");
    ok(OutputLength != 0, "No publishers\n");
}

static VOID
TestSettings(VOID)
{
    static const CHAR Text[] =
        "name: Application\r\nenabled: true\r\ntype: Admin\r\nowningPublisher: \r\nisolation: Application\r\n"
        "channelAccess: " ACCESS "\r\nlogging:\r\n"
        "  logFileName: %s\r\n"
        "  retention: %s\r\n  autoBackup: %s\r\n  maxSize: %s\r\npublishing:\r\n  fileMax: 1\r\n";
    static const CHAR Xml[] =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<channel name=\"Application\" enabled=\"true\" type=\"Admin\" "
        "owningPublisher=\"\" isolation=\"Application\" channelAccess=\"" ACCESS "\" "
        "xmlns=\"http://schemas.microsoft.com/win/2004/08/events\">\r\n  <logging>\r\n"
        "    <logFileName>%s</logFileName>\r\n"
        "    <retention>true</retention>\r\n    <autoBackup>true</autoBackup>\r\n    <maxSize>2097152</maxSize>\r\n"
        "  </logging>\r\n  <publishing>\r\n    <fileMax>1</fileMax>\r\n  </publishing>\r\n</channel>\r\n";
    static const CHAR Refused[] = "Failed to save configuration or activate log Application.\r\nThe parameter is incorrect.\r\n";
    static const PCWSTR RefusedOptions[] =
    {
        L"sl Application /ab:true", L"sl Application /e:true", L"sl Application /l:3", L"sl Application /k:1",
        L"sl Application /ca:bad", L"sl Application /i:system", L"sl Application /fm:2"
    };
    CHAR Expected[2048];
    CHAR File[MAX_PATH] = "";
    PCSTR Line;
    ULONG i;

    ok(Run(L"gl Application") == 0, "gl failed\n");
    Line = strstr(Output, "  logFileName: ");
    ok(Line != NULL && sscanf(Line, "  logFileName: %259[^\r]", File) == 1, "gl wrote '%s'\n", Output);

    for (i = 0; i < ARRAYSIZE(RefusedOptions); i++)
        Check(RefusedOptions[i], ERROR_INVALID_PARAMETER, "", Refused);

    Check(L"sl Application /ca:" L"" ACCESS, 0, "", "");
    Check(L"sl Application /ms:0x200000", 0, "", "");
    _snprintf(Expected, sizeof(Expected), Text, File, "false", "false", "2097152");
    Check(L"gl Application", 0, Expected, "");
    Check(L"sl Application /ms:1", 0, "", "");
    _snprintf(Expected, sizeof(Expected), Text, File, "false", "false", "1052672");
    Check(L"gl Application", 0, Expected, "");
    Check(L"sl Application /ms:-1", 0, "", "");
    _snprintf(Expected, sizeof(Expected), Text, File, "false", "false", "18446744073709551615");
    Check(L"get-log Application /format:TEXT", 0, Expected, "");
    Check(L"set-log Application /maxsize:2097152 /retention:true /autobackup:true", 0, "", "");
    _snprintf(Expected, sizeof(Expected), Text, File, "true", "true", "2097152");
    Check(L"gl Application", 0, Expected, "");
    _snprintf(Expected, sizeof(Expected), Xml, File);
    Check(L"gl -f:xml Application", 0, Expected, "");
    Check(L"sl Application /rt:false /ab:false", 0, "", "");
    Check(L"sl Application", 0, "", "");
    Check(L"gl LntMissing", ERROR_EVT_CHANNEL_NOT_FOUND, "",
          "Failed to read configuration for log LntMissing.\r\nThe specified channel could not be found.\r\n");
    Check(L"sl LntMissing /ms:2097152", ERROR_EVT_CHANNEL_NOT_FOUND, "",
          "Failed to read configuration for log LntMissing.\r\nThe specified channel could not be found.\r\n");
    Check(L"gl \"\"", ERROR_EVT_INVALID_CHANNEL_PATH, "",
          "Failed to read configuration for log .\r\nThe specified channel path is invalid.\r\n");
}

static ULONG
CountText(PCSTR Text)
{
    PCSTR Next = Output;
    ULONG Count = 0;

    while ((Next = strstr(Next, Text)) != NULL)
    {
        Next += strlen(Text);
        Count++;
    }
    return Count;
}

static VOID
TestEvents(VOID)
{
    static const CHAR QueryError[] =
        "Failed to open event query.\r\nThe system cannot find the file specified.\r\n";
    PCWSTR Texts[] = { L"first <event>" };
    HANDLE Log;
    CHAR Copy[4096];
    ULONG i;

    Log = RegisterEventSourceW(NULL, SOURCE_NAME);
    ok(Log != NULL, "RegisterEventSourceW failed, error %lu\n", GetLastError());
    for (i = 0; i < 3; i++)
        ok(ReportEventW(Log, EVENTLOG_WARNING_TYPE, 0, 100 + i, NULL, 1, 0, Texts, NULL), "Error %lu\n", GetLastError());
    DeregisterEventSource(Log);

    ok(Run(L"qe Application " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(CountText("<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'>") == 3, "Events: '%s'\n", Output);
    ok(CountText("</Event>") == 3 && strstr(Output, "\r\n") == NULL, "Events are separated: '%s'\n", Output);
    ok(CountText("<Data>first &lt;event&gt;</Data>") == 3, "Wrong data: '%s'\n", Output);

    ok(Run(L"qe Application /c:2 /e:root " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(strncmp(Output, "<root>\r\n<Event ", 15) == 0, "Got '%s'\n", Output);
    ok(CountText("</Event>") == 2, "Got '%s'\n", Output);
    ok(CountText("</root>\r\n") == 1, "Got '%s'\n", Output);

    ok(Run(L"qe Application /rd:true /c:1 " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(CountText("</Event>") == 1 && CountText(">102</EventID>") == 1, "Got '%s'\n", Output);

    ok(Run(L"qe Application /f:text " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(strncmp(Output, "Event[0]\r\n  Log Name: Application\r\n  Source: LntWevtutil\r\n  Date: ", 66) == 0, "Got '%s'\n", Output);
    ok(CountText("Event[2]\r\n") == 1 && CountText("Event[3]\r\n") == 0, "Got '%s'\n", Output);
    ok(CountText("\r\n  Event ID: 101\r\n") == 1, "Got '%s'\n", Output);
    if (IsEnglish())
        ok(CountText("\r\n  Level: Warning\r\n  Opcode: Info\r\n  Keyword: Classic,\r\n  User: N/A\r\n  User Name: N/A\r\n") == 3,
           "Got '%s'\n", Output);

    Check(L"qe Application /e:root \"/q:*[System[EventID=64999]]\"", 0, "<root>\r\n</root>\r\n", "");
    Check(L"qe Application /f:text \"/q:*[System[EventID=64999]]\"", 0, "", "");

    ok(Run(L"qe Application /c:1 /sbm:mark.xml " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(CountText(">100</EventID>") == 1, "Got '%s'\n", Output);
    ok(Run(L"qe Application /c:1 /bm:mark.xml " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(CountText("</Event>") == 1 && CountText(">101</EventID>") == 1, "Got '%s'\n", Output);
    Check(L"qe Application /bm:nofile.xml", ERROR_FILE_NOT_FOUND, "",
          "Failed to read file nofile.xml.\r\nThe system cannot find the file specified.\r\n");
    Check(L"qe nofile.xml /sq:true", ERROR_FILE_NOT_FOUND, "",
          "Failed to read file nofile.xml.\r\nThe system cannot find the file specified.\r\n");
    ok(Run(L"qe nofile.evtx /lf:true") == ERROR_FILE_NOT_FOUND, "A missing file was opened\n");
    if (IsEnglish())
        ok(strstr(Errors, QueryError) != NULL, "Got '%s'\n", Errors);

    Check(L"epl Application saved.evtx " SOURCE_QUERY, 0, "", "");
    Check(L"epl Application saved.evtx " SOURCE_QUERY, ERROR_FILE_EXISTS, "",
          "Failed to export log Application.\r\nThe file exists.\r\n");
    Check(L"epl Application saved.evtx /ow:true " SOURCE_QUERY, 0, "", "");
    Check(L"epl saved.evtx second.evtx /lf:true", 0, "", "");
    Check(L"epl LntMissing third.evtx", ERROR_EVT_CHANNEL_NOT_FOUND, "",
          "Failed to export log LntMissing.\r\nThe specified channel could not be found.\r\n");
    Check(L"epl nofile.evtx third.evtx /lf:true", ERROR_FILE_NOT_FOUND, "",
          "Failed to export log nofile.evtx.\r\nThe system cannot find the file specified.\r\n");
    Check(L"epl Application C:\\lntnodir\\x.evtx", ERROR_PATH_NOT_FOUND, "",
          "Failed to export log Application.\r\nThe system cannot find the path specified.\r\n");
    Check(L"epl Application third.evtx \"/q:*[\"", ERROR_EVT_INVALID_QUERY, "",
          "Failed to export log Application.\r\nThe specified query is invalid.\r\n");

    ok(Run(L"qe Application " SOURCE_QUERY) == 0, "qe failed: %s\n", Errors);
    ok(strlen(Output) < sizeof(Copy), "Too much output\n");
    strncpy(Copy, Output, sizeof(Copy) - 1);
    Copy[sizeof(Copy) - 1] = 0;
    Check(L"qe second.evtx /lf:true", 0, Copy, "");

    ok(Run(L"gli saved.evtx /lf:true") == 0, "gli failed: %s\n", Errors);
    ok(strncmp(Output, "creationTime: ", 14) == 0, "Got '%s'\n", Output);
    ok(strstr(Output, "Z\r\nlastAccessTime: ") && strstr(Output, "Z\r\nlastWriteTime: ") && strstr(Output, "Z\r\nfileSize: ") &&
       strstr(Output, "\r\nattributes: 32\r\nnumberOfLogRecords: 3\r\noldestRecordNumber: 1\r\n"), "Got '%s'\n", Output);
    Check(L"gli nofile.evtx /lf:true", ERROR_FILE_NOT_FOUND, "",
          "Failed to read log status information for log nofile.evtx.\r\nThe system cannot find the file specified.\r\n");
    Check(L"al saved.evtx /l:en-US", 0, "", "");
    Check(L"al nofile.evtx /l:en-US", ERROR_FILE_NOT_FOUND, "",
          "Failed to archive log nofile.evtx.\r\nThe system cannot find the file specified.\r\n");

    Check(L"cl LntMissing", ERROR_EVT_CHANNEL_NOT_FOUND, "",
          "Failed to clear log LntMissing.\r\nThe specified channel could not be found.\r\n");
    Check(L"cl Application /bu:saved.evtx", ERROR_FILE_EXISTS, "",
          "Failed to clear log Application.\r\nThe file exists.\r\n");
    Check(L"cl Application /bu:all.evtx", 0, "", "");
    Check(L"qe Application " SOURCE_QUERY, 0, "", "");
    Check(L"qe all.evtx /lf:true " SOURCE_QUERY, 0, Copy, "");
}

static VOID
TestPublisher(VOID)
{
    static const CHAR Start[] =
        "name: EventLog\r\nguid: 00000000-0000-0000-0000-000000000000\r\nhelpLink: \r\nmessageFileName: ";

    ok(Run(L"gp EventLog") == 0, "gp failed: %s\n", Errors);
    ok(strncmp(Output, Start, sizeof(Start) - 1) == 0, "Got '%s'\n", Output);
    ok(strstr(Output, "\r\nmessage: \r\nchannels:\r\n  channel:\r\n    name: System\r\n    id: 8\r\n    flags: 1\r\n") != NULL,
       "Got '%s'\n", Output);
    Check(L"gp LntMissing", ERROR_FILE_NOT_FOUND, "",
          "Failed to open metadata for publisher LntMissing.\r\nThe system cannot find the file specified.\r\n");
}

START_TEST(wevtutil)
{
    WCHAR Folder[MAX_PATH];

    if (!CreateTestFolder(Folder))
    {
        skip("No folder for the test files\n");
        return;
    }
    EnterTestFolder(Folder);
    SaveSettings();
    TestHelp();
    TestArguments();
    TestLists();
    TestSettings();
    TestEvents();
    TestPublisher();
    RestoreSettings();
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
