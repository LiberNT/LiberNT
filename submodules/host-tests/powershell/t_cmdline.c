/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows PowerShell 5.1 command lines that the launcher hands to PowerShell 7
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <strsafe.h>

#define GetProcessHeap() NULL
#define HeapAlloc(Heap, Flags, Size) malloc(Size)
#define HeapFree(Heap, Flags, Memory) (free(Memory), TRUE)

#include "base/applications/cmdutils/powershell/pssettings.c"
#include "base/applications/cmdutils/powershell/pscmdline.c"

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
CheckTranslation(
    int Line,
    PCWSTR Arguments,
    PS_TRANSLATE_STATUS ExpectedStatus,
    PCWSTR ExpectedOutput,
    PCWSTR ExpectedFile,
    BOOLEAN ExpectedPolicy)
{
    SIZE_T Length = PsTranslatedLength(Arguments);
    PWSTR Output = malloc(Length * sizeof(WCHAR));
    WCHAR File[MAX_PATH];
    BOOLEAN Policy = 2;
    PS_TRANSLATE_STATUS Status;

    Status = PsTranslateArguments(Arguments, Output, Length, File, ARRAYSIZE(File), &Policy);
    CHECK(Status == ExpectedStatus, "line %d: status %d, expected %d", Line, Status, ExpectedStatus);
    if (Status == PsTranslateSuccess && ExpectedStatus == PsTranslateSuccess)
    {
        CHECK(!wcscmp(Output, ExpectedOutput), "line %d: '%ls', expected '%ls'", Line, Output, ExpectedOutput);
        CHECK(!wcscmp(File, ExpectedFile), "line %d: file '%ls', expected '%ls'", Line, File, ExpectedFile);
        CHECK(Policy == ExpectedPolicy, "line %d: execution policy %u, expected %u", Line, Policy, ExpectedPolicy);
    }
    free(Output);
}

#define TRANSLATES(Arguments, Output) CheckTranslation(__LINE__, Arguments, PsTranslateSuccess, Output, L"", FALSE)

int
main(void)
{
    TRANSLATES(L"", L"");
    TRANSLATES(L"-NoProfile -NonInteractive \"exit 3\"", L"-NoProfile -NonInteractive -Command \"exit 3\"");
    TRANSLATES(L"-NoProfile -NonInteractive -Command Write-Output a b \"c d\"",
               L"-NoProfile -NonInteractive -Command Write-Output a b \"c d\"");
    TRANSLATES(L"-c \"a \\\"b\\\" c\"", L"-Command \"a \\\"b\\\" c\"");
    TRANSLATES(L"-Command -", L"-Command -");
    CheckTranslation(__LINE__, L"-Command", PsTranslateMissingValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-nop -c  \t", PsTranslateMissingValue, NULL, NULL, FALSE);
    TRANSLATES(L"-Co x", L"-Command x");
    TRANSLATES(L"-COMMAND x", L"-Command x");
    TRANSLATES(L"-Version 5.1 -NoProfile -Command exit 7", L"-NoProfile -Command exit 7");
    TRANSLATES(L"-v 2 -c x", L"-Command x");
    TRANSLATES(L"-e ZQB4AGkAdAAgADkA", L"-EncodedCommand ZQB4AGkAdAAgADkA");
    TRANSLATES(L"-ec ZQB4AGkAdAAgADkA", L"-EncodedCommand ZQB4AGkAdAAgADkA");
    TRANSLATES(L"-EncodedCommand ZQ== -NoProfile \"exit\"", L"-EncodedCommand ZQ== -NoProfile -Command \"exit\"");
    TRANSLATES(L"-e \"ZQB4 AGkA\tdAAg ADkA\"", L"-EncodedCommand \"ZQB4 AGkA\tdAAg ADkA\"");
    TRANSLATES(L"-e ZQB4AGk+dA/=", L"-EncodedCommand ZQB4AGk+dA/=");
    TRANSLATES(L"-Bogus -NoProfile", L"-Command -Bogus -NoProfile");
    TRANSLATES(L"-n x", L"-Command -n x");
    TRANSLATES(L"-No x", L"-Command -No x");
    TRANSLATES(L"-Non x", L"-Command -Non x");
    TRANSLATES(L"-NoP -NonI -NoL -NoE -c x", L"-NoProfile -NonInteractive -NoLogo -NoExit -Command x");
    TRANSLATES(L"/nop /c \"exit 1\"", L"-NoProfile -Command \"exit 1\"");
    TRANSLATES(L"--Command x", L"-Command --Command x");
    TRANSLATES(L"-command:\"exit 21\"", L"-Command -command:\"exit 21\"");
    TRANSLATES(L"-S", L"-Command -S");
    TRANSLATES(L"-St -Mta", L"-Sta -Mta");
    TRANSLATES(L"-Mt", L"-Command -Mt");
    TRANSLATES(L"-I Text -O Text -W Hidden", L"-InputFormat Text -OutputFormat Text -WindowStyle Hidden");
    TRANSLATES(L"-Config x", L"-ConfigurationName x");
    TRANSLATES(L"-Confi x", L"-Command -Confi x");
    TRANSLATES(L"-?", L"-?");
    TRANSLATES(L"/?", L"-?");
    TRANSLATES(L"-H", L"-?");
    TRANSLATES(L"-help", L"-?");
    TRANSLATES(L"  -nop\t-c  x  y ", L"-NoProfile -Command x  y ");
    TRANSLATES(L"-NoProfileX -c x", L"-Command -NoProfileX -c x");
    TRANSLATES(L"\"\" -nop", L"-Command \"\" -nop");
    TRANSLATES(L"-c \"&{exit 3}\"", L"-Command \"&{exit 3}\"");
    TRANSLATES(L"-c \"a\\\\\" b", L"-Command \"a\\\\\" b");
    TRANSLATES(L"-w Hidden -Wi Normal -c x", L"-WindowStyle Hidden -WindowStyle Normal -Command x");
    TRANSLATES(L"-InputFormat xml -c x", L"-InputFormat xml -Command x");
    TRANSLATES(L"-v 5.1 -v 2.0 -c x", L"-Command x");
    TRANSLATES(L"-ec ZQB4AGkAdAAgADkA -nop", L"-EncodedCommand ZQB4AGkAdAAgADkA -NoProfile");
    TRANSLATES(L"-NoProfile -Sta -NoProfile -c x", L"-NoProfile -Sta -NoProfile -Command x");
    TRANSLATES(L"-ConfigurationName \"my config\" -c x", L"-ConfigurationName \"my config\" -Command x");
    TRANSLATES(L"-c \"\x05D0\x05D1\"", L"-Command \"\x05D0\x05D1\"");

    CheckTranslation(__LINE__, L"-nop -noni -ex bypass -c \"exit 8\"", PsTranslateSuccess,
                     L"-NoProfile -NonInteractive -ExecutionPolicy bypass -Command \"exit 8\"", L"", TRUE);
    CheckTranslation(__LINE__, L"-ExecutionPolicy \"Remote Signed\" x", PsTranslateBadPolicy, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ExecutionPolicy \"RemoteSigned\" x", PsTranslateSuccess,
                     L"-ExecutionPolicy \"RemoteSigned\" -Command x", L"", TRUE);
    CheckTranslation(__LINE__, L"-File \"C:\\a b\\t.ps1\" x \"y z\"", PsTranslateSuccess,
                     L"-File \"C:\\a b\\t.ps1\" x \"y z\"", L"C:\\a b\\t.ps1", FALSE);
    CheckTranslation(__LINE__, L"-nop -f t.ps1 -NoProfile", PsTranslateSuccess,
                     L"-NoProfile -File t.ps1 -NoProfile", L"t.ps1", FALSE);
    CheckTranslation(__LINE__, L"-File", PsTranslateMissingValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File   ", PsTranslateMissingValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File t.txt", PsTranslateNotScript, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File .ps1", PsTranslateNotScript, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File t.ps1x", PsTranslateNotScript, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File T.PS1", PsTranslateSuccess, L"-File T.PS1", L"T.PS1", FALSE);
    CheckTranslation(__LINE__, L"-ex Bogus -c x", PsTranslateBadPolicy, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ex \"\" -c x", PsTranslateBadPolicy, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ex remotesigned -c x", PsTranslateSuccess,
                     L"-ExecutionPolicy remotesigned -Command x", L"", TRUE);
    CheckTranslation(__LINE__, L"-ex Undefined -c x", PsTranslateSuccess,
                     L"-ExecutionPolicy Undefined -Command x", L"", TRUE);
    CheckTranslation(__LINE__, L"-File \"x y.ps1\" -a \"b c\"", PsTranslateSuccess,
                     L"-File \"x y.ps1\" -a \"b c\"", L"x y.ps1", FALSE);
    CheckTranslation(__LINE__, L"-f .\\\x05D0.ps1", PsTranslateSuccess, L"-File .\\\x05D0.ps1", L".\\\x05D0.ps1", FALSE);
    CheckTranslation(__LINE__, L"-ex Bypass -f t.ps1 -ex Restricted", PsTranslateSuccess,
                     L"-ExecutionPolicy Bypass -File t.ps1 -ex Restricted", L"t.ps1", TRUE);

    CheckTranslation(__LINE__, L"-ep bypass -c x", PsTranslateSuccess, L"-ExecutionPolicy bypass -Command x", L"", TRUE);
    CheckTranslation(__LINE__, L"-nop -EP Bypass -f t.ps1", PsTranslateSuccess,
                     L"-NoProfile -ExecutionPolicy Bypass -File t.ps1", L"t.ps1", TRUE);
    CheckTranslation(__LINE__, L"-ep Bogus -c x", PsTranslateBadPolicy, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ep", PsTranslateMissingValue, NULL, NULL, FALSE);
    TRANSLATES(L"-if Text -of Text -c x", L"-InputFormat Text -OutputFormat Text -Command x");
    TRANSLATES(L"-wd C:\\ -c x", L"-Command x");
    TRANSLATES(L"-WorkingDirectory \"C:\\a b\" -c x", L"-Command x");
    TRANSLATES(L"-ea ZQB4 -encoded ZQB4", L"-EncodedArguments ZQB4 -EncodedCommand ZQB4");
    TRANSLATES(L"-ec ZQB4 -encodedA ZQB4", L"-EncodedCommand ZQB4 -EncodedArguments ZQB4");
    TRANSLATES(L"-ec ZQB4 -EncodedArguments ZQB4", L"-EncodedCommand ZQB4 -EncodedArguments ZQB4");
    CheckTranslation(__LINE__, L"-ea x", PsTranslateBadValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ea", PsTranslateMissingValue, NULL, NULL, FALSE);
    TRANSLATES(L"\x2013NoProfile \x2014NonInteractive \x2015" L"c x", L"-NoProfile -NonInteractive -Command x");
    TRANSLATES(L"\x2212NoProfile", L"-Command \x2212NoProfile");
    TRANSLATES(L"-File -", L"-File -");
    TRANSLATES(L"-nop -File - a b", L"-NoProfile -File -");
    TRANSLATES(L"-File \"-\"", L"-File -");
    CheckTranslation(__LINE__, L"-File --", PsTranslateNotScript, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File \"t.ps1  \" a", PsTranslateSuccess, L"-File \"t.ps1  \" a", L"t.ps1", FALSE);
    CheckTranslation(__LINE__, L"-File \"t.txt \"", PsTranslateNotScript, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-File \" \"", PsTranslateNotScript, NULL, NULL, FALSE);

    CheckTranslation(__LINE__, L"-PSConsoleFile x.psc1", PsTranslateUnsupported, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ExecutionPolicy", PsTranslateMissingValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-Version", PsTranslateMissingValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-E Bypass", PsTranslateBadValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ec Z", PsTranslateBadValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ec \"\"", PsTranslateBadValue, NULL, NULL, FALSE);
    TRANSLATES(L"-ec \" \"", L"-EncodedCommand \" \"");
    CheckTranslation(__LINE__, L"-ec ZQ=B", PsTranslateBadValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ec Z===", PsTranslateBadValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ec ZQB4AGk-dA__", PsTranslateBadValue, NULL, NULL, FALSE);
    CheckTranslation(__LINE__, L"-ec ZQB4AGkAdAAgADkA -c x", PsTranslateSuccess,
                     L"-EncodedCommand ZQB4AGkAdAAgADkA -Command x", L"", FALSE);

    CHECK(!wcscmp(PsSkipProgramName(L"\"C:\\p s\\powershell.exe\" -nop"), L"-nop"), "quoted program name");
    CHECK(!wcscmp(PsSkipProgramName(L"powershell  -nop x"), L"-nop x"), "bare program name");
    CHECK(!wcscmp(PsSkipProgramName(L"powershell"), L""), "program name alone");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
