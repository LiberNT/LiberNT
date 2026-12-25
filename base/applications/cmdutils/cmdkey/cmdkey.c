/*
 * PROJECT:     LiberNT Credential Command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists, saves and deletes the credentials of the user
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdarg.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <wincon.h>
#include <wincred.h>
#include <conutils.h>

#include "resource.h"

typedef enum _SWITCH
{
    SwitchAdd,
    SwitchGeneric,
    SwitchDelete,
    SwitchList,
    SwitchUser,
    SwitchPass,
    SwitchSmartcard,
    SwitchRas,
    SwitchCount
} SWITCH;

static const PCWSTR SwitchNames[SwitchCount] =
    { L"add", L"generic", L"delete", L"list", L"user", L"pass", L"smartcard", L"ras" };

static BOOL Given[SwitchCount];
static PCWSTR Values[SwitchCount];

static int Fail(DWORD Error)
{
    ConResPuts(StdOut, IDS_PREFIX);
    ConMsgPuts(StdOut, FORMAT_MESSAGE_FROM_SYSTEM, NULL, Error, LANG_USER_DEFAULT);
    return 1;
}

static int Usage(UINT Text)
{
    ConResPuts(StdOut, IDS_INCORRECT);
    if (Text == IDS_HELP)
    {
        ConResPuts(StdOut, IDS_HELP);
        return 0;
    }
    ConResPuts(StdOut, IDS_USAGE);
    ConResPuts(StdOut, Text);
    return 0;
}

static SWITCH FindSwitch(PCWSTR Name, SIZE_T Length)
{
    SWITCH Switch;

    for (Switch = SwitchAdd; Length != 0 && Switch < SwitchCount; Switch++)
        if (!_wcsnicmp(Name, SwitchNames[Switch], Length))
            return Switch;
    return SwitchCount;
}

static int List(PCWSTR Name)
{
    PCREDENTIALW *Credentials;
    DWORD Count, Index, Error;

    if (Name != NULL)
        ConResPrintf(StdOut, IDS_LIST_NAME, Name);
    else
        ConResPuts(StdOut, IDS_LIST_ALL);
    if (!CredEnumerateW(Name, Name != NULL ? 0 : CRED_ENUMERATE_ALL_CREDENTIALS, &Count, &Credentials))
    {
        Error = GetLastError();
        if (Error != ERROR_NOT_FOUND)
            return Fail(Error);
        ConResPuts(StdOut, IDS_NONE);
        return 0;
    }
    for (Index = 0; Index < Count; Index++)
    {
        PCREDENTIALW Credential = Credentials[Index];

        ConResPrintf(StdOut, IDS_TARGET, Credential->TargetName);
        if (Credential->Type == CRED_TYPE_GENERIC)
            ConResPuts(StdOut, IDS_TYPE_GENERIC);
        else if (Credential->Type == CRED_TYPE_DOMAIN_PASSWORD)
            ConResPuts(StdOut, IDS_TYPE_DOMAIN);
        else
            ConResPrintf(StdOut, IDS_TYPE_OTHER, Credential->Type);
        if (Credential->UserName != NULL)
            ConResPrintf(StdOut, IDS_USER, Credential->UserName);
        if (Credential->Persist == CRED_PERSIST_SESSION)
            ConResPuts(StdOut, IDS_SESSION);
        else if (Credential->Persist == CRED_PERSIST_LOCAL_MACHINE)
            ConResPuts(StdOut, IDS_MACHINE);
        ConResPuts(StdOut, IDS_END);
    }
    CredFree(Credentials);
    return 0;
}

static int Delete(PCWSTR Name)
{
    static const DWORD Types[] = { CRED_TYPE_GENERIC, CRED_TYPE_DOMAIN_PASSWORD };
    DWORD Index, Error = ERROR_NOT_FOUND;
    BOOL Deleted = FALSE;

    for (Index = 0; Index < ARRAYSIZE(Types); Index++)
    {
        if (CredDeleteW(Name, Types[Index], 0))
            Deleted = TRUE;
        else if (GetLastError() != ERROR_NOT_FOUND && GetLastError() != ERROR_INVALID_PARAMETER)
            Error = GetLastError();
    }
    if (!Deleted)
        return Fail(Error);
    ConResPuts(StdOut, IDS_DELETED);
    return 0;
}

/* FALSE for a password that does not fit: one that is cut would be saved as another password */
static BOOL ReadPassword(PWSTR Password, DWORD Chars)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    char Line[3 * CREDUI_MAX_PASSWORD_LENGTH + 2];
    DWORD Mode, Length = 0, Got;
    BOOL Whole = TRUE;

    if (GetConsoleMode(Input, &Mode))
    {
        SetConsoleMode(Input, (Mode & ~ENABLE_ECHO_INPUT) | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT);
        if (!ReadConsoleW(Input, Password, Chars - 1, &Length, NULL))
            Length = 0;
        SetConsoleMode(Input, Mode);
    }
    else
    {
        while (Length < sizeof(Line) && ReadFile(Input, Line + Length, 1, &Got, NULL) && Got == 1 && Line[Length] != '\n')
            Length++;
        if (Length != 0)
        {
            Whole = Length < sizeof(Line);
            Length = MultiByteToWideChar(GetConsoleCP(), 0, Line, Length, Password, Chars - 1);
            Whole = Whole && Length != 0;
        }
        SecureZeroMemory(Line, sizeof(Line));
    }
    Password[Length] = UNICODE_NULL;
    Password[wcscspn(Password, L"\r\n")] = UNICODE_NULL;
    return Whole && wcslen(Password) <= CREDUI_MAX_PASSWORD_LENGTH;
}

static int Add(DWORD Type, PCWSTR Name)
{
    WCHAR Typed[CREDUI_MAX_PASSWORD_LENGTH + 4] = L"";
    PCWSTR Password = Values[SwitchPass];
    BOOL Ask = Given[SwitchPass] && Password == NULL;
    CREDENTIALW Credential = { 0 };
    DWORD Error = NO_ERROR;

    /* TODO: /smartcard; refused */
    if (Given[SwitchSmartcard])
        return Fail(ERROR_NOT_SUPPORTED);
    if (Values[SwitchUser] == NULL)
    {
        ConResPuts(StdOut, IDS_NEEDS_USER);
        return 1;
    }
    if (Ask)
    {
        ConResPrintf(StdOut, IDS_PASSWORD, Values[SwitchUser], Name);
        if (!ReadPassword(Typed, ARRAYSIZE(Typed)))
        {
            SecureZeroMemory(Typed, sizeof(Typed));
            return Fail(ERROR_INVALID_PARAMETER);
        }
    }
    if (Password == NULL)
        Password = Typed;
    Credential.Type = Type;
    Credential.TargetName = (PWSTR)Name;
    Credential.UserName = (PWSTR)Values[SwitchUser];
    Credential.Persist = CRED_PERSIST_ENTERPRISE;
    Credential.CredentialBlob = (PBYTE)Password;
    Credential.CredentialBlobSize = (DWORD)(wcslen(Password) * sizeof(WCHAR));
    if (!CredWriteW(&Credential, 0))
        Error = GetLastError();
    SecureZeroMemory(Typed, sizeof(Typed));
    if (Error != NO_ERROR)
        return Fail(Error);
    ConResPuts(StdOut, IDS_ADDED);
    if (Ask)
        ConPuts(StdOut, L"\n");
    return 0;
}

int wmain(int argc, WCHAR *argv[])
{
    static const UINT Usages[] = { IDS_USAGE_ADD, IDS_USAGE_GENERIC, IDS_USAGE_DELETE, IDS_USAGE_LIST };
    static const DWORD Allowed[] =
    {
        1 << SwitchAdd | 1 << SwitchUser | 1 << SwitchPass | 1 << SwitchSmartcard,
        1 << SwitchGeneric | 1 << SwitchUser | 1 << SwitchPass | 1 << SwitchSmartcard,
        1 << SwitchDelete | 1 << SwitchRas,
        1 << SwitchList,
    };
    SWITCH Command = SwitchCount, Last = SwitchCount, Switch;
    BOOL Stray = FALSE;
    int Index;

    ConInitStdStreams();
    if (argc < 2)
    {
        ConResPuts(StdOut, IDS_HELP);
        return 1;
    }
    for (Index = 1; Index < argc; Index++)
    {
        PCWSTR Argument = argv[Index], Colon;

        if (Argument[0] != L'/' && Argument[0] != L'-')
        {
            if (Last == SwitchCount || Values[Last] != NULL)
                Stray = TRUE;
            else
                Values[Last] = Argument;
            continue;
        }
        Argument++;
        if (!wcscmp(Argument, L"?"))
        {
            ConResPuts(StdOut, IDS_HELP);
            return 1;
        }
        Colon = wcschr(Argument, L':');
        Last = FindSwitch(Argument, Colon != NULL ? (SIZE_T)(Colon - Argument) : wcslen(Argument));
        if (Last == SwitchCount)
        {
            Usage(IDS_HELP);
            return 1;
        }
        Given[Last] = TRUE;
        if (Colon != NULL && Colon[1] != UNICODE_NULL)
            Values[Last] = Colon + 1;
        if (Command == SwitchCount && Last <= SwitchList)
            Command = Last;
    }
    if (Command == SwitchCount || Stray)
        return Usage(IDS_HELP);
    for (Switch = SwitchAdd; Switch < SwitchCount; Switch++)
        if (Given[Switch] && !(Allowed[Command] & (1 << Switch)))
            return Usage(Usages[Command]);

    if (Command == SwitchList)
        return List(Values[SwitchList]);
    if (Command == SwitchDelete && Given[SwitchRas] && Values[SwitchDelete] == NULL)
        return Delete(CRED_SESSION_WILDCARD_NAME_W);
    if (Values[Command] == NULL || (Command == SwitchDelete && Given[SwitchRas]))
        return Usage(Usages[Command]);
    if (Command == SwitchDelete)
        return Delete(Values[SwitchDelete]);
    return Add(Command == SwitchGeneric ? CRED_TYPE_GENERIC : CRED_TYPE_DOMAIN_PASSWORD, Values[Command]);
}
