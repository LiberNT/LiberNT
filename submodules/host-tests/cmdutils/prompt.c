/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check the REG prompt with Turkish answers and an English fallback
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "base/applications/cmdutils/reg/reg.c"
#include <hostkernel32.h>
#include <hostwine.h>

#define INPUT ((HANDLE)(ULONG_PTR)7)
#define OUTPUT ((HANDLE)(ULONG_PTR)8)

static const char *Input;
static unsigned Prompts;
static BOOL Missing;

HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return NULL; }
HANDLE WINAPI GetStdHandle(DWORD Id) { return Id == STD_INPUT_HANDLE ? INPUT : OUTPUT; }
BOOL WINAPI GetConsoleMode(HANDLE Handle, LPDWORD Mode) { return FALSE; }
UINT WINAPI GetConsoleCP(void) { return 437; }

INT WINAPI
LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, INT Size)
{
    PCWSTR Text = Id == STRING_DEFAULT_VALUE ? L"(Default)" : Missing ? L"" : TEST_LNT_CONFIRM_KEYS;

    HOST_CHECK(Id == STRING_DEFAULT_VALUE || Id == STRING_LNT_CONFIRM_KEYS);
    HOST_CHECK(lstrlenW(Text) < Size);
    lstrcpyW(Buffer, Text);
    return lstrlenW(Text);
}

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Read, LPOVERLAPPED Overlapped)
{
    HOST_CHECK(File == INPUT && Size == 1);
    *Read = *Input != 0;
    if (*Input)
        *(char *)Buffer = *Input++;
    return TRUE;
}

PCWSTR
CmdLoadString(UINT Id)
{
    PWSTR Text = malloc(sizeof(TEST_LNT_OVERWRITE_VALUE));

    HOST_CHECK(Id == STRING_LNT_OVERWRITE_VALUE);
    return lstrcpyW(Text, TEST_LNT_OVERWRITE_VALUE);
}

VOID
CmdWrite(DWORD StdHandle, PCWSTR Text)
{
    HOST_CHECK(StdHandle == STD_OUTPUT_HANDLE && wcsstr(Text, L"test") && !wcschr(Text, L'%'));
    ++Prompts;
}

static void
CheckAnswer(const char *Reply, BOOL Expected, unsigned Count)
{
    WCHAR Name[] = L"test";
    BOOL Result;

    Input = Reply;
    Prompts = 0;
    Result = ask_confirm(STRING_OVERWRITE_VALUE, Name);
    HOST_CHECK_MSG(Result == Expected && Prompts == Count, "%s returned %d after %u prompts", Reply, Result, Prompts);
}

int main(void)
{
    HOST_CHECK(wcsstr(TEST_LNT_OVERWRITE_VALUE, L"(Yes/No)") != NULL);
    HOST_CHECK(!lstrcmpW(TEST_YES, L"E") && !lstrcmpW(TEST_NO, L"H"));
    CheckAnswer("y", TRUE, 1);
    CheckAnswer("N", FALSE, 1);
    CheckAnswer("En", FALSE, 2);
    CheckAnswer("hY", TRUE, 2);
    CheckAnswer("", FALSE, 1);
    Missing = TRUE;
    CheckAnswer("y", FALSE, 0);
    return HOST_CHECK_DONE();
}
