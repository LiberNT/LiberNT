/*
 * PROJECT:     LiberNT WHERE command
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Show the location of the files that match a pattern
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <strsafe.h>
#include <conutils.h>
#include "resource.h"

#define WHERE_MAX_PATH 32767

typedef enum _WHERE_EXIT
{
    WhereFound = 0,
    WhereNotFound = 1,
    WhereFailed = 2
} WHERE_EXIT;

typedef struct _WHERE_LIST
{
    PWSTR *Items;
    ULONG Count;
    ULONG Capacity;
} WHERE_LIST, *PWHERE_LIST;

typedef struct _WHERE_DIRECTORY_MATCH
{
    WIN32_FIND_DATAW Data;
    SIZE_T Copies;
    BOOL Direct;
} WHERE_DIRECTORY_MATCH, *PWHERE_DIRECTORY_MATCH;

typedef struct _WHERE_DIRECTORY_MATCHES
{
    PWHERE_DIRECTORY_MATCH Items;
    SIZE_T Count;
    SIZE_T Capacity;
} WHERE_DIRECTORY_MATCHES, *PWHERE_DIRECTORY_MATCHES;

static BOOL Quiet;
static BOOL Quote;
static BOOL Details;
static PCWSTR RecursiveRoot;
static WHERE_LIST Patterns;
static WHERE_LIST Extensions;
static WHERE_LIST Results;
static WHERE_LIST Missing;

static BOOL
ListAdd(PWHERE_LIST List, PCWSTR Text, SIZE_T Length)
{
    PWSTR Copy;

    if (List->Count == List->Capacity)
    {
        ULONG Capacity = List->Capacity ? List->Capacity * 2 : 16;
        PWSTR *Items = realloc(List->Items, Capacity * sizeof(PWSTR));

        if (!Items)
            return FALSE;
        List->Items = Items;
        List->Capacity = Capacity;
    }
    Copy = malloc((Length + 1) * sizeof(WCHAR));
    if (!Copy)
        return FALSE;
    CopyMemory(Copy, Text, Length * sizeof(WCHAR));
    Copy[Length] = UNICODE_NULL;
    List->Items[List->Count++] = Copy;
    return TRUE;
}

static BOOL
ListContains(PWHERE_LIST List, PCWSTR Text)
{
    ULONG Index;

    for (Index = 0; Index < List->Count; Index++)
    {
        if (!_wcsicmp(List->Items[Index], Text))
            return TRUE;
    }
    return FALSE;
}

static VOID
ListFree(PWHERE_LIST List)
{
    ULONG Index;

    for (Index = 0; Index < List->Count; Index++)
        free(List->Items[Index]);
    free(List->Items);
    ZeroMemory(List, sizeof(*List));
}

static VOID
ReportSystemError(DWORD Error)
{
    PWSTR Message = NULL, Text, Out;
    PCWSTR In;
    DWORD Length;

    Length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS,
                            NULL, Error, LANG_USER_DEFAULT, (PWSTR)&Message, 0, NULL);
    ConPuts(StdErr, L"ERROR: ");
    if (!Length)
        return;
    /* The message keeps its own line ends, each expanded the way a text-mode stream writes it (CR CR LF). */
    Text = malloc((2 * Length + 1) * sizeof(WCHAR));
    if (Text)
    {
        for (In = Message, Out = Text; *In; In++)
        {
            if (In[0] == L'\r' && In[1] == L'\n')
                *Out++ = L'\r';
            *Out++ = *In;
        }
        *Out = UNICODE_NULL;
        ConPuts(StdErr, Text);
        free(Text);
    }
    LocalFree(Message);
}

static VOID
ReportError(UINT Id)
{
    if (!Quiet)
        ConResPuts(StdErr, Id);
}

static PWSTR
CanonicalDirectory(PCWSTR Directory, BOOL Recursive)
{
    PWSTR Full, Final;
    DWORD Length, Size;

    Size = GetFullPathNameW(Directory, 0, NULL, NULL);
    if (!Size)
        return NULL;
    Full = malloc(Size * sizeof(WCHAR));
    if (!Full)
        return NULL;
    Length = GetFullPathNameW(Directory, Size, Full, NULL);
    if (!Length || Length >= Size)
    {
        free(Full);
        return NULL;
    }

    Final = malloc(WHERE_MAX_PATH * sizeof(WCHAR));
    if (!Final)
        return Full;
    if (Recursive)
    {
        Length = GetLongPathNameW(Full, Final, WHERE_MAX_PATH);
    }
    else
    {
        HANDLE Handle = CreateFileW(Full, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

        Length = 0;
        if (Handle != INVALID_HANDLE_VALUE)
        {
            Length = GetFinalPathNameByHandleW(Handle, Final, WHERE_MAX_PATH, VOLUME_NAME_DOS);
            CloseHandle(Handle);
        }
    }
    if (!Length || Length >= WHERE_MAX_PATH)
    {
        free(Final);
        return Full;
    }
    free(Full);
    if (!wcsncmp(Final, L"\\\\?\\UNC\\", 8))
    {
        MoveMemory(Final + 1, Final + 7, (Length - 6) * sizeof(WCHAR));
        Final[0] = L'\\';
    }
    else if (!wcsncmp(Final, L"\\\\?\\", 4))
    {
        MoveMemory(Final, Final + 4, (Length - 3) * sizeof(WCHAR));
    }
    return Final;
}

static PWSTR
JoinPath(PCWSTR Directory, PCWSTR Name, PCWSTR Suffix)
{
    SIZE_T Length = wcslen(Directory);
    BOOL Separator = Length && Directory[Length - 1] != L'\\';
    SIZE_T Total = Length + Separator + wcslen(Name) + wcslen(Suffix) + 1;
    PWSTR Path;

    if (Total > WHERE_MAX_PATH)
        return NULL;
    Path = malloc(Total * sizeof(WCHAR));
    if (Path)
        StringCchPrintfW(Path, Total, Separator ? L"%s\\%s%s" : L"%s%s%s", Directory, Name, Suffix);
    return Path;
}

static BOOL
PrintMatch(PCWSTR Path, PWIN32_FIND_DATAW Data)
{
    WCHAR Date[64], Time[64];
    LARGE_INTEGER Size;
    FILETIME Local;
    SYSTEMTIME System;

    if (Details)
    {
        FileTimeToLocalFileTime(&Data->ftLastWriteTime, &Local);
        FileTimeToSystemTime(&Local, &System);
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &System, NULL, Date, _countof(Date));
        GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &System, NULL, Time, _countof(Time));
        Size.LowPart = Data->nFileSizeLow;
        Size.HighPart = Data->nFileSizeHigh;
        if (Quote)
        {
            SIZE_T QuotedLength = wcslen(Path) + 3;
            PWSTR Quoted = malloc(QuotedLength * sizeof(WCHAR));

            if (!Quoted)
                return FALSE;
            StringCchPrintfW(Quoted, QuotedLength, L"\"%ls\"", Path);
            ConResPrintf(StdOut, IDS_FILE_INFO, Size.QuadPart, Date, Time, Quoted);
            free(Quoted);
        }
        else
        {
            ConResPrintf(StdOut, IDS_FILE_INFO, Size.QuadPart, Date, Time, Path);
        }
    }
    else
    {
        ConPrintf(StdOut, Quote ? L"\"%s\"\n" : L"%s\n", Path);
    }
    return TRUE;
}

static PWHERE_DIRECTORY_MATCH
FindDirectoryMatch(PWHERE_DIRECTORY_MATCHES Matches, PCWSTR Name)
{
    SIZE_T Index;

    for (Index = 0; Index < Matches->Count; Index++)
    {
        if (!wcscmp(Matches->Items[Index].Data.cFileName, Name))
            return &Matches->Items[Index];
    }
    return NULL;
}

static BOOL
AddDirectoryMatch(PWHERE_DIRECTORY_MATCHES Matches, PWIN32_FIND_DATAW Data, BOOL Direct)
{
    PWHERE_DIRECTORY_MATCH Match, Items;
    SIZE_T Capacity;

    Match = FindDirectoryMatch(Matches, Data->cFileName);
    if (Match)
    {
        if (!Match->Direct)
            Match->Copies++;
        return TRUE;
    }

    if (Matches->Count == Matches->Capacity)
    {
        if (Matches->Capacity > (SIZE_T)-1 / 2 / sizeof(*Items))
            return FALSE;
        Capacity = Matches->Capacity ? Matches->Capacity * 2 : 16;
        Items = realloc(Matches->Items, Capacity * sizeof(*Items));
        if (!Items)
            return FALSE;
        Matches->Items = Items;
        Matches->Capacity = Capacity;
    }

    Match = &Matches->Items[Matches->Count++];
    Match->Data = *Data;
    Match->Copies = 1;
    Match->Direct = Direct;
    return TRUE;
}

static BOOL
EmitDirectoryMatch(PCWSTR Directory, PWHERE_DIRECTORY_MATCH Match)
{
    PWSTR Path;
    SIZE_T Index;
    BOOL Success = TRUE;

    Path = JoinPath(Directory, Match->Data.cFileName, L"");
    if (Path)
    {
        if (!ListContains(&Results, Path))
        {
            Success = ListAdd(&Results, Path, wcslen(Path));
            if (Success && !Quiet)
            {
                for (Index = 0; Success && Index < Match->Copies; Index++)
                    Success = PrintMatch(Path, &Match->Data);
            }
        }
        free(Path);
    }

    Match->Copies = 0;
    return Success;
}

static BOOL
PrintDirectoryMatches(PCWSTR Directory, PWHERE_DIRECTORY_MATCHES Matches)
{
    WIN32_FIND_DATAW Data;
    PWHERE_DIRECTORY_MATCH Match;
    HANDLE Find;
    PWSTR Query;
    SIZE_T Index, Remaining = Matches->Count;
    BOOL Success = TRUE;

    if (Remaining > 1)
    {
        Query = JoinPath(Directory, L"*", L"");
        if (Query)
        {
            Find = FindFirstFileExW(Query, FindExInfoBasic, &Data, FindExSearchNameMatch, NULL, 0);
            free(Query);
            if (Find != INVALID_HANDLE_VALUE)
            {
                do
                {
                    if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                        continue;
                    Match = FindDirectoryMatch(Matches, Data.cFileName);
                    if (Match && Match->Copies)
                    {
                        Success = EmitDirectoryMatch(Directory, Match);
                        Remaining--;
                    }
                } while (Success && Remaining && FindNextFileW(Find, &Data));
                FindClose(Find);
            }
        }
    }

    for (Index = 0; Success && Remaining && Index < Matches->Count; Index++)
    {
        if (Matches->Items[Index].Copies)
        {
            Success = EmitDirectoryMatch(Directory, &Matches->Items[Index]);
            Remaining--;
        }
    }
    return Success;
}

/* Prints the files of Directory that match Pattern, as given and with every PATHEXT extension. */
static BOOL
SearchDirectory(PCWSTR Directory, PCWSTR Pattern)
{
    WHERE_DIRECTORY_MATCHES Matches = { 0 };
    WIN32_FIND_DATAW Data;
    ULONG Index;
    HANDLE Find;
    PWSTR Query;
    BOOL Success = TRUE;

    for (Index = 0; Success && Index < Extensions.Count; Index++)
    {
        Query = JoinPath(Directory, Pattern, Extensions.Items[Index]);
        if (!Query)
            continue;
        Find = FindFirstFileExW(Query, FindExInfoBasic, &Data, FindExSearchNameMatch, NULL, 0);
        free(Query);
        if (Find == INVALID_HANDLE_VALUE)
            continue;
        do
        {
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            Success = AddDirectoryMatch(&Matches, &Data, Index == 0);
        } while (Success && FindNextFileW(Find, &Data));
        FindClose(Find);
    }

    if (Success)
        Success = PrintDirectoryMatches(Directory, &Matches);
    free(Matches.Items);
    return Success;
}

static BOOL
SearchTree(PCWSTR Directory, PCWSTR Pattern)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    PWSTR Query, Child;
    BOOL Success;

    Success = SearchDirectory(Directory, Pattern);
    Query = JoinPath(Directory, L"*", L"");
    if (!Success || !Query)
        return Success;
    Find = FindFirstFileExW(Query, FindExInfoBasic, &Data, FindExSearchNameMatch, NULL, 0);
    free(Query);
    if (Find == INVALID_HANDLE_VALUE)
        return TRUE;
    do
    {
        if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            !wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
        {
            continue;
        }
        Child = JoinPath(Directory, Data.cFileName, L"");
        if (!Child)
            continue;
        Success = SearchTree(Child, Pattern);
        free(Child);
    } while (Success && FindNextFileW(Find, &Data));
    FindClose(Find);
    return Success;
}

/* Searches every directory of a ';' separated list, after the current directory when asked. */
static BOOL
SearchDirectoryList(PCWSTR List, PCWSTR Pattern, BOOL CurrentFirst)
{
    PWSTR Copy, Next, Entry, Directory;
    BOOL Success = TRUE;

    if (!*List)
        return TRUE;

    if (CurrentFirst)
    {
        Directory = CanonicalDirectory(L".", FALSE);
        if (!Directory)
            return FALSE;
        Success = SearchDirectory(Directory, Pattern);
        free(Directory);
    }

    Copy = _wcsdup(List);
    if (!Copy)
        return FALSE;
    for (Entry = Copy; Success && Entry; Entry = Next)
    {
        Next = wcschr(Entry, L';');
        if (Next)
            *Next++ = UNICODE_NULL;
        if (!*Entry)
            continue;
        Directory = CanonicalDirectory(Entry, FALSE);
        if (!Directory)
            continue;
        Success = SearchDirectory(Directory, Pattern);
        free(Directory);
    }
    free(Copy);
    return Success;
}

static BOOL
SearchVariable(PCWSTR Name, PCWSTR Pattern, BOOL CurrentFirst, BOOL *Reported)
{
    DWORD Length = GetEnvironmentVariableW(Name, NULL, 0);
    PWSTR Value;
    BOOL Success;

    if (Length <= 1)
    {
        if (!Quiet)
            ConResPrintf(StdErr, IDS_BAD_ENVVAR, Name);
        *Reported = TRUE;
        return CurrentFirst ? SearchDirectoryList(L"", Pattern, TRUE) : TRUE;
    }
    Value = malloc(Length * sizeof(WCHAR));
    if (!Value)
        return FALSE;
    if (!GetEnvironmentVariableW(Name, Value, Length))
        Value[0] = UNICODE_NULL;
    Success = SearchDirectoryList(Value, Pattern, CurrentFirst);
    free(Value);
    return Success;
}

static BOOL
LoadExtensions(VOID)
{
    DWORD Length = GetEnvironmentVariableW(L"PATHEXT", NULL, 0);
    PWSTR Value, Entry, Next;
    BOOL Success = TRUE;

    if (!ListAdd(&Extensions, L"", 0))
        return FALSE;
    if (!Length)
        return TRUE;
    Value = malloc(Length * sizeof(WCHAR));
    if (!Value)
        return FALSE;
    if (!GetEnvironmentVariableW(L"PATHEXT", Value, Length))
        Value[0] = UNICODE_NULL;
    for (Entry = Value; Success && Entry; Entry = Next)
    {
        Next = wcschr(Entry, L';');
        if (Next)
            *Next++ = UNICODE_NULL;
        if (*Entry == L'.')
            Success = ListAdd(&Extensions, Entry, wcslen(Entry));
    }
    free(Value);
    return Success;
}

static BOOL
SetFlag(BOOL *Flag, PCWSTR Option)
{
    if (*Flag)
    {
        ConResPrintf(StdErr, IDS_TOO_MANY, Option, 1);
        ConResPuts(StdErr, IDS_TYPE_HELP);
        return FALSE;
    }
    *Flag = TRUE;
    return TRUE;
}

static PWSTR
TrimArgument(PWSTR Argument)
{
    SIZE_T Length;

    Argument += wcsspn(Argument, L" \t");
    Length = wcslen(Argument);
    while (Length && (Argument[Length - 1] == L' ' || Argument[Length - 1] == L'\t'))
        Length--;
    Argument[Length] = UNICODE_NULL;
    return Argument;
}

static BOOL
IsWhereOption(PCWSTR Argument)
{
    return Argument[0] == L'/' && Argument[1] && !Argument[2] &&
           wcschr(L"?QFTR", towupper(Argument[1])) != NULL;
}

static BOOL
CheckArgumentValues(INT argc, WCHAR **argv)
{
    PCWSTR RecursiveOption = NULL;
    INT Index;

    for (Index = 1; Index < argc; Index++)
    {
        PCWSTR Argument = argv[Index];

        if (RecursiveOption && IsWhereOption(Argument))
            break;
        if (!Argument[wcsspn(Argument, L" \t")])
        {
            if (RecursiveOption)
                ConResPrintf(StdErr, IDS_EMPTY_RECURSIVE, RecursiveOption);
            else
                ConResPuts(StdErr, IDS_EMPTY_DEFAULT);
            ConResPuts(StdErr, IDS_TYPE_HELP);
            return FALSE;
        }
        RecursiveOption = !RecursiveOption && !_wcsicmp(Argument, L"/R") ? Argument : NULL;
    }

    if (RecursiveOption)
    {
        ConResPrintf(StdErr, IDS_WANT_VALUE, RecursiveOption);
        ConResPuts(StdErr, IDS_TYPE_HELP);
        return FALSE;
    }
    return TRUE;
}

static BOOL
ParseArguments(INT argc, WCHAR **argv, BOOL *Help)
{
    BOOL Recursive = FALSE;
    INT Index;

    for (Index = 1; Index < argc; Index++)
    {
        PCWSTR Argument = argv[Index];

        if (Argument[0] != L'/' || !Argument[1] || Argument[2])
        {
            Argument = TrimArgument(argv[Index]);
            if (Argument[0] == L'/')
            {
                ConResPrintf(StdErr, IDS_BAD_ARG, Argument);
                return FALSE;
            }
            if (!ListContains(&Patterns, Argument) && !ListAdd(&Patterns, Argument, wcslen(Argument)))
            {
                ConResPuts(StdErr, IDS_OUTOFMEMORY);
                return FALSE;
            }
            continue;
        }

        switch (towupper(Argument[1]))
        {
            case L'?':
                if (!SetFlag(Help, Argument))
                    return FALSE;
                break;
            case L'Q':
                if (!SetFlag(&Quiet, Argument))
                    return FALSE;
                break;
            case L'F':
                if (!SetFlag(&Quote, Argument))
                    return FALSE;
                break;
            case L'T':
                if (!SetFlag(&Details, Argument))
                    return FALSE;
                break;
            case L'R':
                if (!SetFlag(&Recursive, Argument))
                    return FALSE;
                RecursiveRoot = TrimArgument(argv[++Index]);
                break;
            default:
                ConResPrintf(StdErr, IDS_BAD_ARG, Argument);
                return FALSE;
        }
    }
    return TRUE;
}

static BOOL
SearchPattern(PWSTR Pattern, BOOL *Reported)
{
    PWSTR Separator = wcsrchr(Pattern, L':');

    if (Separator)
    {
        BOOL Success;

        if (wcspbrk(Separator + 1, L"\\/"))
            return TRUE;

        *Separator = UNICODE_NULL;
        if (Pattern[0] == L'$')
            Success = SearchVariable(Pattern + 1, Separator + 1, FALSE, Reported);
        else
            Success = SearchDirectoryList(Pattern, Separator + 1, FALSE);
        *Separator = L':';
        return Success;
    }

    if (wcspbrk(Pattern, L"\\/"))
        return TRUE;

    if (RecursiveRoot)
    {
        PWSTR Root = CanonicalDirectory(RecursiveRoot, TRUE);
        BOOL Success;

        if (!Root)
            return FALSE;
        Success = SearchTree(Root, Pattern);
        free(Root);
        return Success;
    }
    return SearchVariable(L"PATH", Pattern, TRUE, Reported);
}

static BOOL
CheckRecursiveRoot(VOID)
{
    DWORD Attributes;

    Attributes = GetFileAttributesW(RecursiveRoot);
    if (Attributes == INVALID_FILE_ATTRIBUTES)
    {
        ReportSystemError(GetLastError());
        return FALSE;
    }
    if (!(Attributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        ConResPuts(StdErr, IDS_BAD_DIR);
        return FALSE;
    }
    return TRUE;
}

static WHERE_EXIT
RunWhere(INT argc, WCHAR **argv)
{
    typedef BOOL (WINAPI *PFN_DISABLE_REDIRECTION)(PVOID *);
    PFN_DISABLE_REDIRECTION DisableRedirection;
    BOOL Help = FALSE, Found = FALSE;
    PVOID Redirection;
    ULONG Index;

    if (!CheckArgumentValues(argc, argv) || !ParseArguments(argc, argv, &Help))
        return WhereFailed;
    if (Help || argc == 1)
    {
        ConResPuts(StdOut, IDS_USAGE);
        return Help ? WhereFound : WhereFailed;
    }
    if (!Patterns.Count)
    {
        ConResPuts(StdErr, IDS_MISSING_DEFAULT);
        ConResPuts(StdErr, IDS_TYPE_HELP);
        return WhereFailed;
    }
    if (RecursiveRoot && !CheckRecursiveRoot())
        return WhereFailed;

    for (Index = 0; Index < Patterns.Count; Index++)
    {
        PCWSTR Pattern = Patterns.Items[Index];
        PCWSTR Separator = wcsrchr(Pattern, L':');
        WCHAR Drive = towupper(Pattern[0]);

        if (!Separator)
            continue;
        if (RecursiveRoot)
        {
            ConResPuts(StdErr, Pattern[0] == L'$' ? IDS_ENVPAT_WITH_R : IDS_PATHPAT_WITH_R);
            return WhereFailed;
        }
        if (!Separator[1])
        {
            ConResPrintf(StdErr, IDS_MISSING_PATTERN, Pattern[0] == L'$' ? L"$env:pattern" : L"path:pattern");
            return WhereFailed;
        }
        if (Drive >= L'A' && Drive <= L'Z' &&
            Separator == Pattern + 1 && (Separator[1] == L'\\' || Separator[1] == L'/'))
        {
            ConResPuts(StdErr, IDS_BAD_PATHPAT);
            return WhereFailed;
        }
    }

    DisableRedirection = (PFN_DISABLE_REDIRECTION)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                                 "Wow64DisableWow64FsRedirection");
    if (DisableRedirection)
        DisableRedirection(&Redirection);

    if (!LoadExtensions())
    {
        ReportError(IDS_OUTOFMEMORY);
        return WhereFailed;
    }
    for (Index = 0; Index < Patterns.Count; Index++)
    {
        PWSTR Pattern = Patterns.Items[Index];
        BOOL Reported = FALSE;

        if (!SearchPattern(Pattern, &Reported) ||
            (!Results.Count && !Reported && !Quiet && !ListAdd(&Missing, Pattern, wcslen(Pattern))))
        {
            ReportError(IDS_OUTOFMEMORY);
            return WhereFailed;
        }
        Found |= Results.Count != 0;
        ListFree(&Results);
    }

    if (Found)
    {
        for (Index = 0; Index < Missing.Count; Index++)
            ConResPrintf(StdErr, IDS_PATTERN_NOT_FOUND, Missing.Items[Index]);
        return WhereFound;
    }
    ReportError(IDS_NOT_FOUND);
    return WhereNotFound;
}

INT
wmain(INT argc, WCHAR **argv)
{
    WHERE_EXIT Exit;

    ConInitStdStreams();
    Exit = RunWhere(argc, argv);
    ListFree(&Results);
    ListFree(&Missing);
    ListFree(&Patterns);
    ListFree(&Extensions);
    return Exit;
}
