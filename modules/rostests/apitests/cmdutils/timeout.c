/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the timeout command without a console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

#define REDIRECTED "ERROR: Input redirection is not supported, exiting the process immediately.\r\n"
#define USAGE_HINT "Type \"TIMEOUT /?\" for usage.\r\n"
#define INVALID_SYNTAX "ERROR: Invalid syntax.\r\n" USAGE_HINT
#define OUT_OF_RANGE "ERROR: Invalid value for timeout (/T) specified. Valid range is -1 to 99999.\r\n"
#define DEFAULT_TWICE "ERROR: Invalid syntax. Default option is not allowed more than '1' time(s).\r\n" USAGE_HINT
#define T_TWICE "ERROR: Invalid syntax. '/t' option is not allowed more than '1' time(s).\r\n" USAGE_HINT
#define NOBREAK_TWICE "ERROR: Invalid syntax. '/nobreak' option is not allowed more than '1' time(s).\r\n" USAGE_HINT
static CHAR Shown[2][8192];

static PCSTR
Visible(ULONG Slot, PCSTR Text)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0;

    for (; *Text && Used + 5 < sizeof(Shown[Slot]); ++Text)
    {
        UCHAR Character = (UCHAR)*Text;

        if (Character == '\r')
            Used += sprintf(Target + Used, "\\r");
        else if (Character == '\n')
            Used += sprintf(Target + Used, "\\n");
        else if (Character < 0x20 || Character >= 0x7F)
            Used += sprintf(Target + Used, "\\x%02x", Character);
        else
            Target[Used++] = (CHAR)Character;
    }
    Target[Used] = 0;
    return Target;
}

static VOID
CheckHelp(PCWSTR Arguments)
{
    static const PCSTR Switches[] = { "/T", "/NOBREAK", "/?" };
    BOOL Found[ARRAYSIZE(Switches)] = { FALSE };
    PSTR Line;
    PCSTR Option;
    SIZE_T Length;
    ULONG Index;
    DWORD Result;

    Result = RunTool(L"timeout", Arguments, NULL);
    ok(Result == 0, "%ls returned %lu\n", Arguments, Result);
    ok(Output[0] != 0, "%ls wrote nothing\n", Arguments);
    ok(!Errors[0], "%ls reported '%s'\n", Arguments, Visible(0, Errors));
    if (!IsEnglish())
        return;

    /* An entry starts with its switch; the usage line and the examples start otherwise */
    for (Line = strtok(Output, "\r\n"); Line; Line = strtok(NULL, "\r\n"))
    {
        Option = Line + strspn(Line, " ");
        if (*Option != '/')
            continue;
        Length = strcspn(Option, " ");
        for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
        {
            if (Length == strlen(Switches[Index]) && !_strnicmp(Option, Switches[Index], Length))
            {
                Found[Index] = TRUE;
                break;
            }
        }
        ok(Index < ARRAYSIZE(Switches), "%ls documents the unknown switch '%.*s'\n", Arguments, (int)Length, Option);
    }
    for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
        ok(Found[Index], "%ls does not document %s\n", Arguments, Switches[Index]);
}

START_TEST(timeout)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/t 5", 1, "", REDIRECTED },
        { L"/T 5", 1, "", REDIRECTED },
        { L"/t 0", 1, "", REDIRECTED },
        { L"/t -1", 1, "", REDIRECTED },
        { L"/t 99999", 1, "", REDIRECTED },
        { L"/t 5 /nobreak", 1, "", REDIRECTED },
        { L"/nobreak /t 5", 1, "", REDIRECTED },
        { L"/t -1 /nobreak", 1, "", REDIRECTED },
        { L"/NOBREAK /T 5", 1, "", REDIRECTED },
        { L"/nobreak 5", 1, "", REDIRECTED },
        { L"/t 5 -nobreak", 1, "", REDIRECTED },
        { L"5", 1, "", REDIRECTED },
        { L"-1", 1, "", REDIRECTED },
        { L"-t 5", 1, "", REDIRECTED },
        { L"/t:5", 1, "", REDIRECTED },
        { L"/t +5", 1, "", REDIRECTED },
        { L"/t 05", 1, "", REDIRECTED },
        { L"/t \" 5\"", 1, "", REDIRECTED },
        { L"/t -0", 1, "", REDIRECTED },
        { L"", 1, "", INVALID_SYNTAX },
        { L"/nobreak", 1, "", INVALID_SYNTAX },
        { L"/t 5 /?", 1, "", INVALID_SYNTAX },
        { L"/? /t 5", 1, "", INVALID_SYNTAX },
        { L"/t", 1, "", "ERROR: Invalid syntax. Value expected for '/t'.\r\n" USAGE_HINT },
        { L"/T", 1, "", "ERROR: Invalid syntax. Value expected for '/T'.\r\n" USAGE_HINT },
        { L"/t 5 /t", 1, "", "ERROR: Invalid syntax. Value expected for '/t'.\r\n" USAGE_HINT },
        { L"/t5", 1, "", OUT_OF_RANGE },
        { L"/x", 1, "", OUT_OF_RANGE },
        { L"/?x", 1, "", OUT_OF_RANGE },
        { L"abc", 1, "", OUT_OF_RANGE },
        { L"/t 100000", 1, "", OUT_OF_RANGE },
        { L"/t -2", 1, "", OUT_OF_RANGE },
        { L"/t abc", 1, "", OUT_OF_RANGE },
        { L"/t 5x", 1, "", OUT_OF_RANGE },
        { L"/t 0x10", 1, "", OUT_OF_RANGE },
        { L"/t 1e2", 1, "", OUT_OF_RANGE },
        { L"/t 2147483648", 1, "", OUT_OF_RANGE },
        { L"/t 4294967301", 1, "", OUT_OF_RANGE },
        { L"\"\"", 1, "", "ERROR: Value for default option cannot be empty.\r\n" USAGE_HINT },
        { L"/t \"\"", 1, "", "ERROR: Value for '/t' option cannot be empty.\r\n" USAGE_HINT },
        { L"/t 5 /x", 1, "", DEFAULT_TWICE },
        { L"/t 5 6", 1, "", DEFAULT_TWICE },
        { L"5 6", 1, "", DEFAULT_TWICE },
        { L"/no 5", 1, "", DEFAULT_TWICE },
        { L"/nobreakx 5", 1, "", DEFAULT_TWICE },
        { L"/t 5 /t 6", 1, "", T_TWICE },
        { L"/nobreak /nobreak /t 5", 1, "", NOBREAK_TWICE },
        { L"/t 5 /nobreak /nobreak", 1, "", NOBREAK_TWICE },
        { L"/? /?", 1, "", "ERROR: Invalid syntax. '/?' option is not allowed more than '1' time(s).\r\n" USAGE_HINT },
        { L"-t", 1, "", "ERROR: Invalid syntax. Value expected for '-t'.\r\n" USAGE_HINT },
        { L"/t 5 /T 6", 1, "", "ERROR: Invalid syntax. '/T' option is not allowed more than '1' time(s).\r\n" USAGE_HINT },
        { L"5 /t 6", 1, "", T_TWICE },
        { L"/t abc /t 5", 1, "", T_TWICE },
        { L"/t abc /x", 1, "", DEFAULT_TWICE },
        { L"/t:", 1, "", "ERROR: Value for '/t' option cannot be empty.\r\n" USAGE_HINT },
        { L"/nobreak:x /t 5", 1, "", "ERROR: Invalid syntax. Value cannot be specified with '/nobreak' option.\r\n" USAGE_HINT },
        { L"/t 1 2 3", 1, "", DEFAULT_TWICE },
        { L"/NOBREAK /nobreak /t 5", 1, "", NOBREAK_TWICE },
        { L"-? /?", 1, "", "ERROR: Invalid syntax. '/?' option is not allowed more than '1' time(s).\r\n" USAGE_HINT },
        { L"/t abc /nobreak /nobreak", 1, "", NOBREAK_TWICE },
        { L"/t 5 /t abc", 1, "", T_TWICE },
    };
    static const struct
    {
        PCWSTR Arguments;
        PCWSTR Keys;
        DWORD Result;
        PCSTR Output;
    } Console[] =
    {
        { L"/t 0", L"", 0, "\r\nWaiting for 0 seconds, press a key to continue ...\r\n" },
        { L"/t 0 /nobreak", L"", 0, "\r\nWaiting for 0 seconds, press CTRL+C to quit ...\r\n" },
        { L"0", L"", 0, "\r\nWaiting for 0 seconds, press a key to continue ...\r\n" },
        { L"/t -1", L"x", 0, "\r\nPress any key to continue ...\r\n" },
    };
    ULONG Index;
    DWORD Result;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        Result = RunTool(L"timeout", Tests[Index].Arguments, NULL);
        ok(Result == Tests[Index].Result, "%lu: timeout %ls returned %lu\n", Index, Tests[Index].Arguments, Result);
        if (!IsEnglish())
            continue;
        ok(!strcmp(Output, Tests[Index].Output), "%lu: timeout %ls wrote '%s', expected '%s'\n", Index,
           Tests[Index].Arguments, Visible(0, Output), Visible(1, Tests[Index].Output));
        ok(!strcmp(Errors, Tests[Index].Errors), "%lu: timeout %ls reported '%s', expected '%s'\n", Index,
           Tests[Index].Arguments, Visible(0, Errors), Visible(1, Tests[Index].Errors));
    }

    CheckHelp(L"/?");
    CheckHelp(L"-?");

    for (Index = 0; Index < ARRAYSIZE(Console); ++Index)
    {
        if (!RunToolWithKeysAfter(L"timeout", Console[Index].Arguments, L"", '.', Console[Index].Keys, &Result))
        {
            skip("no console\n");
            break;
        }
        ok(Result == Console[Index].Result, "%lu: console timeout %ls returned %lu\n", Index, Console[Index].Arguments, Result);
        if (!IsEnglish())
            continue;
        ok(!strcmp(Output, Console[Index].Output), "%lu: console timeout %ls wrote '%s', expected '%s'\n", Index,
           Console[Index].Arguments, Visible(0, Output), Visible(1, Console[Index].Output));
        ok(!strcmp(Errors, ""), "%lu: console timeout %ls reported '%s'\n", Index, Console[Index].Arguments, Visible(0, Errors));
    }

}

static VOID
CheckArgumentErrors(const TOOL_TEST *Tests, ULONG Count)
{
    ULONG Index;
    DWORD Result;
    BOOL English = IsEnglish();

    if (!English)
        skip("English error text comparisons require an English UI language\n");
    for (Index = 0; Index < Count; ++Index)
    {
        const TOOL_TEST *Test = &Tests[Index];

        if (!RunToolBounded(L"timeout", Test->Arguments, NULL, FALSE, &Result))
        {
            ok(FALSE, "%ls: could not capture timeout output\n", Test->Arguments);
            continue;
        }
        ok(Result == Test->Result, "%ls: returned %lu, expected %lu\n",
           Test->Arguments, Result, Test->Result);
        ok(!Output[0], "%ls: unexpected stdout '%s'\n", Test->Arguments, Visible(0, Output));
        ok(Errors[0] != 0, "%ls: missing stderr\n", Test->Arguments);
        if (English)
            ok(!strcmp(Errors, Test->Errors), "%ls: stderr '%s', expected '%s'\n",
               Test->Arguments, Visible(0, Errors), Visible(1, Test->Errors));
    }
}

START_TEST(timeout_value_whitespace)
{
    static const TOOL_TEST Tests[] =
    {
        { L"/t 0", 1, "", REDIRECTED },
        { L"/t \" 0\"", 1, "", REDIRECTED },
        { L"/t \"\t0\"", 1, "", REDIRECTED },
        { L"/t \"\v0\"", 1, "", REDIRECTED },
        { L"/t \"\f0\"", 1, "", REDIRECTED },
        { L"/t \"\r0\"", 1, "", REDIRECTED },
        { L"/t \"\n0\"", 1, "", REDIRECTED },
        { L"/t \"\x00a0" L"0\"", 1, "", REDIRECTED },
        { L"/t \"\x2003" L"0\"", 1, "", REDIRECTED },
        { L"/t \"\x3000" L"0\"", 1, "", REDIRECTED },
        { L"/t \"0 \"", 1, "", REDIRECTED },
        { L"/t \"0\t\"", 1, "", REDIRECTED },
        { L"/t \"0\v\"", 1, "", OUT_OF_RANGE },
        { L"/t \"0\f\"", 1, "", OUT_OF_RANGE },
        { L"/t \"0\r\"", 1, "", OUT_OF_RANGE },
        { L"/t \"0\n\"", 1, "", OUT_OF_RANGE },
        { L"/t \"0\x00a0\"", 1, "", OUT_OF_RANGE },
        { L"/t \"0\x2003\"", 1, "", OUT_OF_RANGE },
        { L"/t \" \t+0 \t\"", 1, "", REDIRECTED },
        { L"/t \" \t-0 \t\"", 1, "", REDIRECTED },
        { L"/t \" \t+0\"", 1, "", REDIRECTED },
        { L"/t \" \t-0\"", 1, "", REDIRECTED },
        { L"/t \"+\"", 1, "", OUT_OF_RANGE },
        { L"/t \"-\"", 1, "", OUT_OF_RANGE },
        { L"/t \"-1 \"", 1, "", REDIRECTED },
        { L"/t \"99999 \"", 1, "", REDIRECTED },
        { L"/t:0", 1, "", REDIRECTED },
        { L"/t:\"0 \"", 1, "", REDIRECTED },
        { L"\" 0 \"", 1, "", REDIRECTED },
        { L"\" \t-1 \t\"", 1, "", REDIRECTED },
        { L"/t \" \x00a0" L"0 \"", 1, "", REDIRECTED },
        { L"/t \"\x00a0 0\"", 1, "", REDIRECTED },
        { L"/t -2", 1, "", OUT_OF_RANGE },
        { L"/t 100000", 1, "", OUT_OF_RANGE },
    };

    CheckArgumentErrors(Tests, ARRAYSIZE(Tests));
}

START_TEST(timeout_empty_values)
{
#define EMPTY_DEFAULT "ERROR: Value for default option cannot be empty.\r\n" USAGE_HINT
#define EMPTY_T "ERROR: Value for '/t' option cannot be empty.\r\n" USAGE_HINT
    static const TOOL_TEST Tests[] =
    {
        { L"\"\"", 1, "", EMPTY_DEFAULT },
        { L"\"  \"", 1, "", EMPTY_DEFAULT },
        { L"\"\t\"", 1, "", EMPTY_DEFAULT },
        { L"\"\v\"", 1, "", OUT_OF_RANGE },
        { L"\"\f\"", 1, "", OUT_OF_RANGE },
        { L"\"\n\"", 1, "", OUT_OF_RANGE },
        { L"\"\x00a0\"", 1, "", OUT_OF_RANGE },
        { L"\"\x2003\"", 1, "", OUT_OF_RANGE },
        { L"/t \"\"", 1, "", EMPTY_T },
        { L"/t \" \"", 1, "", EMPTY_T },
        { L"/t \"\t\"", 1, "", EMPTY_T },
        { L"/t \" \t\"", 1, "", EMPTY_T },
        { L"/t \"\v\"", 1, "", OUT_OF_RANGE },
        { L"/t \"\x00a0\"", 1, "", OUT_OF_RANGE },
        { L"/t:", 1, "", EMPTY_T },
        { L"/t:\" \"", 1, "", EMPTY_T },
        { L"/t:\" \t \"", 1, "", EMPTY_T },
        { L"/t \" \x00a0 \"", 1, "", OUT_OF_RANGE },
        { L"/t \"\v \t\"", 1, "", OUT_OF_RANGE },
        { L"/? /t \" \"", 1, "", EMPTY_T },
        { L"/t \" \" /?", 1, "", EMPTY_T },
        { L"/t 0 /t \" \"", 1, "", EMPTY_T },
        { L"/t \" \" /t 0", 1, "", EMPTY_T },
        { L"\" \" /t 0", 1, "", EMPTY_DEFAULT },
        { L"/t 0 \" \"", 1, "", EMPTY_DEFAULT },
        { L"/t 5 /t 6", 1, "", T_TWICE },
        { L"/t 5 6", 1, "", DEFAULT_TWICE },
    };

    CheckArgumentErrors(Tests, ARRAYSIZE(Tests));
#undef EMPTY_T
#undef EMPTY_DEFAULT
}

START_TEST(timeout_help_values)
{
#define UNEXPECTED_VALUE(Option) "ERROR: Invalid syntax. Value cannot be specified with '" Option "' option.\r\n" USAGE_HINT
    static const TOOL_TEST Tests[] =
    {
        { L"/?:", 1, "", UNEXPECTED_VALUE("/?") },
        { L"/?:x", 1, "", UNEXPECTED_VALUE("/?") },
        { L"-?:x", 1, "", UNEXPECTED_VALUE("-?") },
        { L"/?:0 /t 0", 1, "", UNEXPECTED_VALUE("/?") },
        { L"/?:x /?", 1, "", UNEXPECTED_VALUE("/?") },
        { L"/? /?:x", 1, "", UNEXPECTED_VALUE("/?") },
        { L"/?:x /? /t 0", 1, "", UNEXPECTED_VALUE("/?") },
        { L"/t:0 /?:x", 1, "", UNEXPECTED_VALUE("/?") },
        { L"/nobreak: /t 0", 1, "", UNEXPECTED_VALUE("/nobreak") },
        { L"/nobreak:x /t 0", 1, "", UNEXPECTED_VALUE("/nobreak") },
        { L"/t 0 /nobreak:", 1, "", UNEXPECTED_VALUE("/nobreak") },
        { L"/? /?", 1, "", "ERROR: Invalid syntax. '/?' option is not allowed more than '1' time(s).\r\n" USAGE_HINT },
        { L"/? /t 0", 1, "", INVALID_SYNTAX },
    };

    CheckArgumentErrors(Tests, ARRAYSIZE(Tests));
#undef UNEXPECTED_VALUE
}
