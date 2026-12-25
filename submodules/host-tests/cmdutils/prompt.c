/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the REG prompt with Turkish answers and an English fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <wchar.h>
#include <wctype.h>

#define TRUE 1
#define FALSE 0
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
typedef wchar_t WCHAR;
typedef int BOOL;

static const WCHAR *Input;
static unsigned Prompts;
static int Failures;
static BOOL Missing;

static int
LoadText(const WCHAR *Text, WCHAR *Buffer, size_t Size)
{
    size_t Length = wcslen(Text);

    if (Missing)
    {
        Buffer[0] = 0;
        return 0;
    }
    if (Length >= Size)
        Length = Size - 1;
    wmemcpy(Buffer, Text, Length);
    Buffer[Length] = 0;
    return (int)Length;
}

#define LoadStringW(module, id, buf, size) ((void)(module), LoadText(id, buf, size))
#define STRING_OVERWRITE_VALUE 205
#define STRING_DEFAULT_VALUE L"(Default)"
#define GetModuleHandleW(name) NULL
typedef void *HMODULE;

static void
output_message(unsigned Id, const WCHAR *Value)
{
    if (Id != STRING_OVERWRITE_VALUE || wcscmp(Value, L"test") != 0)
        ++Failures;
    ++Prompts;
}

static WCHAR
read_answer(void)
{
    return *Input ? *Input++ : WEOF;
}

#include "prompt.h"

static void
CheckAnswer(const WCHAR *Reply, BOOL Expected, unsigned Count)
{
    BOOL Result;

    Input = Reply;
    Prompts = 0;
    Result = ask_confirm(STRING_OVERWRITE_VALUE, L"test");
    if (Result != Expected || Prompts != Count)
    {
        fprintf(stderr, "%ls returned %d after %u prompts\n", Reply, Result, Prompts);
        ++Failures;
    }
}

int main(void)
{
    if (!wcsstr(STRING_LNT_OVERWRITE_VALUE, L"(Yes/No)") ||
        wcscmp(STRING_YES, L"E") != 0 || wcscmp(STRING_NO, L"H") != 0)
        return 1;
    CheckAnswer(L"y", TRUE, 1);
    CheckAnswer(L"N", FALSE, 1);
    CheckAnswer(L"En", FALSE, 2);
    CheckAnswer(L"hY", TRUE, 2);
    CheckAnswer(L"", FALSE, 1);
    Missing = TRUE;
    CheckAnswer(L"y", FALSE, 0);
    return Failures != 0;
}
