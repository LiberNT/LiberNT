/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how the reg command reads the answers to its prompts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>
#include <ntsecapi.h>

#define KEY_ITSELF L"\\"

typedef struct _PROMPT_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    BOOL Pipe;
    DWORD Result;
    ULONG Prompts;
    PCWSTR Value;
    PCWSTR Data;
} PROMPT_TEST, *PPROMPT_TEST;

static WCHAR Root[64], Key[96];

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

static VOID
TestPrompts(VOID)
{
    static const PROMPT_TEST Tests[] =
    {
        { L"add {K} /v S /d one /f", NULL, FALSE, 0, 0, L"S", L"one" },
        { L"add {K} /v S /d two", "y\r\n", FALSE, 0, 1, L"S", L"two" },
        { L"add {K} /v S /d three", "n\r\n", FALSE, 0, 1, L"S", L"two" },
        { L"add {K} /v S /d four", "x\r\ny\r\n", FALSE, 0, 3, L"S", L"four" },
        { L"add {K} /v S /d five", "yes\r\n", FALSE, 0, 1, L"S", L"five" },
        { L"add {K} /v S /d six", "xy\r\ny\r\n", FALSE, 0, 2, L"S", L"six" },
        { L"add {K} /v S /d seven", "\r\ny\r\n", FALSE, 0, 2, L"S", L"seven" },
        { L"add {K} /v S /d eight", "\r\ry\r\n", FALSE, 0, 3, L"S", L"eight" },
        { L"add {K} /v S /d nine", "\n\ny\r\n", FALSE, 0, 3, L"S", L"nine" },
        { L"add {K} /v S /d ten", "y\r\n", TRUE, 0, 1, L"S", L"ten" },
        { L"add {K} /v S /d eleven", "n\r\n", TRUE, 0, 1, L"S", L"ten" },
        { L"add {K} /v S /d twelve", "x\r\ny\r\n", TRUE, 0, 3, L"S", L"twelve" },
        { L"add {K} /v S /d thirteen", "Y\n", TRUE, 0, 1, L"S", L"thirteen" },
        { L"delete {K} /v S", "x\r\nn\r\n", FALSE, 1, 3, L"S", L"thirteen" },
        { L"delete {K} /v S", "y\r\n", FALSE, 0, 1, L"S", NULL },
        { L"add {K} /v A /d a /f", NULL, FALSE, 0, 0, L"A", L"a" },
        { L"delete {K} /va", "n\r\n", FALSE, 1, 1, L"A", L"a" },
        { L"delete {K} /va", "y\r\n", TRUE, 0, 1, L"A", NULL },
        { L"export {K} k.reg /y", NULL, FALSE, 0, 0, NULL, NULL },
        { L"export {K} k.reg", "n\r\n", FALSE, 0, 1, NULL, NULL },
        { L"export {K} k.reg", "y\r\n", TRUE, 0, 1, NULL, NULL },
        { L"delete {K}", "n\r\n", TRUE, 0, 1, KEY_ITSELF, L"" },
        { L"delete {K}", "y\r\n", FALSE, 0, 1, KEY_ITSELF, NULL },
    };
    WCHAR Arguments[256];
    ULONG Index;
    DWORD Result;
    BOOL Finished;

    if (!IsEnglish())
    {
        skip("The answers are the English letters Y and N\n");
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        ExpandArguments(Tests[Index].Arguments, Arguments, ARRAYSIZE(Arguments));
        Finished = RunToolBounded(L"reg", Arguments, Tests[Index].Input, Tests[Index].Pipe, &Result);
        ok(Finished, "%lu: reg %ls was stopped after %lu bytes\n", Index, Tests[Index].Arguments, OutputLength);
        ok(Result == Tests[Index].Result, "%lu: reg %ls returned %lu\n", Index, Tests[Index].Arguments, Result);
        ok(CountPrompts(Output) == Tests[Index].Prompts, "%lu: reg %ls asked %lu times, expected %lu\n", Index,
           Tests[Index].Arguments, CountPrompts(Output), Tests[Index].Prompts);
        ok(!Errors[0], "%lu: reg %ls reported '%s'\n", Index, Tests[Index].Arguments, Errors);
        CheckState(Index, &Tests[Index]);
    }
}

START_TEST(reg)
{
    WCHAR Folder[MAX_PATH];
    ULONG Random[2] = { 0 };
    DWORD Disposition = 0;
    LSTATUS Error;
    HKEY Handle;

    ok(RtlGenRandom(Random, sizeof(Random)), "RtlGenRandom failed with %lu\n", GetLastError());
    swprintf(Root, ARRAYSIZE(Root), L"Software\\LiberNTRegTest%08lx%08lx", Random[0], Random[1]);
    swprintf(Key, ARRAYSIZE(Key), L"%ls\\Key", Root);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Root, 0, NULL, REG_OPTION_NON_VOLATILE, KEY_READ, NULL, &Handle, &Disposition);
    ok(Error == ERROR_SUCCESS, "Creating %ls returned %ld\n", Root, Error);
    if (Error != ERROR_SUCCESS)
        return;
    RegCloseKey(Handle);
    ok(Disposition == REG_CREATED_NEW_KEY, "%ls already existed\n", Root);
    if (Disposition != REG_CREATED_NEW_KEY)
        return;

    if (CreateTestFolder(Folder))
    {
        EnterTestFolder(Folder);
        TestPrompts();
        LeaveTestFolder();
        DeleteTestFolder(Folder);
    }

    Error = RegDeleteTreeW(HKEY_CURRENT_USER, Root);
    ok(Error == ERROR_SUCCESS, "Removing %ls returned %ld\n", Root, Error);
    ok(!KeyExists(Root), "%ls is still there\n", Root);
}
