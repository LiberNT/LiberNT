/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test installing event manifests with the wevtutil command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>

#define GUID_1 "{6e1c1d3a-0d1b-4a52-9d3e-1f0b7c8a9e01}"
#define GUID_2 "{6e1c1d3a-0d1b-4a52-9d3e-1f0b7c8a9e02}"
#define WIDE_1 L"{6e1c1d3a-0d1b-4a52-9d3e-1f0b7c8a9e01}"
#define WIDE_2 L"{6e1c1d3a-0d1b-4a52-9d3e-1f0b7c8a9e02}"
#define WINEVT L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WINEVT\\"
#define PUBLISHER WINEVT L"Publishers\\" WIDE_1
#define CHANNELS WINEVT L"Channels\\"
#define SOURCES L"SYSTEM\\CurrentControlSet\\Services\\EventLog\\"

#define FILES "resourceFileName=\"C:\\lntres.dll\" messageFileName=\"C:\\lntmsg.dll\" "
#define START \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n" \
    "<instrumentationManifest xmlns=\"http://schemas.microsoft.com/win/2004/08/events\"><instrumentation><events>"
#define END "</events></instrumentation></instrumentationManifest>"
#define PROVIDER_1(Attributes, Channels) \
    START "<provider name=\"Lnt-Test\" guid=\"" GUID_1 "\" " Attributes "><channels>" Channels "</channels></provider>" END
#define PROVIDER_2(Name, Channels) \
    START "<provider name=\"" Name "\" guid=\"" GUID_2 "\" " FILES "><channels>" Channels "</channels></provider>" END
#define OPERATIONAL(Attributes, Body) \
    "<channel name=\"Lnt-Test/Operational\" type=\"Operational\" " Attributes ">" Body "</channel>"

#define ACCESS_APPLICATION \
    L"O:BAG:SYD:(A;;0x2;;;S-1-15-2-1)" \
    L"(A;;0x2;;;S-1-15-3-1024-3153509613-960666767-3724611135-2725662640-12138253-543910227-1950414635-4190290187)" \
    L"(A;;0xf0007;;;SY)(A;;0x7;;;BA)(A;;0x7;;;SO)(A;;0x3;;;IU)(A;;0x3;;;SU)(A;;0x3;;;S-1-5-3)(A;;0x3;;;S-1-5-33)" \
    L"(A;;0x1;;;S-1-5-32-573)"

static const CHAR NoFile[] =
    "**** Warning: The resource file for publisher Lnt-Test was not found or could not be opened.\r\n\r\n"
    "resourceFileName: C:\\lntres.dll\r\n\n";
static const CHAR NoAccess[] =
    "**** Warning: Publisher Lnt-Test resources could not be found or are not accessible\r\n"
    "to the EventLog service account (NT SERVICE\\EventLog).\r\n\n";

static WCHAR Folder[MAX_PATH];
static BOOL IsWow64;

static LONG
OpenKey(PCWSTR Path, PHKEY Key)
{
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ | KEY_WOW64_64KEY, Key);
}

static VOID
ExpectNoKey_(ULONG Line, PCWSTR Path)
{
    HKEY Key = NULL;
    const LONG Status = OpenKey(Path, &Key);

    ok_(__FILE__, Line)(Status == ERROR_FILE_NOT_FOUND, "%ls: error %ld\n", Path, Status);
    if (Status == ERROR_SUCCESS)
        RegCloseKey(Key);
}
#define ExpectNoKey(Path) ExpectNoKey_(__LINE__, Path)

static VOID
ExpectText_(ULONG Line, PCWSTR Path, PCWSTR Name, DWORD Type, PCWSTR Expected)
{
    WCHAR Text[1024] = L"";
    DWORD Size = sizeof(Text) - sizeof(WCHAR), Actual = 0;
    LONG Status;
    HKEY Key;

    Status = OpenKey(Path, &Key);
    ok_(__FILE__, Line)(Status == ERROR_SUCCESS, "%ls: error %ld\n", Path, Status);
    if (Status != ERROR_SUCCESS)
        return;
    Status = RegQueryValueExW(Key, Name, NULL, &Actual, (PBYTE)Text, &Size);
    RegCloseKey(Key);
    if (Expected == NULL)
    {
        ok_(__FILE__, Line)(Status == ERROR_FILE_NOT_FOUND, "%ls: error %ld\n", Name, Status);
        return;
    }
    ok_(__FILE__, Line)(Status == ERROR_SUCCESS && Actual == Type, "%ls: error %ld, type %lu\n", Name, Status, Actual);
    ok_(__FILE__, Line)(wcscmp(Text, Expected) == 0, "%ls is '%ls', expected '%ls'\n", Name, Text, Expected);
}
#define ExpectText(Path, Name, Type, Expected) ExpectText_(__LINE__, Path, Name, Type, Expected)

static VOID
ExpectNumber_(ULONG Line, PCWSTR Path, PCWSTR Name, DWORD Expected)
{
    DWORD Value = 0xdeadbeef, Size = sizeof(Value), Type = 0;
    LONG Status;
    HKEY Key;

    Status = OpenKey(Path, &Key);
    ok_(__FILE__, Line)(Status == ERROR_SUCCESS, "%ls: error %ld\n", Path, Status);
    if (Status != ERROR_SUCCESS)
        return;
    Status = RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)&Value, &Size);
    RegCloseKey(Key);
    ok_(__FILE__, Line)(Status == ERROR_SUCCESS && Type == REG_DWORD, "%ls: error %ld, type %lu\n", Name, Status, Type);
    ok_(__FILE__, Line)(Value == Expected, "%ls is %#lx, expected %#lx\n", Name, Value, Expected);
}
#define ExpectNumber(Path, Name, Expected) ExpectNumber_(__LINE__, Path, Name, Expected)

static VOID
Expect_(ULONG Line, PCWSTR Arguments, PCSTR Manifest, DWORD Expected, PCSTR Text, PCSTR Error)
{
    DWORD Result;

    if (Manifest != NULL)
        CreateTestFile(Folder, L"m.man", Manifest);
    Result = RunTool(L"wevtutil", Arguments, NULL);
    ok_(__FILE__, Line)(Result == Expected || (Result == 0 && IsWow64), "wevtutil %ls returned %lu, expected %lu\n", Arguments, Result, Expected);
    if (!IsEnglish())
        return;
    ok_(__FILE__, Line)(strcmp(Output, Text) == 0, "wevtutil %ls wrote '%s', expected '%s'\n", Arguments, Output, Text);
    ok_(__FILE__, Line)(strcmp(Errors, Error) == 0, "wevtutil %ls reported '%s', expected '%s'\n", Arguments, Errors, Error);
}
#define Expect(Arguments, Manifest, Expected, Text, Error) Expect_(__LINE__, Arguments, Manifest, Expected, Text, Error)

static PCSTR
Join(PCSTR First, PCSTR Second, PCSTR Third)
{
    static CHAR Text[2048];

    _snprintf(Text, sizeof(Text) - 1, "%s%s%s", First, Second, Third);
    return Text;
}

static VOID
ExpectNothing(VOID)
{
    ExpectNoKey(PUBLISHER);
    ExpectNoKey(CHANNELS L"Lnt-Test/Operational");
    ExpectNoKey(CHANNELS L"Lnt-Test/Admin");
    ExpectNoKey(CHANNELS L"Lnt-Test/Analytic");
    ExpectNoKey(CHANNELS L"Lnt-Test/Debug");
    ExpectNoKey(SOURCES L"Application\\Lnt-Test");
    ExpectNoKey(SOURCES L"System\\Lnt-Test");
}

static VOID
TestInstall(VOID)
{
    static const CHAR Manifest[] = PROVIDER_1(FILES "parameterFileName=\"C:\\lntpar.dll\" helpLink=\"http://a/b\"",
        "<importChannel name=\"Application\"/>"
        OPERATIONAL("enabled=\"true\"",
                    "<logging><maxSize>2097152</maxSize><retention>true</retention><autoBackup>true</autoBackup></logging>")
        "<channel name=\"Lnt-Test/Admin\" type=\"Admin\" isolation=\"System\" value=\"40\" access=\"O:BAG:SYD:(A;;0x7;;;BA)\"/>"
        "<channel name=\"Lnt-Test/Analytic\" type=\"analytic\" isolation=\"Custom\"><publishing><level>3</level>"
        "<keywords>0x10</keywords><bufferSize>16</bufferSize><minBuffers>2</minBuffers><maxBuffers>9</maxBuffers>"
        "<latency>5</latency><clockType>QPC</clockType></publishing></channel>"
        "<channel name=\"Lnt-Test/Debug\" type=\"Debug\"/>");

    Expect(L"im m.man", Manifest, 0, Join(NoFile, NoAccess, ""), "");
    ExpectText(PUBLISHER, NULL, REG_SZ, L"Lnt-Test");
    ExpectText(PUBLISHER, L"ResourceFileName", REG_EXPAND_SZ, L"C:\\lntres.dll");
    ExpectText(PUBLISHER, L"MessageFileName", REG_EXPAND_SZ, L"C:\\lntmsg.dll");
    ExpectText(PUBLISHER, L"ParameterFileName", REG_EXPAND_SZ, L"C:\\lntpar.dll");
    ExpectText(PUBLISHER, L"HelpLink", REG_SZ, L"http://a/b");
    ExpectNumber(PUBLISHER, L"Enabled", 1);
    ExpectNumber(PUBLISHER L"\\ChannelReferences", L"Count", 5);
    ExpectText(PUBLISHER L"\\ChannelReferences\\0", NULL, REG_SZ, L"Application");
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\0", L"Id", 9);
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\0", L"Flags", 1);
    ExpectText(PUBLISHER L"\\ChannelReferences\\1", NULL, REG_SZ, L"Lnt-Test/Operational");
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\1", L"Id", 16);
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\1", L"Flags", 0);
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\2", L"Id", 40);
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\3", L"Id", 17);
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\4", L"Id", 18);

    ExpectText(CHANNELS L"Lnt-Test/Operational", L"OwningPublisher", REG_SZ, WIDE_1);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"Enabled", 1);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"Isolation", 0);
    ExpectText(CHANNELS L"Lnt-Test/Operational", L"ChannelAccess", REG_SZ, ACCESS_APPLICATION);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"MaxSize", 0x200000);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"MaxSizeUpper", 0);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"Retention", MAXDWORD);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"AutoBackupLogFiles", 1);
    ExpectNumber(CHANNELS L"Lnt-Test/Operational", L"Type", 1);
    ExpectNumber(CHANNELS L"Lnt-Test/Admin", L"Enabled", 0);
    ExpectNumber(CHANNELS L"Lnt-Test/Admin", L"Isolation", 1);
    ExpectText(CHANNELS L"Lnt-Test/Admin", L"ChannelAccess", REG_SZ, L"O:BAG:SYD:(A;;0x7;;;BA)");
    ExpectText(CHANNELS L"Lnt-Test/Admin", L"MaxSize", REG_DWORD, NULL);
    ExpectNumber(CHANNELS L"Lnt-Test/Admin", L"Type", 0);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"Isolation", 2);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"Type", 2);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"BufferSize", 16);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"MinBuffers", 2);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"MaxBuffers", 9);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"Latency", 5);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"ClockType", 1);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"Level", 3);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"KeywordsLower", 16);
    ExpectNumber(CHANNELS L"Lnt-Test/Analytic", L"KeywordsUpper", 0);
    ExpectNumber(CHANNELS L"Lnt-Test/Debug", L"Type", 3);
    ExpectText(SOURCES L"Application\\Lnt-Test", L"ProviderGuid", REG_SZ, WIDE_1);
    ExpectText(SOURCES L"Application\\Lnt-Test", L"EventMessageFile", REG_EXPAND_SZ, L"C:\\lntmsg.dll");

    Expect(L"um m.man", NULL, 0, "", "");
    ExpectNothing();
    Expect(L"uninstall-manifest m.man", NULL, 0, "", "");

    Expect(L"install-manifest m.man /rf:C:\\lntres.dll /messageFilePath:C:\\b.dll /pf:C:\\c.dll", PROVIDER_1("", ""), 0, NoFile, "");
    ExpectText(PUBLISHER, L"ResourceFileName", REG_EXPAND_SZ, L"C:\\lntres.dll");
    ExpectText(PUBLISHER, L"MessageFileName", REG_EXPAND_SZ, L"C:\\b.dll");
    ExpectText(PUBLISHER, L"ParameterFileName", REG_EXPAND_SZ, L"C:\\c.dll");
    ExpectNoKey(PUBLISHER L"\\ChannelReferences");
    Expect(L"um m.man", NULL, 0, "", "");
    Expect(L"im m.man", PROVIDER_1("", ""), 0, "Failed to load resource .\n", "");
    ExpectText(PUBLISHER, L"ResourceFileName", REG_EXPAND_SZ, NULL);
    Expect(L"um m.man", NULL, 0, "", "");

    Expect(L"im m.man", PROVIDER_1(FILES, "<importChannel name=\"System\"/>"), 0, Join(NoFile, NoAccess, ""), "");
    ExpectText(SOURCES L"System\\Lnt-Test", L"ProviderGuid", REG_SZ, WIDE_1);
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\0", L"Id", 8);
    Expect(L"um m.man", NULL, 0, "", "");
    ExpectNothing();
}

static VOID
TestInstalled(VOID)
{
    static const CHAR Installed[] =
        "**** Warning: Publisher " GUID_1 " is installed on\r\nthe system. Only new values would be added. "
        "If you want to update previous \r\nsettings, uninstall the manifest first.\r\n\n";

    Expect(L"im m.man", PROVIDER_1(FILES, OPERATIONAL("enabled=\"1\"", "")), 0, Join(NoFile, NoAccess, ""), "");
    Expect(L"im m.man", PROVIDER_2("Lnt-Test2", OPERATIONAL("", "")), ERROR_EVT_CONFIGURATION_ERROR,
           "Channel Lnt-Test/Operational is declared by an existing provider Lnt-Test{" GUID_1 "}.\r\n\n", "Configuration error.\r\n");
    Expect(L"im m.man", PROVIDER_2("Lnt-Test", ""), ERROR_EVT_CONFIGURATION_ERROR,
           "Provider Lnt-Test is already installed with GUID " GUID_1 ".\r\n\n", "Configuration error.\r\n");
    ExpectNoKey(WINEVT L"Publishers\\" WIDE_2);
    Expect(L"im m.man", PROVIDER_1(FILES, "<channel name=\"Lnt-Test/Admin\" type=\"Admin\"/>"), 0,
           Join(Installed, NoFile, NoAccess), "");
    ExpectNoKey(CHANNELS L"Lnt-Test/Operational");
    ExpectNumber(CHANNELS L"Lnt-Test/Admin", L"Type", 0);
    ExpectText(PUBLISHER L"\\ChannelReferences\\0", NULL, REG_SZ, L"Lnt-Test/Admin");
    ExpectNumber(PUBLISHER L"\\ChannelReferences", L"Count", 1);
    Expect(L"um m.man", PROVIDER_1(FILES, ""), 0, "", "");
    ExpectNothing();
}

static VOID
TestErrors(VOID)
{
    static const CHAR NoEvents[] =
        "assembly/instrumentation/events:events or \r\nevents:instrumentationManifest/events:instrumentation/events:events node\r\n"
        "is not found in manifest file m.man.\r\nxmlns:events=\"http://schemas.microsoft.com/win/2004/08/events\"\r\n\r\n"
        "Element not found.\r\n";
    static const CHAR Data[] = "The data is invalid.\r\n", Parameter[] = "The parameter is incorrect.\r\n";
    static const CHAR NoGuid[] = START "<provider name=\"Lnt-Test\" " FILES "/>" END;
    static const CHAR NoName[] = START "<provider guid=\"" GUID_1 "\" " FILES "/>" END;
    static const CHAR BadGuid[] = START "<provider name=\"Lnt-Test\" guid=\"{zz}\" " FILES "/>" END;

    Expect(L"im m.man", "<root/>", ERROR_NOT_FOUND, "", NoEvents);
    Expect(L"um m.man", NULL, ERROR_NOT_FOUND, "", NoEvents);
    Expect(L"im m.man", START END, 0, "", "");
    Expect(L"im m.man", NoGuid, ERROR_INVALID_DATA, "Provider is missing the GUID attribute.\r\n\n", Data);
    Expect(L"um m.man", NULL, ERROR_INVALID_DATA, "Provider is missing the GUID attribute.\r\n\n", Data);
    Expect(L"im m.man", NoName, ERROR_INVALID_DATA,
           "Provider " GUID_1 " in the manifest is missing the channel name attribute.\r\n\n", Data);
    Expect(L"im m.man", BadGuid, ERROR_INVALID_DATA, "", Data);
    Expect(L"im m.man", PROVIDER_1(FILES, "<channel name=\"Lnt-Test/Admin\"/>"), ERROR_INVALID_DATA,
           Join(NoFile, "Provider " GUID_1 " in the manifest contains channel Lnt-Test/Admin that is missing the type attribute.\r\n\n", ""),
           Data);
    Expect(L"im m.man", PROVIDER_1(FILES, "<channel name=\"Lnt-Test/Admin\" type=\"Foo\"/>"), ERROR_INVALID_DATA,
           Join(NoFile, "Provider " GUID_1 " manifest has declared a channel Lnt-Test/Admin that uses a non-supported type Foo\r\n\n", ""),
           Data);
    Expect(L"im m.man", PROVIDER_1(FILES, "<channel type=\"Admin\"/>"), ERROR_INVALID_DATA,
           "Provider " GUID_1 "{Lnt-Test} is missing the channel name attribute.\r\n\n", Data);
    Expect(L"im m.man", PROVIDER_1(FILES, OPERATIONAL("isolation=\"Foo\"", "")), ERROR_INVALID_DATA,
           Join(NoFile, "Provider " GUID_1 " manifest has declared a channel Lnt-Test/Operational that uses a non-supported "
                "isolation Foo\r\n\n", ""), Data);
    Expect(L"im m.man", PROVIDER_1(FILES, OPERATIONAL("enabled=\"maybe\"", "")), ERROR_INVALID_DATA, NoFile, Data);
    Expect(L"im m.man", PROVIDER_1(FILES, OPERATIONAL("", "<logging><maxSize>x</maxSize></logging>")), ERROR_INVALID_PARAMETER,
           NoFile, Parameter);
    Expect(L"im m.man", PROVIDER_1(FILES, "<channel name=\"a\\b\" type=\"Admin\"/>"), ERROR_EVT_INVALID_CHANNEL_PATH, NoFile,
           "The specified channel path is invalid.\r\n");
    Expect(L"im m.man", PROVIDER_1(FILES, OPERATIONAL("", "") OPERATIONAL("", "")), ERROR_ALREADY_EXISTS, NoFile,
           "Cannot create a file when that file already exists.\r\n");
    ExpectNothing();
    Expect(L"im m.man", PROVIDER_1(FILES, "<importChannel name=\"LntNone\"/>"), ERROR_EVT_CHANNEL_NOT_FOUND,
           Join(NoFile, "Provider Lnt-Test has imported a channel named LntNone that is not one of channels supported for import "
                "(Application or System).\r\n\n",
                "Failed to assert changes to one or more publishers and channels (error 0x3a9f)\r\n\n"), "The publishers and channels were installed successfully, but we can't enable one or more "
           "publishers and channels.\r\nThe specified channel could not be found.\r\n");
    ExpectNumber(PUBLISHER L"\\ChannelReferences\\0", L"Id", 16);
    Expect(L"um m.man", NULL, 0, "", "");
    ExpectNothing();
    Expect(L"im nofile.man", NULL, ERROR_FILE_NOT_FOUND, "",
           "Failed to load XML document nofile.man.\r\nThe system cannot find the file specified.\r\n");
}

START_TEST(eventmanifest)
{
    IsWow64Process(GetCurrentProcess(), &IsWow64);
    if (!CreateTestFolder(Folder))
    {
        skip("No folder for the test files\n");
        return;
    }
    EnterTestFolder(Folder);
    TestInstall();
    TestInstalled();
    TestErrors();
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
