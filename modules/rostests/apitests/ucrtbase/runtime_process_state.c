/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for process command-line and environment state accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

START_TEST(runtime_process_state)
{
    wchar_t ***WideArgvPointer;
    wchar_t **WideProgramPointer;
    wchar_t **WideCommandPointer;
    wchar_t ***WideEnvironmentPointer;
    char ***ArgvPointer;
    char **ProgramPointer;
    char **CommandPointer;
    char ***EnvironmentPointer;
    int *ArgcPointer;
    int Error;

    errno = 7;
    ArgcPointer = __p___argc();
    Error = errno;
    ok(ArgcPointer != NULL, "__p___argc returned null\n");
    ok_eq_int(Error, 7);
    if (ArgcPointer)
        ok_eq_int(*ArgcPointer, 2);

    errno = 7;
    ArgvPointer = __p___argv();
    Error = errno;
    ok(ArgvPointer != NULL, "__p___argv returned null\n");
    ok_eq_int(Error, 7);
    if (ArgvPointer)
    {
        ok(*ArgvPointer != NULL, "narrow argv table is null\n");
        if (*ArgvPointer && ArgcPointer && *ArgcPointer == 2)
        {
            ok((*ArgvPointer)[0] != NULL, "narrow argv[0] is null\n");
            ok((*ArgvPointer)[0] != NULL && (*ArgvPointer)[0][0] != '\0',
               "narrow argv[0] is empty\n");
            ok((*ArgvPointer)[1] != NULL, "narrow argv[1] is null\n");
            ok((*ArgvPointer)[1] != NULL && strcmp((*ArgvPointer)[1], "runtime_process_state") == 0,
               "narrow argv[1] is not runtime_process_state\n");
            ok((*ArgvPointer)[2] == NULL, "narrow argv[2] is not null\n");
        }
    }

    errno = 7;
    WideArgvPointer = __p___wargv();
    Error = errno;
    ok(WideArgvPointer != NULL, "__p___wargv returned null\n");
    ok_eq_int(Error, 7);
    if (WideArgvPointer)
        ok(*WideArgvPointer == NULL, "wide argv table is not null in the narrow test host\n");

    errno = 7;
    ProgramPointer = __p__pgmptr();
    Error = errno;
    ok(ProgramPointer != NULL, "__p__pgmptr returned null\n");
    ok_eq_int(Error, 7);
    if (ProgramPointer)
    {
        ok(*ProgramPointer != NULL, "narrow program pointer is null\n");
        ok(*ProgramPointer != NULL && (*ProgramPointer)[0] != '\0',
           "narrow program pointer is empty\n");
    }

    errno = 7;
    WideProgramPointer = __p__wpgmptr();
    Error = errno;
    ok(WideProgramPointer != NULL, "__p__wpgmptr returned null\n");
    ok_eq_int(Error, 7);
    if (WideProgramPointer)
        ok(*WideProgramPointer == NULL, "wide program pointer is not null in the narrow test host\n");

    errno = 7;
    CommandPointer = __p__acmdln();
    Error = errno;
    ok(CommandPointer != NULL, "__p__acmdln returned null\n");
    ok_eq_int(Error, 7);
    if (CommandPointer)
    {
        ok(*CommandPointer != NULL, "narrow command line is null\n");
        ok(*CommandPointer != NULL && (*CommandPointer)[0] != '\0',
           "narrow command line is empty\n");
    }

    errno = 7;
    WideCommandPointer = __p__wcmdln();
    Error = errno;
    ok(WideCommandPointer != NULL, "__p__wcmdln returned null\n");
    ok_eq_int(Error, 7);
    if (WideCommandPointer)
    {
        ok(*WideCommandPointer != NULL, "wide command line is null\n");
        ok(*WideCommandPointer != NULL && (*WideCommandPointer)[0] != L'\0',
           "wide command line is empty\n");
    }

    errno = 7;
    EnvironmentPointer = __p__environ();
    Error = errno;
    ok(EnvironmentPointer != NULL, "__p__environ returned null\n");
    ok_eq_int(Error, 7);
    if (EnvironmentPointer)
    {
        ok(*EnvironmentPointer != NULL, "narrow environment table is null\n");
        ok(*EnvironmentPointer != NULL && (*EnvironmentPointer)[0] != NULL,
           "narrow environment table is empty\n");
    }

    errno = 7;
    WideEnvironmentPointer = __p__wenviron();
    Error = errno;
    ok(WideEnvironmentPointer != NULL, "__p__wenviron returned null\n");
    ok_eq_int(Error, 7);
    if (WideEnvironmentPointer)
        ok(*WideEnvironmentPointer == NULL, "wide environment table is not null in the narrow test host\n");
}
