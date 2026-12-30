/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the CMD prompt with French answers and an English fallback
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

#define LoadStringW(module, id, buf, size) LoadText(id, buf, size)
#define MAX_PATH 260
#define GetStdHandle(id) 1
#define GetConsoleMode(input, mode) ((void)(mode), TRUE)
#define WCMD_LoadMessage(id) (id)
#define WCMD_format_string(message, name) ((void)(name), (message))
#define WCMD_output_asis(text) (++Prompts)
#define WCMD_output_flush() ((void)0)
#define LocalFree(ptr) ((void)(ptr))
typedef int HANDLE;
typedef unsigned DWORD;

static WCHAR *
WCMD_fgets(WCHAR *Line, size_t Size, HANDLE InputHandle)
{
    if (Size < 2 || InputHandle != GetStdHandle(STD_INPUT_HANDLE))
    {
        ++Failures;
        return NULL;
    }
    if (!*Input)
        return NULL;
    Line[0] = *Input++;
    Line[1] = 0;
    return Line;
}

#include "prompt.h"

static void
CheckAnswer(const WCHAR *Reply, BOOL Expected, BOOL ExpectedAll, unsigned Count)
{
    BOOL Result, All = FALSE;

    Input = Reply;
    Prompts = 0;
    Result = WCMD_ask_overwrite(L"test", &All);
    if (Result != Expected || All != ExpectedAll || Prompts != Count)
    {
        fprintf(stderr, "%ls returned %d, all %d after %u prompts\n", Reply, Result, All, Prompts);
        ++Failures;
    }
}

int main(void)
{
    if (!wcsstr(WCMD_LNT_OVERWRITE, L"(Yes/No/All)") ||
        wcscmp(WCMD_YES, L"O") != 0 || wcscmp(WCMD_NO, L"N") != 0 || wcscmp(WCMD_ALL, L"T") != 0)
        return 1;
    CheckAnswer(L"y", TRUE, FALSE, 1);
    CheckAnswer(L"N", FALSE, FALSE, 1);
    CheckAnswer(L"a", TRUE, TRUE, 1);
    CheckAnswer(L"On", FALSE, FALSE, 2);
    CheckAnswer(L"tY", TRUE, FALSE, 2);
    CheckAnswer(L"", FALSE, FALSE, 1);
    Missing = TRUE;
    CheckAnswer(L"a", FALSE, FALSE, 0);
    return Failures != 0;
}
