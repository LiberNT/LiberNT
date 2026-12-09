/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for setting the date with the date command of cmd.exe
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <strsafe.h>

static DWORD
RunCommand(HANDLE Token, PCSTR Command, PCSTR Arguments, PSTR Output, DWORD cbOutput)
{
    CHAR CommandLine[MAX_PATH];
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Read, Write;
    DWORD Length = 0, Chunk, ExitCode = 0xdeadbeef;

    Output[0] = ANSI_NULL;
    StringCchPrintfA(CommandLine, _countof(CommandLine), "cmd.exe /c %s %s", Command, Arguments);
    if (!CreatePipe(&Read, &Write, &Attributes, 0))
        return ExitCode;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &Attributes, OPEN_EXISTING, 0, NULL);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!(Token ? CreateProcessAsUserA(Token, NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process)
               : CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process)))
    {
        ok(FALSE, "CreateProcessA failed with %lu\n", GetLastError());
        CloseHandle(Startup.hStdInput);
        CloseHandle(Write);
        CloseHandle(Read);
        return ExitCode;
    }
    CloseHandle(Write);
    CloseHandle(Startup.hStdInput);
    while (Length < cbOutput - 1 && ReadFile(Read, Output + Length, cbOutput - 1 - Length, &Chunk, NULL) && Chunk)
        Length += Chunk;
    Output[Length] = ANSI_NULL;
    CloseHandle(Read);
    ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "%s %s did not exit\n", Command, Arguments);
    GetExitCodeProcess(Process.hProcess, &ExitCode);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return ExitCode;
}

static DWORD
RunDate(HANDLE Token, PCSTR Arguments, PSTR Output, DWORD cbOutput)
{
    return RunCommand(Token, "date", Arguments, Output, cbOutput);
}

static BOOL
CanSetTime(VOID)
{
    HANDLE Token;
    TOKEN_PRIVILEGES Privileges = { 1 };
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    LookupPrivilegeValueW(NULL, L"SeSystemtimePrivilege", &Privileges.Privileges[0].Luid);
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Result = AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Result;
}

static VOID
MakeDate(PSTR Buffer, size_t cchBuffer, PCSTR Year, PCSTR Month, PCSTR Day, CHAR Sep1, CHAR Sep2, PCSTR Tail)
{
    CHAR Format[80];
    PCSTR Field[3];
    int Count = 0;
    PCSTR p;

    GetLocaleInfoA(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Format, sizeof(Format));
    for (p = Format; *p && Count < 3; p++)
    {
        if (p != Format && p[-1] == *p)
            continue;
        if (*p == 'y')
            Field[Count++] = Year;
        else if (*p == 'M')
            Field[Count++] = Month;
        else if (*p == 'd')
            Field[Count++] = Day;
    }
    ok(Count == 3, "Unexpected short date format '%s'\n", Format);
    if (Count == 3)
        StringCchPrintfA(Buffer, cchBuffer, "%s%c%s%c%s%s", Field[0], Sep1, Field[1], Sep2, Field[2], Tail);
    else
        Buffer[0] = ANSI_NULL;
}

static VOID
CheckSet(PCSTR Year, PCSTR Month, PCSTR Day, CHAR Sep1, CHAR Sep2, PCSTR Tail, WORD wYear, WORD wMonth, WORD wDay)
{
    CHAR Arguments[64], Output[512];
    SYSTEMTIME Now;
    DWORD ExitCode;

    MakeDate(Arguments, _countof(Arguments), Year, Month, Day, Sep1, Sep2, Tail);
    ExitCode = RunDate(NULL, Arguments, Output, sizeof(Output));
    GetLocalTime(&Now);
    ok(ExitCode == 0, "date %s: exit code %lu, output '%s'\n", Arguments, ExitCode, Output);
    ok(!Output[0], "date %s: output '%s'\n", Arguments, Output);
    ok(Now.wYear == wYear && Now.wMonth == wMonth && Now.wDay == wDay,
       "date %s: now %04u-%02u-%02u\n", Arguments, Now.wYear, Now.wMonth, Now.wDay);
}

static VOID
CheckRejectedText(HANDLE Token, PCSTR Arguments)
{
    CHAR Output[512];
    SYSTEMTIME Before, After;
    DWORD ExitCode;

    GetLocalTime(&Before);
    ExitCode = RunDate(Token, Arguments, Output, sizeof(Output));
    GetLocalTime(&After);
    ok(ExitCode == 1, "date %s: exit code %lu\n", Arguments, ExitCode);
    ok(Output[0] != ANSI_NULL, "date %s: no output\n", Arguments);
    ok(After.wYear == Before.wYear && After.wMonth == Before.wMonth,
       "date %s changed the date to %04u-%02u-%02u\n", Arguments, After.wYear, After.wMonth, After.wDay);
}

static VOID
CheckRejected(PCSTR Year, PCSTR Month, PCSTR Day, CHAR Sep1, CHAR Sep2, PCSTR Tail)
{
    CHAR Arguments[64];

    MakeDate(Arguments, _countof(Arguments), Year, Month, Day, Sep1, Sep2, Tail);
    CheckRejectedText(NULL, Arguments);
}

typedef enum _DISPLAY_LANGUAGE
{
    DisplayOther,
    DisplayEnglish,
    DisplayJapanese
} DISPLAY_LANGUAGE;

static DISPLAY_LANGUAGE
GetDisplayLanguage(VOID)
{
    switch (PRIMARYLANGID(GetUserDefaultUILanguage()))
    {
        case LANG_ENGLISH:
            return DisplayEnglish;
        case LANG_JAPANESE:
            return DisplayJapanese;
        default:
            return DisplayOther;
    }
}

static VOID
ToConsoleText(PCWSTR Text, PSTR Buffer, int cbBuffer)
{
    UINT CodePage = GetConsoleOutputCP();

    if (!WideCharToMultiByte(CodePage ? CodePage : CP_OEMCP, 0, Text, -1, Buffer, cbBuffer, NULL, NULL))
        Buffer[0] = ANSI_NULL;
}

static VOID
CheckDisplay(PCWSTR Format, PCSTR Date, BOOL Weekday, PCSTR Order)
{
    static const PCWSTR EnglishParts[] = { L"yy", L"mm", L"dd" };
    static const PCWSTR JapaneseParts[] = { L"\x5e74", L"\x6708", L"\x65e5" };
    DISPLAY_LANGUAGE Language = GetDisplayLanguage();
    SYSTEMTIME Now;
    CHAR Day[32], Shown[128], Alternate[128], Expected[512], Output[512];
    WCHAR Prompt[256];
    PCWSTR const *Parts;
    int Field;

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Format), "SetLocaleInfoW(%ls) failed with %lu\n", Format, GetLastError());
    GetLocalTime(&Now);
    GetDateFormatA(LOCALE_USER_DEFAULT, 0, &Now, "ddd", Day, sizeof(Day));

    StringCchCopyA(Shown, _countof(Shown), Date);
    Alternate[0] = ANSI_NULL;
    if (Weekday)
    {
        if (Language == DisplayJapanese)
            StringCchPrintfA(Shown, _countof(Shown), "%s %s", Date, Day);
        else
            StringCchPrintfA(Shown, _countof(Shown), "%s %s", Day, Date);
        if (Language == DisplayOther)
            StringCchPrintfA(Alternate, _countof(Alternate), "%s %s", Date, Day);
    }

    RunCommand(NULL, "date", "/t", Output, sizeof(Output));
    StringCchPrintfA(Expected, _countof(Expected), "%s \r\n", Shown);
    if (Alternate[0] && strcmp(Output, Expected))
        StringCchPrintfA(Expected, _countof(Expected), "%s \r\n", Alternate);
    ok(!strcmp(Output, Expected), "%ls: date /t printed '%s', expected '%s'\n", Format, Output, Expected);

    RunCommand(NULL, "echo", "[%date%]", Output, sizeof(Output));
    StringCchPrintfA(Expected, _countof(Expected), "[%s]\r\n", Shown);
    if (Alternate[0] && strcmp(Output, Expected))
        StringCchPrintfA(Expected, _countof(Expected), "[%s]\r\n", Alternate);
    ok(!strcmp(Output, Expected), "%ls: %%date%% is '%s', expected '%s'\n", Format, Output, Expected);

    RunCommand(NULL, "date", "", Output, sizeof(Output));
    if (Language == DisplayOther)
    {
        StringCchPrintfA(Expected, _countof(Expected), "%s \r\n", Shown);
        ok(strstr(Output, Expected) != NULL || (Alternate[0] && strstr(Output, Alternate)),
           "%ls: date printed '%s'\n", Format, Output);
        return;
    }

    Parts = (Language == DisplayJapanese) ? JapaneseParts : EnglishParts;
    StringCchCopyW(Prompt, _countof(Prompt), (Language == DisplayJapanese) ? L"\x73fe\x5728\x306e\x65e5\x4ed8: " : L"The current date is: ");
    ToConsoleText(Prompt, Expected, sizeof(Expected));
    StringCchCatA(Expected, _countof(Expected), Shown);
    StringCchCopyW(Prompt, _countof(Prompt), (Language == DisplayJapanese) ?
                   L" \r\n\x65b0\x3057\x3044\x65e5\x4ed8\x3092\x5165\x529b\x3057\x3066\x304f\x3060\x3055\x3044: (" :
                   L" \r\nEnter the new date: (");
    for (Field = 0; Field < 3; Field++)
    {
        int Index = (Order[Field] == 'y') ? 0 : (Order[Field] == 'M') ? 1 : 2;

        if (Field)
            StringCchCatW(Prompt, _countof(Prompt), L"-");
        StringCchCatW(Prompt, _countof(Prompt), Parts[Index]);
    }
    StringCchCatW(Prompt, _countof(Prompt), L") ");
    ToConsoleText(Prompt, Expected + strlen(Expected), (int)(sizeof(Expected) - strlen(Expected)));
    ok(!strcmp(Output, Expected), "%ls: date printed '%s', expected '%s'\n", Format, Output, Expected);
}

static VOID
Test_Display(VOID)
{
    WCHAR Saved[80];
    CHAR Month[32], Day[32], Date[64];
    SYSTEMTIME Now;

    ok(GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Saved, _countof(Saved)) != 0,
       "GetLocaleInfoW failed with %lu\n", GetLastError());
    GetLocalTime(&Now);
    Now.wYear = 2027;
    Now.wMonth = 3;
    Now.wDay = 4;
    ok(SetLocalTime(&Now), "SetLocalTime failed with %lu\n", GetLastError());
    GetLocalTime(&Now);
    ok(Now.wDayOfWeek == 4, "2027-03-04 is day %u\n", Now.wDayOfWeek);
    GetDateFormatA(LOCALE_USER_DEFAULT, 0, &Now, "MMM", Month, sizeof(Month));
    GetDateFormatA(LOCALE_USER_DEFAULT, 0, &Now, "ddd", Day, sizeof(Day));

    CheckDisplay(L"M/d/yyyy", "03/04/2027", TRUE, "Mdy");
    CheckDisplay(L"dd/MM/yyyy", "04/03/2027", FALSE, "dMy");
    CheckDisplay(L"d.M.yy", "04.03.27", TRUE, "dMy");
    CheckDisplay(L"yyyy/M/d", "2027/03/04", TRUE, "yMd");
    CheckDisplay(L"dd/M/yyyy", "04/03/2027", FALSE, "dMy");
    CheckDisplay(L"yyyy-MM-dd", "2027-03-04", FALSE, "yMd");
    CheckDisplay(L"d/MM/yyyy", "04/03/2027", TRUE, "dMy");
    CheckDisplay(L"yyyy'x'M'y'd", "2027x03y04", TRUE, "yMd");
    StringCchPrintfA(Date, _countof(Date), "%s, 04 %s 2027", Day, Month);
    CheckDisplay(L"dddd, d MMMM yyyy", Date, FALSE, "dMy");
    StringCchPrintfA(Date, _countof(Date), "04 %s 2027", Month);
    CheckDisplay(L"d MMMM yyyy", Date, TRUE, "dMy");
    StringCchPrintfA(Date, _countof(Date), "%s 04/03/2027", Day);
    CheckDisplay(L"ddd dd/MM/yyyy", Date, FALSE, "dMy");
    StringCchPrintfA(Date, _countof(Date), "04-%s-27", Month);
    CheckDisplay(L"dd-MMM-yy", Date, FALSE, "dMy");

    ok(SetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SSHORTDATE, Saved), "SetLocaleInfoW failed with %lu\n", GetLastError());
}

START_TEST(date)
{
    SYSTEMTIME Saved, Now;
    ULONGLONG Start;
    CHAR Arguments[64];

    if (!CanSetTime())
    {
        skip("The system time privilege is not held\n");
        return;
    }
    GetLocalTime(&Saved);
    Start = GetTickCount64();

    CheckSet("2027", "03", "04", '/', '/', "", 2027, 3, 4);
    CheckSet("2028", "1", "2", '/', '/', "", 2028, 1, 2);
    CheckSet("29", "5", "6", '/', '/', "", 2029, 5, 6);
    CheckSet("99", "5", "6", '/', '/', "", 1999, 5, 6);
    CheckSet("79", "1", "1", '/', '/', "", 2079, 1, 1);
    CheckSet("80", "1", "1", '/', '/', "", 1980, 1, 1);
    CheckSet("00", "1", "1", '/', '/', "", 2000, 1, 1);
    CheckSet("2030", "07", "08", '-', '-', "", 2030, 7, 8);
    CheckSet("2031", "09", "10", '.', '.', "", 2031, 9, 10);
    CheckSet("2032", "5", "6", '-', '/', "", 2032, 5, 6);
    CheckSet("2033", "5", "6", '/', '.', "", 2033, 5, 6);
    CheckSet("2034", "3", "4", '/', '/', " x", 2034, 3, 4);
    CheckSet("2035", "3", "4", '/', '/', "/05", 2035, 3, 4);
    CheckSet("2036", "02", "29", '/', '/', "", 2036, 2, 29);
    CheckSet("2099", "12", "31", '/', '/', "", 2099, 12, 31);
    CheckSet("2108", "01", "01", '/', '/', "", 2108, 1, 1);
    CheckRejectedText(NULL, "abc");
    CheckRejectedText(NULL, "2033/4");
    CheckRejected("1979", "01", "01", '/', '/', "");
    CheckRejected("1", "1", "1", '/', '/', "");
    CheckRejected("100", "1", "1", '/', '/', "");
    CheckRejected("20270", "1", "1", '/', '/', "");
    CheckRejected("2027", "003", "04", '/', '/', "");
    CheckRejected("2027", "03", "004", '/', '/', "");
    CheckRejected("2027", "13", "01", '/', '/', "");
    CheckRejected("2027", "0", "1", '/', '/', "");
    CheckRejected("2027", "1", "0", '/', '/', "");
    CheckRejected("2027", "02", "30", '/', '/', "");
    CheckRejected("2029", "2", "29", '/', '/', "");
    CheckRejected("2027", "5", "6", '/', '/', "x");
    CheckRejected("2027", "5", "6", ' ', ' ', "");
    MakeDate(Arguments, _countof(Arguments), "2027", "5", "6", '/', '/', "");
    {
        PSTR First = strchr(Arguments, '/');

        if (First && strchr(First + 1, '/'))
            memmove(First + 1, strchr(First + 1, '/'), strlen(strchr(First + 1, '/')) + 1);
    }
    CheckRejectedText(NULL, Arguments);
    CheckSet("2038", "5", "6", '/', '/', "  ", 2038, 5, 6);
    Test_Display();

    {
        HANDLE Token, Restricted = NULL;

        if (OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &Token))
        {
            CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Restricted);
            CloseHandle(Token);
        }
        ok(Restricted != NULL, "CreateRestrictedToken failed with %lu\n", GetLastError());
        if (Restricted)
        {
            MakeDate(Arguments, _countof(Arguments), "2039", "3", "4", '/', '/', "");
            CheckRejectedText(Restricted, Arguments);
            CloseHandle(Restricted);
        }
    }

    {
        FILETIME File;
        ULARGE_INTEGER Value;

        SystemTimeToFileTime(&Saved, &File);
        Value.LowPart = File.dwLowDateTime;
        Value.HighPart = File.dwHighDateTime;
        Value.QuadPart += (GetTickCount64() - Start) * 10000;
        File.dwLowDateTime = Value.LowPart;
        File.dwHighDateTime = Value.HighPart;
        FileTimeToSystemTime(&File, &Now);
        ok(SetLocalTime(&Now), "SetLocalTime failed with %lu\n", GetLastError());
    }
}
