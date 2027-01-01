/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What becomes of a registered command: placeholders, parameters, programs and messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "shellexecuteworld.h"

#define DOCUMENT L"C:\\data\\a.txt"

static BOOL RunCommand(PCWSTR Command, PCWSTR Parameters, DWORD Error = 0, UINT Instance = 42, ULONG Mask = 0, DWORD Type = REG_SZ)
{
    HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSNAME | Mask);

    HostEntryCount = 0;
    HostSetVerb(L"lntfile", L"open", Command, Type);
    Request.lpClass = L"lntfile";
    Request.lpParameters = Parameters;
    Request.lpDirectory = L"C:\\programs";
    Request.nShow = SW_SHOWMAXIMIZED;
    Request.dwHotKey = 0x241;
    return Request.Run(Error, Instance);
}

/* The rest of the line that the program gets */
static void CheckRest(PCWSTR Template, PCWSTR Parameters, PCWSTR Expected, ULONG Mask = 0)
{
    const CStringW Start(L"\"" PROBE L"\" ");

    if (!RunCommand(PROBE L" " + CStringW(Template), Parameters, 0, 42, Mask))
        return;
    HOST_CHECK_MSG(!wcscmp(HostStart.CommandLine, Start + Expected), "%s with %s: <%s> instead of <%s>", (PCSTR)CStringA(Template),
                   (PCSTR)CStringA(Parameters), (PCSTR)CStringA(HostStart.CommandLine.Mid(Start.GetLength())),
                   (PCSTR)CStringA(Expected));
}

static void TestPlaceholders()
{
    static const struct { PCWSTR Template, Parameters, Expected; } Cases[] =
    {
        { L"<%1>", NULL, L"<" DOCUMENT L">" },
        { L"%0,%l,%L,%d,%D,%v,%V", NULL, DOCUMENT L"," DOCUMENT L"," DOCUMENT L"," DOCUMENT L"," DOCUMENT L"," DOCUMENT L"," DOCUMENT },
        { L"%w,%W", NULL, L"C:\\programs,C:\\programs" },
        { L"<%*>", L" a  \"b c\" ", L"< a  \"b c\" >" },
        { L"<%*>", NULL, L"<>" },
        { L"%s,%S", NULL, L"3,3" },
        { L"%h,%H", NULL, L"0,0" },
        { L"%%1 100%% %%%%", NULL, L"%1 100% %%" },
        { L"<%u%U>", NULL, L"<>" },
        { L"%x%q%\"%-", NULL, L"xq\"-" },
        { L"a %", NULL, L"a " },
        { L"%10", NULL, DOCUMENT L"0" },
        { L"<%2><%3><%4>", L"one two", L"<one><two><>" },
        { L"%9", L"2 3 4 5 6 7 8 9 10", L"9" },
        { L"<%~2>", L"one  two \"three\"", L"<one  two \"three\">" },
        { L"<%~3>", L"one  two \"three\"", L"<  two \"three\">" },
        { L"<%~4>", L"one  two \"three\"", L"< \"three\">" },
        { L"<%~9>", L"one two", L"<>" },
        { L"%~", L"one", L"%~" },
        { L"%~0,%~1,%~x,%~*,%~~", L"one", L"%~0,%~1,%~x,%~*,%~~" },
    };

    HostResetWorld();
    for (UINT i = 0; i < _countof(Cases); i++)
        CheckRest(Cases[i].Template, Cases[i].Parameters, Cases[i].Expected);
    CheckRest(L"%h", NULL, L"577", SEE_MASK_HOTKEY);
}

/* The item list goes into memory that the program opens with the two numbers. It stays if the program starts */
static void TestItems()
{
    HostResetWorld();
    HostShared = 0;
    CheckRest(L"%I,%i", NULL, L":85:77,:85:77");
    HOST_CHECK(HostShared == 1);
    HostStartError = ERROR_BAD_EXE_FORMAT;
    HostShared = 0;
    CheckRest(L"%1", NULL, DOCUMENT);
    HOST_CHECK(!HostShared);
}

/* Only a blank or an odd number of quotes ends a parameter */
static void TestParameters()
{
    static const struct { PCWSTR Parameters, Second, Third, Rest; } Cases[] =
    {
        { L"a b", L"a", L"b", L" b" },
        { L"  a   b", L"a", L"b", L"   b" },
        { L"a\tb c", L"a\tb", L"c", L" c" },
        { L"\"a b\" c", L"a b", L"c", L" c" },
        { L"\"a b\"c d", L"a b", L"c", L"c d" },
        { L"a\"b\"c", L"a", L"b", L"b\"c" },
        { L"\"a\"\"b\" c", L"a\"b", L"c", L" c" },
        { L"a\"\"b c", L"a\"b", L"c", L" c" },
        { L"\"a\\\" b", L"a\\", L"b", L" b" },
        { L"\"a\"\"\"b c", L"a\"", L"b", L"b c" },
        { L"\"a b", L"", L"", L"" },
        { L"\"a\"\" b", L"a\"", L"", L"" },
        { L"\"a b\"\" c d", L"a b\"", L"", L"" },
        { L"\"\"\"", L"\"", L"", L"" },
        { L"\"", L"", L"", L"" },
        { L"\"\"", L"", L"", L"" },
        { L"", L"", L"", L"" },
        { L"   ", L"", L"", L"" },
    };

    HostResetWorld();
    for (UINT i = 0; i < _countof(Cases); i++)
        CheckRest(L"<%2><%3><%~3>", Cases[i].Parameters,
                  L"<" + CStringW(Cases[i].Second) + L"><" + Cases[i].Third + L"><" + Cases[i].Rest + L">");
}

/* Any mix of these characters is taken without a fault, and what is no placeholder comes through */
static void TestMixtures()
{
    static const WCHAR Letters[] = L"\"\" %~*12349aSI\\";
    UINT Seed = 12345;

    HostResetWorld();
    for (UINT i = 0; i < 3000; i++)
    {
        WCHAR Template[20], Parameters[20];
        CStringW Command(PROBE L" #");

        for (UINT k = 0; k < _countof(Template); k++)
        {
            Seed = Seed * 1103515245 + 12345;
            Template[k] = Letters[(Seed >> 16) % (_countof(Letters) - 1)];
            Seed = Seed * 1103515245 + 12345;
            Parameters[k] = Letters[(Seed >> 16) % (_countof(Letters) - 1)];
        }
        Template[(Seed >> 20) % _countof(Template)] = 0;
        Parameters[(Seed >> 25) % _countof(Parameters)] = 0;
        Template[_countof(Template) - 1] = Parameters[_countof(Parameters) - 1] = 0;
        Command += Template;
        RunCommand(Command, Parameters);
        HOST_CHECK(!wcsncmp(HostStart.CommandLine, L"\"" PROBE L"\" #", _countof(PROBE) + 3));
    }
}

/* How a command names its program */
static void TestPrograms()
{
    static const struct { PCWSTR Command, Program, Line; DWORD Error; } Cases[] =
    {
        { L"\"" PROBE L"\" a", PROBE, L"\"" PROBE L"\" a" },
        { L"\"" PROBE L"\"   a", PROBE, L"\"" PROBE L"\"   a" },
        { L"\"" PROBE L"\"a", PROBE, L"\"" PROBE L"\" a" },
        { L"C:\\programs\\my tool.exe a", L"C:\\programs\\my tool.exe", L"\"C:\\programs\\my tool.exe\" a" },
        { L"C:\\programs\\probe a", PROBE, L"\"" PROBE L"\" a" },
        { L"\"C:\\programs\\probe\" a", PROBE, L"\"" PROBE L"\" a" },
        { L"lntsystem.exe a", L"C:\\Windows\\System32\\lntsystem.exe", L"\"lntsystem.exe\" a" },
        { L"\"lntsystem.exe\" a", L"C:\\Windows\\System32\\lntsystem.exe", L"\"lntsystem.exe\" a" },
        { L"lntregistered a", PROBE, L"\"probe.exe\" a" },
        { L"lntquoted.exe a", L"C:\\programs\\my tool.exe", L"\"my tool.exe\" a" },
        { L"C:\\programs\\none.exe a", NULL, NULL, (DWORD)CO_E_APPNOTFOUND },
        { L"lntnone.exe a", NULL, NULL, (DWORD)CO_E_APPNOTFOUND },
        { L"C:\\programs a", NULL, NULL, (DWORD)CO_E_APPNOTFOUND },
        { L"programs\\probe.exe a", NULL, NULL, ERROR_ACCESS_DENIED },
    };

    HostResetWorld();
    HostAdd(L"C:\\programs\\my tool.exe");
    HostAdd(L"C:\\Windows\\System32\\lntsystem.exe");
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSNAME);

        HostEntryCount = 0;
        HostSetVerb(L"lntfile", L"open", Cases[i].Command);
        HostSet(L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\lntregistered.exe", L"", PROBE);
        HostSet(L"HKLM\\Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\lntquoted.exe", L"", L"\"C:\\programs\\my tool.exe\"");
        Request.lpClass = L"lntfile";
        Request.Run(Cases[i].Error, Cases[i].Error ? SE_ERR_ACCESSDENIED : 42);
        HOST_CHECK(HostStart.Count == !Cases[i].Error);
        if (Cases[i].Error)
            continue;
        CHECK_TEXT(HostStart.Program, Cases[i].Program);
        CHECK_TEXT(HostStart.CommandLine, Cases[i].Line);
    }

    /* Variables count where the type of the value says so */
    RunCommand(L"%SystemRoot%\\System32\\cmd.exe %Data%", NULL, 0, 42, 0, REG_EXPAND_SZ);
    CHECK_LINE(L"\"C:\\Windows\\System32\\cmd.exe\" C:\\data");
    RunCommand(L"%SystemRoot%\\System32\\cmd.exe", NULL, ERROR_ACCESS_DENIED, SE_ERR_ACCESSDENIED);

    /* The interpreter of a batch file gets the full name, and the system finds the interpreter */
    HostAdd(L"C:\\programs\\my batch.cmd");
    RunCommand(L"\"C:\\programs\\my batch.cmd\" \"%1\"", NULL);
    CHECK_LINE(L"\"C:\\programs\\my batch.cmd\" \"" DOCUMENT L"\"");
    HOST_CHECK(!HostStart.HasProgram);
}

/* A program that runs gets a message, one that does not run is started first */
static void TestMessages()
{
    HostResetWorld();
    HostListenerTopic = L"System";
    for (UINT i = 0; i < 6; i++)
    {
        HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSNAME);
        const BOOL Named = i & 1, Running = i < 2, Silent = i >= 4;

        HostEntryCount = 0;
        HostSetVerb(L"lntfile", L"open", PROBE L" /dde");
        HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec", L"", L"[open(\"%1\")]");
        if (Named)
        {
            HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec\\application", L"", L"Lister");
            HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec\\topic", L"", L"Files");
            HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec\\ifexec", L"", L"[started(\"%1\")]");
        }
        HostListener = Silent ? NULL : Named ? L"Lister" : L"probe";
        HostListenerTopic = Named ? L"Files" : L"System";
        HostListenerStarts = !Running;
        Request.lpClass = L"lntfile";
        Request.Run();
        HOST_CHECK(HostStart.Count == !Running);
        HOST_CHECK(HostConversations == !Silent);
        if (!Running)
            CHECK_TEXT(HostStart.CommandLine, L"\"" PROBE L"\" /dde");
        if (!Silent)
            CHECK_TEXT(HostDdeText, Named && !Running ? L"[started(\"" DOCUMENT L"\")]" : L"[open(\"" DOCUMENT L"\")]");
    }

    /* No message at all is an ordinary start */
    {
        HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSNAME);

        HostEntryCount = 0;
        HostSetVerb(L"lntfile", L"open", PROBE L" plain");
        HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec", L"", L"");
        HostListener = L"probe";
        Request.lpClass = L"lntfile";
        Request.Run();
        HOST_CHECK(!HostConversations);
        CHECK_LINE(L"\"" PROBE L"\" plain");
    }
}

/* A long message, name and topic come through whole */
static void TestLongMessages()
{
    static const int Lengths[] = { 254, 255, 256, 1023, 1024, 5000 };

    HostResetWorld();
    for (UINT i = 0; i < _countof(Lengths); i++)
    {
        HOST_REQUEST Request(DOCUMENT, SEE_MASK_CLASSNAME);
        const CStringW Name = Repeat(L'n', Lengths[i]), Message = Repeat(L'm', Lengths[i]);

        HostEntryCount = 0;
        HostSetVerb(L"lntfile", L"open", PROBE);
        HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec", L"", Message);
        HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec\\application", L"", Name);
        HostSet(L"HKCR\\lntfile\\shell\\open\\ddeexec\\topic", L"", Name);
        HostListener = HostListenerTopic = Name;
        Request.lpClass = L"lntfile";
        Request.Run();
        HOST_CHECK(!HostStart.Count);
        HOST_CHECK(HostDdeText == Message);
    }
}

int main(int Arguments, char **Values)
{
    static const HOST_TEST Tests[] =
    {
        { "placeholders", TestPlaceholders }, { "items", TestItems }, { "parameters", TestParameters }, { "mixtures", TestMixtures },
        { "programs", TestPrograms }, { "messages", TestMessages }, { "longmessages", TestLongMessages },
    };

    return HostRunTests(Tests, Arguments, Values);
}
