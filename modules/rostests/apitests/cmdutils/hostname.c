/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the output and exit codes of the hostname command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "run.h"

typedef struct _HOSTNAME_TEST
{
    PCWSTR Arguments;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} HOSTNAME_TEST;

static CHAR HostName[256];
static CHAR Shown[2][4096];
static CHAR Typed[512];
static CHAR Masked[sizeof(Output)];

static PCSTR
VisibleArguments(PCWSTR Text)
{
    DWORD Used = 0;

    for (; *Text && Used + 8 < sizeof(Typed); ++Text)
    {
        if (*Text >= 0x20 && *Text < 0x7F)
            Typed[Used++] = (CHAR)*Text;
        else
            Used += sprintf(Typed + Used, "\\x%04x", *Text);
    }
    Typed[Used] = 0;
    return Typed;
}

static PCSTR
Visible(ULONG Slot, PCSTR Text)
{
    PSTR Target = Shown[Slot];
    DWORD Used = 0;

    for (; *Text && Used + 5 < sizeof(Shown[Slot]); ++Text)
    {
        UCHAR Character = (UCHAR)*Text;

        if (Character == '\\')
            Used += sprintf(Target + Used, "\\\\");
        else if (Character == '\r')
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

/* Replaces each copy of the host name with @, so the rows do not depend on the machine. */
static PCSTR
MaskHostName(PCSTR Text)
{
    size_t Length = strlen(HostName), Used = 0;

    while (*Text && Used + 1 < sizeof(Masked))
    {
        if (Length && !_strnicmp(Text, HostName, Length))
        {
            Masked[Used++] = '@';
            Text += Length;
            continue;
        }
        Masked[Used++] = *Text++;
    }
    Masked[Used] = 0;
    return Masked;
}

static BOOL
LoadHostName(VOID)
{
    WCHAR Name[256];
    DWORD Length = ARRAYSIZE(Name);
    int Converted;

    if (!GetComputerNameExW(ComputerNameDnsHostname, Name, &Length) || !Length)
    {
        ok(0, "GetComputerNameExW failed: %lu\n", GetLastError());
        return FALSE;
    }
    Converted = WideCharToMultiByte(CP_ACP, 0, Name, -1, HostName, sizeof(HostName), NULL, NULL);
    ok(Converted > 1, "Cannot convert the host name: %lu\n", GetLastError());
    return Converted > 1;
}

static VOID
RunCases(const HOSTNAME_TEST *Tests, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        const HOSTNAME_TEST *Test = &Tests[Index];
        DWORD Result;
        BOOL Ended;

        Ended = RunToolBounded(L"hostname", Test->Arguments, NULL, FALSE, &Result);
        ok(Ended, "%lu: hostname %s did not end\n", Index, VisibleArguments(Test->Arguments));
        ok(Result == Test->Result, "%lu: hostname %s returned %lu\n", Index, VisibleArguments(Test->Arguments), Result);
        if (IsEnglish())
        {
            ok(!strcmp(MaskHostName(Output), Test->Output), "%lu: hostname %s wrote '%s'\n", Index,
               VisibleArguments(Test->Arguments), Visible(0, Masked));
            ok(!strcmp(Errors, Test->Errors), "%lu: hostname %s reported '%s'\n", Index,
               VisibleArguments(Test->Arguments), Visible(1, Errors));
        }
    }
}

static VOID
TestArguments(VOID)
{
    static const HOSTNAME_TEST Tests[] =
    {
        { L"", 0, "@\r\n", "" },
        { L"-s", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"-S", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"/s", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"-s x", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"x", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"-x", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"/x", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"a b", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"-", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"/", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"\"\"", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"x /?", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"-h", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"/h", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
        { L"--help", 1,
          "",
          "sethostname: Use the Network Control Panel Applet to set hostname.\r\n"
          "hostname -s is not supported.\r\n" },
    };

    RunCases(Tests, ARRAYSIZE(Tests));
}

static VOID
TestHelp(VOID)
{
    static const PCWSTR Arguments[] = { L"-?", L"/?", L"/? x", L"-?x", L"/??" };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Arguments); ++Index)
    {
        DWORD Result;
        BOOL Ended;

        Ended = RunToolBounded(L"hostname", Arguments[Index], NULL, FALSE, &Result);
        ok(Ended, "help %lu: hostname %ls did not end\n", Index, Arguments[Index]);
        ok(Result == 1, "help %lu: hostname %ls returned %lu\n", Index, Arguments[Index], Result);
        ok(!Errors[0], "help %lu: hostname %ls reported '%s'\n", Index, Arguments[Index], Visible(1, Errors));
        if (IsEnglish())
        {
            ok(strstr(Output, "\r\nhostname\r\n") != NULL, "help %lu: hostname %ls wrote no synopsis\n", Index,
               Arguments[Index]);
        }
        ok(OutputLength >= 2 && !strcmp(Output + OutputLength - 2, "\r\n"),
           "help %lu: hostname %ls did not end its help with a line break\n", Index, Arguments[Index]);
    }
}

START_TEST(hostname)
{
    if (!LoadHostName())
        return;
    TestArguments();
    TestHelp();
}
