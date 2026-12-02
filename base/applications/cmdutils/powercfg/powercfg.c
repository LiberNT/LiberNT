/*
 * PROJECT:     LiberNT power configuration utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists the power plans and changes the active plan and its settings from the command line
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF
 */

#include <windows.h>
#include <powrprof.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "aliases.h"

#define POWERCFG_GUID_LENGTH 36

ULONG NTAPI RtlNtStatusToDosError(LONG Status);
#define POWERCFG_MAX_ITEMS 64
#define POWERCFG_NAME_LENGTH 256

typedef struct _POWERCFG_TIMEOUT
{
    PCWSTR Name;
    PCWSTR Subgroup;
    PCWSTR Setting;
    BOOL Ac;
} POWERCFG_TIMEOUT;

/* /change takes minutes and stores seconds */
static const POWERCFG_TIMEOUT PowerCfgTimeouts[] =
{
    {L"monitor-timeout-ac", L"SUB_VIDEO", L"VIDEOIDLE", TRUE},
    {L"monitor-timeout-dc", L"SUB_VIDEO", L"VIDEOIDLE", FALSE},
    {L"disk-timeout-ac", L"SUB_DISK", L"DISKIDLE", TRUE},
    {L"disk-timeout-dc", L"SUB_DISK", L"DISKIDLE", FALSE},
    {L"standby-timeout-ac", L"SUB_SLEEP", L"STANDBYIDLE", TRUE},
    {L"standby-timeout-dc", L"SUB_SLEEP", L"STANDBYIDLE", FALSE},
    {L"hibernate-timeout-ac", L"SUB_SLEEP", L"HIBERNATEIDLE", TRUE},
    {L"hibernate-timeout-dc", L"SUB_SLEEP", L"HIBERNATEIDLE", FALSE},
};

static int
InvalidParameters(VOID)
{
    wprintf(L"Invalid Parameters -- try \"/?\" for help\n");
    return 1;
}

static BOOL
ParseGuid(
    PCWSTR Text,
    GUID *Guid)
{
    unsigned int Words[10];
    unsigned long Data1;
    size_t Length;
    WCHAR Trailing;
    int Index;

    if (*Text == L'{')
        Text++;
    Length = wcslen(Text);
    if (Length < POWERCFG_GUID_LENGTH || (Length > POWERCFG_GUID_LENGTH && Text[POWERCFG_GUID_LENGTH] != L'}'))
        return FALSE;
    for (Index = 0; Index < POWERCFG_GUID_LENGTH; Index++)
    {
        if ((Index == 8 || Index == 13 || Index == 18 || Index == 23) ? (Text[Index] != L'-') : !iswxdigit(Text[Index]))
            return FALSE;
    }
    if (swscanf(Text, L"%8lx-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x%c", &Data1, &Words[0], &Words[1], &Words[2], &Words[3],
                &Words[4], &Words[5], &Words[6], &Words[7], &Words[8], &Words[9], &Trailing) < 11)
    {
        return FALSE;
    }
    Guid->Data1 = Data1;
    Guid->Data2 = (USHORT)Words[0];
    Guid->Data3 = (USHORT)Words[1];
    for (Index = 0; Index < 8; Index++)
        Guid->Data4[Index] = (UCHAR)Words[Index + 2];
    return TRUE;
}

static VOID
FormatGuid(
    const GUID *Guid,
    WCHAR Text[POWERCFG_GUID_LENGTH + 1])
{
    _snwprintf(Text, POWERCFG_GUID_LENGTH + 1, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", Guid->Data1,
               Guid->Data2, Guid->Data3,
               Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5],
               Guid->Data4[6], Guid->Data4[7]);
    Text[POWERCFG_GUID_LENGTH] = UNICODE_NULL;
}

/* A plan, subgroup or setting is named by its GUID or its alias; SCHEME_CURRENT is the active plan */
static BOOL
ResolveGuid(
    PCWSTR Text,
    GUID *Guid)
{
    GUID *Active;
    UINT Index;

    if (!_wcsicmp(Text, L"SCHEME_CURRENT"))
    {
        if (PowerGetActiveScheme(NULL, &Active) != ERROR_SUCCESS)
            return FALSE;
        *Guid = *Active;
        LocalFree(Active);
        return TRUE;
    }
    for (Index = 0; Index < _countof(PowerCfgAliases); Index++)
    {
        if (!_wcsicmp(Text, PowerCfgAliases[Index].Alias))
            return ParseGuid(PowerCfgAliases[Index].Guid, Guid);
    }
    return ParseGuid(Text, Guid);
}

static BOOL
ParseValue(
    PCWSTR Text,
    DWORD *Value)
{
    PWSTR End;
    unsigned long Parsed;

    if (!*Text)
        return FALSE;
    Parsed = wcstoul(Text, &End, 0);
    if (*End)
        return FALSE;
    *Value = (DWORD)Parsed;
    return TRUE;
}

/* /GETACTIVESCHEME ends its one line without a line break */
static VOID
PrintScheme(
    const GUID *Scheme,
    BOOL Active,
    BOOL LineBreak)
{
    WCHAR Text[POWERCFG_GUID_LENGTH + 1];
    WCHAR Name[256];
    DWORD Size = sizeof(Name);

    FormatGuid(Scheme, Text);
    if (PowerReadFriendlyName(NULL, Scheme, NULL, NULL, (UCHAR *)Name, &Size) != ERROR_SUCCESS)
        Name[0] = UNICODE_NULL;
    wprintf(L"Power Scheme GUID: %s  (%s)%s%s", Text, Name, Active ? L" *" : L"", LineBreak ? L"\n" : L"");
}

static int
ListSchemes(VOID)
{
    GUID *Active = NULL;
    GUID Scheme;
    DWORD Size;
    ULONG Index;

    if (PowerGetActiveScheme(NULL, &Active) != ERROR_SUCCESS)
        Active = NULL;
    wprintf(L"\nExisting Power Schemes (* Active)\n-----------------------------------\n");
    for (Index = 0; ; Index++)
    {
        Size = sizeof(Scheme);
        if (PowerEnumerate(NULL, NULL, NULL, ACCESS_SCHEME, Index, (UCHAR *)&Scheme, &Size) != ERROR_SUCCESS)
            break;
        PrintScheme(&Scheme, Active && IsEqualGUID(&Scheme, Active), TRUE);
    }
    if (Active)
        LocalFree(Active);
    return 0;
}

static int
ShowActiveScheme(VOID)
{
    GUID *Active;

    if (PowerGetActiveScheme(NULL, &Active) != ERROR_SUCCESS)
        return InvalidParameters();
    PrintScheme(Active, FALSE, FALSE);
    LocalFree(Active);
    return 0;
}

static int
SetActiveScheme(
    PCWSTR Text)
{
    GUID Scheme;

    if (!ResolveGuid(Text, &Scheme) || PowerSetActiveScheme(NULL, &Scheme) != ERROR_SUCCESS)
        return InvalidParameters();
    return 0;
}

/* The value is stored in the plan; /setactive applies it */
static int
SetValueIndex(
    BOOL Ac,
    PCWSTR SchemeText,
    PCWSTR SubgroupText,
    PCWSTR SettingText,
    PCWSTR ValueText)
{
    GUID Scheme, Subgroup, Setting;
    DWORD Value, Error;

    if (!ResolveGuid(SchemeText, &Scheme) || !ResolveGuid(SubgroupText, &Subgroup) ||
        !ResolveGuid(SettingText, &Setting) || !ParseValue(ValueText, &Value))
    {
        return InvalidParameters();
    }
    Error = Ac ? PowerWriteACValueIndex(NULL, &Scheme, &Subgroup, &Setting, Value)
               : PowerWriteDCValueIndex(NULL, &Scheme, &Subgroup, &Setting, Value);
    return (Error == ERROR_SUCCESS) ? 0 : InvalidParameters();
}

static int
ChangeTimeout(
    PCWSTR Name,
    PCWSTR MinutesText)
{
    GUID *Active, Subgroup, Setting;
    DWORD Minutes, Error;
    UINT Index;

    for (Index = 0; Index < _countof(PowerCfgTimeouts); Index++)
    {
        if (!_wcsicmp(Name, PowerCfgTimeouts[Index].Name))
            break;
    }
    if (Index == _countof(PowerCfgTimeouts) || !ParseValue(MinutesText, &Minutes) || Minutes > MAXDWORD / 60 ||
        !ResolveGuid(PowerCfgTimeouts[Index].Subgroup, &Subgroup) || !ResolveGuid(PowerCfgTimeouts[Index].Setting, &Setting) ||
        PowerGetActiveScheme(NULL, &Active) != ERROR_SUCCESS)
    {
        return InvalidParameters();
    }
    Error = PowerCfgTimeouts[Index].Ac ? PowerWriteACValueIndex(NULL, Active, &Subgroup, &Setting, Minutes * 60)
                                       : PowerWriteDCValueIndex(NULL, Active, &Subgroup, &Setting, Minutes * 60);
    if (Error == ERROR_SUCCESS)
        Error = PowerSetActiveScheme(NULL, Active);
    LocalFree(Active);
    return (Error == ERROR_SUCCESS) ? 0 : InvalidParameters();
}

static int
ListAliases(VOID)
{
    UINT Index;

    wprintf(L"\n");
    for (Index = 0; Index < _countof(PowerCfgAliasListing); Index++)
        wprintf(L"%s\n", PowerCfgAliasListing[Index]);
    wprintf(L"\n");
    return 0;
}

static PCWSTR
FindAlias(
    const GUID *Guid)
{
    WCHAR Text[POWERCFG_GUID_LENGTH + 1];
    UINT Index;

    FormatGuid(Guid, Text);
    for (Index = 0; Index < _countof(PowerCfgAliases); Index++)
    {
        if (!_wcsicmp(Text, PowerCfgAliases[Index].Guid))
            return PowerCfgAliases[Index].Alias;
    }
    return NULL;
}

/* A plan, subgroup or setting line names the item when it has a name, then its alias one level deeper */
static VOID
PrintItem(
    PCWSTR Indent,
    PCWSTR Label,
    const GUID *Guid,
    PCWSTR Name)
{
    WCHAR Text[POWERCFG_GUID_LENGTH + 1];
    PCWSTR Alias;

    FormatGuid(Guid, Text);
    if (Name[0])
        wprintf(L"%s%s GUID: %s  (%s)\n", Indent, Label, Text, Name);
    else
        wprintf(L"%s%s GUID: %s  \n", Indent, Label, Text);
    Alias = FindAlias(Guid);
    if (Alias)
        wprintf(L"%s  GUID Alias: %s\n", Indent, Alias);
}

static VOID
ReadName(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting,
    WCHAR Name[POWERCFG_NAME_LENGTH])
{
    DWORD Size = POWERCFG_NAME_LENGTH * sizeof(WCHAR);

    if (PowerReadFriendlyName(NULL, Scheme, Subgroup, Setting, (UCHAR *)Name, &Size) != ERROR_SUCCESS)
        Name[0] = UNICODE_NULL;
    Name[POWERCFG_NAME_LENGTH - 1] = UNICODE_NULL;
}

static int
CompareGuids(
    const void *First,
    const void *Second)
{
    WCHAR FirstText[POWERCFG_GUID_LENGTH + 1], SecondText[POWERCFG_GUID_LENGTH + 1];

    FormatGuid(First, FirstText);
    FormatGuid(Second, SecondText);
    return wcscmp(FirstText, SecondText);
}

/* Subgroups and settings come in the order of their GUIDs */
static ULONG
Enumerate(
    const GUID *Scheme,
    const GUID *Subgroup,
    POWER_DATA_ACCESSOR Access,
    GUID Items[POWERCFG_MAX_ITEMS])
{
    DWORD Size;
    ULONG Count;

    for (Count = 0; Count < POWERCFG_MAX_ITEMS; Count++)
    {
        Size = sizeof(GUID);
        if (PowerEnumerate(NULL, Scheme, Subgroup, Access, Count, (UCHAR *)&Items[Count], &Size) != ERROR_SUCCESS)
            break;
    }
    qsort(Items, Count, sizeof(GUID), CompareGuids);
    return Count;
}

static BOOL
Listed(
    const GUID *Guid,
    const GUID *Items,
    ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (IsEqualGUID(Guid, &Items[Index]))
            return TRUE;
    }
    return FALSE;
}

static BOOL
Visible(
    const GUID *Subgroup,
    const GUID *Setting)
{
    return !(PowerReadSettingAttributes(Subgroup, Setting) & POWER_ATTRIBUTE_HIDE);
}

/* A setting shows its range when it has one, otherwise the names of its possible values */
static VOID
PrintSetting(
    const GUID *Scheme,
    const GUID *Subgroup,
    const GUID *Setting)
{
    WCHAR Name[POWERCFG_NAME_LENGTH];
    DWORD Minimum, Maximum, Increment, Ac = 0, Dc = 0, Size;
    ULONG Index;

    ReadName(Scheme, Subgroup, Setting, Name);
    PrintItem(L"    ", L"Power Setting", Setting, Name);
    if (PowerReadValueMin(NULL, Subgroup, Setting, &Minimum) == ERROR_SUCCESS)
    {
        if (PowerReadValueMax(NULL, Subgroup, Setting, &Maximum) != ERROR_SUCCESS)
            Maximum = 0;
        if (PowerReadValueIncrement(NULL, Subgroup, Setting, &Increment) != ERROR_SUCCESS)
            Increment = 0;
        Size = sizeof(Name);
        if (PowerReadValueUnitsSpecifier(NULL, Subgroup, Setting, (UCHAR *)Name, &Size) != ERROR_SUCCESS)
            Name[0] = UNICODE_NULL;
        Name[POWERCFG_NAME_LENGTH - 1] = UNICODE_NULL;
        wprintf(L"      Minimum Possible Setting: 0x%08lx\n", Minimum);
        wprintf(L"      Maximum Possible Setting: 0x%08lx\n", Maximum);
        wprintf(L"      Possible Settings increment: 0x%08lx\n", Increment);
        wprintf(L"      Possible Settings units: %s\n", Name);
    }
    else
    {
        for (Index = 0; ; Index++)
        {
            Size = sizeof(Name);
            if (PowerReadPossibleFriendlyName(NULL, Subgroup, Setting, Index, (UCHAR *)Name, &Size) != ERROR_SUCCESS)
                break;
            Name[POWERCFG_NAME_LENGTH - 1] = UNICODE_NULL;
            wprintf(L"      Possible Setting Index: %03lu\n", Index);
            wprintf(L"      Possible Setting Friendly Name: %s\n", Name);
        }
    }
    PowerReadACValueIndex(NULL, Scheme, Subgroup, Setting, &Ac);
    PowerReadDCValueIndex(NULL, Scheme, Subgroup, Setting, &Dc);
    wprintf(L"    Current AC Power Setting Index: 0x%08lx\n", Ac);
    wprintf(L"    Current DC Power Setting Index: 0x%08lx\n\n", Dc);
}

static int
NotFound(VOID)
{
    wprintf(L"The power scheme, subgroup or setting specified does not exist.\n");
    return 1;
}

/* /Q leaves out the hidden settings and the subgroups left empty; /QH shows them */
static int
Query(
    BOOL Hidden,
    int argc,
    WCHAR **argv)
{
    GUID Scheme, Subgroup, Setting;
    GUID Subgroups[POWERCFG_MAX_ITEMS], Settings[POWERCFG_MAX_ITEMS];
    WCHAR Name[POWERCFG_NAME_LENGTH];
    ULONG SubgroupCount, SettingCount, SubgroupIndex, SettingIndex, Shown;

    if (argc > 3)
        return InvalidParameters();
    if (!ResolveGuid(argc >= 1 ? argv[0] : L"SCHEME_CURRENT", &Scheme) ||
        (argc >= 2 && !ResolveGuid(argv[1], &Subgroup)) || (argc == 3 && !ResolveGuid(argv[2], &Setting)))
    {
        return NotFound();
    }

    SubgroupCount = Enumerate(&Scheme, NULL, ACCESS_SUBGROUP, Subgroups);
    if (argc >= 2)
    {
        if (!Listed(&Subgroup, Subgroups, SubgroupCount))
            return NotFound();
        Subgroups[0] = Subgroup;
        SubgroupCount = 1;
    }
    if (argc == 3)
    {
        SettingCount = Enumerate(&Scheme, &Subgroup, ACCESS_INDIVIDUAL_SETTING, Settings);
        if (!Listed(&Setting, Settings, SettingCount))
            return NotFound();
    }

    ReadName(&Scheme, NULL, NULL, Name);
    PrintItem(L"", L"Power Scheme", &Scheme, Name);
    for (SubgroupIndex = 0; SubgroupIndex < SubgroupCount; SubgroupIndex++)
    {
        if (argc == 3)
        {
            Settings[0] = Setting;
            SettingCount = 1;
        }
        else
        {
            SettingCount = Enumerate(&Scheme, &Subgroups[SubgroupIndex], ACCESS_INDIVIDUAL_SETTING, Settings);
        }
        for (SettingIndex = 0, Shown = 0; SettingIndex < SettingCount; SettingIndex++)
        {
            if (argc != 3 && !Hidden && !Visible(&Subgroups[SubgroupIndex], &Settings[SettingIndex]))
                continue;
            if (Shown++ == 0)
            {
                ReadName(&Scheme, &Subgroups[SubgroupIndex], NULL, Name);
                PrintItem(L"  ", L"Subgroup", &Subgroups[SubgroupIndex], Name);
            }
            PrintSetting(&Scheme, &Subgroups[SubgroupIndex], &Settings[SettingIndex]);
        }
    }
    return 0;
}

/* The sleep states in the order they are listed, each with whether this machine has it */
static int
AvailableSleepStates(VOID)
{
    SYSTEM_POWER_CAPABILITIES Caps;
    PCWSTR Names[7] = {L"Standby (S1)", L"Standby (S2)", L"Standby (S3)", L"Hibernate", L"Standby (S0 Low Power Idle)",
                       L"Hybrid Sleep", L"Fast Startup"};
    BOOL Available[7];
    BOOL Hibernate, Any = FALSE, Pass;
    UINT Index;

    if (!GetPwrCapabilities(&Caps))
        return InvalidParameters();
    Hibernate = Caps.SystemS4 && Caps.HiberFilePresent;
    Available[0] = Caps.SystemS1 && !Caps.AoAc;
    Available[1] = Caps.SystemS2 && !Caps.AoAc;
    Available[2] = Caps.SystemS3 && !Caps.AoAc;
    Available[3] = Hibernate;
    Available[4] = Caps.AoAc;
    Available[5] = Available[2] && Hibernate;
    Available[6] = Hibernate;

    for (Pass = TRUE; ; Pass = FALSE)
    {
        for (Index = 0, Any = FALSE; Index < _countof(Names); Index++)
            Any |= (Available[Index] == Pass);
        if (Any)
        {
            wprintf(Pass ? L"The following sleep states are available on this system:\n"
                         : L"The following sleep states are not available on this system:\n");
            for (Index = 0; Index < _countof(Names); Index++)
            {
                if (Available[Index] != Pass)
                    continue;
                /* TODO: the reasons a state is not available need the power state disable reasons, not provided */
                wprintf(Pass ? L"    %s\n" : L"    %s\n\n", Names[Index]);
            }
            if (Pass)
                wprintf(L"\n");
        }
        if (!Pass)
            break;
    }
    wprintf(L"\n");
    return 0;
}

/* /HIBERNATE ON reserves the hibernation file, OFF removes it */
static int
SetHibernation(
    PCWSTR State)
{
    WCHAR Message[512];
    BOOLEAN Reserve;
    LONG Status;

    if (!_wcsicmp(State, L"on"))
        Reserve = TRUE;
    else if (!_wcsicmp(State, L"off"))
        Reserve = FALSE;
    else
    {
        wprintf(L"Hibernation state must be \"on\" or \"off\"\n");
        return 1;
    }

    Status = CallNtPowerInformation(SystemReserveHiberFile, &Reserve, sizeof(Reserve), NULL, 0);
    if (Status >= 0)
        return 0;
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, RtlNtStatusToDosError(Status), 0,
                        Message, _countof(Message), NULL))
    {
        _snwprintf(Message, _countof(Message), L"0x%08lx", Status);
        Message[_countof(Message) - 1] = UNICODE_NULL;
    }
    /* FIXME: the items that prevent hibernation are not listed after the error */
    wprintf(L"Hibernation failed with the following error: %s\n", Message);
    return 1;
}

static int
Usage(VOID)
{
    wprintf(L"\nPOWERCFG /COMMAND [ARGUMENTS]\n\n"
            L"Shows and changes the power plans of this computer.\n\n"
            L"  /LIST, /L                 Show every power plan; * marks the active one.\n"
            L"  /GETACTIVESCHEME          Show the active power plan.\n"
            L"  /SETACTIVE, /S <plan>     Make a power plan active.\n"
            L"  /CHANGE, /X <name> <min>  Set a monitor, disk, standby or hibernate timeout of the active plan.\n"
            L"  /SETACVALUEINDEX <plan> <subgroup> <setting> <value>\n"
            L"                            Set a setting of a plan for mains power.\n"
            L"  /SETDCVALUEINDEX <plan> <subgroup> <setting> <value>\n"
            L"                            Set a setting of a plan for battery power.\n"
            L"  /QUERY, /Q [<plan> [<subgroup> [<setting>]]]\n"
            L"                            Show the settings of a plan; /QH shows the hidden ones as well.\n"
            L"  /ALIASES                  Show the names that stand for plan, subgroup and setting GUIDs.\n"
            L"  /AVAILABLESLEEPSTATES, /A Show which sleep states this computer has.\n"
            L"  /HIBERNATE, /H on|off     Turn hibernation on or off.\n");
    return 0;
}

int
wmain(
    int argc,
    WCHAR **argv)
{
    PCWSTR Command;

    if (argc < 2 || (argv[1][0] != L'/' && argv[1][0] != L'-'))
        return InvalidParameters();
    Command = argv[1] + 1;

    if (!_wcsicmp(Command, L"?") || !_wcsicmp(Command, L"help"))
        return Usage();
    if ((!_wcsicmp(Command, L"list") || !_wcsicmp(Command, L"l")) && argc == 2)
        return ListSchemes();
    if (!_wcsicmp(Command, L"getactivescheme") && argc == 2)
        return ShowActiveScheme();
    if ((!_wcsicmp(Command, L"setactive") || !_wcsicmp(Command, L"s")) && argc == 3)
        return SetActiveScheme(argv[2]);
    if (!_wcsicmp(Command, L"setacvalueindex") && argc == 6)
        return SetValueIndex(TRUE, argv[2], argv[3], argv[4], argv[5]);
    if (!_wcsicmp(Command, L"setdcvalueindex") && argc == 6)
        return SetValueIndex(FALSE, argv[2], argv[3], argv[4], argv[5]);
    if ((!_wcsicmp(Command, L"change") || !_wcsicmp(Command, L"x")) && argc == 4)
        return ChangeTimeout(argv[2], argv[3]);
    if (!_wcsicmp(Command, L"aliases") && argc == 2)
        return ListAliases();
    if (!_wcsicmp(Command, L"query") || !_wcsicmp(Command, L"q"))
        return Query(FALSE, argc - 2, argv + 2);
    if (!_wcsicmp(Command, L"qh"))
        return Query(TRUE, argc - 2, argv + 2);
    if ((!_wcsicmp(Command, L"availablesleepstates") || !_wcsicmp(Command, L"a")) && argc == 2)
        return AvailableSleepStates();
    if ((!_wcsicmp(Command, L"hibernate") || !_wcsicmp(Command, L"h")) && argc == 3)
        return SetHibernation(argv[2]);
    /* TODO: /HIBERNATE SIZE and TYPE, /REQUESTS, /DEVICEQUERY and the report commands are not provided */
    return InvalidParameters();
}
