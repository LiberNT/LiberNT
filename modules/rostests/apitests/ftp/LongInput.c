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

START_TEST(LongInput)
{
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
