/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the reg command reads the answers to its prompts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>

#define KEY_ITSELF L"\\"

typedef struct _PROMPT_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    ULONG Prompts;
    PCWSTR Value;
    PCWSTR Data;
} PROMPT_TEST, *PPROMPT_TEST;

static WCHAR Key[64];

/* {K} names the test key */
static VOID
ExpandArguments(PCWSTR Text, PWSTR Target, SIZE_T Size)
{
    SIZE_T Used = 0;
    int Written;

    for (; *Text && Used + 1 < Size; ++Text)
    {
        if (Text[0] != L'{' || Text[1] != L'K' || Text[2] != L'}')
        {
            Target[Used++] = *Text;
            continue;
        }
        Written = swprintf(Target + Used, Size - Used, L"HKCU\\%ls", Key);
        if (Written < 0)
            break;
        Used += Written;
        Text += 2;
    }
    Target[Used] = UNICODE_NULL;
}

static BOOL
KeyExists(PCWSTR Name)
{
    HKEY Handle;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, Name, 0, KEY_READ, &Handle) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Handle);
    return TRUE;
}

/* Every prompt holds one question mark */
static ULONG
CountPrompts(PCSTR Text)
{
    ULONG Count = 0;

    for (; *Text; ++Text)
    {
        if (*Text == '?')
            ++Count;
    }
    return Count;
}

static VOID
CheckState(ULONG Index, const PROMPT_TEST *Test)
{
    WCHAR Data[32];
    DWORD Size = sizeof(Data);
    LSTATUS Error;
    BOOL Exists;

    if (!Test->Value)
        return;
    if (!wcscmp(Test->Value, KEY_ITSELF))
    {
        Exists = KeyExists(Key);
        ok(Exists == (Test->Data != NULL), "%lu: after reg %ls the key %s\n", Index, Test->Arguments,
           Exists ? "exists" : "is gone");
        return;
    }
    Error = RegGetValueW(HKEY_CURRENT_USER, Key, Test->Value, RRF_RT_REG_SZ, NULL, Data, &Size);
    if (!Test->Data)
    {
        ok(Error == ERROR_FILE_NOT_FOUND, "%lu: after reg %ls reading %ls returned %ld\n", Index, Test->Arguments,
           Test->Value, Error);
        return;
    }
    ok(Error == ERROR_SUCCESS, "%lu: after reg %ls reading %ls returned %ld\n", Index, Test->Arguments, Test->Value, Error);
    if (Error == ERROR_SUCCESS)
        ok(!wcscmp(Data, Test->Data), "%lu: after reg %ls %ls is '%ls', expected '%ls'\n", Index, Test->Arguments,
           Test->Value, Data, Test->Data);
}

START_TEST(reg)
{
    static const PROMPT_TEST Tests[] =
    {
        { L"add {K} /v S /d one /f", NULL, 0, 0, L"S", L"one" },
        { L"add {K} /v S /d two", "y\r\n", 0, 1, L"S", L"two" },
        { L"add {K} /v S /d three", "n\r\n", 0, 1, L"S", L"two" },
        { L"add {K} /v S /d four", "x\r\ny\r\n", 0, 3, L"S", L"four" },
        { L"add {K} /v S /d five", "yes\r\n", 0, 1, L"S", L"five" },
        { L"add {K} /v S /d six", "xy\r\ny\r\n", 0, 2, L"S", L"six" },
        { L"add {K} /v S /d seven", "\r\ny\r\n", 0, 2, L"S", L"seven" },
        { L"add {K} /v S /d eight", "\r\ry\r\n", 0, 3, L"S", L"eight" },
        { L"add {K} /v S /d nine", "\n\ny\r\n", 0, 3, L"S", L"nine" },
        { L"delete {K} /v S", "x\r\nn\r\n", 1, 3, L"S", L"nine" },
        { L"delete {K} /v S", "y\r\n", 0, 1, L"S", NULL },
        { L"add {K} /v A /d a /f", NULL, 0, 0, L"A", L"a" },
        { L"delete {K} /va", "n\r\n", 1, 1, L"A", L"a" },
        { L"delete {K} /va", "y\r\n", 0, 1, L"A", NULL },
        { L"export {K} k.reg /y", NULL, 0, 0, NULL, NULL },
        { L"export {K} k.reg", "n\r\n", 0, 1, NULL, NULL },
        { L"export {K} k.reg", "y\r\n", 0, 1, NULL, NULL },
        { L"delete {K}", "n\r\n", 0, 1, KEY_ITSELF, L"" },
        { L"delete {K}", "y\r\n", 0, 1, KEY_ITSELF, NULL },
    };
    WCHAR Folder[MAX_PATH], Arguments[256];
    ULONG Index;
    DWORD Result;

    swprintf(Key, ARRAYSIZE(Key), L"Software\\LiberNTRegTest%lu", GetCurrentProcessId());
    ok(!KeyExists(Key), "%ls already exists\n", Key);
    if (KeyExists(Key))
        return;
    if (!CreateTestFolder(Folder))
        return;
    EnterTestFolder(Folder);

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        ExpandArguments(Tests[Index].Arguments, Arguments, ARRAYSIZE(Arguments));
        Result = RunTool(L"reg", Arguments, Tests[Index].Input);
        ok(Result == Tests[Index].Result, "%lu: reg %ls returned %lu\n", Index, Tests[Index].Arguments, Result);
        ok(CountPrompts(Output) == Tests[Index].Prompts, "%lu: reg %ls asked %lu times, expected %lu\n", Index,
           Tests[Index].Arguments, CountPrompts(Output), Tests[Index].Prompts);
        ok(!Errors[0], "%lu: reg %ls reported '%s'\n", Index, Tests[Index].Arguments, Errors);
        CheckState(Index, &Tests[Index]);
    }

    if (KeyExists(Key))
        ok(RegDeleteTreeW(HKEY_CURRENT_USER, Key) == ERROR_SUCCESS, "%ls could not be removed\n", Key);
    LeaveTestFolder();
    DeleteTestFolder(Folder);
}
