/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the options of the defrag command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>
#include <stdio.h>
#include <string.h>

#include "command.h"

CHAR CommandOutput[64 * 1024];

BOOL
IsEnglish(VOID)
{
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
}

DWORD
RunDefrag(PCWSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = { sizeof(Security), NULL, TRUE };
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR System[MAX_PATH], Command[MAX_PATH + 128];
    DWORD Result = MAXDWORD, Read, Length = 0, Index;
    HANDLE Reader, Writer;

    CommandOutput[0] = 0;
    if (!CreatePipe(&Reader, &Writer, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Reader, HANDLE_FLAG_INHERIT, 0);
    GetSystemDirectoryW(System, ARRAYSIZE(System));
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\\defrag.exe\" %ls", System, Arguments);
    Command[ARRAYSIZE(Command) - 1] = 0;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Startup.hStdError = Writer;
    if (CreateProcessW(NULL, Command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Writer);
        Writer = NULL;
        while (Length < sizeof(CommandOutput) - 1 &&
               ReadFile(Reader, CommandOutput + Length, sizeof(CommandOutput) - 1 - Length, &Read, NULL) && Read)
            Length += Read;
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Result);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    if (Writer)
        CloseHandle(Writer);
    CloseHandle(Reader);
    for (Index = Read = 0; Index < Length; ++Index)
    {
        if (CommandOutput[Index] != '\r')
            CommandOutput[Read++] = CommandOutput[Index];
    }
    CommandOutput[Read] = 0;
    return Result;
}

START_TEST(syntax)
{
    static const CHAR Usage[] = "\nDefrag <Volumes> <Operations> [<Options>]\n";
    static const CHAR BadPath[] = "\nThe given volume path is invalid. (0x89000001)\n";
    static const CHAR BadOption[] = "\nAn invalid command line option was specified. (0x89000008)\n";
    static const CHAR Skipped[] = "\n\n\t%s:  skipped.        \n\n%s\n";
    static const struct
    {
        PCWSTR Arguments;
        PCSTR Error;
    } Tests[] =
    {
        { L"", "" },
        { L"/?", "" },
        { L"hello", BadPath },
        { L"C /A", BadPath },
        { L"C: /Y", BadOption },
        { L"C: /A /A", BadOption },
        { L"C: /A /D", BadOption },
        { L"/A", "\nPlease specify a volume to perform the operation on. (0x89000007)\n" },
    };
    CHAR Expected[256];
    DWORD Result;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        Result = RunDefrag(Tests[Index].Arguments);
        ok(Result == 0, "defrag %ls returned %lu\n", Tests[Index].Arguments, Result);
        if (!IsEnglish())
            continue;
        strcpy(Expected, Tests[Index].Error);
        strcat(Expected, Usage);
        ok(!strncmp(CommandOutput, Expected, strlen(Expected)), "defrag %ls wrote '%.200s'\n", Tests[Index].Arguments,
           CommandOutput);
    }
    if (!IsEnglish())
        return;

    Result = RunDefrag(L"C: /T");
    ok(Result == 0, "defrag C: /T returned %lu\n", Result);
    ok(!strcmp(CommandOutput, "\nThere is no operation in progress on the specified volume. (0x8900000A)\n"),
       "defrag C: /T wrote '%s'\n", CommandOutput);

    Result = RunDefrag(L"C: /B");
    ok(Result == 0, "defrag C: /B returned %lu\n", Result);
    ok(!strncmp(CommandOutput, "\nInvoking boot optimization on ", 31), "defrag C: /B wrote '%s'\n", CommandOutput);
    sprintf(Expected, Skipped, "Analysis",
            "Boot optimization could not run because the prefetch layout file is missing or invalid. (0x8900001B)");
    ok(strstr(CommandOutput, Expected) != NULL, "defrag C: /B wrote '%s'\n", CommandOutput);

    Result = RunDefrag(L"C: /G");
    ok(Result == 0, "defrag C: /G returned %lu\n", Result);
    ok(!strncmp(CommandOutput, "\nInvoking tier optimization on ", 31), "defrag C: /G wrote '%s'\n", CommandOutput);
    sprintf(Expected, Skipped, "Tier Optimization",
            "The operation requested is not supported by the hardware backing the volume. (0x8900002A)");
    ok(strstr(CommandOutput, Expected) != NULL, "defrag C: /G wrote '%s'\n", CommandOutput);
}
