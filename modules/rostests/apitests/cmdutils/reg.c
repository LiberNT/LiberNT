/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the prompts, messages, streams and exit codes of the reg command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"
#include <winreg.h>
#include <ntsecapi.h>
#include <sddl.h>
#include <strsafe.h>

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
static CHAR FullKey[128], FullCopyKey[128];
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
        if (Text[0] != '{' || (Text[1] != 'F' && Text[1] != 'G') || Text[2] != '}')
        {
            Target[Used++] = *Text;
            continue;
        }
        for (Name = Text[1] == 'F' ? FullKey : FullCopyKey; *Name && Used + 1 < Size; ++Name)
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
    CHAR Expected[4096];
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

#define IDENTICAL "\r\nResult Compared:  Identical\r\n" SUCCESS
#define DIFFERENT "\r\nResult Compared:  Different\r\n" SUCCESS
#define COMPARE_SYNTAX "ERROR: Invalid syntax.\r\nType \"REG COMPARE /?\" for usage.\r\n"
#define ITSELF "ERROR: The registry entry is being compared with itself.\r\n"
#define SAME_S "= Value: {F}  S REG_SZ hello\r\n"
#define DIFF_S "< Value: {F}  S REG_SZ hello\r\n> Value: {G}  S REG_SZ changed\r\n"
#define SAME_REST "= Value: {F}  D REG_DWORD 0x2a\r\n= Value: {F}  B REG_BINARY 0102FF\r\n" \
                  "= Value: {F}  M REG_MULTI_SZ a\\0b\r\n= Value: {F}  (Default) REG_SZ def\r\n"
#define DIFF_SUB "< Value: {F}\\Sub  X REG_SZ one\r\n> Value: {G}\\Sub  X REG_SZ two\r\n"
#define OWN_KEYS "< Key: {F}\\Only\r\n> Key: {G}\\Extra\r\n"
#define DIFF_ON "< Value: {F}  O REG_QWORD 0x9\r\n> Value: {G}  N REG_DWORD 0x7\r\n"
#define DIFF_B "< Value: {F}  B REG_BINARY 0102FF\r\n> Value: {G}  B REG_BINARY 0102FE\r\n"
#define DIFF_M "< Value: {F}  M REG_MULTI_SZ a\\0b\r\n> Value: {G}  M REG_MULTI_SZ a\\0c\r\n"
#define DIFF_A "< Value: {F}\\A  X REG_SZ 1\r\n> Value: {G}\\A  X REG_SZ 2\r\n"
#define DIFF_C "< Value: {F}\\C  X REG_SZ 1\r\n> Value: {G}\\C  X REG_SZ 2\r\n"
#define DIFF_TYPES "< Value: {F}  T REG_SZ 1\r\n> Value: {G}  T REG_DWORD 0x1\r\n"
#define OWN_VALUES "< Value: {F}  (Default) REG_SZ def\r\n< Value: {F}  Big REG_DWORD_BIG_ENDIAN 0x1\r\n" \
                   "< Value: {F}  Ex REG_EXPAND_SZ x\r\n< Value: {F}  Empty REG_SZ \r\n< Value: {F}  Bin REG_BINARY \r\n"

static VOID
CheckCompare(const MESSAGE_TEST *Tests, ULONG Count)
{
    WCHAR Arguments[256];
    CHAR Expected[4096];
    ULONG Index;
    DWORD Result;
    BOOL Finished;

    for (Index = 0; Index < Count; ++Index)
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

static VOID
TestCompare(VOID)
{
    static const MESSAGE_TEST Tests[] =
    {
        { L"add {K} /v S /d hello /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v D /t REG_DWORD /d 42 /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v B /t REG_BINARY /d 0102ff /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v M /t REG_MULTI_SZ /d a\\0b /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /ve /d def /f", NULL, 0, SUCCESS, "" },
        { L"add {K}\\Sub /v X /d one /f", NULL, 0, SUCCESS, "" },
        { L"copy {K} {C} /s /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C}", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /s", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /oa", NULL, 0, SAME_S SAME_REST IDENTICAL, "" },
        { L"compare {K} {C} /os", NULL, 0, SAME_S SAME_REST IDENTICAL, "" },
        { L"compare {K} {C} /on", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /oa /s", NULL, 0, SAME_S SAME_REST "= Key: {F}\\Sub\r\n= Value: {F}\\Sub  X REG_SZ one\r\n" IDENTICAL, "" },
        { L"add {C} /v S /d changed /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C}", NULL, 2, DIFF_S DIFFERENT, "" },
        { L"compare {K} {C} /oa", NULL, 2, DIFF_S SAME_REST DIFFERENT, "" },
        { L"compare {K} {C} /os", NULL, 2, SAME_REST DIFFERENT, "" },
        { L"compare {K} {C} /on", NULL, 2, DIFFERENT, "" },
        { L"compare {K} {C} /od", NULL, 2, DIFF_S DIFFERENT, "" },
        { L"compare {K} {C} /v S", NULL, 2, DIFF_S DIFFERENT, "" },
        { L"compare {K} {C} /v D", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /ve", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /v Missing", NULL, 1, "", NOT_FOUND },
        { L"compare {K} {C} /oa /v S", NULL, 2, DIFF_S DIFFERENT, "" },
        { L"compare {K} {C} /oa /ve", NULL, 0, "= Value: {F}  (Default) REG_SZ def\r\n" IDENTICAL, "" },
        { L"compare {K} {C} -os /v D", NULL, 0, "= Value: {F}  D REG_DWORD 0x2a\r\n" IDENTICAL, "" },
        { L"COMPARE {K} {C} /OA /V S", NULL, 2, DIFF_S DIFFERENT, "" },
        { L"add {C}\\Sub /v X /d two /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C} /s", NULL, 2, DIFF_S DIFF_SUB DIFFERENT, "" },
        { L"compare {K}\\Sub {C}\\Sub", NULL, 2, DIFF_SUB DIFFERENT, "" },
        { L"add {C}\\Extra /f", NULL, 0, SUCCESS, "" },
        { L"add {K}\\Only /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C}", NULL, 2, DIFF_S DIFFERENT, "" },
        { L"compare {K} {C} /s", NULL, 2, DIFF_S DIFF_SUB OWN_KEYS DIFFERENT, "" },
        { L"compare {K} {C} /oa /s", NULL, 2, DIFF_S SAME_REST "= Key: {F}\\Sub\r\n" DIFF_SUB OWN_KEYS DIFFERENT, "" },
        { L"add {C} /v N /t REG_DWORD /d 7 /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v O /t REG_QWORD /d 9 /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C}", NULL, 2, DIFF_S DIFF_ON DIFFERENT, "" },
        { L"add {C} /v B /t REG_BINARY /d 0102fe /f", NULL, 0, SUCCESS, "" },
        { L"add {C} /v M /t REG_MULTI_SZ /d a\\0c /f", NULL, 0, SUCCESS, "" },
        { L"add {C} /v E /t REG_EXPAND_SZ /d e /f", NULL, 0, SUCCESS, "" },
        { L"add {C} /v Z /t REG_NONE /d 00 /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C} /v B", NULL, 2, DIFF_B DIFFERENT, "" },
        { L"compare {K} {C} /v M", NULL, 2, DIFF_M DIFFERENT, "" },
        { L"compare {K} {C} /v E", NULL, 1, "", NOT_FOUND },
        { L"compare {K} {C} /reg:64", NULL, 2, DIFF_S DIFF_B DIFF_M DIFF_ON
          "> Value: {G}  E REG_EXPAND_SZ e\r\n> Value: {G}  Z REG_NONE 300030000000\r\n" DIFFERENT, "" },
        { L"compare {K} {K}", NULL, 1, "", ITSELF },
        { L"compare {K} {K} /v S", NULL, 1, "", ITSELF },
        { L"compare {K} \\\\. /s", NULL, 1, "", ITSELF },
        { L"compare {K}", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K}\\Missing {C}", NULL, 1, "", NOT_FOUND },
        { L"compare {K} {C}\\Missing", NULL, 1, "", NOT_FOUND },
        { L"compare {K} {C} /v S /ve", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v S /oa", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v S /od", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v S /on", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /ve /oa", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /oa /od", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /bogus", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /s /s", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /s /v S", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v S /s", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /ve /s", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /reg:32 /reg:64", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v S /v S", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /v S S", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} extra", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare {K} {C} /oa:x", NULL, 1, "", COMPARE_SYNTAX },
        { L"compare HKXX\\A {C}", NULL, 1, "", "ERROR: Invalid key name.\r\nType \"REG COMPARE /?\" for usage.\r\n" },
        { L"delete {K} /f", NULL, 0, SUCCESS, "" },
        { L"delete {C} /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v S /d hello /f", NULL, 0, SUCCESS, "" },
        { L"add {K}\\A /v X /d 1 /f", NULL, 0, SUCCESS, "" },
        { L"add {K}\\A\\Deep /f", NULL, 0, SUCCESS, "" },
        { L"add {K}\\B\\Inner /v I /d i /f", NULL, 0, SUCCESS, "" },
        { L"add {K}\\C /v X /d 1 /f", NULL, 0, SUCCESS, "" },
        { L"add {C} /v S /d hello /f", NULL, 0, SUCCESS, "" },
        { L"add {C}\\A /v X /d 2 /f", NULL, 0, SUCCESS, "" },
        { L"add {C}\\C /v X /d 2 /f", NULL, 0, SUCCESS, "" },
        { L"add {C}\\D /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C} /s", NULL, 2, DIFF_A "< Key: {F}\\A\\Deep\r\n" DIFF_C "< Key: {F}\\B\r\n> Key: {G}\\D\r\n" DIFFERENT, "" },
        { L"compare {K} {C} /s /oa", NULL, 2, SAME_S "= Key: {F}\\A\r\n" DIFF_A "< Key: {F}\\A\\Deep\r\n= Key: {F}\\C\r\n" DIFF_C
          "< Key: {F}\\B\r\n> Key: {G}\\D\r\n" DIFFERENT, "" },
        { L"compare {K} {C} /s /os", NULL, 2, SAME_S "= Key: {F}\\A\r\n= Key: {F}\\C\r\n" DIFFERENT, "" },
        { L"compare {K} {C} /oa /v S", NULL, 0, SAME_S IDENTICAL, "" },
        { L"compare {K} {C} /v S /reg:64", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /reg:64 /v S", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /oa /ve", NULL, 1, "", NOT_FOUND },
        { L"add {K} /v T /d 1 /f", NULL, 0, SUCCESS, "" },
        { L"add {C} /v T /t REG_DWORD /d 1 /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v Case /d same /f", NULL, 0, SUCCESS, "" },
        { L"add {C} /v CASE /d same /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /ve /d def /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v Big /t REG_DWORD_BIG_ENDIAN /d 1 /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v Ex /t REG_EXPAND_SZ /d x /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v Empty /d \"\" /f", NULL, 0, SUCCESS, "" },
        { L"add {K} /v Bin /t REG_BINARY /f", NULL, 0, SUCCESS, "" },
        { L"compare {K} {C}", NULL, 2, DIFF_TYPES OWN_VALUES DIFFERENT, "" },
        { L"compare {K} {C} /oa", NULL, 2, SAME_S DIFF_TYPES "= Value: {F}  Case REG_SZ same\r\n" OWN_VALUES DIFFERENT, "" },
        { L"compare {K} {C} /ve", NULL, 1, "", NOT_FOUND },
        { L"compare {C} {K} /ve", NULL, 1, "", NOT_FOUND },
        { L"compare {K} {C} /v Case", NULL, 0, IDENTICAL, "" },
        { L"compare {K}\\B {C}\\D /s", NULL, 2, "> Value: {G}\\D  (Default) REG_SZ \r\n< Key: {F}\\B\\Inner\r\n" DIFFERENT, "" },
        { L"compare {K}\\A\\Deep {C}\\D", NULL, 0, IDENTICAL, "" },
        { L"compare {K}\\A\\Deep {C}\\D /oa", NULL, 0, "= Value: {F}\\A\\Deep  (Default) REG_SZ \r\n" IDENTICAL, "" },
        { L"compare {K}\\A {C}\\A /oa", NULL, 2, DIFF_A DIFFERENT, "" },
        { L"compare {K}\\A {C}\\A /oa /s", NULL, 2, DIFF_A "< Key: {F}\\A\\Deep\r\n" DIFFERENT, "" },
        { L"compare hkcu\\Software\\LiberNTNoSuchKey1 hkcu\\Software\\LiberNTNoSuchKey2", NULL, 1, "", NOT_FOUND },
        { L"compare {K} HKLM\\Software\\LiberNTNoSuchKey", NULL, 1, "", NOT_FOUND },
    };
    CheckCompare(Tests, ARRAYSIZE(Tests));
}

/* reg add keeps REG_DWORD_BIG_ENDIAN data in the order of a REG_DWORD */
static VOID
TestBigEndian(VOID)
{
    static const BYTE Expected[] = { 0x04, 0x03, 0x02, 0x01 };
    WCHAR Arguments[256];
    BYTE Data[8] = { 0 };
    DWORD Size = sizeof(Data), Type = 0, Result;
    LSTATUS Error;
    BOOL Finished;

    ExpandArguments(L"add {K} /v Big /t REG_DWORD_BIG_ENDIAN /d 0x01020304 /f", Arguments, ARRAYSIZE(Arguments));
    Finished = RunToolBounded(L"reg", Arguments, NULL, FALSE, &Result);
    ok(Finished && Result == 0, "reg add returned %lu\n", Result);
    Error = RegGetValueW(HKEY_CURRENT_USER, Key, L"Big", RRF_RT_ANY, &Type, Data, &Size);
    ok(Error == ERROR_SUCCESS, "Reading Big returned %ld\n", Error);
    ok(Type == REG_DWORD_BIG_ENDIAN, "Big has type %lu\n", Type);
    ok(Size == sizeof(Expected) && !memcmp(Data, Expected, sizeof(Expected)), "Big holds %lu bytes %02x %02x %02x %02x\n",
       Size, Data[0], Data[1], Data[2], Data[3]);
    ExpandArguments(L"delete {K} /f", Arguments, ARRAYSIZE(Arguments));
    RunToolBounded(L"reg", Arguments, NULL, FALSE, &Result);
    ok(Result == 0, "reg delete returned %lu\n", Result);
}

#define INCOMPLETE "\r\nNot all keys were successfully accessed. You may have insufficient privileges to perform this operation.\r\n"
#define UNREADABLE "ERROR: The operation completed successfully.\r\r\n"

/* Creates the key with the value X; with Deny, the key is left unreadable and its handle kept to undo that */
static HKEY
CreateCompareKey(PCWSTR Parent, PCWSTR Name, PSECURITY_DESCRIPTOR Deny)
{
    WCHAR Path[128];
    LSTATUS Error;
    HKEY Handle;

    swprintf(Path, ARRAYSIZE(Path), L"%ls\\%ls", Parent, Name);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Handle, NULL);
    ok(Error == ERROR_SUCCESS, "Creating %ls returned %ld\n", Path, Error);
    if (Error != ERROR_SUCCESS)
        return NULL;
    Error = RegSetValueExW(Handle, L"X", 0, REG_SZ, (const BYTE *)L"1", 2 * sizeof(WCHAR));
    ok(Error == ERROR_SUCCESS, "Setting X in %ls returned %ld\n", Path, Error);
    if (!Deny)
    {
        RegCloseKey(Handle);
        return NULL;
    }
    Error = RegSetKeySecurity(Handle, DACL_SECURITY_INFORMATION, Deny);
    ok(Error == ERROR_SUCCESS, "Denying read access to %ls returned %ld\n", Path, Error);
    ok(!KeyExists(Path), "%ls still opens for reading\n", Path);
    return Handle;
}

static VOID
UnlockCompareKey(HKEY Handle, PSECURITY_DESCRIPTOR Allow)
{
    LSTATUS Error;

    if (!Handle)
        return;
    Error = RegSetKeySecurity(Handle, DACL_SECURITY_INFORMATION, Allow);
    ok(Error == ERROR_SUCCESS, "Allowing read access returned %ld\n", Error);
    RegCloseKey(Handle);
}

/* A subkey reg compare cannot read is reported on its own, apart from the result */
static VOID
TestCompareDenied(VOID)
{
    static const MESSAGE_TEST One[] =
    {
        { L"compare {K} {C}", NULL, 0, IDENTICAL, "" },
        { L"compare {K} {C} /s", NULL, 0, IDENTICAL, INCOMPLETE },
        { L"compare {K} {C} /s /oa", NULL, 0, "= Key: {F}\\Locked\r\n" IDENTICAL, INCOMPLETE },
        { L"compare {K} {C} /s /on", NULL, 0, IDENTICAL, INCOMPLETE },
        { L"compare {C} {K} /s", NULL, 0, IDENTICAL, INCOMPLETE },
        { L"compare {C} {K} /s /oa", NULL, 0, "= Key: {G}\\Locked\r\n" IDENTICAL, INCOMPLETE },
        { L"compare {K}\\Locked {C}\\Locked", NULL, 1, "", UNREADABLE },
        { L"compare {C}\\Locked {K}\\Locked /v X", NULL, 1, "", UNREADABLE },
    };
    static const MESSAGE_TEST More[] =
    {
        { L"compare {K} {C} /s", NULL, 2, "< Key: {F}\\Alone\r\n" DIFFERENT, INCOMPLETE },
        { L"compare {K} {C} /s /oa", NULL, 2, "= Key: {F}\\Locked\r\n= Key: {F}\\Locked2\r\n< Key: {F}\\Alone\r\n" DIFFERENT,
          INCOMPLETE },
        { L"compare {C} {K} /s /oa", NULL, 2, "= Key: {G}\\Locked\r\n= Key: {G}\\Locked2\r\n> Key: {F}\\Alone\r\n" DIFFERENT,
          INCOMPLETE },
    };
    PSECURITY_DESCRIPTOR Deny = NULL, Allow = NULL;
    HKEY Locked, Second = NULL, Alone = NULL;
    WCHAR Arguments[256];
    CHAR Expected[512];
    LSTATUS Error;
    DWORD Result;

    RegDeleteTreeW(HKEY_CURRENT_USER, Key);
    RegDeleteTreeW(HKEY_CURRENT_USER, CopyKey);
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(D;;KR;;;WD)(A;;KA;;;WD)", SDDL_REVISION_1, &Deny, NULL),
       "Converting the denying descriptor failed: %lu\n", GetLastError());
    ok(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;KA;;;WD)", SDDL_REVISION_1, &Allow, NULL),
       "Converting the allowing descriptor failed: %lu\n", GetLastError());
    if (!Deny || !Allow)
    {
        LocalFree(Deny);
        LocalFree(Allow);
        return;
    }
    CreateCompareKey(CopyKey, L"Locked", NULL);
    Locked = CreateCompareKey(Key, L"Locked", Deny);
    if (Locked)
    {
        CheckCompare(One, ARRAYSIZE(One));
        ExpandArguments(L"/c reg compare {K} {C} /s /oa 2>&1", Arguments, ARRAYSIZE(Arguments));
        ok(RunToolBounded(L"cmd", Arguments, NULL, FALSE, &Result), "cmd was stopped after %lu bytes\n", OutputLength);
        ok(Result == 0, "reg compare in one stream returned %lu\n", Result);
        ExpandText("= Key: {F}\\Locked\r\n" IDENTICAL INCOMPLETE, Expected, sizeof(Expected));
        ok(!IsEnglish() || !strcmp(Output, Expected), "reg compare in one stream wrote '%s', expected '%s'\n",
           Visible(0, Output), Visible(1, Expected));
        CreateCompareKey(CopyKey, L"Locked2", NULL);
        Second = CreateCompareKey(Key, L"Locked2", Deny);
        Alone = CreateCompareKey(Key, L"Alone", Deny);
        if (Second && Alone)
            CheckCompare(More, ARRAYSIZE(More));
    }
    UnlockCompareKey(Alone, Allow);
    UnlockCompareKey(Second, Allow);
    UnlockCompareKey(Locked, Allow);
    LocalFree(Deny);
    LocalFree(Allow);
    Error = RegDeleteTreeW(HKEY_CURRENT_USER, Key);
    ok(Error == ERROR_SUCCESS, "Removing %ls returned %ld\n", Key, Error);
    Error = RegDeleteTreeW(HKEY_CURRENT_USER, CopyKey);
    ok(Error == ERROR_SUCCESS, "Removing %ls returned %ld\n", CopyKey, Error);
}

typedef struct _TYPE_TEST
{
    PCWSTR Name;
    DWORD Type;
    DWORD Size;
    PCSTR Shown;
} TYPE_TEST;

/* The default value of a device property has the property's own type, above the registry's */
static VOID
TestQueryTypes(VOID)
{
    static const BYTE Data[] = { 0x04, 0x03, 0x02, 0x01, 0xAB, 0xCD, 0xEF, 0x10 };
    static const TYPE_TEST Tests[] =
    {
        { L"None", REG_NONE, 4, "    None    REG_NONE    04030201\r\n" },
        { L"Link", REG_LINK, 4, "    Link    REG_LINK    04030201\r\n" },
        { L"BigEndian", REG_DWORD_BIG_ENDIAN, 4, "    BigEndian    REG_DWORD_BIG_ENDIAN    0x1020304\r\n" },
        { L"Resources", REG_RESOURCE_LIST, 8, "    Resources    REG_RESOURCE_LIST    04030201ABCDEF10\r\n" },
        { L"Descriptor", REG_FULL_RESOURCE_DESCRIPTOR, 8, "    Descriptor    REG_FULL_RESOURCE_DESCRIPTOR    04030201ABCDEF10\r\n" },
        { L"Requirements", REG_RESOURCE_REQUIREMENTS_LIST, 8, "    Requirements    REG_NONE    04030201ABCDEF10\r\n" },
        { L"Empty", REG_RESOURCE_LIST, 0, "    Empty    REG_RESOURCE_LIST    \r\n" },
        { L"Twelve", 12, 4, "    Twelve    REG_NONE    04030201\r\n" },
        { L"Property", 0xFFFF0012, 8, "    Property    REG_NONE    04030201ABCDEF10\r\n" },
        { L"ShortDword", REG_DWORD, 2, "    ShortDword    REG_DWORD    0x304\r\n" },
        { L"LongDword", REG_DWORD, 8, "    LongDword    REG_DWORD    0x1020304\r\n" },
        { L"ShortQword", REG_QWORD, 4, "    ShortQword    REG_QWORD    0x1020304\r\n" },
        { L"NoDword", REG_DWORD, 0, "    NoDword    REG_DWORD    \r\n" },
    };
    CHAR Expected[512];
    WCHAR Arguments[256];
    DWORD Result;
    LSTATUS Error;
    BOOL Finished;
    HKEY Handle;
    ULONG i;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Key, 0, NULL, 0, KEY_SET_VALUE, NULL, &Handle, NULL);
    ok(Error == ERROR_SUCCESS, "Creating %ls returned %ld\n", Key, Error);
    if (Error != ERROR_SUCCESS)
        return;
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Error = RegSetValueExW(Handle, Tests[i].Name, 0, Tests[i].Type, Data, Tests[i].Size);
        ok(Error == ERROR_SUCCESS, "Setting %ls returned %ld\n", Tests[i].Name, Error);
        ExpandArguments(L"query {K} /v ", Arguments, ARRAYSIZE(Arguments));
        wcscat(Arguments, Tests[i].Name);
        Finished = RunToolBounded(L"reg", Arguments, NULL, FALSE, &Result);
        ok(Finished && Result == 0, "reg %ls returned %lu\n", Arguments, Result);
        sprintf(Expected, "\r\n%s\r\n%s\r\n", FullKey, Tests[i].Shown);
        ok(!strcmp(Output, Expected), "reg %ls wrote '%s', expected '%s'\n", Arguments, Visible(0, Output), Visible(1, Expected));
        ok(!*Errors, "reg %ls wrote the error '%s'\n", Arguments, Visible(0, Errors));
    }
    RegCloseKey(Handle);
    Error = RegDeleteTreeW(HKEY_CURRENT_USER, Key);
    ok(Error == ERROR_SUCCESS, "Removing %ls returned %ld\n", Key, Error);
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
    StringCbPrintfA(FullKey, sizeof(FullKey), "HKEY_CURRENT_USER\\%ls", Key);
    StringCbPrintfA(FullCopyKey, sizeof(FullCopyKey), "HKEY_CURRENT_USER\\%ls", CopyKey);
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
        TestCompare();
        TestBigEndian();
        TestQueryTypes();
        TestCompareDenied();
        LeaveTestFolder();
        DeleteTestFolder(Folder);
    }

    Error = RegDeleteTreeW(HKEY_CURRENT_USER, Root);
    ok(Error == ERROR_SUCCESS, "Removing %ls returned %ld\n", Root, Error);
    ok(!KeyExists(Root), "%ls is still there\n", Root);
}
