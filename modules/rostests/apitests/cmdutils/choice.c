/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the choice command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define HINT "Type \"CHOICE /?\" for usage.\r\n"
#define BAD_CHARACTER "ERROR: Invalid choice. The valid choice characters are: a-z, A-Z, 0-9 and ASCII values of 128 to 254.\r\n"

START_TEST(choice)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/T 0 /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T 0 /D n", 2, "[Y,N]?N\r\n", "" },
        { L"/T 1 /D N", 2, "[Y,N]?N\r\n", "" },
        { L"/T \" 0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T:0 /D:Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/C abc /T 0 /D B", 2, "[A,B,C]?B\r\n", "" },
        { L"/C abC /CS /T 0 /D C", 3, "[a,b,C]?C\r\n", "" },
        { L"/C aA /CS /T 0 /D A", 2, "[a,A]?A\r\n", "" },
        { L"/C 019 /T 0 /D 9 /N", 3, "9\r\n", "" },
        { L"/M \"Go on\" /T 0 /D Y", 1, "Go on [Y,N]?Y\r\n", "" },
        { L"/M \"Go on\" /N /T 0 /D Y", 1, "Go on Y\r\n", "" },
        { L"/M \"\" /T 0 /D Y", 1, " [Y,N]?Y\r\n", "" },
        { L"/T 0 /D Y /M /x", 1, "/x [Y,N]?Y\r\n", "" },
        { L"/C \"\"", 255, "", "ERROR: List of choices cannot be empty.\r\n" },
        { L"/C aba", 255, "", "ERROR: Duplicate choices are not allowed.\r\n" },
        { L"/C aA", 255, "", "ERROR: Duplicate choices are not allowed.\r\n" },
        { L"/C a-b", 255, "", BAD_CHARACTER },
        { L"/T 0 /D Y /C -x", 255, "", BAD_CHARACTER },
        { L"/T 5", 255, "", "ERROR: Invalid syntax. /T can be specified only when /D is specified.\r\n" HINT },
        { L"/T \"\"", 255, "", "ERROR: Invalid syntax. /T can be specified only when /D is specified.\r\n" HINT },
        { L"/D Y", 255, "", "ERROR: Invalid syntax. /D can only be specified when /T is specified.\r\n" HINT },
        { L"/T 10000 /D Y", 255, "", "ERROR: Invalid syntax. Valid range for /T is 0 - 9999.\r\n" HINT },
        { L"/T -1 /D Y", 255, "", "ERROR: Invalid syntax. Valid range for /T is 0 - 9999.\r\n" HINT },
        { L"/T abc /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T 1x /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T 9999999999 /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T 0 /D YN", 255, "", "ERROR: Invalid syntax. /D only accepts single character.\r\n" HINT },
        { L"/T 0 /D \"\"", 255, "", "ERROR: The default choice cannot be empty.\r\n" },
        { L"/T 0 /D X", 255, "", "ERROR: Invalid syntax. Default choice is not found in the specified choices.\r\n" HINT },
        { L"/C", 255, "", "ERROR: Invalid syntax. Value expected for '/C'.\r\n" HINT },
        { L"-c", 255, "", "ERROR: Invalid syntax. Value expected for '-c'.\r\n" HINT },
        { L"/n /N", 255, "", "ERROR: Invalid syntax. '/N' option is not allowed more than '1' time(s).\r\n" HINT },
        { L"/T 0 /D Y /n:1", 255, "", "ERROR: Invalid syntax. Value cannot be specified with '/n' option.\r\n" HINT },
        { L"/Zz", 255, "", "ERROR: Invalid argument/option - '/Zz'.\r\n" HINT },
        { L"/? x", 255, "", "ERROR: Invalid argument/option - 'x'.\r\n" HINT },
        { L"/T 0 /D Y /?", 255, "", "ERROR: Invalid syntax.\r\n" HINT },
    };
    static const struct
    {
        PCWSTR Arguments;
        PCSTR Input;
        DWORD Result;
        PCSTR Output;
        PCSTR Errors;
    } Keys[] =
    {
        { L"", "y", 1, "[Y,N]?Y\r\n", "" },
        { L"", "xn", 2, "[Y,N]?N\r\n", "" },
        { L"/CS", "yN\r\n", 2, "[Y,N]?N\r\n", "" },
        { L"/C abc /N", "\r\nc", 3, "C\r\n", "" },
        { L"", "x", 255, "[Y,N]?", "\r\nERROR: The file is either empty or does not contain the valid choices.\r\n" },
        { L"", "", 255, "[Y,N]?", "\r\nERROR: The file is either empty or does not contain the valid choices.\r\n" },
    };
    static const struct
    {
        PCWSTR Arguments;
        PCWSTR EarlyKeys;
        PCWSTR Keys;
        DWORD Result;
        PCSTR Output;
    } Console[] =
    {
        { L"/T 30 /D Y", L"", L"n", 2, "[Y,N]?N\r\n" },
        { L"/T 30 /D y /CS /C yY", L"", L"Y", 2, "[y,Y]?Y\r\n" },
        { L"/T 1 /D N", L"", L"x", 2, "[Y,N]?N\r\n" },
        { L"/T 1 /D N", L"", L"", 2, "[Y,N]?N\r\n" },
        { L"/T 30 /D Y", L"y", L"n", 2, "[Y,N]?N\r\n" },
    };
    DWORD Result;
    ULONG Index;

    CheckTool(L"choice", Tests, ARRAYSIZE(Tests));
    for (Index = 0; Index < ARRAYSIZE(Keys); ++Index)
    {
        Result = RunTool(L"choice", Keys[Index].Arguments, Keys[Index].Input);
        ok(Result == Keys[Index].Result, "keys %lu returned %ld\n", Index, Result);
        ok(!strcmp(Output, Keys[Index].Output), "keys %lu wrote '%s'\n", Index, Output);
        if (IsEnglish())
            ok(!strcmp(Errors, Keys[Index].Errors), "keys %lu reported '%s'\n", Index, Errors);
    }

    for (Index = 0; Index < ARRAYSIZE(Console); ++Index)
    {
        if (!RunToolWithKeys(L"choice", Console[Index].Arguments, Console[Index].EarlyKeys, Console[Index].Keys, &Result))
        {
            skip("there is no console\n");
            break;
        }
        ok(Result == Console[Index].Result, "console %lu returned %ld\n", Index, Result);
        ok(!strcmp(Output, Console[Index].Output), "console %lu wrote '%s'\n", Index, Output);
        ok(!Errors[0], "console %lu reported '%s'\n", Index, Errors);
    }

    Result = RunTool(L"choice", L"/?", NULL);
    ok(Result == 0, "got %ld\n", Result);
    ok(!strncmp(Output, "\r\nCHOICE [/C ", 13), "got '%.40s'\n", Output);
    ok(!Errors[0], "got '%s'\n", Errors);
}

START_TEST(choice_timeout_values)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/T 0 /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T +0 /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T -0 /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"0 \" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \" 0 \" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\t0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"0 \t\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"-0 \" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T 0000000000000000000000 /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\" /D Y", 255, "", "ERROR: The timeout factor cannot be empty.\r\n" },
        { L"/T \" \" /D Y", 255, "", "ERROR: The timeout factor cannot be empty.\r\n" },
        { L"/T \"\t\" /D Y", 255, "", "ERROR: The timeout factor cannot be empty.\r\n" },
        { L"/T \"  \t \" /D Y", 255, "", "ERROR: The timeout factor cannot be empty.\r\n" },
        { L"/T 0x0 /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"+ 0\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0 x\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0\t0\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"\x00a0\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0\x00a0\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"\x2003\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0\x2003\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T -1 /D Y", 255, "", "ERROR: Invalid syntax. Valid range for /T is 0 - 9999.\r\n" HINT },
        { L"/T 10000 /D Y", 255, "", "ERROR: Invalid syntax. Valid range for /T is 0 - 9999.\r\n" HINT },
        { L"/T \"\"", 255, "", "ERROR: Invalid syntax. /T can be specified only when /D is specified.\r\n" HINT },
    };

    CheckTool(L"choice", Tests, ARRAYSIZE(Tests));
}
