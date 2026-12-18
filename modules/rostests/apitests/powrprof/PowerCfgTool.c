/*
 * PROJECT:     LiberNT powrprof API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     powercfg lists and changes the plans and settings that powrprof reports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <apitest.h>
#include <windows.h>
#include <powrprof.h>
#include <stdio.h>

static const GUID Processor = {0x54533251, 0x82be, 0x4824, {0x96, 0xc1, 0x47, 0xb6, 0x0b, 0x74, 0x0d, 0x00}};
static const GUID Cooling = {0x94d3a615, 0xa899, 0x4ac5, {0xae, 0x2b, 0xe4, 0xd8, 0xf6, 0x34, 0x36, 0x7f}};
static const GUID Video = {0x7516b95f, 0xf776, 0x4464, {0x8c, 0x53, 0x06, 0x16, 0x7f, 0x40, 0xcc, 0x99}};
static const GUID VideoIdle = {0x3c0bc021, 0xc8a8, 0x4e07, {0xa9, 0x73, 0x6b, 0x14, 0xcb, 0xcb, 0x2b, 0x7e}};
static const GUID HighPerformance = {0x8c5e7fda, 0xe8bf, 0x4a96, {0x9a, 0x85, 0xa6, 0xe2, 0x3a, 0x8c, 0x63, 0x5c}};

static CHAR Output[16384];
static const CHAR HibernateFailed[] = "Hibernation failed with the following error: ";
static const CHAR ListHeader[] = "\nExisting Power Schemes (* Active)\n-----------------------------------\n";

static DWORD RunPowerCfg(PCSTR Arguments)
{
    SECURITY_ATTRIBUTES Security = {sizeof(Security), NULL, TRUE};
    STARTUPINFOA Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    CHAR CommandLine[512], System[MAX_PATH];
    HANDLE Read, Write;
    DWORD Exit = MAXDWORD, Got, Total = 0;

    Output[0] = '\0';
    GetSystemDirectoryA(System, MAX_PATH);
    sprintf(CommandLine, "\"%s\\powercfg.exe\" %s", System, Arguments);
    if (!CreatePipe(&Read, &Write, &Security, 0))
        return MAXDWORD;
    SetHandleInformation(Read, HANDLE_FLAG_INHERIT, 0);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Write;
    Startup.hStdError = Write;
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &Startup, &Process))
    {
        CloseHandle(Read);
        CloseHandle(Write);
        return MAXDWORD;
    }
    CloseHandle(Write);
    while (Total + 1 < sizeof(Output) && ReadFile(Read, Output + Total, sizeof(Output) - 1 - Total, &Got, NULL) && Got)
        Total += Got;
    Output[Total] = '\0';
    CloseHandle(Read);
    for (Got = 0, Total = 0; Output[Got]; Got++)
    {
        if (Output[Got] != '\r')
            Output[Total++] = Output[Got];
    }
    Output[Total] = '\0';
    WaitForSingleObject(Process.hProcess, 10000);
    GetExitCodeProcess(Process.hProcess, &Exit);
    CloseHandle(Process.hProcess);
    CloseHandle(Process.hThread);
    return Exit;
}

static void FormatGuid(const GUID *Guid, CHAR Text[37])
{
    sprintf(Text, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", Guid->Data1, Guid->Data2, Guid->Data3,
            Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5],
            Guid->Data4[6], Guid->Data4[7]);
}

static GUID ActiveScheme(void)
{
    GUID *Scheme = NULL, Copy = {0};

    if (PowerGetActiveScheme(NULL, &Scheme) == ERROR_SUCCESS && Scheme)
    {
        Copy = *Scheme;
        LocalFree(Scheme);
    }
    return Copy;
}

START_TEST(PowerCfgTool)
{
    CHAR Text[37], Expected[1024], Line[128];
    GUID Original, Active, Scheme;
    DWORD Value, OriginalCooling = 0, OriginalVideo = 0, Size, Ac = 0, Dc = 0;
    ULONG Index, Marks = 0;
    PCSTR Mark;
    SYSTEM_POWER_CAPABILITIES Capabilities;
    BOOLEAN HiberFileWasPresent, OffRefused;
    HKEY MiniNt;
    BOOL Queried;

    Original = ActiveScheme();
    FormatGuid(&Original, Text);

    ok_long(RunPowerCfg("/getactivescheme"), 0);
    sprintf(Expected, "Power Scheme GUID: %s  (", Text);
    ok(!strncmp(Output, Expected, strlen(Expected)), "/getactivescheme printed \"%s\"\n", Output);
    ok(Output[0] && Output[strlen(Output) - 1] == ')', "/getactivescheme ends its line: \"%s\"\n", Output);

    ok_long(RunPowerCfg("/list"), 0);
    ok(!strncmp(Output, ListHeader, sizeof(ListHeader) - 1), "/list header: \"%s\"\n", Output);
    Size = (DWORD)strlen(Output);
    ok(Size > 2 && Output[Size - 1] == '\n' && Output[Size - 2] != '\n', "/list ends with a blank line: \"%s\"\n", Output);
    for (Index = 0; ; Index++)
    {
        Size = sizeof(Scheme);
        if (PowerEnumerate(NULL, NULL, NULL, ACCESS_SCHEME, Index, (UCHAR *)&Scheme, &Size) != ERROR_SUCCESS)
            break;
        FormatGuid(&Scheme, Line);
        sprintf(Expected, "Power Scheme GUID: %s  (", Line);
        ok(strstr(Output, Expected) != NULL, "/list misses %s\n", Line);
    }
    for (Mark = Output; (Mark = strstr(Mark, ") *")) != NULL; Mark++)
        Marks++;
    ok_long(Marks, 1);
    sprintf(Expected, "Power Scheme GUID: %s  (", Text);
    Mark = strstr(Output, Expected);
    ok(Mark && strchr(Mark, '\n') && strstr(Mark, ") *") && strstr(Mark, ") *") < strchr(Mark, '\n'),
       "The active plan is not marked\n");

    ok_long(RunPowerCfg("/setactive SCHEME_MIN"), 0);
    Active = ActiveScheme();
    ok(IsEqualGUID(&Active, &HighPerformance), "/setactive SCHEME_MIN left another plan active\n");
    sprintf(Line, "/setactive %s", Text);
    ok_long(RunPowerCfg(Line), 0);
    Active = ActiveScheme();
    ok(IsEqualGUID(&Active, &Original), "/setactive did not bring the plan back\n");

    PowerReadACValueIndex(NULL, &Original, &Processor, &Cooling, &OriginalCooling);
    ok_long(RunPowerCfg("/setacvalueindex SCHEME_CURRENT SUB_PROCESSOR SYSCOOLPOL 0"), 0);
    ok(Output[0] == '\0', "/setacvalueindex printed \"%s\"\n", Output);
    Value = MAXDWORD;
    ok_long(PowerReadACValueIndex(NULL, &Original, &Processor, &Cooling, &Value), ERROR_SUCCESS);
    ok_long(Value, 0);
    PowerWriteACValueIndex(NULL, &Original, &Processor, &Cooling, OriginalCooling);

    PowerReadACValueIndex(NULL, &Original, &Video, &VideoIdle, &OriginalVideo);
    ok_long(RunPowerCfg("/change monitor-timeout-ac 7"), 0);
    Value = MAXDWORD;
    ok_long(PowerReadACValueIndex(NULL, &Original, &Video, &VideoIdle, &Value), ERROR_SUCCESS);
    ok_long(Value, 420);
    PowerWriteACValueIndex(NULL, &Original, &Video, &VideoIdle, OriginalVideo);
    PowerSetActiveScheme(NULL, &Original);

    ok_long(RunPowerCfg("/bogus"), 1);
    ok(strstr(Output, "Invalid Parameters -- try \"/?\" for help") != NULL, "/bogus printed \"%s\"\n", Output);
    ok_long(RunPowerCfg("/setactive 11111111-2222-3333-4444-555555555555"), 1);
    ok(strstr(Output, "Invalid Parameters -- try \"/?\" for help") != NULL, "An unknown plan printed \"%s\"\n", Output);

    ok_long(RunPowerCfg("/aliases"), 0);
    ok(strstr(Output, "a1841308-3541-4fab-bc81-f71556f20b4a  SCHEME_MAX") != NULL, "/aliases printed \"%s\"\n", Output);
    ok(strstr(Output, "54533251-82be-4824-96c1-47b60b740d00  SUB_PROCESSOR") != NULL, "/aliases has no SUB_PROCESSOR\n");
    ok(strstr(Output, "3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e    VIDEOIDLE") != NULL, "/aliases has no VIDEOIDLE\n");

    PowerReadACValueIndex(NULL, &Original, &Video, &VideoIdle, &Ac);
    PowerReadDCValueIndex(NULL, &Original, &Video, &VideoIdle, &Dc);
    ok_long(RunPowerCfg("/qh SCHEME_CURRENT SUB_VIDEO VIDEOIDLE"), 0);
    sprintf(Expected, "  Subgroup GUID: 7516b95f-f776-4464-8c53-06167f40cc99  (Display)\n"
                      "    GUID Alias: SUB_VIDEO\n"
                      "    Power Setting GUID: 3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e  (Turn off display after)\n"
                      "      GUID Alias: VIDEOIDLE\n"
                      "      Minimum Possible Setting: 0x00000000\n"
                      "      Maximum Possible Setting: 0xffffffff\n"
                      "      Possible Settings increment: 0x00000001\n"
                      "      Possible Settings units: Seconds\n"
                      "    Current AC Power Setting Index: 0x%08lx\n"
                      "    Current DC Power Setting Index: 0x%08lx\n\n", Ac, Dc);
    Mark = strstr(Output, "  Subgroup GUID:");
    ok(Mark && !strcmp(Mark, Expected), "/qh VIDEOIDLE printed \"%s\"\n", Output);

    PowerReadACValueIndex(NULL, &Original, &Processor, &Cooling, &Ac);
    PowerReadDCValueIndex(NULL, &Original, &Processor, &Cooling, &Dc);
    ok_long(RunPowerCfg("/qh SCHEME_CURRENT SUB_PROCESSOR SYSCOOLPOL"), 0);
    sprintf(Expected, "  Subgroup GUID: 54533251-82be-4824-96c1-47b60b740d00  (Processor power management)\n"
                      "    GUID Alias: SUB_PROCESSOR\n"
                      "    Power Setting GUID: 94d3a615-a899-4ac5-ae2b-e4d8f634367f  (System cooling policy)\n"
                      "      GUID Alias: SYSCOOLPOL\n"
                      "      Possible Setting Index: 000\n"
                      "      Possible Setting Friendly Name: Passive\n"
                      "      Possible Setting Index: 001\n"
                      "      Possible Setting Friendly Name: Active\n"
                      "    Current AC Power Setting Index: 0x%08lx\n"
                      "    Current DC Power Setting Index: 0x%08lx\n\n", Ac, Dc);
    Mark = strstr(Output, "  Subgroup GUID:");
    ok(Mark && !strcmp(Mark, Expected), "/qh SYSCOOLPOL printed \"%s\"\n", Output);

    ok_long(RunPowerCfg("/q SCHEME_CURRENT SUB_PROCESSOR"), 0);
    ok(strstr(Output, "893dee8e-2bef-41e0-89c6-b55d0929964c  (Minimum processor state)") != NULL, "/q has no minimum state\n");
    ok(strstr(Output, "bc5038f7-23e0-4960-96da-33abaf5935ec  (Maximum processor state)") != NULL, "/q has no maximum state\n");
    ok(strstr(Output, "94d3a615") == NULL, "/q shows the hidden cooling policy\n");

    ok_long(RunPowerCfg("/qh SCHEME_CURRENT SUB_PROCESSOR 11111111-2222-3333-4444-555555555555"), 1);
    ok(!strcmp(Output, "The power scheme, subgroup or setting specified does not exist.\n"), "An unknown setting printed \"%s\"\n", Output);

    ok_long(RunPowerCfg("/hibernate bogus"), 1);
    ok(!strcmp(Output, "Hibernation state must be \"on\" or \"off\"\n"), "/hibernate bogus printed \"%s\"\n", Output);
    ok_long(RunPowerCfg("/hibernate"), 1);
    ok(strstr(Output, "Invalid Parameters -- try \"/?\" for help") != NULL, "/hibernate printed \"%s\"\n", Output);
    Queried = GetPwrCapabilities(&Capabilities);
    ok(Queried, "GetPwrCapabilities failed with %lu\n", GetLastError());
    HiberFileWasPresent = !Queried || Capabilities.HiberFilePresent;
    /* Windows PE refuses every change of the hibernation file */
    OffRefused = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\MiniNT", 0, KEY_QUERY_VALUE,
                               &MiniNt) == ERROR_SUCCESS;
    if (OffRefused)
        RegCloseKey(MiniNt);
    Value = RunPowerCfg("/hibernate on");
    ok((Value == 0 && Output[0] == '\0') ||
       (Value == 1 && !strncmp(Output, HibernateFailed, sizeof(HibernateFailed) - 1)),
       "/hibernate on returned %lu and printed \"%s\"\n", Value, Output);

    ok_long(RunPowerCfg("/a"), 0);
    ok(strstr(Output, "The following sleep states are ") == Output, "/a printed \"%s\"\n", Output);
    {
        static const char *States[] = {"    Standby (S1)\n", "    Standby (S2)\n", "    Standby (S3)\n", "    Hibernate\n",
                                       "    Standby (S0 Low Power Idle)\n", "    Hybrid Sleep\n", "    Fast Startup\n"};
        ULONG State;

        for (State = 0; State < _countof(States); State++)
        {
            Mark = strstr(Output, States[State]);
            ok(Mark != NULL && strstr(Mark + 1, States[State]) == NULL, "/a lists %s", States[State]);
        }
    }

    if (!HiberFileWasPresent)
    {
        Value = RunPowerCfg("/hibernate off");
        ok(Value == (OffRefused ? 1 : 0), "/hibernate off returned %lu\n", Value);
        ok(OffRefused ? !strncmp(Output, HibernateFailed, sizeof(HibernateFailed) - 1) : Output[0] == '\0',
           "/hibernate off printed \"%s\"\n", Output);
        ok(GetPwrCapabilities(&Capabilities), "GetPwrCapabilities failed with %lu\n", GetLastError());
        ok(!Capabilities.HiberFilePresent, "The hibernation file is still present\n");
    }
}
