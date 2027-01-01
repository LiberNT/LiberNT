/*
 * PROJECT:     LiberNT Console Code Page Command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Query and change the input and output code pages of a console
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <limits.h>
#include <stdlib.h>
#include <libernt/lntcmd.h>
#include "resource.h"

static PCWSTR
Arguments(VOID)
{
    PCWSTR Cursor = GetCommandLineW();
    BOOL Quoted = FALSE;

    while (*Cursor)
    {
        if (*Cursor == L'"')
            Quoted = !Quoted;
        else if (!Quoted && (*Cursor == L' ' || *Cursor == L'\t'))
            break;
        ++Cursor;
    }
    return Cursor + wcsspn(Cursor, L" \t");
}

static BOOL
ParseNumber(PCWSTR Word, UINT *Page)
{
    PCWSTR Digit;
    UINT Value = 0;

    if (Word[wcsspn(Word, L"0123456789+-")])
        return FALSE;
    Digit = Word + (*Word == L'+' || *Word == L'-');
    while (*Digit >= L'0' && *Digit <= L'9')
    {
        UINT Next = *Digit++ - L'0';

        if (Value > (INT_MAX - Next) / 10)
            return FALSE;
        Value = Value * 10 + Next;
    }
    *Page = *Word == L'-' ? 0 : Value;
    return TRUE;
}

static BOOL
ChangePage(UINT Page)
{
    UINT Original = GetConsoleCP();

    if (!Page || !Original || !SetConsoleCP(Page))
        return FALSE;
    if (SetConsoleOutputCP(Page))
        return TRUE;
    SetConsoleCP(Original);
    return FALSE;
}

int
wmain(VOID)
{
    PCWSTR Text = Arguments();
    UINT Page = 0;

    if (!*Text)
        Page = GetConsoleCP();
    else
    {
        PWSTR Copy = _wcsdup(Text);
        PWSTR Word, Extra;
        BOOL Help;

        if (!Copy)
            return 1;
        Word = wcstok(Copy, L" \t");
        Extra = wcstok(NULL, L" \t");
        Help = !wcscmp(Word, L"/?");
        if (!Help && !ParseNumber(Word, &Page))
            Extra = Word;
        if (Extra)
        {
            CmdPrintResource(STD_ERROR_HANDLE, STRING_ERROR_INVALID_PARAM_FORMAT, Extra);
            free(Copy);
            return 1;
        }
        free(Copy);
        if (Help)
        {
            CmdPrintResource(STD_OUTPUT_HANDLE, STRING_CHCP_HELP);
            return 0;
        }
        if (!ChangePage(Page))
        {
            CmdPrintResource(STD_ERROR_HANDLE, STRING_CHCP_ERROR4);
            return 1;
        }
    }
    CmdPrintResource(STD_OUTPUT_HANDLE, STRING_CHCP_ERROR1, Page);
    return 0;
}
