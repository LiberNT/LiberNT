/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the prompts, messages, streams and exit codes of the reg command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>
#include <ntsecapi.h>

#define KEY_ITSELF L"\\"

#define SUCCESS "The operation completed successfully.\r\r\n"
#define CANCELED "The operation was canceled by the user.\r\r\n"
#define NOT_FOUND "ERROR: The system was unable to find the specified registry key or value.\r\n"
#define ADD_HINT "Type \"REG ADD /?\" for usage.\r\n"

typedef struct _MESSAGE_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} MESSAGE_TEST, *PMESSAGE_TEST;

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

static WCHAR Root[64], Key[96], CopyKey[96];
static CHAR FullKey[128];
static CHAR Shown[2][8192];

static PCSTR
Visible(ULONG Slot, PCSTR Text)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0;

    for (; *Text && Used + 5 < sizeof(Shown[Slot]); ++Text)
    {
        UCHAR Character = (UCHAR)*Text;

        if (Character == '\r')
            Used += sprintf(Target + Used, "\\r");
        else if (Character == '\n')
            Used += sprintf(Target + Used, "\\n");
        else if (Character < 0x20 || Character >= 0x7F)
            Used += sprintf(Target + Used, "\\x%02x", Character);
        else
            Target[Used++] = (CHAR)Character;
    }
    Target[Used] = 0;
    return Target;
}

/* {K} and {C} name the test keys */
static VOID
ExpandArguments(PCWSTR Text, PWSTR Target, SIZE_T Size)
{
    SIZE_T Used = 0;
    int Written;

    for (; *Text && Used + 1 < Size; ++Text)
    {
        if (Text[0] != L'{' || (Text[1] != L'K' && Text[1] != L'C') || Text[2] != L'}')
        {
            Target[Used++] = *Text;
            continue;
        }
        Written = swprintf(Target + Used, Size - Used, L"HKCU\\%ls", Text[1] == L'K' ? Key : CopyKey);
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

/* {F} is the full name of the test key in what reg writes */
static VOID
ExpandText(PCSTR Text, PSTR Target, SIZE_T Size)
{
    SIZE_T Used = 0;
    PCSTR Name;

    for (; *Text && Used + 1 < Size; ++Text)
    {
        if (Text[0] != '{' || Text[1] != 'F' || Text[2] != '}')
        {
            Target[Used++] = *Text;
            continue;
        }
        for (Name = FullKey; *Name && Used + 1 < Size; ++Name)
            Target[Used++] = *Name;
        Text += 2;
    }
    Target[Used] = 0;
}

static VOID
TestMessages(VOID)
{
    static const MESSAGE_TEST Tests[] =
    {
        { L"query {K}", NULL, 1, "", NOT_FOUND },
        { L"add {K} /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v S /t REG_SZ /d hello /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v S /t REG_SZ /d other", "n\r\n", 0, "Value S exists, overwrite(Yes/No)? " CANCELED, "" },
        { L"add {K} /v D /t REG_DWORD /d abc /f", NULL, 1, "", "ERROR: Invalid syntax. Specify valid numeric value for '/d'.\r\n" ADD_HINT },
        { L"add {K} /v T /t REG_FOO /d x /f", NULL, 1, "", "ERROR: Invalid syntax.\r\n" ADD_HINT },
        { L"add {K} /v Q /t REG_QWORD /d abc /f", NULL, 1, "", "ERROR: Invalid syntax. Specify valid numeric value for '/d'.\r\n" ADD_HINT },
        { L"add {K} /v B /t REG_BINARY /d xyz /f", NULL, 1, "", "ERROR: Invalid syntax. Specify valid hex value for '/d'.\r\n" ADD_HINT },
        { L"add {K} /v M /t REG_MULTI_SZ /d a\\0\\0b /f", NULL, 1, "", "ERROR: Invalid value specified for '/d'.\r\n" ADD_HINT },
        { L"add {K} /v N /t REG_DWORD /f", NULL, 1, "", "ERROR: Invalid syntax. Specify valid numeric value for '/d'.\r\n" ADD_HINT },
        { L"add {K} /v D /t REG_DWORD /d 42 /f", NULL, 0, SUCCESS, "" },
        { L"query {K} /v S", NULL, 0, "\r\n{F}\r\n    S    REG_SZ    hello\r\n\r\n", "" },
        { L"query {K} /v Missing", NULL, 1, "\r\n\r\n", NOT_FOUND },
        { L"query {K}\\Missing", NULL, 1, "", NOT_FOUND },
        { L"copy {K} {C} /s /f", NULL, 0, SUCCESS, "" },
        { L"copy {K} {K} /f", NULL, 1, "", "ERROR: The registry entry cannot be copied onto itself.\r\nType \"REG COPY /?\" for usage.\r\n" },
        { L"copy {K}\\Missing {C} /f", NULL, 1, "", NOT_FOUND },
        { L"export {K}\\Missing m.reg", NULL, 1, "", NOT_FOUND },
        { L"export {K} k.reg /y", NULL, 0, SUCCESS, "" },
        { L"export {K} k.reg", "n\r\n", 0, "File k.reg already exists. Overwrite (Yes/No)?" CANCELED, "" },
        { L"delete {K} /v S /f", NULL, 0, SUCCESS, "" },
        { L"delete {K} /v S /f", NULL, 1, "", NOT_FOUND },
        { L"import k.reg", NULL, 0, "", SUCCESS },
        { L"import missing.reg", NULL, 1, "", "ERROR: Error opening the file. There may be a disk or file system error.\r\n" },
        { L"delete {K} /v S", "n\r\n", 1, "Delete the registry value S (Yes/No)? " CANCELED, "" },
        { L"delete {K} /va", "n\r\n", 1, "Delete all values under the registry key {F} (Yes/No)? " CANCELED, "" },
        { L"delete {K}", "n\r\n", 0, "Permanently delete the registry key {F} (Yes/No)? " CANCELED, "" },
        { L"delete {C} /f", NULL, 0, SUCCESS, "" },
        { L"delete {C} /f", NULL, 1, "", NOT_FOUND },
        { L"", NULL, 1, "", "ERROR: Invalid syntax.\r\nType \"REG /?\" for usage.\r\n" },
        { L"bogus", NULL, 1, "", "ERROR: Invalid Argument/Option - 'bogus'.\r\nType \"REG /?\" for usage.\r\n" },
        { L"query", NULL, 1, "", "ERROR: Invalid syntax.\r\nType \"REG QUERY /?\" for usage.\r\n" },
        { L"query HKXX\\Software", NULL, 1, "", "ERROR: Invalid key name.\r\nType \"REG QUERY /?\" for usage.\r\n" },
        { L"query HK", NULL, 1, "", "ERROR: Invalid key name.\r\nType \"REG QUERY /?\" for usage.\r\n" },
        { L"query {K} /bogus", NULL, 1, "", "ERROR: Invalid syntax.\r\nType \"REG QUERY /?\" for usage.\r\n" },
        { L"load HKCU\\LiberNTRegHive h.hiv", NULL, 1, "", "ERROR: The root key must be HKLM or HKU for LOAD/UNLOAD.\r\nType \"REG LOAD /?\" for usage.\r\n" },
        { L"add", NULL, 1, "", "ERROR: Invalid syntax.\r\n" ADD_HINT },
        { L"delete {K} /f", NULL, 0, SUCCESS, "" },
        { L"query {K}", NULL, 1, "", NOT_FOUND },
    };
    WCHAR Arguments[256];
    CHAR Expected[1024];
    ULONG Index;
    DWORD Result;
    BOOL Finished;

    for (Index = 0; Index < ARRAYSIZE(Tests); ++Index)
    {
        if (Tests[Index].Input && !IsEnglish())
            continue;
        ExpandArguments(Tests[Index].Arguments, Arguments, ARRAYSIZE(Arguments));
        Finished = RunToolBounded(L"reg", Arguments, Tests[Index].Input, FALSE, &Result);
        ok(Finished, "%lu: reg %ls was stopped after %lu bytes\n", Index, Tests[Index].Arguments, OutputLength);
        ok(Result == Tests[Index].Result, "%lu: reg %ls returned %lu\n", Index, Tests[Index].Arguments, Result);
        if (!IsEnglish())
            continue;
        ExpandText(Tests[Index].Output, Expected, sizeof(Expected));
        ok(!strcmp(Output, Expected), "%lu: reg %ls wrote '%s', expected '%s'\n", Index, Tests[Index].Arguments,
           Visible(0, Output), Visible(1, Expected));
        ExpandText(Tests[Index].Errors, Expected, sizeof(Expected));
        ok(!strcmp(Errors, Expected), "%lu: reg %ls reported '%s', expected '%s'\n", Index, Tests[Index].Arguments,
           Visible(0, Errors), Visible(1, Expected));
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
    swprintf(CopyKey, ARRAYSIZE(CopyKey), L"%ls\\Copy", Root);
    sprintf(FullKey, "HKEY_CURRENT_USER\\%ls", Key);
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
        TestMessages();
        LeaveTestFolder();
        DeleteTestFolder(Folder);
    }

    Error = RegDeleteTreeW(HKEY_CURRENT_USER, Root);
    ok(Error == ERROR_SUCCESS, "Removing %ls returned %ld\n", Root, Error);
    ok(!KeyExists(Root), "%ls is still there\n", Root);
}
