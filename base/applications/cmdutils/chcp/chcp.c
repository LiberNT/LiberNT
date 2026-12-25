/*
 * PROJECT:     ReactOS Change CodePage Command
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Displays or changes the active console input and output code pages.
 * COPYRIGHT:   Copyright 1999 Eric Kohl
 *              Copyright 2017-2021 Hermes Belusca-Maito
 */
/*
 * CHCP.C - chcp internal command.
 *
 * 23-Dec-1998 (Eric Kohl)
 *     Started.
 *
 * 02-Apr-2005 (Magnus Olsen <magnus@greatlord.com>)
 *     Remove all hardcoded strings in En.rc
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <wincon.h>

#include <conutils.h>

#include "resource.h"

static PCWSTR SkipProgramName(PCWSTR Line)
{
    BOOL Quoted = FALSE;

    Line += wcsspn(Line, L" \t");
    for (; *Line; ++Line)
    {
        if (*Line == L'"')
            Quoted = !Quoted;
        else if (!Quoted && (*Line == L' ' || *Line == L'\t'))
            break;
    }

    return Line;
}

static PWSTR NextArgument(PWSTR *Cursor)
{
    PWSTR Argument = *Cursor + wcsspn(*Cursor, L" \t");
    PWSTR End = Argument + wcscspn(Argument, L" \t");

    if (*End)
        *End++ = L'\0';
    *Cursor = End;
    return Argument;
}

// INT CommandChcp(LPTSTR cmd, LPTSTR param)
int wmain(VOID)
{
    UINT uOldCodePage, uNewCodePage;
    PWSTR Arguments, Cursor, Argument;
    LONG CodePage;

    /* Initialize the Console Standard Streams */
    ConInitStdStreams();

    Arguments = _wcsdup(SkipProgramName(GetCommandLineW()));
    if (!Arguments)
    {
        ConMsgPuts(StdErr, FORMAT_MESSAGE_FROM_SYSTEM, NULL, ERROR_NOT_ENOUGH_MEMORY, LANG_USER_DEFAULT);
        return 1;
    }

    Cursor = Arguments;
    Argument = NextArgument(&Cursor);

    /* Print help */
    if (wcscmp(Argument, L"/?") == 0)
    {
        ConResPuts(StdOut, STRING_CHCP_HELP);
        free(Arguments);
        return 0;
    }

    if (!*Argument)
    {
        /* Display the active code page number */
        ConResPrintf(StdOut, STRING_CHCP_ERROR1, GetConsoleOutputCP());
        free(Arguments);
        return 0;
    }

    if (Argument[wcsspn(Argument, L"0123456789+-")])
        goto InvalidFormat;

    errno = 0;
    CodePage = wcstol(Argument, NULL, 10);
    if (errno == ERANGE)
        goto InvalidFormat;

    Argument = NextArgument(&Cursor);
    if (*Argument)
        goto InvalidFormat;

    free(Arguments);
    if (CodePage <= 0)
    {
        ConResPuts(StdErr, STRING_CHCP_ERROR4);
        return 1;
    }

    uNewCodePage = (UINT)CodePage;

/**
 ** IMPORTANT NOTE: This code must be kept synchronized with MODE.COM!SetConsoleCPState()
 **/

    /*
     * Save the original console code page to be restored
     * in case SetConsoleCP() or SetConsoleOutputCP() fails.
     */
    uOldCodePage = GetConsoleCP();

    /*
     * Try changing the console input and output code pages.
     * If it succeeds, refresh the local code page information.
     */
    if (SetConsoleCP(uNewCodePage))
    {
        if (SetConsoleOutputCP(uNewCodePage))
        {
            /* Success, reset the current thread UI language
             * and update the streams cached code page. */
            ConSetThreadUILanguage(0);
            ConStdStreamsSetCacheCodePage(uNewCodePage, uNewCodePage);

            /* Display the active code page number */
            ConResPrintf(StdOut, STRING_CHCP_ERROR1, GetConsoleOutputCP());
            return 0;
        }
        else
        {
            /* Failure, restore the original console code page */
            SetConsoleCP(uOldCodePage);
        }
    }

    /* An error happened, display an error and bail out */
    ConResPuts(StdErr, STRING_CHCP_ERROR4);
    return 1;

InvalidFormat:
    ConResPrintf(StdErr, STRING_ERROR_INVALID_PARAM_FORMAT, Argument);
    free(Arguments);
    return 1;
}
