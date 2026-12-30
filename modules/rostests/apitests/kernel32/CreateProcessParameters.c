/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CreateProcessW reports missing parameters as invalid
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

static void TestMissing(PCSTR Label, PCWSTR Command, BOOL HasStartup, BOOL HasInformation)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Information = { 0 };
    WCHAR Buffer[64];
    BOOL Result = TRUE;
    DWORD Error = 0;

    if (Command)
        wcscpy(Buffer, Command);
    StartSeh()
        SetLastError(0xdeadbeef);
        Result = CreateProcessW(NULL, Command ? Buffer : NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL,
                                HasStartup ? &Startup : NULL, HasInformation ? &Information : NULL);
        Error = GetLastError();
    EndSeh(STATUS_SUCCESS);
    ok(Result == FALSE, "%s: returned %d\n", Label, Result);
    ok(Error == ERROR_INVALID_PARAMETER, "%s: last error %lu\n", Label, Error);
    ok(Information.hProcess == NULL, "%s: process %p\n", Label, Information.hProcess);
}

START_TEST(CreateProcessParameters)
{
    static const WCHAR Missing[] = L"definitely-not-a-real-program.exe";

    TestMissing("nothing", NULL, FALSE, FALSE);
    TestMissing("no name", NULL, TRUE, TRUE);
    TestMissing("no name and information", NULL, TRUE, FALSE);
    TestMissing("no name and startup", NULL, FALSE, TRUE);
    TestMissing("no information", Missing, TRUE, FALSE);
    TestMissing("no startup", Missing, FALSE, TRUE);
}
