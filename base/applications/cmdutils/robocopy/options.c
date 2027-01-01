/*
 * PROJECT:     LiberNT Robocopy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Command line options, job files and saved defaults
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "robocopy.h"

#include <winreg.h>

#define RC_DEFAULT_RETRIES 1000000
#define RC_DEFAULT_WAIT 30
#define RC_DEFAULT_THREADS 8
#define RC_MINIMUM_RATE 0x80000
#define RC_FIRST_YEAR 1900
#define RC_DEFAULTS_KEY L"Software\\Microsoft\\ResKit\\Robocopy"

typedef enum _RC_KIND
{
    KindSwitch,
    KindValue,
    KindOptional,
    KindList
} RC_KIND;

typedef enum _RC_GROUP
{
    GroupCopy,
    GroupSpeed,
    GroupFiles,
    GroupRetry,
    GroupLog,
    GroupJob,
    GroupCount
} RC_GROUP;

typedef struct _RC_DEFINITION
{
    PCWSTR Name;
    PCWSTR Syntax;
    RC_KIND Kind;
    RC_GROUP Group;
} RC_DEFINITION;

typedef struct _RC_LETTER
{
    WCHAR Letter;
    ULONG Flag;
} RC_LETTER;

RC_OPTIONS Options;

static const RC_DEFINITION Definitions[OptCount] =
{
    { L"S", L"/S", KindSwitch, GroupCopy },
    { L"E", L"/E", KindSwitch, GroupCopy },
    { L"LEV", L"/LEV:n", KindValue, GroupCopy },
    { L"Z", L"/Z", KindSwitch, GroupCopy },
    { L"B", L"/B", KindSwitch, GroupCopy },
    { L"ZB", L"/ZB", KindSwitch, GroupCopy },
    { L"J", L"/J", KindSwitch, GroupCopy },
    { L"EFSRAW", L"/EFSRAW", KindSwitch, GroupCopy },
    { L"COPY", L"/COPY:flags", KindValue, GroupCopy },
    { L"SEC", L"/SEC", KindSwitch, GroupCopy },
    { L"COPYALL", L"/COPYALL", KindSwitch, GroupCopy },
    { L"NOCOPY", L"/NOCOPY", KindSwitch, GroupCopy },
    { L"SECFIX", L"/SECFIX", KindSwitch, GroupCopy },
    { L"TIMFIX", L"/TIMFIX", KindSwitch, GroupCopy },
    { L"PURGE", L"/PURGE", KindSwitch, GroupCopy },
    { L"MIR", L"/MIR", KindSwitch, GroupCopy },
    { L"MOV", L"/MOV", KindSwitch, GroupCopy },
    { L"MOVE", L"/MOVE", KindSwitch, GroupCopy },
    { L"A+", L"/A+:[RASHCNET]", KindValue, GroupCopy },
    { L"A-", L"/A-:[RASHCNETO]", KindValue, GroupCopy },
    { L"CREATE", L"/CREATE", KindSwitch, GroupCopy },
    { L"FAT", L"/FAT", KindSwitch, GroupCopy },
    { L"256", L"/256", KindSwitch, GroupCopy },
    { L"MON", L"/MON:n", KindValue, GroupCopy },
    { L"MOT", L"/MOT:m", KindValue, GroupCopy },
    { L"RH", L"/RH:hhmm-hhmm", KindValue, GroupCopy },
    { L"PF", L"/PF", KindSwitch, GroupCopy },
    { L"IPG", L"/IPG:n", KindValue, GroupCopy },
    { L"SJ", L"/SJ", KindSwitch, GroupCopy },
    { L"SL", L"/SL", KindSwitch, GroupCopy },
    { L"MT", L"/MT[:n]", KindOptional, GroupCopy },
    { L"DCOPY", L"/DCOPY:flags", KindValue, GroupCopy },
    { L"NODCOPY", L"/NODCOPY", KindSwitch, GroupCopy },
    { L"NOOFFLOAD", L"/NOOFFLOAD", KindSwitch, GroupCopy },
    { L"COMPRESS", L"/COMPRESS", KindSwitch, GroupCopy },
    { L"SPARSE", L"/SPARSE[:Y|N]", KindOptional, GroupCopy },
    { L"NOCLONE", L"/NOCLONE", KindSwitch, GroupCopy },
    { L"IoMaxSize", L"/IoMaxSize:n[KMG]", KindValue, GroupSpeed },
    { L"IoRate", L"/IoRate:n[KMG]", KindValue, GroupSpeed },
    { L"Threshold", L"/Threshold:n[KMG]", KindValue, GroupSpeed },
    { L"A", L"/A", KindSwitch, GroupFiles },
    { L"M", L"/M", KindSwitch, GroupFiles },
    { L"IA", L"/IA:[RASHCNETO]", KindValue, GroupFiles },
    { L"XA", L"/XA:[RASHCNETO]", KindValue, GroupFiles },
    { L"XF", L"/XF file...", KindList, GroupFiles },
    { L"XD", L"/XD folder...", KindList, GroupFiles },
    { L"XC", L"/XC", KindSwitch, GroupFiles },
    { L"XN", L"/XN", KindSwitch, GroupFiles },
    { L"XO", L"/XO", KindSwitch, GroupFiles },
    { L"XX", L"/XX", KindSwitch, GroupFiles },
    { L"XL", L"/XL", KindSwitch, GroupFiles },
    { L"IS", L"/IS", KindSwitch, GroupFiles },
    { L"IT", L"/IT", KindSwitch, GroupFiles },
    { L"IM", L"/IM", KindSwitch, GroupFiles },
    { L"MAX", L"/MAX:n", KindValue, GroupFiles },
    { L"MIN", L"/MIN:n", KindValue, GroupFiles },
    { L"MAXAGE", L"/MAXAGE:n", KindValue, GroupFiles },
    { L"MINAGE", L"/MINAGE:n", KindValue, GroupFiles },
    { L"MAXLAD", L"/MAXLAD:n", KindValue, GroupFiles },
    { L"MINLAD", L"/MINLAD:n", KindValue, GroupFiles },
    { L"FFT", L"/FFT", KindSwitch, GroupFiles },
    { L"DST", L"/DST", KindSwitch, GroupFiles },
    { L"XJ", L"/XJ", KindSwitch, GroupFiles },
    { L"XJD", L"/XJD", KindSwitch, GroupFiles },
    { L"XJF", L"/XJF", KindSwitch, GroupFiles },
    { L"R", L"/R:n", KindValue, GroupRetry },
    { L"W", L"/W:n", KindValue, GroupRetry },
    { L"REG", L"/REG", KindSwitch, GroupRetry },
    { L"TBD", L"/TBD", KindSwitch, GroupRetry },
    { L"LFSM", L"/LFSM[:n[KMG]]", KindOptional, GroupRetry },
    { L"L", L"/L", KindSwitch, GroupLog },
    { L"X", L"/X", KindSwitch, GroupLog },
    { L"V", L"/V", KindSwitch, GroupLog },
    { L"TS", L"/TS", KindSwitch, GroupLog },
    { L"FP", L"/FP", KindSwitch, GroupLog },
    { L"BYTES", L"/BYTES", KindSwitch, GroupLog },
    { L"NS", L"/NS", KindSwitch, GroupLog },
    { L"NC", L"/NC", KindSwitch, GroupLog },
    { L"NFL", L"/NFL", KindSwitch, GroupLog },
    { L"NDL", L"/NDL", KindSwitch, GroupLog },
    { L"NP", L"/NP", KindSwitch, GroupLog },
    { L"ETA", L"/ETA", KindSwitch, GroupLog },
    { L"LOG", L"/LOG:file", KindValue, GroupLog },
    { L"LOG+", L"/LOG+:file", KindValue, GroupLog },
    { L"UNILOG", L"/UNILOG:file", KindValue, GroupLog },
    { L"UNILOG+", L"/UNILOG+:file", KindValue, GroupLog },
    { L"TEE", L"/TEE", KindSwitch, GroupLog },
    { L"NJH", L"/NJH", KindSwitch, GroupLog },
    { L"NJS", L"/NJS", KindSwitch, GroupLog },
    { L"UNICODE", L"/UNICODE", KindSwitch, GroupLog },
    { L"JOB", L"/JOB:file", KindValue, GroupJob },
    { L"SAVE", L"/SAVE:file", KindValue, GroupJob },
    { L"QUIT", L"/QUIT", KindSwitch, GroupJob },
    { L"NOSD", L"/NOSD", KindSwitch, GroupJob },
    { L"NODD", L"/NODD", KindSwitch, GroupJob },
    { L"IF", L"/IF file...", KindList, GroupJob },
    { L"SD", L"/SD:folder", KindValue, GroupJob },
    { L"DD", L"/DD:folder", KindValue, GroupJob },
};

static const UINT GroupTitles[GroupCount] =
{
    IDS_GROUP_COPY, IDS_GROUP_SPEED, IDS_GROUP_FILES, IDS_GROUP_RETRY, IDS_GROUP_LOG, IDS_GROUP_JOB
};

static const UCHAR LineOrder[] =
{
    OptJob, OptTbd, OptFat, OptShort, OptFft, OptDst, OptVerbose, OptReportExtra, OptTs, OptFp, OptBytes, OptNs, OptNc,
    OptNdl, OptNfl, OptNjh, OptNjs, OptTee, OptUnicode, OptList, OptSubfolders, OptEmpty, OptDcopy, OptCopy, OptSecfix,
    OptTimfix, OptMov, OptMove, OptPurge, OptMir, OptCreate, OptRestart, OptBackup, OptRestartBackup, OptUnbuffered,
    OptEfsraw, OptNooffload, OptLfsm, OptNp, OptEta, OptArchive, OptArchiveReset, OptIa, OptXa, OptAplus, OptAminus,
    OptCompress, OptSparse, OptIs, OptIm, OptIt, OptXl, OptXx, OptXo, OptXn, OptXc, OptXj, OptXjd, OptXjf, OptMax,
    OptMin, OptMaxage, OptMinage, OptMaxlad, OptMinlad, OptLevels, OptMon, OptMot, OptRh, OptPf, OptIpg, OptMt,
    OptIorate, OptIomax, OptThreshold, OptReg, OptRetry, OptWait
};

static const RC_LETTER AttributeLetters[] =
{
    { L'R', FILE_ATTRIBUTE_READONLY }, { L'A', FILE_ATTRIBUTE_ARCHIVE }, { L'S', FILE_ATTRIBUTE_SYSTEM },
    { L'H', FILE_ATTRIBUTE_HIDDEN }, { L'C', FILE_ATTRIBUTE_COMPRESSED },
    { L'N', FILE_ATTRIBUTE_NOT_CONTENT_INDEXED }, { L'E', FILE_ATTRIBUTE_ENCRYPTED },
    { L'T', FILE_ATTRIBUTE_TEMPORARY }, { L'O', FILE_ATTRIBUTE_OFFLINE }, { 0, 0 }
};

static const RC_LETTER FileLetters[] =
{
    { L'D', COPY_DATA }, { L'A', COPY_ATTRIBUTES }, { L'T', COPY_TIMES }, { L'X', COPY_NO_STREAMS },
    { L'S', COPY_SECURITY }, { L'O', COPY_OWNER }, { L'U', COPY_AUDITING }, { 0, 0 }
};

static const RC_LETTER DirLetters[] =
{
    { L'E', COPY_EAS }, { L'D', COPY_DATA }, { L'A', COPY_ATTRIBUTES }, { L'T', COPY_TIMES }, { L'X', COPY_NO_STREAMS },
    { 0, 0 }
};

static BOOL RcReadJob(_In_ PCWSTR Name);

VOID
RcInitializeOptions(VOID)
{
    DWORD Value, Size = sizeof(Value);

    Options.CopyFlags = COPY_DATA | COPY_ATTRIBUTES | COPY_TIMES;
    Options.DirFlags = COPY_DATA | COPY_ATTRIBUTES;
    Options.Retries = RC_DEFAULT_RETRIES;
    Options.Wait = RC_DEFAULT_WAIT;
    if (!RegGetValueW(HKEY_CURRENT_USER, RC_DEFAULTS_KEY, L"RetryMax", RRF_RT_REG_DWORD, NULL, &Value, &Size))
        Options.Retries = Value;
    Size = sizeof(Value);
    if (!RegGetValueW(HKEY_CURRENT_USER, RC_DEFAULTS_KEY, L"WaitTime", RRF_RT_REG_DWORD, NULL, &Value, &Size))
        Options.Wait = Value / 1000;
}

VOID
RcSaveDefaults(VOID)
{
    DWORD Wait = min(Options.Wait, MAXDWORD / 1000) * 1000;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, RC_DEFAULTS_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL))
        return;
    RegSetValueExW(Key, L"RetryMax", 0, REG_DWORD, (const BYTE *)&Options.Retries, sizeof(Options.Retries));
    RegSetValueExW(Key, L"WaitTime", 0, REG_DWORD, (const BYTE *)&Wait, sizeof(Wait));
    RegCloseKey(Key);
}

static BOOL
RcParseNumber(_In_ PCWSTR Text, _In_ BOOL AllowUnit, _Out_ PULONGLONG Value)
{
    PWSTR End;

    *Value = 0;
    if (!iswdigit(*Text))
        return FALSE;
    *Value = _wcstoui64(Text, &End, 10);
    if (AllowUnit && *End)
    {
        switch (towupper(*End))
        {
            case L'G':
                *Value *= 1024;
            /* fall through */
            case L'M':
                *Value *= 1024;
            /* fall through */
            case L'K':
                *Value *= 1024;
                ++End;
                break;
        }
    }
    return !*End;
}

static BOOL
RcParseSmallNumber(_In_ PCWSTR Text, _Out_ PULONG Value)
{
    ULONGLONG Number;

    if (!RcParseNumber(Text, FALSE, &Number) || Number > MAXLONG)
        return FALSE;
    *Value = (ULONG)Number;
    return TRUE;
}

static BOOL
RcParseAge(_In_ PCWSTR Text, _Out_ PULONG Value)
{
    SYSTEMTIME Date = { 0 };
    FILETIME Time;

    if (!RcParseSmallNumber(Text, Value))
        return FALSE;
    if (*Value < RC_FIRST_YEAR)
        return TRUE;
    Date.wYear = (WORD)min(*Value / 10000, MAXWORD);
    Date.wMonth = (WORD)(*Value / 100 % 100);
    Date.wDay = (WORD)(*Value % 100);
    return Date.wYear >= RC_FIRST_YEAR && SystemTimeToFileTime(&Date, &Time);
}

static BOOL
RcParseLetters(_In_ PCWSTR Text, _In_ const RC_LETTER *Letters, _Out_ PULONG Flags)
{
    const RC_LETTER *Entry;

    *Flags = 0;
    for (; *Text; ++Text)
    {
        for (Entry = Letters; Entry->Letter && Entry->Letter != towupper(*Text); ++Entry)
            ;
        if (!Entry->Letter)
            return FALSE;
        *Flags |= Entry->Flag;
    }
    return TRUE;
}

static BOOL
RcParseHours(_In_ PCWSTR Text)
{
    ULONG From, Until;
    PWSTR End;

    if (wcslen(Text) != 9 || Text[4] != L'-' || !iswdigit(Text[0]) || !iswdigit(Text[5]))
        return FALSE;
    From = wcstoul(Text, &End, 10);
    if (End != Text + 4)
        return FALSE;
    Until = wcstoul(Text + 5, &End, 10);
    if (*End || From >= 2400 || Until >= 2400 || From % 100 >= 60 || Until % 100 >= 60 || From == Until)
        return FALSE;
    Options.HoursFrom = From;
    Options.HoursUntil = Until;
    return TRUE;
}

static BOOL
RcSetFolder(_Inout_ PWSTR *Folder, _In_ PCWSTR Text, _In_ UINT Verb)
{
    DWORD Length, Error;
    PWSTR Path;

    if (wcspbrk(Text, L"*?"))
        return FALSE;
    Length = GetFullPathNameW(Text, 0, NULL, NULL);
    Path = RcAlloc((Length + 2) * sizeof(WCHAR));
    if (!*Text || !Length || !GetFullPathNameW(Text, Length + 1, Path, NULL))
    {
        Error = *Text ? GetLastError() : ERROR_INVALID_NAME;
        RcWrite(L"\n");
        RcPrintError(Error, Verb, Text);
        free(Path);
        return FALSE;
    }
    if (Path[wcslen(Path) - 1] != L'\\')
        wcscat(Path, L"\\");
    free(*Folder);
    *Folder = Path;
    return TRUE;
}

static BOOL
RcSetSwitch(_In_ RC_OPTION_ID Id)
{
    Options.On[Id] = TRUE;
    switch (Id)
    {
        case OptSubfolders:
            Options.On[OptEmpty] = FALSE;
            break;

        case OptMir:
            Options.On[OptPurge] = TRUE;
            Options.On[OptEmpty] = TRUE;
            Options.On[OptSubfolders] = TRUE;
            break;

        case OptEmpty:
            Options.On[OptSubfolders] = TRUE;
            break;

        case OptRestart:
            Options.On[OptBackup] = Options.On[OptRestartBackup] = FALSE;
            break;

        case OptBackup:
            Options.On[OptRestart] = Options.On[OptRestartBackup] = FALSE;
            break;

        case OptRestartBackup:
            Options.On[OptRestart] = Options.On[OptBackup] = FALSE;
            break;

        case OptMov:
            Options.On[OptMov] = !Options.On[OptMove];
            break;

        case OptMove:
            Options.On[OptMov] = FALSE;
            break;

        case OptArchive:
            Options.On[OptArchive] = !Options.On[OptArchiveReset];
            break;

        case OptArchiveReset:
            Options.On[OptArchive] = FALSE;
            break;

        case OptXj:
            Options.On[OptXjd] = Options.On[OptXjf] = TRUE;
            break;

        case OptSec:
            Options.CopyFlags |= COPY_DATA | COPY_ATTRIBUTES | COPY_TIMES | COPY_SECURITY;
            break;

        case OptCopyall:
            Options.CopyFlags = COPY_ALL;
            break;

        case OptNocopy:
            Options.CopyFlags = Options.DirFlags = 0;
            break;

        case OptNodcopy:
            Options.DirFlags = 0;
            Options.DirFlagsGiven = TRUE;
            break;

        default:
            break;
    }
    return TRUE;
}

static BOOL
RcSetCopyFlags(_In_ PCWSTR Text)
{
    BOOL Valid = RcParseLetters(Text, FileLetters, &Options.CopyFlags);

    if (!Valid)
        Options.CopyFlags = 0;
    if (Options.CopyFlags & COPY_DATA)
        Options.CopyFlags |= COPY_TIMES;
    if (!(Options.CopyFlags & COPY_ATTRIBUTES) && !Options.DirFlagsGiven)
        Options.DirFlags &= ~COPY_ATTRIBUTES;
    return Valid;
}

static BOOL
RcSetValue(_In_ RC_OPTION_ID Id, _In_opt_ PCWSTR Text)
{
    ULONGLONG Number;
    ULONG Small;

    if (Text)
    {
        switch (Id)
        {
            case OptCopy:
                return RcSetCopyFlags(Text);

            case OptDcopy:
                Options.DirFlagsGiven = TRUE;
                if (RcParseLetters(Text, DirLetters, &Options.DirFlags))
                    return TRUE;
                Options.DirFlags = 0;
                return FALSE;

            case OptAplus:
                if (!RcParseLetters(Text, AttributeLetters, &Small) || (Small & FILE_ATTRIBUTE_OFFLINE))
                    return FALSE;
                Options.AddAttributes = Small;
                break;

            case OptAminus:
                if (!RcParseLetters(Text, AttributeLetters, &Small))
                    return FALSE;
                Options.RemoveAttributes = Small;
                break;

            case OptIa:
                if (!RcParseLetters(Text, AttributeLetters, &Small))
                    return FALSE;
                Options.IncludeAttributes = Small;
                break;

            case OptXa:
                if (!RcParseLetters(Text, AttributeLetters, &Small))
                    return FALSE;
                Options.ExcludeAttributes = Small;
                break;

            case OptRetry:
                if (!*Text)
                    Options.Retries = 0;
                else if (RcParseSmallNumber(Text, &Small))
                    Options.Retries = Small;
                return TRUE;

            case OptWait:
                if (!*Text)
                    Options.Wait = 0;
                else if (RcParseSmallNumber(Text, &Small))
                    Options.Wait = Small;
                return TRUE;

            case OptMax:
                if (!RcParseNumber(Text, FALSE, &Options.MaxSize))
                    return FALSE;
                break;

            case OptMin:
                if (!RcParseNumber(Text, FALSE, &Options.MinSize))
                    return FALSE;
                break;

            case OptMaxage:
            case OptMinage:
            case OptMaxlad:
            case OptMinlad:
                if (!RcParseAge(Text, &Small))
                    return FALSE;
                Options.Number[Id] = Small;
                Options.On[Id] = Small != 0;
                return TRUE;

            case OptLevels:
            case OptMon:
            case OptMot:
            case OptIpg:
                if (!RcParseSmallNumber(Text, &Small))
                    return FALSE;
                Options.Number[Id] = Small;
                Options.On[Id] = Small != 0;
                return TRUE;

            case OptRh:
                if (!RcParseHours(Text))
                    return FALSE;
                break;

            case OptIorate:
                if (!RcParseNumber(Text, TRUE, &Number) || !Number)
                    return FALSE;
                Options.IoRate = max(Number, RC_MINIMUM_RATE);
                break;

            case OptIomax:
                if (!RcParseNumber(Text, TRUE, &Number) || !Number)
                    return FALSE;
                Options.IoMaxSize = Number;
                break;

            case OptThreshold:
                if (!RcParseNumber(Text, TRUE, &Options.Threshold))
                    return FALSE;
                break;

            case OptLfsm:
                if (!RcParseNumber(Text, TRUE, &Options.Floor))
                    return FALSE;
                break;

            case OptMt:
                if (!RcParseSmallNumber(Text, &Small))
                    Small = 1;
                Options.Threads = min(max(Small, 1), RC_MAX_THREADS);
                break;

            case OptSparse:
                if (!_wcsicmp(Text, L"N") || !_wcsicmp(Text, L"NO"))
                    Options.FillHoles = TRUE;
                else if (!_wcsicmp(Text, L"Y") || !_wcsicmp(Text, L"YES"))
                    Options.FillHoles = FALSE;
                else
                    return FALSE;
                break;

            case OptLog:
            case OptLogadd:
            case OptUnilog:
            case OptUnilogadd:
            {
                PWSTR Path = NULL;
                BOOL Opened;

                Small = GetFullPathNameW(Text, 0, NULL, NULL);
                if (!Small)
                    return FALSE;
                Path = RcAlloc((Small + 1) * sizeof(WCHAR));
                GetFullPathNameW(Text, Small + 1, Path, NULL);
                Opened = RcOpenLog(Path, Id == OptLogadd || Id == OptUnilogadd, Id == OptUnilog || Id == OptUnilogadd);
                if (!Opened)
                {
                    Small = GetLastError();
                    RcWrite(L"\n");
                    RcPrintError(Small, IDS_VERB_OPEN_LOG, Path);
                }
                free(Path);
                return Opened;
            }

            case OptJob:
                if (!RcReadJob(Text))
                    return FALSE;
                break;

            case OptSave:
                if (!*Text)
                    return FALSE;
                free(Options.SaveName);
                Options.SaveName = RcFormat(L"%s", Text);
                break;

            case OptSd:
                return RcSetFolder(&Options.Source, Text, IDS_VERB_EXPAND_SOURCE);

            case OptDd:
                return RcSetFolder(&Options.Dest, Text, IDS_VERB_EXPAND_DEST);

            default:
                break;
        }
    }
    else if (Id == OptMt)
    {
        Options.Threads = RC_DEFAULT_THREADS;
    }
    Options.On[Id] = TRUE;
    return TRUE;
}

static int
RcFindOption(_In_ PCWSTR Argument, _Out_ PCWSTR *Value)
{
    PCWSTR Colon = wcschr(Argument, L':');
    SIZE_T Length = Colon ? (SIZE_T)(Colon - Argument) : wcslen(Argument);
    int Id;

    *Value = Colon ? Colon + 1 : NULL;
    for (Id = 0; Id < OptCount; ++Id)
    {
        if (wcslen(Definitions[Id].Name) != Length || _wcsnicmp(Definitions[Id].Name, Argument, Length))
            continue;
        if (Definitions[Id].Kind == KindOptional || (Definitions[Id].Kind == KindValue) == (Colon != NULL))
            return Id;
        return -1;
    }
    return -1;
}

static BOOL
RcAddName(_In_ PCWSTR Text, _In_ int List)
{
    PCWSTR Last = wcsrchr(Text, L'\\');

    if (List == OptXd)
    {
        RcListAdd(&Options.ExcludedDirs, Text);
        return TRUE;
    }
    if (List == OptXf)
    {
        if (Last && wcspbrk(Text, L"*?"))
            return FALSE;
        RcListAdd(&Options.ExcludedFiles, Text);
        return TRUE;
    }
    if (List != OptIf && !Options.Source && !Options.On[OptNosd])
        return RcSetFolder(&Options.Source, Text, IDS_VERB_EXPAND_SOURCE);
    if (List != OptIf && !Options.Dest && !Options.On[OptNodd])
        return RcSetFolder(&Options.Dest, Text, IDS_VERB_EXPAND_DEST);
    if (Last)
        return FALSE;
    RcListAdd(&Options.Files, Text);
    if (!*Text || !wcscmp(Text, L"*") || !wcscmp(Text, L"*.*"))
        Options.AllFiles = TRUE;
    return TRUE;
}

static BOOL
RcTakeArgument(_In_ PCWSTR Argument, _Inout_ int *List)
{
    PCWSTR Value;
    int Id;

    if (*Argument != L'/' && *Argument != L'-')
        return RcAddName(Argument, *List);
    *List = -1;
    Id = RcFindOption(Argument + 1, &Value);
    if (Id < 0)
        return FALSE;
    if (Definitions[Id].Kind == KindList)
    {
        *List = Id;
        return TRUE;
    }
    return Definitions[Id].Kind == KindSwitch ? RcSetSwitch(Id) : RcSetValue(Id, Value);
}

BOOL
RcParseCommandLine(_In_ int Count, _In_reads_(Count) PWSTR *Arguments, _Out_ int *Bad)
{
    int Index, List = -1;

    for (Index = 1; Index < Count; ++Index)
    {
        if (!RcTakeArgument(Arguments[Index], &List))
        {
            *Bad = Index;
            return FALSE;
        }
    }
    if (!Options.Files.Count)
        Options.AllFiles = TRUE;
    for (Index = 0; (ULONG)Index < Options.Files.Count; ++Index)
    {
        if (!wcscmp(Options.Files.Items[Index], L"*.*"))
        {
            Options.Files.Items[0] = Options.Files.Items[Index];
            Options.Files.Count = 1;
        }
    }
    *Bad = 0;
    return TRUE;
}

static PWSTR
RcJobPath(_In_ PCWSTR Name)
{
    PCWSTR Last = wcsrchr(Name, L'\\');
    PWSTR Full, Path;
    DWORD Length;

    Path = RcFormat(L"%s%s", Name, wcschr(Last ? Last : Name, L'.') ? L"" : L".RCJ");
    Length = GetFullPathNameW(Path, 0, NULL, NULL);
    Full = RcAlloc((Length + 1) * sizeof(WCHAR));
    if (!Length || !GetFullPathNameW(Path, Length + 1, Full, NULL))
        *Full = UNICODE_NULL;
    free(Path);
    CharUpperW(Full);
    return Full;
}

static PWSTR
RcReadText(_In_ PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER Size;
    UINT CodePage = CP_ACP;
    PWSTR Text = NULL;
    PUCHAR Bytes, Start;
    DWORD Read;
    int Length;

    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    if (!GetFileSizeEx(File, &Size) || Size.QuadPart > RC_MEGABYTE)
    {
        CloseHandle(File);
        SetLastError(ERROR_FILE_TOO_LARGE);
        return NULL;
    }
    Bytes = RcAlloc(Size.LowPart + sizeof(WCHAR));
    if (ReadFile(File, Bytes, Size.LowPart, &Read, NULL))
    {
        if (Read >= 2 && Bytes[0] == 0xFF && Bytes[1] == 0xFE)
        {
            Text = RcAlloc(Read);
            memcpy(Text, Bytes + 2, Read - 2);
        }
        else
        {
            Start = Bytes;
            if (Read >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF)
            {
                Start += 3;
                Read -= 3;
                CodePage = CP_UTF8;
            }
            Length = Read ? MultiByteToWideChar(CodePage, 0, (PCSTR)Start, (int)Read, NULL, 0) : 0;
            Text = RcAlloc((Length + 1) * sizeof(WCHAR));
            if (Length)
                MultiByteToWideChar(CodePage, 0, (PCSTR)Start, (int)Read, Text, Length);
        }
    }
    free(Bytes);
    CloseHandle(File);
    return Text;
}

static VOID
RcTrim(_Inout_ PWSTR Text)
{
    SIZE_T Length = wcslen(Text);

    while (Length && iswspace(Text[Length - 1]))
        Text[--Length] = UNICODE_NULL;
    if (Length >= 2 && Text[0] == L'"' && Text[Length - 1] == L'"')
    {
        Text[Length - 1] = UNICODE_NULL;
        memmove(Text, Text + 1, (Length - 1) * sizeof(WCHAR));
    }
}

static BOOL
RcTakeNames(_Inout_ PWSTR Text, _Inout_ int *List)
{
    BOOL Quoted;
    PWSTR Start;

    for (;;)
    {
        while (iswspace(*Text))
            ++Text;
        if (!*Text)
            return TRUE;
        Quoted = *Text == L'"';
        Start = Quoted ? ++Text : Text;
        while (*Text && (Quoted ? *Text != L'"' : !iswspace(*Text)))
            ++Text;
        if (*Text)
            *Text++ = UNICODE_NULL;
        if (!RcTakeArgument(Start, List))
            return FALSE;
    }
}

static BOOL
RcTakeJobLine(_Inout_ PWSTR Line, _Inout_ int *List)
{
    PCWSTR Value;
    PWSTR Next, End;
    BOOL Names;

    for (Next = Line; (Next = wcsstr(Next, L"::")) != NULL; Next += 2)
    {
        if (Next == Line || iswspace(Next[-1]))
        {
            *Next = UNICODE_NULL;
            break;
        }
    }
    while (iswspace(*Line))
        ++Line;
    RcTrim(Line);
    if (!*Line)
        return TRUE;
    if (*Line != L'/')
        return RcTakeArgument(Line, List);

    while (Line)
    {
        for (Next = Line + 1; *Next && !(iswspace(*Next) && Next[1] == L'/'); ++Next)
            ;
        Next = *Next ? Next : NULL;
        if (Next)
            *Next++ = UNICODE_NULL;
        for (End = Line; *End && !iswspace(*End); ++End)
            ;
        Names = FALSE;
        if (*End)
        {
            *End = UNICODE_NULL;
            *List = RcFindOption(Line + 1, &Value);
            Names = *List >= 0 && Definitions[*List].Kind == KindList;
            if (!Names)
                *End = L' ';
        }
        if (!Names)
            RcTrim(Line);
        if (!RcTakeArgument(Line, List) || (Names && !RcTakeNames(End + 1, List)))
            return FALSE;
        Line = Next;
    }
    return TRUE;
}

static BOOL
RcReadJob(_In_ PCWSTR Name)
{
    PWSTR Path = RcJobPath(Name), Text, Line, End;
    ULONG Number = 0;
    BOOL Valid = TRUE;
    PWSTR Original;
    int List = -1;
    DWORD Error;

    Text = RcReadText(Path);
    if (!Text)
    {
        Error = GetLastError();
        RcWrite(L"\n");
        RcPrintError(Error, IDS_VERB_OPEN_JOB, Path);
        free(Path);
        return FALSE;
    }
    RcPrintResource(IDS_JOB_FILE, Path);
    Options.On[OptJob] = TRUE;
    free(Path);
    for (Line = Text; Line && Valid; Line = End)
    {
        End = wcschr(Line, L'\n');
        if (End)
            *End++ = UNICODE_NULL;
        ++Number;
        RcTrim(Line);
        Original = RcFormat(L"%s", Line);
        Valid = RcTakeJobLine(Line, &List);
        if (!Valid)
        {
            RcWrite(L"\n");
            RcPrintResource(IDS_BAD_JOB_LINE, Number, Original);
        }
        free(Original);
    }
    free(Text);
    return Valid;
}

static VOID
RcFormatLetters(_In_ ULONG Flags, _In_ const RC_LETTER *Letters, _Out_writes_(16) PWSTR Text)
{
    for (; Letters->Letter; ++Letters)
    {
        if (Flags & Letters->Flag)
            *Text++ = Letters->Letter;
    }
    *Text = UNICODE_NULL;
}

static PWSTR
RcOptionText(_In_ RC_OPTION_ID Id)
{
    PCWSTR Name = Definitions[Id].Name;
    WCHAR Letters[16];

    switch (Id)
    {
        case OptCopy:
            RcFormatLetters(Options.CopyFlags, FileLetters, Letters);
            return RcFormat(L"/COPY:%s", Letters);

        case OptDcopy:
            RcFormatLetters(Options.DirFlags, DirLetters, Letters);
            return RcFormat(L"/DCOPY:%s", Letters);

        case OptRetry:
            return RcFormat(L"/R:%lu", Options.Retries);

        case OptWait:
            return RcFormat(L"/W:%lu", Options.Wait);

        case OptXjd:
        case OptXjf:
            if (Options.On[OptXjd] && Options.On[OptXjf])
                return NULL;
            break;

        case OptSec:
        case OptCopyall:
        case OptNocopy:
        case OptNodcopy:
            return NULL;

        default:
            break;
    }
    if (Id == OptXj ? !Options.On[OptXjd] || !Options.On[OptXjf] : !Options.On[Id])
        return NULL;

    switch (Id)
    {
        case OptAplus:
            RcFormatLetters(Options.AddAttributes, AttributeLetters, Letters);
            return RcFormat(L"/A+:%s", Letters);

        case OptAminus:
            RcFormatLetters(Options.RemoveAttributes, AttributeLetters, Letters);
            return RcFormat(L"/A-:%s", Letters);

        case OptIa:
            RcFormatLetters(Options.IncludeAttributes, AttributeLetters, Letters);
            return RcFormat(L"/IA:%s", Letters);

        case OptXa:
            RcFormatLetters(Options.ExcludeAttributes, AttributeLetters, Letters);
            return RcFormat(L"/XA:%s", Letters);

        case OptMax:
            return Options.MaxSize ? RcFormat(L"/MAX:%I64u", Options.MaxSize) : NULL;

        case OptMin:
            return Options.MinSize ? RcFormat(L"/MIN:%I64u", Options.MinSize) : NULL;

        case OptMaxage:
        case OptMinage:
        case OptMaxlad:
        case OptMinlad:
        case OptLevels:
        case OptMon:
        case OptMot:
        case OptIpg:
            return RcFormat(L"/%s:%lu", Name, Options.Number[Id]);

        case OptRh:
            return RcFormat(L"/RH:%04lu-%04lu", Options.HoursFrom, Options.HoursUntil);

        case OptMt:
            return RcFormat(L"/MT:%lu", Options.Threads);

        case OptSparse:
            return RcFormat(L"/SPARSE:%s", Options.FillHoles ? L"NO" : L"YES");

        case OptIorate:
            return RcFormat(L"/IoRate:%I64u", Options.IoRate);

        case OptIomax:
            return RcFormat(L"/IoMaxSize:%I64u", Options.IoMaxSize);

        case OptThreshold:
            return RcFormat(L"/Threshold:%I64u", Options.Threshold);

        default:
            return RcFormat(L"/%s", Name);
    }
}

VOID
RcPrintOptionsLine(_In_ BOOL Complete)
{
    BOOL Nothing = !Options.CopyFlags && !Options.DirFlags;
    BOOL Everything = Options.CopyFlags == COPY_ALL && Options.DirFlags == (COPY_DATA | COPY_ATTRIBUTES);
    PWSTR Line = RcFormat(L"%s", Complete && Options.AllFiles && !Options.Files.Count ? L"*.* " : L"");
    PWSTR Longer, Text;
    ULONG Index;

    if (Complete && Options.Files.Count && !wcscmp(Options.Files.Items[0], L"*.*"))
    {
        free(Line);
        Line = RcFormat(L"*.* ");
    }
    for (Index = 0; Index < ARRAYSIZE(LineOrder); ++Index)
    {
        if (LineOrder[Index] == OptDcopy && (Nothing || Everything))
            Text = RcFormat(Nothing ? L"/NOCOPY" : L"/COPYALL");
        else if (LineOrder[Index] == OptDcopy &&
                 !(Options.DirFlags & (COPY_DATA | COPY_ATTRIBUTES | COPY_TIMES | COPY_EAS)))
            Text = RcFormat(L"/NODCOPY");
        else if (LineOrder[Index] == OptCopy && (Nothing || Everything))
            Text = NULL;
        else
            Text = RcOptionText(LineOrder[Index]);
        if (!Text)
            continue;
        Longer = RcFormat(L"%s%s ", Line, Text);
        free(Line);
        free(Text);
        Line = Longer;
    }
    RcPrintResource(IDS_OPTIONS, Line);
    free(Line);
}

VOID
RcPrintUsage(VOID)
{
    ULONG Group, Id;
    PWSTR Text, Line, Next;

    RcPrintResource(IDS_USAGE);
    for (Group = 0; Group < GroupCount; ++Group)
    {
        Text = (PWSTR)CmdLoadString(GroupTitles[Group]);
        RcPrintResource(IDS_GROUP, Text);
        free(Text);
        for (Id = 0; Id < OptCount; ++Id)
        {
            if (Definitions[Id].Group != Group)
                continue;
            Text = (PWSTR)CmdLoadString(IDS_HELP + Id);
            RcPrint(L"%19s :: ", Definitions[Id].Syntax);
            for (Line = Text; Line; Line = Next)
            {
                Next = wcschr(Line, L'\n');
                if (Next)
                    *Next++ = UNICODE_NULL;
                RcPrint(L"%*s%s\n", Line == Text ? 0 : 23, L"", Line);
            }
            free(Text);
        }
    }
    RcPrintResource(IDS_RESULT);
}

static VOID
RcAppend(_Inout_ PWSTR *Text, _In_ PCWSTR Format, ...)
{
    va_list Arguments;
    PWSTR More, Longer;

    va_start(Arguments, Format);
    More = RcFormatV(Format, Arguments);
    va_end(Arguments);
    Longer = RcFormat(L"%s%s", *Text ? *Text : L"", More);
    free(More);
    free(*Text);
    *Text = Longer;
}

static VOID
RcAppendTitle(_Inout_ PWSTR *Text, _In_ UINT Id)
{
    PCWSTR Title = CmdLoadString(Id);

    RcAppend(Text, L"\n::\n:: %s :\n::\n", Title);
    free((PVOID)Title);
}

static VOID
RcAppendOption(_Inout_ PWSTR *Text, _In_ RC_OPTION_ID Id, _In_ PCWSTR Value)
{
    PWSTR Help = (PWSTR)CmdLoadString(IDS_HELP + Id);

    Help[wcscspn(Help, L"\n")] = UNICODE_NULL;
    RcAppend(Text, L"\t%s%s:: %s\n", Value, wcslen(Value) < 8 ? L"\t\t" : L"\t", Help);
    free(Help);
}

static VOID
RcAppendFolder(_Inout_ PWSTR *Text, _In_opt_ PCWSTR Folder, _In_ RC_OPTION_ID Given, _In_ RC_OPTION_ID Missing)
{
    PWSTR Value;

    if (Folder)
    {
        Value = RcFormat(L"/%s:%s", Definitions[Given].Name, Folder);
        RcAppendOption(Text, Given, Value);
        free(Value);
        return;
    }
    Value = (PWSTR)CmdLoadString(IDS_JOB_LATER);
    RcAppendOption(Text, Missing, Definitions[Missing].Syntax);
    RcAppend(Text, L"::\t\t\t:: %s\n", Value);
    free(Value);
}

static VOID
RcAppendList(_Inout_ PWSTR *Text, _In_ UINT Title, _In_ RC_OPTION_ID Id, _In_ const RC_LIST *List, _In_ UINT Empty)
{
    PWSTR Value = RcFormat(L"/%s", Definitions[Id].Name);
    PCWSTR Note;
    ULONG Index;

    RcAppendTitle(Text, Title);
    RcAppendOption(Text, Id, Value);
    for (Index = 0; Index < List->Count; ++Index)
        RcAppend(Text, L"\t\t%s\n", List->Items[Index]);
    if (!List->Count)
    {
        Note = CmdLoadString(Empty);
        RcAppend(Text, L"::\t\t%s\t:: %s\n", Id == OptIf ? L"*.*" : L"", Note);
        free((PVOID)Note);
    }
    free(Value);
}

static BOOL
RcWriteText(_In_ PCWSTR Path, _In_ PCWSTR Text)
{
    static const WCHAR Mark = 0xFEFF;
    BOOL Lossy = FALSE, Written;
    DWORD Size, Done;
    PSTR Bytes;
    HANDLE File;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Size = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, Text, (int)wcslen(Text), NULL, 0, NULL, &Lossy);
    if (Lossy || !Size)
    {
        Written = WriteFile(File, &Mark, sizeof(Mark), &Done, NULL) &&
                  WriteFile(File, Text, (DWORD)(wcslen(Text) * sizeof(WCHAR)), &Done, NULL);
    }
    else
    {
        Bytes = RcAlloc(Size);
        WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, Text, (int)wcslen(Text), Bytes, Size, NULL, NULL);
        Written = WriteFile(File, Bytes, Size, &Done, NULL);
        free(Bytes);
    }
    Size = GetLastError();
    CloseHandle(File);
    SetLastError(Size);
    return Written;
}

BOOL
RcSaveJob(VOID)
{
    PWSTR Path = RcJobPath(Options.SaveName), Text = NULL, Value, Lines;
    WCHAR User[256] = L"", Date[128] = L"", Time[64] = L"";
    DWORD Size = ARRAYSIZE(User), Error = ERROR_SUCCESS;
    PCWSTR Format = CmdLoadString(IDS_JOB_HEADER);
    ULONG Group, Id, Length;

    GetUserNameW(User, &Size);
    GetDateFormatW(LOCALE_USER_DEFAULT, DATE_LONGDATE, NULL, NULL, Date, ARRAYSIZE(Date));
    GetTimeFormatW(LOCALE_USER_DEFAULT, 0, NULL, NULL, Time, ARRAYSIZE(Time));
    RcAppend(&Text, L"\n");
    RcAppend(&Text, Format, Path, User, Date, Time);
    RcAppendTitle(&Text, IDS_JOB_SOURCE);
    RcAppendFolder(&Text, Options.Source, OptSd, OptNosd);
    RcAppendTitle(&Text, IDS_JOB_DEST);
    RcAppendFolder(&Text, Options.Dest, OptDd, OptNodd);
    RcAppendList(&Text, IDS_JOB_FILES, OptIf, &Options.Files, IDS_JOB_ALL);
    RcAppendList(&Text, IDS_JOB_XDIRS, OptXd, &Options.ExcludedDirs, IDS_JOB_NONE);
    RcAppendList(&Text, IDS_JOB_XFILES, OptXf, &Options.ExcludedFiles, IDS_JOB_NONE);
    for (Group = 0; Group < GroupJob; ++Group)
    {
        RcAppendTitle(&Text, GroupTitles[Group]);
        for (Id = 0; Id < OptCount; ++Id)
        {
            if (Definitions[Id].Group != Group || Definitions[Id].Kind == KindList)
                continue;
            Value = RcOptionText(Id);
            if (Value)
                RcAppendOption(&Text, Id, Value);
            free(Value);
        }
    }
    Lines = RcExpandLines(Text, &Length);
    if (!RcWriteText(Path, Lines))
    {
        Error = GetLastError();
        RcWrite(L"\n");
        RcPrintError(Error, IDS_VERB_SAVE_JOB, Path);
    }
    free(Lines);
    free(Text);
    free(Path);
    free((PVOID)Format);
    return !Error;
}
