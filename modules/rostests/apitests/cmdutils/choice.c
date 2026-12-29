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

static VOID
CheckChoiceValues(const TOOL_TEST *Tests, ULONG Count)
{
    ULONG Index;
    DWORD Result;
    size_t Length;

    for (Index = 0; Index < Count; ++Index)
    {
        Result = RunTool(L"choice", Tests[Index].Arguments, NULL);
        ok(Result == Tests[Index].Result, "case %lu returned %lu, expected %lu\n", Index, Result, Tests[Index].Result);
        if (!IsEnglish())
            continue;
        Length = strlen(Tests[Index].Output);
        ok(OutputLength == Length && !memcmp(Output, Tests[Index].Output, Length),
           "case %lu wrote '%s', expected '%s'\n", Index, Output, Tests[Index].Output);
        ok(!strcmp(Errors, Tests[Index].Errors), "case %lu reported '%s', expected '%s'\n",
           Index, Errors, Tests[Index].Errors);
    }
}

START_TEST(choice_pipe_input)
{
    static const char NoInput[] = "\r\nERROR: The file is either empty or does not contain the valid choices.\r\n";
    static const REDIRECT_TEST Tests[] =
    {
        { L"/T 1 /D N", "", 0, 255, "[Y,N]?", 2, "[Y,N]?N\r\n", NoInput },
        { L"/T 1 /D N", "x", 1, 255, "[Y,N]?", 2, "[Y,N]?N\r\n", NoInput },
        { L"/T 1 /D N", "xy", 2, 1, "[Y,N]?Y\r\n", 1, "[Y,N]?Y\r\n" },
        { L"/T 1 /D N", "n", 1, 2, "[Y,N]?N\r\n", 2, "[Y,N]?N\r\n" },
        { L"/T 0 /D N", "y", 1, 2, "[Y,N]?N\r\n", 2, "[Y,N]?N\r\n" },
        { L"/T 0 /D N", "", 0, 2, "[Y,N]?N\r\n", 2, "[Y,N]?N\r\n" },
        { L"/C abc /N", "xc", 2, 3, "C\r\n", 3, "C\r\n" },
    };

    CheckRedirectedInput(L"choice", Tests, ARRAYSIZE(Tests));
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
        { L"/T \" 0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \" \t+0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x00a0" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x2003" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\v0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\f0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\r0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\n0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x0085" L"0\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"\x1680" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x2009" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x2028" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x2029" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x202f" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x3000" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\xfeff" L"0\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \" \x00a0" L"0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\t\v0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\x00a0" L"+0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"\v-0\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \"0\v\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0\n\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0\f\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \"0\r\" /D Y", 255, "", "ERROR: The timeout factor is invalid.\r\n" },
        { L"/T \" \t0 \t\" /D Y", 1, "[Y,N]?Y\r\n", "" },
        { L"/T \" \t-0 \t\" /D Y", 1, "[Y,N]?Y\r\n", "" },
    };

    CheckChoiceValues(Tests, ARRAYSIZE(Tests));
}

START_TEST(choice_extended_keys)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/C \"A\x007e\" /T 0 /D A", 255, "", BAD_CHARACTER },
        { L"/C \"A\x007f\" /T 0 /D A", 1, "[A,\x7f]?A\r\n", "" },
        { L"/C \"A\x0080\" /T 0 /D A", 1, "[A,?]?A\r\n", "" },
        { L"/C \"A\x0085\" /T 0 /D A", 1, "[A,?]?A\r\n", "" },
        { L"/C \"A\x009f\" /T 0 /D A", 1, "[A,?]?A\r\n", "" },
        { L"/C \"A\x00a0\" /T 0 /D A", 255, "", BAD_CHARACTER },
        { L"/C \"A\x00a1\" /T 0 /D A", 1, "[A,\xad]?A\r\n", "" },
        { L"/C \"A\x00e9\" /T 0 /D A", 1, "[A,\x82]?A\r\n", "" },
        { L"/C \"A\x00fe\" /T 0 /D A", 1, "[A,_]?A\r\n", "" },
        { L"/C \"A\x00ff\" /T 0 /D A", 1, "[A,\x98]?A\r\n", "" },
        { L"/C \"A\x1680\" /T 0 /D A", 1, "[A,?]?A\r\n", "" },
        { L"/C \"A\x2003\" /T 0 /D A", 1, "[A, ]?A\r\n", "" },
        { L"/C \"A\x2500\" /T 0 /D A", 1, "[A,\xc4]?A\r\n", "" },
        { L"/C \"A\x25a0\" /T 0 /D A", 1, "[A,\xfe]?A\r\n", "" },
        { L"/C \"A\x4e2d\" /T 0 /D A", 1, "[A,?]?A\r\n", "" },
        { L"/C \"A\x00e9\" /T 0 /D \x00e9", 2, "[A,\x82]?\x82\r\n", "" },
        { L"/C \"A\x00e9\" /T 0 /D \x00c9", 255, "",
          "ERROR: Invalid syntax. Default choice is not found in the specified choices.\r\n" HINT },
        { L"/C \"A\x00e9\" /CS /T 0 /D \x00e9", 2, "[A,\x82]?\x82\r\n", "" },
        { L"/C \"A\x00e9\" /CS /T 0 /D \x00c9", 255, "",
          "ERROR: Invalid syntax. Default choice is not found in the specified choices.\r\n" HINT },
        { L"/C \"\x00e9\x00c9\" /T 0 /D \x00e9", 1, "[\x82,\x90]?\x82\r\n", "" },
        { L"/C \"\x00e9\x00c9\" /CS /T 0 /D \x00c9", 2, "[\x82,\x90]?\x90\r\n", "" },
        { L"/C \"A\x00e9\x00e9\" /T 0 /D A", 255, "", "ERROR: Duplicate choices are not allowed.\r\n" },
        { L"/C \"A\x00e6\" /T 0 /D \x00e6", 2, "[A,\x91]?\x91\r\n", "" },
        { L"/C \"A\x03b1\" /T 0 /D \x03b1", 2, "[A,\xe0]?\xe0\r\n", "" },
        { L"/C \"A\x03b1\" /T 0 /D \x0391", 255, "",
          "ERROR: Invalid syntax. Default choice is not found in the specified choices.\r\n" HINT },
        { L"/C \"A\x017f\" /T 0 /D S", 255, "",
          "ERROR: Invalid syntax. Default choice is not found in the specified choices.\r\n" HINT },
        { L"/C AY /T 0 /D y", 2, "[A,Y]?Y\r\n", "" },
        { L"/C AY /CS /T 0 /D y", 255, "",
          "ERROR: Invalid syntax. Default choice is not found in the specified choices.\r\n" HINT },
    };

    if (GetOEMCP() != 437)
    {
        skip("Extended choice output requires OEM code page 437\n");
        return;
    }

    CheckChoiceValues(Tests, ARRAYSIZE(Tests));
}
