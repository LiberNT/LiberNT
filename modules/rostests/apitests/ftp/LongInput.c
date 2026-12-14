/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Black-box overlong-input tests for ftp.exe
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FtpTest.h"

#define LONG_INPUT_CHARS (256 * 1024)
#define FTP_TIMEOUT_MS 10000

static void CheckChildSurvivesAndParses(PCSTR Input, SIZE_T InputLength,
                                        PCSTR TestName)
{
    FTP_CHILD_RESULT Result;
    BOOL Started;

    Started = RunFtpChild(Input, InputLength, NULL, FTP_TIMEOUT_MS, &Result);
    ok(Started, "%s: failed to start ftp.exe\n", TestName);
    if (!Started)
        return;

    ok(!Result.TimedOut, "%s: ftp.exe timed out\n", TestName);
    ok(Result.WaitResult == WAIT_OBJECT_0,
       "%s: wait result %lu\n", TestName, Result.WaitResult);
    ok(Result.ExitCode == 0,
       "%s: exit code 0x%lx, output length %lu\n",
       TestName, Result.ExitCode, Result.OutputLength);
}

static PSTR BuildLongInput(BOOL PromptPath, PSIZE_T InputLength)
{
    SIZE_T Size = LONG_INPUT_CHARS + 128;
    PSTR Input = malloc(Size);
    SIZE_T Length = 0;

    if (!Input)
        return NULL;

    if (PromptPath)
    {
        memcpy(Input, "open\n127.0.0.1 ", 15);
        Length = 15;
    }
    memset(Input + Length, 'x', LONG_INPUT_CHARS);
    Length += LONG_INPUT_CHARS;
    memcpy(Input + Length, "\nhelp\nquit\n", 11);
    Length += 11;
    *InputLength = Length;
    return Input;
}

/*
 * A line whose truncated prefix is still a complete command must not run at
 * all: "help" followed by enough spaces to overflow the 200-byte line buffer
 * would otherwise execute as the bare help command. The fixed client drains
 * and discards the whole overlong line, so the help banner must be absent.
 */
static void CheckTruncatedCommandNotExecuted(void)
{
    static const char Marker[] = "Commands may be abbreviated.";
    FTP_CHILD_RESULT Result;
    SIZE_T InputLength = 0;
    PSTR Input;
    SIZE_T Pos = 0;
    SIZE_T Fill;
    BOOL Started;

    Input = malloc(512);
    ok(Input != NULL, "failed to allocate truncation test input\n");
    if (!Input)
        return;

    memcpy(Input, "help ", 5);
    Pos = 5;
    for (Fill = 0; Fill < 300; Fill++)
        Input[Pos++] = ' ';
    memcpy(Input + Pos, "\nquit\n", 6);
    Pos += 6;
    InputLength = Pos;

    Started = RunFtpChild(Input, InputLength, NULL, FTP_TIMEOUT_MS, &Result);
    free(Input);
    ok(Started, "truncation: failed to start ftp.exe\n");
    if (!Started)
        return;

    ok(!Result.TimedOut, "truncation: ftp.exe timed out\n");
    ok(Result.ExitCode == 0,
       "truncation: exit code 0x%lx, output length %lu\n",
       Result.ExitCode, Result.OutputLength);
    ok(Result.OutputLength > 0, "truncation: no output captured\n");
    if (Result.OutputLength > 0)
    {
        ok(strstr(Result.Output, Marker) == NULL,
           "truncation: the truncated help command executed, output starts %.60s\n",
           Result.Output);
    }
}

/* Positive control: a short help line must print the same banner. */
static void CheckShortHelpStillExecutes(void)
{
    static const char Marker[] = "Commands may be abbreviated.";
    static const char Input[] = "help\nquit\n";
    FTP_CHILD_RESULT Result;
    BOOL Started;

    Started = RunFtpChild(Input, sizeof(Input) - 1, NULL, FTP_TIMEOUT_MS, &Result);
    ok(Started, "short-help: failed to start ftp.exe\n");
    if (!Started)
        return;

    ok(!Result.TimedOut, "short-help: ftp.exe timed out\n");
    ok(Result.ExitCode == 0, "short-help: exit code 0x%lx\n", Result.ExitCode);
    ok(Result.OutputLength > 0, "short-help: no output captured\n");
    if (Result.OutputLength > 0)
    {
        ok(strstr(Result.Output, Marker) != NULL,
           "short-help: the help banner is missing, output starts %.60s\n",
           Result.Output);
    }
}

START_TEST(LongInput)
{
    CheckTruncatedCommandNotExecuted();
    CheckShortHelpStillExecutes();

    PSTR Input;
    SIZE_T InputLength;

    Input = BuildLongInput(FALSE, &InputLength);
    ok(Input != NULL, "failed to allocate command-input test data\n");
    if (Input)
    {
        CheckChildSurvivesAndParses(Input, InputLength, "command line");
        free(Input);
    }

    Input = BuildLongInput(TRUE, &InputLength);
    ok(Input != NULL, "failed to allocate prompt-input test data\n");
    if (Input)
    {
        CheckChildSurvivesAndParses(Input, InputLength, "prompt line");
        free(Input);
    }
}
