/*
 * PROJECT:     LiberNT Network Shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command interpreter of netsh.exe
 * COPYRIGHT:   Copyright 2023 Eric Kohl <eric.kohl@reactos.org>
 *              Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

static
BOOL
IsHelpToken(
    _In_ PCWSTR Token)
{
    return !_wcsicmp(Token, L"?") || !_wcsicmp(Token, L"/?") || !_wcsicmp(Token, L"-?") || !_wcsicmp(Token, L"help");
}

static
BOOL
IsAvailable(
    _In_ PNS_OSVERSIONCHECK VersionCheck,
    _In_ DWORD Flags)
{
    if (!CheckOsVersion(VersionCheck))
        return FALSE;
    if ((Flags & CMD_FLAG_LOCAL) && g_pszMachine != NULL)
        return FALSE;
    if ((Flags & CMD_FLAG_ONLINE) && !g_bOnline)
        return FALSE;
    return TRUE;
}

static
PCOMMAND_ENTRY
FindCommand(
    _In_ PCWSTR Token,
    _In_opt_ PCOMMAND_ENTRY Command)
{
    for (; Command != NULL; Command = Command->pNext)
    {
        if (MatchToken(Token, Command->pwszCmdToken))
            return Command;
    }
    return NULL;
}

static
PCOMMAND_GROUP
FindGroup(
    _In_ PCWSTR Token,
    _In_ PCONTEXT_ENTRY Context)
{
    PCOMMAND_GROUP Group;

    for (Group = Context->pGroupListHead; Group != NULL; Group = Group->pNext)
    {
        if (MatchToken(Token, Group->pwszCmdGroupToken))
            return Group;
    }
    return NULL;
}

static
PCONTEXT_ENTRY
FindSubContext(
    _In_ PCWSTR Token,
    _In_ PCONTEXT_ENTRY Context)
{
    PCONTEXT_ENTRY SubContext;

    for (SubContext = Context->pSubContextHead; SubContext != NULL; SubContext = SubContext->pNext)
    {
        if (MatchToken(Token, SubContext->pszContextName))
            return SubContext;
    }
    return NULL;
}

typedef enum _COMMAND_RESULT
{
    CommandFinished,
    CommandContinues
} COMMAND_RESULT;

static
COMMAND_RESULT
RunCommand(
    _In_ PCONTEXT_ENTRY Context,
    _In_opt_ PCOMMAND_GROUP Group,
    _In_ PCOMMAND_ENTRY Command,
    _In_ LPWSTR *Arguments,
    _Inout_ PDWORD Index,
    _In_ DWORD Count,
    _Inout_ PBOOL Done,
    _Out_ PDWORD Error)
{
    ASSERT(*Index < Count);

    *Error = ERROR_SUCCESS;
    if (!IsAvailable(Command->pfnOsVersionCheck, Command->dwFlags))
    {
        *Error = ERROR_CMD_NOT_FOUND;
        return CommandFinished;
    }
    if (*Index + 2 == Count && IsHelpToken(Arguments[*Index + 1]))
    {
        PrintCommandHelp(Context, Group, Command);
        return CommandFinished;
    }
    if (Command->pfnCmdHandler == NULL)
        return CommandFinished;

    (*Index)++;
    *Error = Command->pfnCmdHandler(g_pszMachine, Arguments, *Index, Count, 0, NULL, Done);
    switch (*Error)
    {
        case ERROR_SUCCESS:
            if (!_wcsicmp(Command->pwszCmdToken, L"pushd") && *Index < Count)
                return CommandContinues;
            break;

        case ERROR_SHOW_USAGE:
            PrintCommandHelp(Context, Group, Command);
            *Error = ERROR_SUPPRESS_OUTPUT;
            break;

        case ERROR_INVALID_SYNTAX:
            PrintError(NULL, ERROR_INVALID_SYNTAX);
            PrintCommandHelp(Context, Group, Command);
            *Error = ERROR_SUCCESS;
            break;
    }
    return CommandFinished;
}

static
DWORD
InterpretCommand(
    _In_ LPWSTR *Arguments,
    _In_ DWORD Count,
    _Inout_ PBOOL Done)
{
    PCONTEXT_ENTRY Context, SubContext;
    PCOMMAND_ENTRY Command;
    PCOMMAND_GROUP Group;
    BOOL Descended = FALSE;
    DWORD Index = 0, Error;

    if (Count == 0)
        return ERROR_SUCCESS;
    if (pCurrentContext == NULL)
        pCurrentContext = pRootContext;
    if (Count == 1 && (!_wcsicmp(Arguments[0], L"?") || !_wcsicmp(Arguments[0], L"help")))
    {
        PrintContextHelp(pCurrentContext);
        return ERROR_SUCCESS;
    }

    Context = pCurrentContext;
    while (Index < Count)
    {
        Command = FindCommand(Arguments[Index], Context->pCommandListHead);
        if (Command != NULL)
        {
            if (RunCommand(Context, NULL, Command, Arguments, &Index, Count, Done, &Error) == CommandContinues)
                continue;
            return Error;
        }

        Group = FindGroup(Arguments[Index], Context);
        if (Group != NULL)
        {
            if (!IsAvailable(Group->pfnOsVersionCheck, Group->dwFlags))
                return ERROR_CMD_NOT_FOUND;
            if (Index + 1 == Count || IsHelpToken(Arguments[Index + 1]))
            {
                PrintGroupHelp(Context, Group->pwszCmdGroupToken, TRUE);
                return ERROR_SUCCESS;
            }
            Index++;
            Command = FindCommand(Arguments[Index], Group->pCommandListHead);
            if (Command == NULL)
                return ERROR_CMD_NOT_FOUND;
            if (RunCommand(Context, Group, Command, Arguments, &Index, Count, Done, &Error) == CommandContinues)
                continue;
            return Error;
        }

        SubContext = FindSubContext(Arguments[Index], Context);
        if (SubContext != NULL)
        {
            if (!IsAvailable(SubContext->pfnOsVersionCheck, SubContext->dwFlags))
                return ERROR_CMD_NOT_FOUND;
            if (SubContext == pCurrentContext)
                return Index + 1 == Count ? ERROR_SUCCESS : ERROR_CMD_NOT_FOUND;
            if (Index + 1 == Count)
            {
                pCurrentContext = SubContext;
                return SubContext->pfnConnectFn ? SubContext->pfnConnectFn(g_pszMachine) : ERROR_SUCCESS;
            }
            if (IsHelpToken(Arguments[Index + 1]))
            {
                PrintContextHelp(SubContext);
                return ERROR_SUCCESS;
            }
            Context = SubContext;
            Index++;
            Descended = TRUE;
            continue;
        }

        /* TODO: the commands of the parent contexts below a subcontext named on the line (interface dump) */
        if (Context->pParentContext == NULL || Descended)
            return ERROR_CMD_NOT_FOUND;
        Context = Context->pParentContext;
        Index = 0;
    }
    return ERROR_SUCCESS;
}

static
VOID
PrintCommandError(
    _In_ DWORD Error,
    _In_ LPWSTR *Arguments,
    _In_ DWORD Count)
{
    LPWSTR Line = MergeStrings(Arguments, Count);

    if (Line == NULL)
    {
        PrintError(NULL, ERROR_NOT_ENOUGH_MEMORY);
        return;
    }
    PrintError(NULL, Error, Line);
    HeapFree(GetProcessHeap(), 0, Line);
}

DWORD
InterpretArguments(
    _In_ LPWSTR *Arguments,
    _In_ DWORD Count)
{
    BOOL Done = FALSE;
    DWORD Error = InterpretCommand(Arguments, Count, &Done);

    if (Error != ERROR_SUCCESS && Error != ERROR_SUPPRESS_OUTPUT)
    {
        PrintCommandError(Error, Arguments, Count);
        if (Error != ERROR_CMD_NOT_FOUND)
            ConPuts(StdOut, L"\n");
    }
    return Error;
}

static
DWORD
SplitLine(
    _Inout_ LPWSTR Line,
    _Out_writes_(MAX_ARGS_COUNT) LPWSTR *Arguments)
{
    BOOL InQuotes = FALSE, InToken = FALSE;
    DWORD Count = 0, Index;
    LPWSTR Next;

    for (Next = Line; *Next != UNICODE_NULL; Next++)
    {
        if (*Next == L'"')
            InQuotes = !InQuotes;
        if (*Next == L'\n' || (iswspace(*Next) && !InQuotes))
        {
            *Next = UNICODE_NULL;
            InToken = FALSE;
            continue;
        }
        if (!InToken && Count < MAX_ARGS_COUNT)
            Arguments[Count++] = Next;
        InToken = TRUE;
    }

    for (Index = 0; Index < Count; Index++)
    {
        LPWSTR Open = wcschr(Arguments[Index], L'"');
        LPWSTR Close = Open ? wcschr(Open + 1, L'"') : NULL;

        if (Close == NULL)
            continue;
        MoveMemory(Open, Open + 1, (Close - Open - 1) * sizeof(WCHAR));
        MoveMemory(Close - 1, Close + 1, (wcslen(Close + 1) + 1) * sizeof(WCHAR));
    }
    return Count;
}

DWORD
InterpretLine(
    _In_ LPWSTR pszInputLine)
{
    LPWSTR Arguments[MAX_ARGS_COUNT];
    DWORD Count = SplitLine(pszInputLine, Arguments);

    return InterpretArguments(Arguments, Count);
}

static
VOID
PrintPrompt(
    _In_ PCONTEXT_ENTRY Context)
{
    if (Context != pRootContext)
    {
        PrintPrompt(Context->pParentContext);
        ConPuts(StdOut, L" ");
    }
    ConPuts(StdOut, Context->pszContextName);
}

DWORD
InterpretInteractive(VOID)
{
    WCHAR Line[MAX_STRING_SIZE];
    LPWSTR Arguments[MAX_ARGS_COUNT];
    DWORD Count, Error, Result = ERROR_SUCCESS;
    BOOL Done = FALSE;

    while (!Done)
    {
        if (g_pszMachine != NULL)
            ConPrintf(StdOut, L"[%s] ", g_pszMachine);
        PrintPrompt(pCurrentContext);
        ConPuts(StdOut, L">");
        if (fgetws(Line, ARRAYSIZE(Line), stdin) == NULL)
            break;

        Count = SplitLine(Line, Arguments);
        if (Count == 0)
            continue;
        Error = InterpretCommand(Arguments, Count, &Done);
        if (Error == ERROR_SUPPRESS_OUTPUT)
            continue;
        if (Error != ERROR_SUCCESS)
        {
            Result = Error;
            PrintCommandError(Error, Arguments, Count);
        }
        ConPuts(StdOut, L"\n");
    }
    return Result;
}
