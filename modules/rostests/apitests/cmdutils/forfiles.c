/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the forfiles command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#include <aclapi.h>
#include <sddl.h>

#define HINT "Type \"FORFILES /?\" for usage.\r\n"
#define BAD_DATE "ERROR: Invalid date specified.\r\n" HINT
#define NOT_FOUND "ERROR: No files found with the specified search criteria.\r\n"

static VOID
SetAge(PCWSTR Name, ULONG Days)
{
    ULARGE_INTEGER Value;
    FILETIME Time;
    HANDLE File;

    GetSystemTimeAsFileTime(&Time);
    Value.LowPart = Time.dwLowDateTime;
    Value.HighPart = Time.dwHighDateTime;
    Value.QuadPart -= Days * 864000000000ULL;
    Time.dwLowDateTime = Value.LowPart;
    Time.dwHighDateTime = Value.HighPart;
    File = CreateFileW(Name, FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    ok(SetFileTime(File, NULL, NULL, &Time), "got %lu\n", GetLastError());
    CloseHandle(File);
}

static VOID
TestDenied(PCWSTR Folder)
{
    PSECURITY_DESCRIPTOR Closed, Open;
    CHAR Expected[MAX_PATH + 64];
    DWORD Result;

    CreateDirectoryW(L"closed", NULL);
    CreateDirectoryW(L"closed\\in", NULL);
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P", SDDL_REVISION_1, &Closed, NULL);
    ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;OICI;FA;;;WD)", SDDL_REVISION_1, &Open, NULL);
    ok(SetFileSecurityW(L"closed\\in", DACL_SECURITY_INFORMATION, Closed), "got %lu\n", GetLastError());

    Result = RunTool(L"forfiles", L"/p closed\\in", NULL);
    ok(Result == 1, "got %ld\n", Result);
    ok(!Output[0], "got '%s'\n", Output);
    if (IsEnglish())
        ok(!strcmp(Errors, "ERROR: Access is denied.\r\r\n"), "got '%s'\n", Errors);

    Result = RunTool(L"forfiles", L"/p closed /s", NULL);
    ok(Result == 0, "got %ld\n", Result);
    ok(!strcmp(Output, "\r\n\"in\"\r\n"), "got '%s'\n", Output);
    sprintf(Expected, "ERROR: Access is denied for \"%ls\\closed\\in\\\".\r\n", Folder);
    if (IsEnglish())
        ok(!strcmp(Errors, Expected), "got '%s'\n", Errors);

    ok(SetFileSecurityW(L"closed\\in", DACL_SECURITY_INFORMATION, Open), "got %lu\n", GetLastError());
    LocalFree(Closed);
    LocalFree(Open);
}

START_TEST(forfiles)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/p t", 0, "\r\n\"a\"\r\n\"b\"\r\n\"r.txt\"\r\n", "" },
        { L"/p t\\", 0, "\r\n\"a\"\r\n\"b\"\r\n\"r.txt\"\r\n", "" },
        { L"/p t /s", 0, "\r\n\"a\"\r\n\"b\"\r\n\"r.txt\"\r\n\"a1\"\r\n\"x.txt\"\r\n\"y.txt\"\r\n\"d.txt\"\r\n", "" },
        { L"/p t /s /c \"cmd /c echo @relpath\"", 0,
          "\r\n\".\\a\"\r\n\".\\b\"\r\n\".\\r.txt\"\r\n\".\\a\\a1\"\r\n\".\\a\\x.txt\"\r\n\".\\a\\a1\\y.txt\"\r\n\".\\b\\d.txt\"\r\n", "" },
        { L"/p t /m r.txt", 0, "\r\n\"r.txt\"\r\n", "" },
        { L"/p t /s /m D*", 0, "\r\n\"d.txt\"\r\n", "" },
        { L"/p t /c \"cmd /c echo @fname @ext @isdir @fsize @FILE\"", 0,
          "\r\n\"a\" \"\" TRUE 0 \"a\"\r\n\"b\" \"\" TRUE 0 \"b\"\r\n\"r\" \"txt\" FALSE 4 \"r.txt\"\r\n", "" },
        { L"/p t /m r.txt /c \"cmd /c echo @fnamex @foo @ 0x41 0x5a 0xZZ 0x5 0X41\"", 0, "\r\n\"r\"x @foo @ A Z 0xZZ 0x5 0X41\r\n", "" },
        { L"/p t /s /m x.txt /c \"cmd /c type @file\"", 0, "\r\nxx\r\n", "" },
        { L"/p t /m r.txt /c \"cmd /c echo out& echo err>&2\"", 0, "\r\nout\r\n", "err\r\n" },
        { L"/p t /c \"cmd /c exit 3\"", 0, "\r\n", "" },
        { L"/p t /m r.txt /c \"lnt_no_such_program\"", 1, "\r\n", "ERROR: The system cannot find the file specified.\r\r\n" },
        { L"/p sp", 0, "\r\n\"a b.txt\"\r\n", "" },
        { L"/p hidden", 0, "\r\n\"h.txt\"\r\n", "" },
        { L"/p empty", 1, "", "ERROR: The system cannot find the file specified.\r\r\n" },
        { L"/p empty /m *", 1, "", "ERROR: Files of type \"*\" not found. \r\n" },
        { L"/p t /s /m nope", 1, "", "ERROR: Files of type \"nope\" not found. \r\n" },
        { L"/p none", 1, "", "ERROR: The specified directory does not exist.\r\n" },
        { L"/p t\\r.txt", 1, "", "ERROR: The specified directory does not exist.\r\n" },
        { L"/p \\\\server\\share", 1, "", "ERROR: UNC paths (\\\\machine\\share) are not supported.\r\n" },
        { L"/p age /d 0", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/p age /d +0", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/p age /d -0", 0, "\r\n\"new.txt\"\r\n\"old.txt\"\r\n", "" },
        { L"/p age /d -10", 0, "\r\n\"old.txt\"\r\n", "" },
        { L"/p age /d -11", 1, "", NOT_FOUND },
        { L"/p age /d 1", 1, "", NOT_FOUND },
        { L"/p age /d -32768", 1, "", NOT_FOUND },
        { L"/p age /d 32769", 1, "", BAD_DATE },
        { L"/p age /d +", 1, "", BAD_DATE },
        { L"/p age /d abc", 1, "", BAD_DATE },
        { L"/p age /d 01-01-2020", 1, "", BAD_DATE },
        { L"/p t /z", 1, "", "ERROR: Invalid argument/option - '/z'.\r\n" HINT },
        { L"/p t extra", 1, "", "ERROR: Invalid argument/option - 'extra'.\r\n" HINT },
        { L"-P", 1, "", "ERROR: Invalid syntax. Value expected for '-P'.\r\n" HINT },
        { L"/m \"\"", 1, "", "ERROR: Value for '/m' option cannot be empty.\r\n" HINT },
        { L"/s /s", 1, "", "ERROR: Invalid syntax. '/s' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"/s /?", 1, "", "ERROR: Invalid syntax.\r\n" HINT },
    };
    static const TOOL_TEST Dates[] =
    {
        { L"/p age /d 1/1/2020", 0, "\r\n\"new.txt\"\r\n\"old.txt\"\r\n", "" },
        { L"/p age /d +01/01/2020", 0, "\r\n\"new.txt\"\r\n\"old.txt\"\r\n", "" },
        { L"/p age /d -01/01/2020", 1, "", NOT_FOUND },
        { L"/p age /d 02/30/2020", 1, "", BAD_DATE },
        { L"/p age /d +13/13/2020", 1, "", BAD_DATE },
        { L"/p age /d 01/01/20", 1, "", BAD_DATE },
        { L"/p age /d 2020/01/01", 1, "", BAD_DATE },
    };
    WCHAR Folder[MAX_PATH], Date[64], Time[64];
    WIN32_FILE_ATTRIBUTE_DATA Data;
    SYSTEMTIME Universal, Local;
    CHAR Expected[2 * MAX_PATH];
    DWORD Result;

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"t", NULL);
    CreateTestFile(Folder, L"t\\a", NULL);
    CreateTestFile(Folder, L"t\\a\\a1", NULL);
    CreateTestFile(Folder, L"t\\a\\a1\\y.txt", "y\r\n");
    CreateTestFile(Folder, L"t\\a\\x.txt", "xx\r\n");
    CreateTestFile(Folder, L"t\\b", NULL);
    CreateTestFile(Folder, L"t\\b\\d.txt", "d\r\n");
    CreateTestFile(Folder, L"t\\r.txt", "rr\r\n");
    CreateTestFile(Folder, L"sp", NULL);
    CreateTestFile(Folder, L"sp\\a b.txt", "sp\r\n");
    CreateTestFile(Folder, L"hidden", NULL);
    CreateTestFile(Folder, L"hidden\\h.txt", "h\r\n");
    CreateTestFile(Folder, L"empty", NULL);
    CreateTestFile(Folder, L"age", NULL);
    CreateTestFile(Folder, L"age\\new.txt", "n\r\n");
    CreateTestFile(Folder, L"age\\old.txt", "o\r\n");
    EnterTestFolder(Folder);
    SetFileAttributesW(L"hidden\\h.txt", FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
    SetAge(L"age\\old.txt", 10);

    CheckTool(L"forfiles", Tests, ARRAYSIZE(Tests));
    if (GetUserDefaultLCID() == MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT))
        CheckTool(L"forfiles", Dates, ARRAYSIZE(Dates));

    Result = RunTool(L"forfiles", L"/s /m x.txt /c \"cmd /c echo @path& cd\"", NULL);
    ok(Result == 0, "got %ld\n", Result);
    sprintf(Expected, "\r\n\"%ls\\t\\a\\x.txt\"\r\n%ls\\t\\a\r\n", Folder, Folder);
    ok(!strcmp(Output, Expected), "got '%s', expected '%s'\n", Output, Expected);

    ok(GetFileAttributesExW(L"age\\old.txt", GetFileExInfoStandard, &Data), "got %lu\n", GetLastError());
    FileTimeToSystemTime(&Data.ftLastWriteTime, &Universal);
    SystemTimeToTzSpecificLocalTime(NULL, &Universal, &Local);
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Local, NULL, Date, ARRAYSIZE(Date));
    GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &Local, NULL, Time, ARRAYSIZE(Time));
    Result = RunTool(L"forfiles", L"/p age /m old.txt /c \"cmd /c echo @fdate @ftime\"", NULL);
    ok(Result == 0, "got %ld\n", Result);
    sprintf(Expected, "\r\n%ls %ls\r\n", Date, Time);
    ok(!strcmp(Output, Expected), "got '%s', expected '%s'\n", Output, Expected);

    TestDenied(Folder);

    Result = RunTool(L"forfiles", L"/?", NULL);
    ok(Result == 0, "got %ld\n", Result);
    ok(!strncmp(Output, "\r\nFORFILES [/P ", 15), "got '%.40s'\n", Output);
    ok(!Errors[0], "got '%s'\n", Errors);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}

START_TEST(forfiles_dates)
{
    static const TOOL_TEST RelativeTests[] =
    {
        { L"/m new.txt /d 000000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d +000000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d -000000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 0000000000000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d +0000000000000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d -0000000000000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 000001", 1, "", NOT_FOUND },
        { L"/m new.txt /d +000001", 1, "", NOT_FOUND },
        { L"/m new.txt /d -000001", 1, "", NOT_FOUND },
        { L"/m old.txt /d -000001", 0, "\r\n\"old.txt\"\r\n", "" },
        { L"/m new.txt /d 00032768", 1, "", NOT_FOUND },
        { L"/m new.txt /d +00032768", 1, "", NOT_FOUND },
        { L"/m new.txt /d -00032768", 1, "", NOT_FOUND },
        { L"/m new.txt /d 00032769", 1, "", BAD_DATE },
        { L"/m new.txt /d +00032769", 1, "", BAD_DATE },
        { L"/m new.txt /d -00032769", 1, "", BAD_DATE },
        { L"/m new.txt /d 0", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 32768", 1, "", NOT_FOUND },
        { L"/m new.txt /d 32769", 1, "", BAD_DATE },
    };
    static const TOOL_TEST CalendarTests[] =
    {
        { L"/m new.txt /d 01/01/0001", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d -01/01/0001", 1, "", NOT_FOUND },
        { L"/m new.txt /d 01/01/0099", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 01/01/0100", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 12/31/1599", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d -12/31/1599", 1, "", NOT_FOUND },
        { L"/m new.txt /d 01/01/1600", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 02/29/1600", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d -02/29/1600", 1, "", NOT_FOUND },
        { L"/m new.txt /d 01/01/1601", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 02/29/1500", 1, "", BAD_DATE },
        { L"/m new.txt /d 02/29/1900", 1, "", BAD_DATE },
        { L"/m new.txt /d 02/29/2000", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 01/01/0000", 1, "", BAD_DATE },
        { L"/m new.txt /d 01/01/9999", 1, "", NOT_FOUND },
        { L"/m new.txt /d -01/01/9999", 0, "\r\n\"new.txt\"\r\n", "" },
        { L"/m new.txt /d 00001/01/2020", 1, "", BAD_DATE },
        { L"/m new.txt /d 001/01/2020", 1, "", BAD_DATE },
        { L"/m new.txt /d 01/001/2020", 1, "", BAD_DATE },
        { L"/m new.txt /d 01/01/02020", 1, "", BAD_DATE },
        { L"/m new.txt /d 1/1/20", 1, "", BAD_DATE },
        { L"/m new.txt /d 1/1/2020", 0, "\r\n\"new.txt\"\r\n", "" },
    };
    WCHAR Folder[MAX_PATH];

    if (!CreateTestFolder(Folder))
        return;
    CreateTestFile(Folder, L"new.txt", "new\r\n");
    CreateTestFile(Folder, L"old.txt", "old\r\n");
    EnterTestFolder(Folder);
    SetAge(L"old.txt", 10);
    CheckTool(L"forfiles", RelativeTests, ARRAYSIZE(RelativeTests));
    if (GetUserDefaultLCID() == MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT))
        CheckTool(L"forfiles", CalendarTests, ARRAYSIZE(CalendarTests));
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
