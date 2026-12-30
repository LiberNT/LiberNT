/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Machine execution policy in the settings file the launcher gives PowerShell 7
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windef.h>
#include <winbase.h>

#include "base/applications/cmdutils/powershell/pssettings.c"

static unsigned Checks, Failures;

#define CHECK(Condition, ...) \
    do \
    { \
        Checks++; \
        if (!(Condition)) \
        { \
            Failures++; \
            printf("%s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

static void
CheckRead(
    int Line,
    const char *Settings,
    BOOLEAN Expected,
    PCWSTR ExpectedPolicy)
{
    size_t Length = strlen(Settings);
    char *Copy = malloc(Length + 1);
    WCHAR Policy[16];
    BOOLEAN Result;

    memcpy(Copy, Settings, Length);
    Result = PsReadSettingsPolicy(Copy, Length, Policy, ARRAYSIZE(Policy));
    CHECK(Result == Expected, "line %d: result %u, expected %u", Line, Result, Expected);
    CHECK(!wcscmp(Policy, ExpectedPolicy), "line %d: policy '%ls', expected '%ls'", Line, Policy, ExpectedPolicy);
    free(Copy);
}

static void
CheckWrite(
    int Line,
    const char *Settings,
    PCWSTR Policy,
    const char *Expected)
{
    size_t Length = strlen(Settings);
    size_t Size;
    char *Copy = malloc(Length + 1);
    char *Output;
    SIZE_T Written;
    BOOLEAN Result;

    memcpy(Copy, Settings, Length);
    Size = Length + PS_SETTINGS_OVERHEAD;
    Output = malloc(Size);
    Result = PsWriteSettingsPolicy(Copy, Length, Policy, Output, Size, &Written);
    CHECK(Result == (Expected != NULL), "line %d: result %u", Line, Result);
    if (Result && Expected)
    {
        CHECK(Written == strlen(Expected) && !memcmp(Output, Expected, Written),
              "line %d: '%.*s', expected '%s'", Line, (int)Written, Output, Expected);
        for (Size = 0; Size < strlen(Expected); Size++)
        {
            CHECK(!PsWriteSettingsPolicy(Copy, Length, Policy, Output, Size, &Written),
                  "line %d: fits in %u bytes", Line, (unsigned)Size);
            CHECK(Written <= Size, "line %d: wrote %u of %u bytes", Line, (unsigned)Written, (unsigned)Size);
        }
    }
    free(Output);
    free(Copy);
}

#define KEY "\"Microsoft.PowerShell:ExecutionPolicy\""
#define READS(Settings, Policy) CheckRead(__LINE__, Settings, TRUE, Policy)
#define BAD(Settings) \
    do \
    { \
        CheckRead(__LINE__, Settings, FALSE, L""); \
        CheckWrite(__LINE__, Settings, L"AllSigned", NULL); \
    } while (0)
#define WRITES(Settings, Policy, Expected) CheckWrite(__LINE__, Settings, Policy, Expected)

int
main(void)
{
    READS("{}", L"");
    READS(" { } \r\n", L"");
    READS("{" KEY ":\"RemoteSigned\"}", L"RemoteSigned");
    READS("\xEF\xBB\xBF{\r\n  " KEY ": \"AllSigned\"\r\n}\r\n", L"AllSigned");
    READS("{\"microsoft.powershell:executionpolicy\":\"bypass\"}", L"bypass");
    READS("{\"a\":{" KEY ":\"Bypass\"}}", L"");
    READS("{\"a\":[1,{\"b\":\"}\\\"]\"}],\"c\":-1.5e3," KEY ":\"Bypass\",\"d\":null}", L"Bypass");
    READS("// c }\n{/* \" */" KEY "/**/:/**/\"Bypass\"/**/,\"a\":true}//", L"Bypass");
    READS("{" KEY ":\"Bogus\"}", L"");
    READS("{" KEY ":\"\"}", L"");
    READS("{" KEY ":\"UnrestrictedUnrestricted\"}", L"");
    READS("{" KEY ":null}", L"");
    READS("{" KEY ":3}", L"");
    READS("{" KEY ":\"Bypass\"," KEY ":\"AllSigned\"}", L"AllSigned");

    BAD("");
    BAD(" ");
    BAD("[]");
    BAD("{");
    BAD("{\"a\"");
    BAD("{\"a");
    BAD("{\"a\\");
    BAD("{\"a\":");
    BAD("{\"a\":}");
    BAD("{\"a\":1");
    BAD("{\"a\":1,");
    READS("{\"a\":1,}", L"");
    READS("{" KEY ":\"Bypass\" , /**/ }", L"Bypass");
    BAD("{,}");
    BAD("{\"a\":1,,}");
    WRITES("{\"a\":1,\r\n}", L"AllSigned", "{" KEY ":\"AllSigned\",\"a\":1}");
    BAD("{,\"a\":1}");
    BAD("{\"a\":1 \"b\":2}");
    BAD("{\"a\":[1}");
    BAD("{\"a\":\"b}");
    BAD("{a:1}");
    BAD("{} x");
    BAD("{/*}");
    BAD("{" KEY ":\"Bypass\"");

    WRITES("{}", L"", "{}");
    WRITES("{}", L"Unrestricted", "{" KEY ":\"Unrestricted\"}");
    WRITES("{" KEY ":\"RemoteSigned\"}", L"", "{}");
    WRITES("{" KEY ":\"RemoteSigned\"}", L"AllSigned", "{" KEY ":\"AllSigned\"}");
    WRITES("{\r\n  " KEY ": \"RemoteSigned\",\r\n  \"DenyList\": [\r\n    \"x, }\"\r\n  ]\r\n}\r\n", L"",
           "{\"DenyList\": [\r\n    \"x, }\"\r\n  ]}");
    WRITES("{\"a\":1," KEY ":\"RemoteSigned\",\"b\":{\"c\":[]}}", L"Restricted",
           "{" KEY ":\"Restricted\",\"a\":1,\"b\":{\"c\":[]}}");
    WRITES("{\"a\":1," KEY ":\"RemoteSigned\",\"b\":2," KEY ":\"Bypass\"}", L"", "{\"a\":1,\"b\":2}");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
