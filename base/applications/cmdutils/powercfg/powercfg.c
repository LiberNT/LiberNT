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

static VOID
PrintScheme(
    const GUID *Scheme,
    BOOL Active)
{
    WCHAR Text[POWERCFG_GUID_LENGTH + 1];
    WCHAR Name[256];
    DWORD Size = sizeof(Name);

    FormatGuid(Scheme, Text);
    if (PowerReadFriendlyName(NULL, Scheme, NULL, NULL, (UCHAR *)Name, &Size) != ERROR_SUCCESS)
        Name[0] = UNICODE_NULL;
    wprintf(L"Power Scheme GUID: %s  (%s)%s\n", Text, Name, Active ? L" *" : L"");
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
        PrintScheme(&Scheme, Active && IsEqualGUID(&Scheme, Active));
    }
    wprintf(L"\n");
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
    PrintScheme(Active, FALSE);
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
    wprintf(L"\n\n");
    return 0;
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
            L"  /ALIASES                  Show the names that stand for plan, subgroup and setting GUIDs.\n");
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
    /* TODO: /QUERY, /Q and /QH need the possible-value reads powrprof does not provide yet */
    /* TODO: /A, /HIBERNATE, /REQUESTS, /DEVICEQUERY and the report commands are not provided */
    return InvalidParameters();
}
