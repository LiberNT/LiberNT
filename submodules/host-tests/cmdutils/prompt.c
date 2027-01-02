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
#include <hostres.h>

#define INPUT ((HANDLE)(ULONG_PTR)7)
#define OUTPUT ((HANDLE)(ULONG_PTR)8)

static const char *Input;
static unsigned Prompts;
static BOOL Missing;

HMODULE WINAPI GetModuleHandleW(LPCWSTR Name) { return NULL; }
HANDLE WINAPI GetStdHandle(DWORD Id) { return Id == STD_INPUT_HANDLE ? INPUT : OUTPUT; }
BOOL WINAPI GetConsoleMode(HANDLE Handle, LPDWORD Mode) { return FALSE; }
UINT WINAPI GetConsoleCP(void) { return 437; }

static INT
LoadMessage(UINT Id, PWSTR Buffer, INT Size)
{
    INT Length = HostLoadString(LANG_TURKISH, Id, Buffer, Size);

    return Length ? Length : HostLoadString(LANG_ENGLISH, Id, Buffer, Size);
}

static BOOL
MessageIs(UINT Id, PCWSTR Expected)
{
    WCHAR Text[16];

    return LoadMessage(Id, Text, ARRAY_SIZE(Text)) && !lstrcmpW(Text, Expected);
}

INT WINAPI
LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, INT Size)
{
    HOST_CHECK(Id == STRING_DEFAULT_VALUE || Id == STRING_LNT_CONFIRM_KEYS);
    Buffer[0] = 0;
    return Missing && Id == STRING_LNT_CONFIRM_KEYS ? 0 : LoadMessage(Id, Buffer, Size);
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
    PWSTR Text = malloc(256 * sizeof(WCHAR));

    HOST_CHECK(Id == STRING_LNT_OVERWRITE_VALUE && LoadMessage(Id, Text, 256));
    return Text;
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
    WCHAR Question[256];

    HOST_CHECK(LoadMessage(STRING_LNT_OVERWRITE_VALUE, Question, ARRAY_SIZE(Question)) && wcsstr(Question, L"(Yes/No)"));
    HOST_CHECK(MessageIs(STRING_YES, L"E") && MessageIs(STRING_NO, L"H"));
    CheckAnswer("y", TRUE, 1);
    CheckAnswer("N", FALSE, 1);
    CheckAnswer("En", FALSE, 2);
    CheckAnswer("hY", TRUE, 2);
    CheckAnswer("", FALSE, 1);
    Missing = TRUE;
    CheckAnswer("y", FALSE, 0);
    return HOST_CHECK_DONE();
}
