/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the CMD prompt with French answers and an English fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/shell/cmd/builtins.c"
#include <hostwine.h>

#define INPUT ((HANDLE)(ULONG_PTR)7)
#define QUESTION ((WCHAR *)(ULONG_PTR)0x1000)

WCHAR quals[MAXSTRING], param1[MAXSTRING], param2[MAXSTRING];
int errorlevel;
struct batch_context *context;
static const WCHAR *Input;
static unsigned Prompts, Frees;
static BOOL Missing;

HANDLE WINAPI GetStdHandle(DWORD Id) { return Id == STD_INPUT_HANDLE ? INPUT : NULL; }
BOOL WINAPI GetConsoleMode(HANDLE Handle, LPDWORD Mode) { return Handle == INPUT; }
RETURN_CODE WCMD_output_flush(void) { return NO_ERROR; }

int WINAPI
LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, int Size)
{
    HOST_CHECK(Id == WCMD_LNT_OVERWRITE_KEYS);
    Buffer[0] = 0;
    if (Missing)
        return 0;
    HOST_CHECK(wcslen(TEST_LNT_OVERWRITE_KEYS) < (size_t)Size);
    wcscpy(Buffer, TEST_LNT_OVERWRITE_KEYS);
    return (int)wcslen(Buffer);
}

WCHAR *
WCMD_LoadMessage(UINT Id)
{
    HOST_CHECK(Id == WCMD_LNT_OVERWRITE);
    return L"%1?";
}

WCHAR * WINAPIV
WCMD_format_string(const WCHAR *Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    HOST_CHECK(!wcscmp(Format, L"%1?") && !wcscmp(va_arg(Arguments, const WCHAR *), L"test"));
    va_end(Arguments);
    return QUESTION;
}

RETURN_CODE
WCMD_output_asis(const WCHAR *Text)
{
    HOST_CHECK(Text == QUESTION);
    ++Prompts;
    return NO_ERROR;
}

HLOCAL WINAPI
LocalFree(HLOCAL Memory)
{
    HOST_CHECK(Memory == (HLOCAL)QUESTION);
    ++Frees;
    return NULL;
}

WCHAR *
WCMD_fgets(WCHAR *Line, DWORD Size, HANDLE Handle)
{
    HOST_CHECK(Size >= 2 && Handle == INPUT);
    if (!*Input)
        return NULL;
    Line[0] = *Input++;
    Line[1] = 0;
    return Line;
}

static void
CheckAnswer(const WCHAR *Reply, BOOL Expected, BOOL ExpectedAll, unsigned Count)
{
    BOOL Result, All = FALSE;

    Input = Reply;
    Prompts = Frees = 0;
    Result = WCMD_ask_overwrite(L"test", &All);
    HOST_CHECK_MSG(Result == Expected && All == ExpectedAll, "answer %c: %d, all %d", (char)Reply[0], Result, All);
    HOST_CHECK_MSG(Prompts == Count && Frees == Count, "answer %c: %u prompts, %u freed", (char)Reply[0], Prompts, Frees);
}

int main(void)
{
    HOST_CHECK(wcsstr(TEST_LNT_OVERWRITE, L"(Yes/No/All)") != NULL);
    HOST_CHECK(!wcscmp(TEST_YES, L"O") && !wcscmp(TEST_NO, L"N") && !wcscmp(TEST_ALL, L"T"));
    CheckAnswer(L"y", TRUE, FALSE, 1);
    CheckAnswer(L"N", FALSE, FALSE, 1);
    CheckAnswer(L"a", TRUE, TRUE, 1);
    CheckAnswer(L"On", FALSE, FALSE, 2);
    CheckAnswer(L"tY", TRUE, FALSE, 2);
    CheckAnswer(L"", FALSE, FALSE, 1);
    Missing = TRUE;
    CheckAnswer(L"a", FALSE, FALSE, 0);
    return HOST_CHECK_DONE();
}
