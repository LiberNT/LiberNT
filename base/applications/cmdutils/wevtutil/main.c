/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choose and start a command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wevtutil.h"

#define COMMON (OPTION_BIT(OptionRemote) | OPTION_BIT(OptionUser) | OPTION_BIT(OptionPassword) | \
                OPTION_BIT(OptionAuthentication) | OPTION_BIT(OptionUnicode))
#define SOURCE (OPTION_BIT(OptionLogFile) | OPTION_BIT(OptionStructuredQuery) | OPTION_BIT(OptionQuery))

#define FILES (OPTION_BIT(OptionResourceFile) | OPTION_BIT(OptionMessageFile) | OPTION_BIT(OptionParameterFile))

static const COMMAND Commands[] =
{
    { L"el", L"enum-logs", IDS_HELP_EL, 0, 0, COMMON, ListChannels },
    { L"gl", L"get-log", IDS_HELP_GL, 1, 1, COMMON | OPTION_BIT(OptionFormat), ShowChannel },
    { L"sl", L"set-log", IDS_HELP_SL, 1, 1,
      COMMON | OPTION_BIT(OptionEnabled) | OPTION_BIT(OptionQuiet) | OPTION_BIT(OptionFileMax) |
      OPTION_BIT(OptionIsolation) | OPTION_BIT(OptionLogFileName) | OPTION_BIT(OptionRetention) |
      OPTION_BIT(OptionAutoBackup) | OPTION_BIT(OptionMaxSize) | OPTION_BIT(OptionLevel) |
      OPTION_BIT(OptionKeywords) | OPTION_BIT(OptionChannelAccess) | OPTION_BIT(OptionConfig), ChangeChannel },
    { L"ep", L"enum-publishers", IDS_HELP_EP, 0, 0, COMMON, ListPublishers },
    { L"gp", L"get-publisher", IDS_HELP_GP, 1, 1,
      COMMON | OPTION_BIT(OptionGetEvents) | OPTION_BIT(OptionGetMessage) | OPTION_BIT(OptionFormat), ShowPublisher },
    { L"qe", L"query-events", IDS_HELP_QE, 1, 1,
      COMMON | SOURCE | OPTION_BIT(OptionBookmark) | OPTION_BIT(OptionSaveBookmark) | OPTION_BIT(OptionReverse) |
      OPTION_BIT(OptionFormat) | OPTION_BIT(OptionLocale) | OPTION_BIT(OptionCount) | OPTION_BIT(OptionElement),
      QueryEvents },
    { L"gli", L"get-loginfo", IDS_HELP_GLI, 1, 1, COMMON | OPTION_BIT(OptionLogFile), ShowLogStatus },
    { L"epl", L"export-log", IDS_HELP_EPL, 2, 2, COMMON | SOURCE | OPTION_BIT(OptionOverwrite), ExportLog },
    { L"al", L"archive-log", IDS_HELP_AL, 1, 1, COMMON | OPTION_BIT(OptionLocale), ArchiveLog },
    { L"cl", L"clear-log", IDS_HELP_CL, 1, 1, COMMON | OPTION_BIT(OptionBackup), ClearLog },
    { L"im", L"install-manifest", IDS_HELP_IM, 1, 1,
      COMMON | FILES, InstallManifest },
    { L"um", L"uninstall-manifest", IDS_HELP_UM, 1, 1, COMMON | FILES, UninstallManifest },
};

static BOOL
IsThisComputer(PCWSTR Name)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = ARRAYSIZE(Computer);

    return wcscmp(Name, L".") == 0 || _wcsicmp(Name, L"localhost") == 0 ||
           (GetComputerNameW(Computer, &Length) && _wcsicmp(Name, Computer) == 0);
}

static VOID
AskPassword(PCWSTR User, PWSTR Password, DWORD Size)
{
    const HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    PWSTR Prompt;
    DWORD Mode, Length;

    if (!GetConsoleMode(Input, &Mode))
        return;
    Prompt = LoadText(IDS_ASK_PASSWORD, User);
    if (Prompt != NULL)
    {
        ReportText(Prompt);
        LocalFree(Prompt);
    }
    SetConsoleMode(Input, (Mode | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT) & ~ENABLE_ECHO_INPUT);
    if (!ReadConsoleW(Input, Password, Size - 1, &Length, NULL))
        Length = 0;
    SetConsoleMode(Input, Mode);
    ReportText(L"\r\n");
    Password[Length] = UNICODE_NULL;
    Password[wcscspn(Password, L"\r\n")] = UNICODE_NULL;
}

static DWORD
OpenSession(PCOMMAND_LINE Line)
{
    static const PCWSTR Methods[] = { L"Default", L"Negotiate", L"Kerberos", L"NTLM" };
    WCHAR User[512], Password[256] = L"";
    EVT_RPC_LOGIN Login = { 0 };
    PWSTR Separator;
    DWORD Error;
    ULONG i;

    if (Line->Values[OptionRemote] == NULL || IsThisComputer(Line->Values[OptionRemote]))
        return ERROR_SUCCESS;
    Login.Server = (PWSTR)Line->Values[OptionRemote];
    Login.Flags = EvtRpcLoginAuthNegotiate;
    for (i = 0; Line->Values[OptionAuthentication] != NULL && i < ARRAYSIZE(Methods); i++)
    {
        if (_wcsicmp(Line->Values[OptionAuthentication], Methods[i]) == 0)
            Login.Flags = i;
    }
    if (Line->Values[OptionUser] != NULL)
    {
        lstrcpynW(User, Line->Values[OptionUser], ARRAYSIZE(User));
        Separator = wcschr(User, L'\\');
        Login.User = User;
        if (Separator != NULL)
        {
            *Separator = UNICODE_NULL;
            Login.Domain = User;
            Login.User = Separator + 1;
        }
        Login.Password = (PWSTR)Line->Values[OptionPassword];
        if (Login.Password == NULL || wcscmp(Login.Password, L"*") == 0)
        {
            AskPassword(Line->Values[OptionUser], Password, ARRAYSIZE(Password));
            Login.Password = Password;
        }
    }
    SetLastError(ERROR_NOT_SUPPORTED);
    Line->Session = EvtOpenSession(EvtRpcLogin, &Login, 0, 0);
    Error = GetLastError();
    SecureZeroMemory(Password, sizeof(Password));
    return Line->Session != NULL ? ERROR_SUCCESS : Report(Error, IDS_OPEN_SESSION, Login.Server);
}

static const COMMAND *
FindCommand(PCWSTR Name)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Commands); i++)
    {
        if (_wcsicmp(Name, Commands[i].Short) == 0 || _wcsicmp(Name, Commands[i].Long) == 0)
            return &Commands[i];
    }
    return NULL;
}

int
wmain(int Count, WCHAR **Arguments)
{
    const COMMAND *Command;
    COMMAND_LINE Line = { { 0 } };
    PCWSTR Name = NULL;
    BOOL Help = FALSE;
    DWORD Error;
    int Index;

    for (Index = 1; Index < Count; Index++)
    {
        if (IsHelpOption(Arguments[Index]))
            Help = TRUE;
        else if (Name == NULL && *Arguments[Index] != L'/' && *Arguments[Index] != L'-')
            Name = Arguments[Index];
    }
    if (Name == NULL)
    {
        PrintResource(IDS_HELP);
        if (!Help)
            ReportResource(IDS_NO_COMMAND);
        return ERROR_SUCCESS;
    }
    Command = FindCommand(Name);
    if (Command == NULL)
        return Report(ERROR_INVALID_PARAMETER, IDS_BAD_COMMAND, Name);
    if (Help)
    {
        PrintResource(Command->Help);
        return ERROR_SUCCESS;
    }
    Error = ParseCommandLine(Command, Count - 1, Arguments + 1, &Line);
    if (Error == ERROR_SUCCESS)
        Error = OpenSession(&Line);
    if (Error == ERROR_SUCCESS)
        Error = Command->Run(&Line);
    if (Line.Session != NULL)
        EvtClose(Line.Session);
    return Error;
}
