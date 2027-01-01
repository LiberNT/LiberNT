/*
 * PROJECT:     LiberNT DOSKEY
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Manage aliases, command history and console editing modes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <libernt/wincon_undoc.h>
#include <libernt/lntcmd.h>
#include "doskey.h"

typedef enum _CONSOLE_LIST
{
    Macros,
    Executables,
    History
} CONSOLE_LIST;

static BOOL
PrintList(CONSOLE_LIST Kind, PCWSTR Name)
{
    DWORD Size, Used;
    PWSTR Buffer, Item;
    BOOL Success = TRUE;

    if (Kind == Executables)
        Size = GetConsoleAliasExesLengthW();
    else if (Kind == History)
        Size = GetConsoleCommandHistoryLengthW(Name);
    else
        Size = GetConsoleAliasesLengthW(Name);
    if (!Size)
        return TRUE;
    if (Size % sizeof(WCHAR) || Size > MAXDWORD - sizeof(WCHAR))
        return FALSE;

    Buffer = calloc(1, Size + sizeof(WCHAR));
    if (!Buffer)
        return FALSE;
    if (Kind == Executables)
        Used = GetConsoleAliasExesW(Buffer, Size);
    else if (Kind == History)
        Used = GetConsoleCommandHistoryW(Buffer, Size, Name);
    else
        Used = GetConsoleAliasesW(Buffer, Size, Name);
    if (!Used || Used > Size || Used % sizeof(WCHAR))
    {
        free(Buffer);
        return FALSE;
    }

    for (Item = Buffer; Item < Buffer + Used / sizeof(WCHAR) && *Item; Item += wcslen(Item) + 1)
    {
        if (Kind == Executables)
        {
            CmdPrint(STD_OUTPUT_HANDLE, L"[%ls]\n", Item);
            if (!PrintList(Macros, Item))
                Success = FALSE;
            CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        }
        else
            CmdPrint(STD_OUTPUT_HANDLE, L"%ls\n", Item);
    }
    free(Buffer);
    return Success;
}

static VOID
InvalidMacro(PCWSTR Line)
{
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_INVALID_MACRO_DEF, Line);
}

static BOOL
DefineMacro(PCWSTR Exe, PWSTR Line)
{
    PWSTR Value = wcschr(Line, L'=');

    if (!Value || Value == Line || Line + wcscspn(Line, L" \t") < Value)
    {
        InvalidMacro(Line);
        return TRUE;
    }
    *Value++ = UNICODE_NULL;
    return AddConsoleAliasW(Line, *Value ? Value : NULL, Exe);
}

static BOOL
ReadMacros(PCWSTR Exe, PCWSTR Path)
{
    FILE *File = _wfopen(Path, L"rt");
    SIZE_T Count = 0, Capacity = 0;
    PWSTR Line = NULL;
    BOOL Success = TRUE;
    wint_t Ch;

    if (!File)
        return FALSE;
    do
    {
        Ch = fgetwc(File);
        if (Ch == WEOF && ferror(File))
        {
            Success = FALSE;
            break;
        }
        if (Ch == WEOF || Ch == L'\n')
        {
            if (Count)
            {
                Line[Count] = UNICODE_NULL;
                if (!DefineMacro(Exe, Line))
                {
                    Success = FALSE;
                    break;
                }
                Count = 0;
            }
            continue;
        }
        if (Count + 1 >= Capacity)
        {
            PWSTR Larger;

            if (Capacity > (SIZE_T)-1 / (2 * sizeof(WCHAR)))
            {
                Success = FALSE;
                break;
            }
            Capacity = Capacity ? Capacity * 2 : 256;
            Larger = realloc(Line, Capacity * sizeof(WCHAR));
            if (!Larger)
            {
                Success = FALSE;
                break;
            }
            Line = Larger;
        }
        Line[Count++] = Ch;
    } while (Ch != WEOF);

    free(Line);
    fclose(File);
    return Success;
}

static BOOL
SetInsertion(BOOL Insert)
{
    HANDLE Input;
    DWORD Mode;
    BOOL Success;

    Input = CreateFileW(L"CONIN$",
                        GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL,
                        OPEN_EXISTING,
                        0,
                        NULL);
    if (Input == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = GetConsoleMode(Input, &Mode);
    if (Success)
    {
        Mode |= ENABLE_EXTENDED_FLAGS;
        Mode = Insert ? Mode | ENABLE_INSERT_MODE : Mode & ~ENABLE_INSERT_MODE;
        Success = SetConsoleMode(Input, Mode);
    }
    CloseHandle(Input);
    return Success;
}

static PWSTR
TakeOption(PWSTR *Rest)
{
    PWSTR Begin = *Rest, Out = Begin, In = Begin;
    BOOL Quoted = FALSE;

    while (*In)
    {
        if (*In == L'"')
            Quoted = !Quoted;
        else if (!Quoted && (*In == L' ' || *In == L'\t'))
            break;
        else
            *Out++ = *In;
        ++In;
    }
    *Rest = In + wcsspn(In, L" \t");
    *Out = UNICODE_NULL;
    return Begin;
}

static BOOL
ProcessOptions(PWSTR Line)
{
    PCWSTR Exe = L"cmd.exe";

    TakeOption(&Line);
    while (*Line == L'/')
    {
        PWSTR Option = TakeOption(&Line);

        if (!wcscmp(Option, L"/?"))
        {
            CmdPrintResource(STD_OUTPUT_HANDLE, IDS_HELP);
            return TRUE;
        }
        if (!_wcsnicmp(Option, L"/exename=", 9) && Option[9])
            Exe = Option + 9;
        else if (!_wcsicmp(Option, L"/reinstall"))
            ExpungeConsoleCommandHistoryW(Exe);
        else if (!_wcsicmp(Option, L"/history") || !_wcsicmp(Option, L"/h"))
            return PrintList(History, Exe);
        else if (!_wcsicmp(Option, L"/macros") || !_wcsicmp(Option, L"/m"))
            return PrintList(Macros, Exe);
        else if (!_wcsnicmp(Option, L"/macros:", 8) || !_wcsnicmp(Option, L"/m:", 3))
        {
            PCWSTR Target = wcschr(Option, L':') + 1;

            return !_wcsicmp(Target, L"all") ? PrintList(Executables, NULL) : PrintList(Macros, Target);
        }
        else if (!_wcsnicmp(Option, L"/macrofile=", 11) && Option[11])
        {
            if (!ReadMacros(Exe, Option + 11))
                return FALSE;
        }
        else if (!_wcsnicmp(Option, L"/listsize=", 10) && Option[10])
        {
            PWSTR End;
            ULONG Size;

            errno = 0;
            Size = wcstoul(Option + 10, &End, 10);
            if (*End || Option[10] == L'-' || errno == ERANGE)
            {
                InvalidMacro(Option);
                return TRUE;
            }
            if (!SetConsoleNumberOfCommandsW(Size, Exe))
                return FALSE;
        }
        else if (!_wcsicmp(Option, L"/insert") || !_wcsicmp(Option, L"/overstrike"))
        {
            if (!SetInsertion(!_wcsicmp(Option, L"/insert")))
                return FALSE;
        }
        else
        {
            InvalidMacro(Option);
            return TRUE;
        }
    }
    return !*Line || DefineMacro(Exe, Line);
}

int
wmain(VOID)
{
    PWSTR Line = _wcsdup(GetCommandLineW());
    BOOL Success;

    if (!Line)
        return 1;
    Success = ProcessOptions(Line);
    free(Line);
    return Success ? 0 : 1;
}
