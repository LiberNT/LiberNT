/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read the options of a command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wevtutil.h"

typedef struct _OPTION
{
    PCWSTR Short;
    PCWSTR Long;
    BOOL Boolean;
    BOOL Number;
} OPTION;

static const OPTION Options[OptionCountOf] =
{
    [OptionRemote] = { L"r", L"remote" },
    [OptionUser] = { L"u", L"username" },
    [OptionPassword] = { L"p", L"password" },
    [OptionAuthentication] = { L"a", L"authentication" },
    [OptionUnicode] = { L"uni", L"unicode", TRUE },
    [OptionFormat] = { L"f", L"format" },
    [OptionLogFile] = { L"lf", L"logfile", TRUE },
    [OptionStructuredQuery] = { L"sq", L"structuredquery", TRUE },
    [OptionQuery] = { L"q", L"query" },
    [OptionBookmark] = { L"bm", L"bookmark" },
    [OptionSaveBookmark] = { L"sbm", L"savebookmark" },
    [OptionReverse] = { L"rd", L"reversedirection", TRUE },
    [OptionLocale] = { L"l", L"locale" },
    [OptionCount] = { L"c", L"count", FALSE, TRUE },
    [OptionElement] = { L"e", L"element" },
    [OptionOverwrite] = { L"ow", L"overwrite", TRUE },
    [OptionBackup] = { L"bu", L"backup" },
    [OptionGetEvents] = { L"ge", L"getevents", TRUE },
    [OptionGetMessage] = { L"gm", L"getmessage", TRUE },
    [OptionEnabled] = { L"e", L"enabled", TRUE },
    [OptionQuiet] = { L"q", L"quiet", TRUE },
    [OptionFileMax] = { L"fm", L"filemax", FALSE, TRUE },
    [OptionIsolation] = { L"i", L"isolation" },
    [OptionLogFileName] = { L"lfn", L"logfilename" },
    [OptionRetention] = { L"rt", L"retention", TRUE },
    [OptionAutoBackup] = { L"ab", L"autobackup", TRUE },
    [OptionMaxSize] = { L"ms", L"maxsize", FALSE, TRUE },
    [OptionLevel] = { L"l", L"level", FALSE, TRUE },
    [OptionKeywords] = { L"k", L"keywords", FALSE, TRUE },
    [OptionChannelAccess] = { L"ca", L"channelaccess" },
    [OptionConfig] = { L"c", L"config" },
    [OptionResourceFile] = { L"rf", L"resourceFilePath" },
    [OptionMessageFile] = { L"mf", L"messageFilePath" },
    [OptionParameterFile] = { L"pf", L"parameterFilePath" },
};

static DWORD
Refuse(UINT Id, PCWSTR First, PCWSTR Second)
{
    ReportResource(Id, First, Second);
    ReportSystem(ERROR_INVALID_PARAMETER);
    return ERROR_INVALID_PARAMETER;
}

static BOOL
IsOption(PCWSTR Argument)
{
    return *Argument == L'/' || *Argument == L'-';
}

BOOL
IsHelpOption(PCWSTR Argument)
{
    return IsOption(Argument) && (wcscmp(Argument + 1, L"?") == 0 || _wcsicmp(Argument + 1, L"h") == 0 ||
                                  _wcsicmp(Argument + 1, L"help") == 0);
}

static DWORD
ReadOption(const COMMAND *Command, PWSTR Argument, PCOMMAND_LINE Line)
{
    PWSTR Name = Argument + 1, Value = wcschr(Name, L':');
    ULONG Id;

    if (*Name == UNICODE_NULL || Value == Name)
        return Refuse(IDS_OPTION_NAME, Argument, NULL);
    if (Value != NULL)
        *Value++ = UNICODE_NULL;
    for (Id = 0; Id < OptionCountOf; Id++)
    {
        if ((Command->Options & OPTION_BIT(Id)) &&
            (_wcsicmp(Name, Options[Id].Short) == 0 || _wcsicmp(Name, Options[Id].Long) == 0))
            break;
    }
    if (Id == OptionCountOf)
        return Refuse(IDS_OPTION_UNKNOWN, Name, NULL);
    if (Line->Names[Id] != NULL || (Options[Id].Number && Value != NULL && *Value == UNICODE_NULL))
        return Refuse(IDS_OPTION_TWICE, Name, NULL);
    if (Value == NULL && !Options[Id].Boolean)
        return Refuse(IDS_OPTION_NO_VALUE, Name, NULL);
    Line->Names[Id] = Name;
    Line->Values[Id] = Value != NULL ? Value : L"true";
    return ERROR_SUCCESS;
}

static DWORD
CheckOptions(PCOMMAND_LINE Line)
{
    DWORD Error;
    BOOL Value;
    ULONG Id;

    if (Line->Values[OptionUser] != NULL && Line->Values[OptionRemote] == NULL)
        return Refuse(IDS_OPTION_NEEDS, Options[OptionUser].Long, Options[OptionRemote].Long);
    if (Line->Values[OptionPassword] != NULL && Line->Values[OptionUser] == NULL)
        return Refuse(IDS_OPTION_NEEDS, Options[OptionPassword].Long, Options[OptionUser].Long);
    for (Id = 0; Id < OptionCountOf; Id++)
    {
        if (!Options[Id].Boolean || Id == OptionQuiet)
            continue;
        Error = GetBooleanOption(Line, Id, &Value);
        if (Error != ERROR_SUCCESS)
            return Error;
        if (Id == OptionUnicode && Value)
            SetUnicodeOutput();
    }
    return ERROR_SUCCESS;
}

DWORD
ParseCommandLine(const COMMAND *Command, int Count, WCHAR **Arguments, PCOMMAND_LINE Line)
{
    int i, Found = -1;
    DWORD Error;

    for (i = 0; i < Count; i++)
    {
        if (IsOption(Arguments[i]))
            continue;
        if (Found >= Command->MaxArguments)
            return Refuse(IDS_TOO_MANY, NULL, NULL);
        if (Found >= 0)
            Line->Arguments[Found] = Arguments[i];
        Found++;
    }
    for (i = 0; i < Count; i++)
    {
        if (!IsOption(Arguments[i]))
            continue;
        Error = ReadOption(Command, Arguments[i], Line);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    if (Line->Values[OptionConfig] != NULL && Found > 0)
        return Refuse(IDS_TOO_MANY, NULL, NULL);
    if (Line->Values[OptionConfig] == NULL && Found < Command->MinArguments)
        return Refuse(IDS_TOO_FEW, NULL, NULL);
    return CheckOptions(Line);
}

DWORD
GetBooleanOption(const COMMAND_LINE *Line, OPTION_ID Id, PBOOL Value)
{
    *Value = FALSE;
    if (Line->Values[Id] == NULL || _wcsicmp(Line->Values[Id], L"false") == 0)
        return ERROR_SUCCESS;
    if (_wcsicmp(Line->Values[Id], L"true") != 0)
        return Refuse(IDS_OPTION_BOOLEAN, Line->Names[Id], NULL);
    *Value = TRUE;
    return ERROR_SUCCESS;
}

DWORD
GetNumberOption(const COMMAND_LINE *Line, OPTION_ID Id, PCWSTR Property, PULONGLONG Value)
{
    const PCWSTR Text = Line->Values[Id];
    PWSTR End;

    *Value = _wcstoui64(Text, &End, 0);
    if (End == Text)
        return Refuse(IDS_PROPERTY_VALUE, Property, NULL);
    return ERROR_SUCCESS;
}

DWORD
GetFormatOption(const COMMAND_LINE *Line, const PCWSTR *Names, ULONG Count, PULONG Format)
{
    *Format = 0;
    if (Line->Values[OptionFormat] == NULL)
        return ERROR_SUCCESS;
    for (; *Format < Count; ++*Format)
    {
        if (_wcsicmp(Line->Values[OptionFormat], Names[*Format]) == 0)
            return ERROR_SUCCESS;
    }
    return Refuse(IDS_OPTION_BAD_VALUE, Line->Names[OptionFormat], NULL);
}

DWORD
GetLocaleOption(const COMMAND_LINE *Line, LCID *Locale)
{
    *Locale = 0;
    if (Line->Values[OptionLocale] == NULL)
        return ERROR_SUCCESS;
    *Locale = LocaleNameToLCID(Line->Values[OptionLocale], 0);
    return *Locale != 0 ? ERROR_SUCCESS : Refuse(IDS_BAD_LOCALE, Line->Values[OptionLocale], NULL);
}
