/*
 * PROJECT:     LiberNT ForFiles
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Runs a command for each file that matches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <winnls.h>
#include <winuser.h>

#include "resource.h"

#define FORFILES_TOOL L"FORFILES"
#define MAX_DAYS 32768
#define TICKS_PER_DAY (24 * 60 * 60 * 10000000LL)

enum
{
    OptionHelp,
    OptionPath,
    OptionMask,
    OptionRecurse,
    OptionCommand,
    OptionDate,
    OptionCount
};

static CMD_OPTION Options[OptionCount] =
{
    [OptionHelp] = { L"/?", CmdOptionSwitch },
    [OptionPath] = { L"/P", CmdOptionValue },
    [OptionMask] = { L"/M", CmdOptionValue },
    [OptionRecurse] = { L"/S", CmdOptionSwitch },
    [OptionCommand] = { L"/C", CmdOptionValue },
    [OptionDate] = { L"/D", CmdOptionValue }
};

typedef struct _TEXT_BUFFER
{
    PWSTR Text;
    size_t Length;
    size_t Size;
} TEXT_BUFFER, *PTEXT_BUFFER;

typedef struct _FOUND_FILE
{
    PCWSTR Folder;
    PCWSTR Relative;
    const WIN32_FIND_DATAW *Data;
} FOUND_FILE, *PFOUND_FILE;

static PCWSTR Mask = L"*";
static PCWSTR Command = L"cmd /c echo @file";
static LONGLONG LimitDay;
static BOOL Newer = TRUE;
static ULONG FoundCount;
static BOOL Failed;

static VOID
AppendChars(_Inout_ PTEXT_BUFFER Buffer, _In_reads_(Length) PCWSTR Text, _In_ size_t Length)
{
    PWSTR Grown;

    if (Buffer->Length + Length + 1 > Buffer->Size)
    {
        Buffer->Size = 2 * (Buffer->Length + Length + 1);
        Grown = realloc(Buffer->Text, Buffer->Size * sizeof(WCHAR));
        if (!Grown)
            ExitProcess(1);
        Buffer->Text = Grown;
    }
    memcpy(Buffer->Text + Buffer->Length, Text, Length * sizeof(WCHAR));
    Buffer->Length += Length;
    Buffer->Text[Buffer->Length] = UNICODE_NULL;
}

static VOID
AppendText(_Inout_ PTEXT_BUFFER Buffer, _In_ PCWSTR Text)
{
    AppendChars(Buffer, Text, wcslen(Text));
}

static VOID
AppendQuoted(_Inout_ PTEXT_BUFFER Buffer, _In_ PCWSTR Folder, _In_ PCWSTR Name, _In_ size_t Length)
{
    AppendText(Buffer, L"\"");
    AppendText(Buffer, Folder);
    AppendChars(Buffer, Name, Length);
    AppendText(Buffer, L"\"");
}

/* Days since 1601 in local time */
static LONGLONG
LocalDay(_In_ const FILETIME *Time)
{
    FILETIME Local;
    ULARGE_INTEGER Value;

    if (!FileTimeToLocalFileTime(Time, &Local))
        Local = *Time;
    Value.LowPart = Local.dwLowDateTime;
    Value.HighPart = Local.dwHighDateTime;
    return (LONGLONG)(Value.QuadPart / TICKS_PER_DAY);
}

static LONGLONG
Today(VOID)
{
    FILETIME Now;

    GetSystemTimeAsFileTime(&Now);
    return LocalDay(&Now);
}

static BOOL
ReadDigits(_Inout_ PCWSTR *Text, _In_ ULONG MaximumDigits, _Out_ PULONG Number, _Out_ PULONG Digits)
{
    *Number = 0;
    for (*Digits = 0; **Text >= L'0' && **Text <= L'9' && *Digits <= MaximumDigits; ++*Text, ++*Digits)
        *Number = 10 * *Number + (**Text - L'0');
    return *Digits && *Digits <= MaximumDigits;
}

static BOOL
ParseCalendarDate(_In_ PCWSTR Text, _Out_ PLONGLONG Day)
{
    static const UCHAR Fields[][3] = { { 1, 2, 0 }, { 2, 1, 0 }, { 0, 1, 2 } };
    WCHAR Separator[8] = L"/";
    ULONG Parts[3] = { 0 }, Order = 0, Index, Digits;
    SYSTEMTIME Time = { 0 };
    ULARGE_INTEGER Value;
    FILETIME FileTime;
    LONGLONG OffsetDays = 0;

    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_IDATE | LOCALE_RETURN_NUMBER, (PWSTR)&Order, sizeof(Order) / sizeof(WCHAR));
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SDATE, Separator, ARRAYSIZE(Separator));
    if (Order >= ARRAYSIZE(Fields))
        Order = 0;
    for (Index = 0; Index < 3; ++Index)
    {
        if (Index)
        {
            if (wcsncmp(Text, Separator, wcslen(Separator)))
                return FALSE;
            Text += wcslen(Separator);
        }
        if (!ReadDigits(&Text, Fields[Order][Index] ? 2 : 4, &Parts[Fields[Order][Index]], &Digits))
            return FALSE;
        if (!Fields[Order][Index] && Digits != 4)
            return FALSE;
    }
    if (*Text)
        return FALSE;

    Time.wYear = (WORD)Parts[0];
    Time.wMonth = (WORD)Parts[1];
    Time.wDay = (WORD)Parts[2];
    if (!Time.wYear)
        return FALSE;
    while (Time.wYear < 1601)
    {
        Time.wYear += 400;
        OffsetDays += 146097;
    }
    if (!SystemTimeToFileTime(&Time, &FileTime))
        return FALSE;
    Value.LowPart = FileTime.dwLowDateTime;
    Value.HighPart = FileTime.dwHighDateTime;
    *Day = (LONGLONG)(Value.QuadPart / TICKS_PER_DAY) - OffsetDays;
    return TRUE;
}

static BOOL
ParseDate(_In_ PCWSTR Text)
{
    ULONG Days, Digits;
    PCWSTR End;

    if (*Text == L'+' || *Text == L'-')
        Newer = *Text++ == L'+';
    End = Text;
    while (*End == L'0' && End[1] >= L'0' && End[1] <= L'9')
        ++End;
    if (ReadDigits(&End, 5, &Days, &Digits) && !*End)
    {
        LimitDay = Newer ? Today() + Days : Today() - Days;
        return Days <= MAX_DAYS;
    }
    return ParseCalendarDate(Text, &LimitDay);
}

static BOOL
MatchesMask(_In_ PCWSTR Name, _In_ PCWSTR Pattern)
{
    PCWSTR AfterStar = NULL, Retry = NULL;

    while (*Name)
    {
        if (*Pattern == L'*')
        {
            AfterStar = ++Pattern;
            Retry = Name;
        }
        else if (*Pattern == L'?' || (*Pattern && CompareStringOrdinal(Pattern, 1, Name, 1, TRUE) == CSTR_EQUAL))
        {
            ++Name;
            ++Pattern;
        }
        else if (AfterStar)
        {
            Pattern = AfterStar;
            Name = ++Retry;
        }
        else
            return FALSE;
    }
    while (*Pattern == L'*')
        ++Pattern;
    return !*Pattern;
}

static BOOL
Matches(_In_ const WIN32_FIND_DATAW *Data)
{
    LONGLONG Day;

    if (Options[OptionMask].Present && !MatchesMask(Data->cFileName, Mask))
        return FALSE;
    if (!Options[OptionDate].Present)
        return TRUE;
    Day = LocalDay(&Data->ftLastWriteTime);
    return Newer ? Day >= LimitDay : Day <= LimitDay;
}

static VOID
AppendTime(_Inout_ PTEXT_BUFFER Buffer, _In_ const FILETIME *Time, _In_ BOOL Date)
{
    SYSTEMTIME Universal, Local;
    WCHAR Text[80];
    int Length;

    if (!FileTimeToSystemTime(Time, &Universal) || !SystemTimeToTzSpecificLocalTime(NULL, &Universal, &Local))
        return;
    if (Date)
        Length = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &Local, NULL, Text, ARRAYSIZE(Text));
    else
        Length = GetTimeFormatW(LOCALE_USER_DEFAULT, 0, &Local, NULL, Text, ARRAYSIZE(Text));
    if (Length)
        AppendText(Buffer, Text);
}

static size_t
AppendVariable(_Inout_ PTEXT_BUFFER Buffer, _In_ PCWSTR Text, _In_ const FOUND_FILE *File)
{
    static const PCWSTR Names[] = { L"@relpath", L"@fname", L"@fsize", L"@fdate", L"@ftime", L"@isdir", L"@file", L"@path", L"@ext" };
    const WIN32_FIND_DATAW *Data = File->Data;
    BOOL Folder = (Data->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    PCWSTR Name = Data->cFileName, Extension = wcsrchr(Name, L'.');
    size_t Length = wcslen(Name), BaseLength = Extension ? (size_t)(Extension - Name) : Length;
    ULARGE_INTEGER Size;
    WCHAR Number[32];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Names) && _wcsnicmp(Text, Names[Index], wcslen(Names[Index])); ++Index)
        continue;
    switch (Index)
    {
        case 0:
            AppendQuoted(Buffer, File->Relative, Name, Length);
            break;
        case 1:
            AppendQuoted(Buffer, L"", Name, BaseLength);
            break;
        case 2:
            Size.LowPart = Data->nFileSizeLow;
            Size.HighPart = Data->nFileSizeHigh;
            _snwprintf(Number, ARRAYSIZE(Number), L"%I64u", Folder ? 0 : Size.QuadPart);
            AppendText(Buffer, Number);
            break;
        case 3:
        case 4:
            AppendTime(Buffer, &Data->ftLastWriteTime, Index == 3);
            break;
        case 5:
            AppendText(Buffer, Folder ? L"TRUE" : L"FALSE");
            break;
        case 6:
            AppendQuoted(Buffer, L"", Name, Length);
            break;
        case 7:
            AppendQuoted(Buffer, File->Folder, Name, Length);
            break;
        case 8:
            AppendQuoted(Buffer, L"", Extension ? Extension + 1 : L"", Extension ? wcslen(Extension + 1) : 0);
            break;
        default:
            return 0;
    }
    return wcslen(Names[Index]);
}

static int
HexDigit(_In_ WCHAR Digit)
{
    if (Digit >= L'0' && Digit <= L'9')
        return Digit - L'0';
    Digit |= 0x20;
    return Digit >= L'a' && Digit <= L'f' ? Digit - L'a' + 10 : -1;
}

static PWSTR
ExpandCommand(_In_ const FOUND_FILE *File)
{
    TEXT_BUFFER Buffer = { 0 };
    PCWSTR Text = Command;
    size_t Used;
    WCHAR Character;

    while (*Text)
    {
        if (*Text == L'@')
        {
            Used = AppendVariable(&Buffer, Text, File);
            if (Used)
            {
                Text += Used;
                continue;
            }
        }
        if (Text[0] == L'0' && Text[1] == L'x' && HexDigit(Text[2]) >= 0 && HexDigit(Text[3]) >= 0)
        {
            Character = (WCHAR)(16 * HexDigit(Text[2]) + HexDigit(Text[3]));
            if (Character)
            {
                AppendChars(&Buffer, &Character, 1);
                Text += 4;
                continue;
            }
        }
        AppendChars(&Buffer, Text++, 1);
    }
    return Buffer.Text;
}

static VOID
RunCommand(_In_ const FOUND_FILE *File)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    PWSTR Line = ExpandCommand(File);

    if (CreateProcessW(NULL, Line, NULL, NULL, TRUE, 0, NULL, File->Folder, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    else
    {
        CmdPrintSystemError(GetLastError());
        Failed = TRUE;
    }
    free(Line);
}

static PWSTR
JoinPath(_In_ PCWSTR Folder, _In_ PCWSTR Name, _In_ PCWSTR End)
{
    TEXT_BUFFER Buffer = { 0 };

    AppendText(&Buffer, Folder);
    AppendText(&Buffer, Name);
    AppendText(&Buffer, End);
    return Buffer.Text;
}

static BOOL
IsDots(_In_ PCWSTR Name)
{
    return Name[0] == L'.' && (!Name[1] || (Name[1] == L'.' && !Name[2]));
}

/* Both paths end with a backslash */
static DWORD
SearchFolder(_In_ PCWSTR Folder, _In_ PCWSTR Relative)
{
    FOUND_FILE File = { Folder, Relative };
    WIN32_FIND_DATAW Data;
    PWSTR Pattern, Below, RelativeBelow;
    HANDLE Find;
    DWORD Error;

    File.Data = &Data;
    Pattern = JoinPath(Folder, L"*", L"");
    Find = FindFirstFileW(Pattern, &Data);
    Error = Find == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(Pattern);
    if (Error != ERROR_SUCCESS)
        return Error;
    do
    {
        if (IsDots(Data.cFileName) || !Matches(&Data))
            continue;
        if (!FoundCount++)
            CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        RunCommand(&File);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    if (!Options[OptionRecurse].Present)
        return ERROR_SUCCESS;

    Pattern = JoinPath(Folder, L"*", L"");
    Find = FindFirstFileW(Pattern, &Data);
    free(Pattern);
    if (Find == INVALID_HANDLE_VALUE)
        return ERROR_SUCCESS;
    do
    {
        if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            IsDots(Data.cFileName))
            continue;
        Below = JoinPath(Folder, Data.cFileName, L"\\");
        RelativeBelow = JoinPath(Relative, Data.cFileName, L"\\");
        if (SearchFolder(Below, RelativeBelow) == ERROR_ACCESS_DENIED)
            CmdPrintResource(STD_ERROR_HANDLE, IDS_DENIED, Below);
        free(RelativeBelow);
        free(Below);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return ERROR_SUCCESS;
}

static int
Fail(_In_ UINT Message)
{
    CmdPrintResource(STD_ERROR_HANDLE, Message);
    return 1;
}

static int
FailSystem(_In_ DWORD Error)
{
    CmdPrintSystemError(Error);
    return 1;
}

static PWSTR
FullFolder(_In_ PCWSTR Path)
{
    DWORD Size = GetFullPathNameW(Path, 0, NULL, NULL);
    PWSTR Full = malloc((Size + 2) * sizeof(WCHAR));

    if (!Full || !Size || !GetFullPathNameW(Path, Size, Full, NULL))
    {
        free(Full);
        return NULL;
    }
    if (Full[wcslen(Full) - 1] != L'\\')
        wcscat(Full, L"\\");
    return Full;
}

int
wmain(int Count, WCHAR **Arguments)
{
    PCWSTR Path = L".";
    DWORD Attributes, Error;
    PWSTR Folder;

    if (!CmdParseOptions(FORFILES_TOOL, Count, Arguments, Options, OptionCount, NULL))
        return 1;
    if (Options[OptionHelp].Present)
    {
        if (Count > 2)
            return !CmdFailSyntax(FORFILES_TOOL);
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 0;
    }
    if (Options[OptionPath].Present)
        Path = Options[OptionPath].Value;
    if (Options[OptionMask].Present)
        Mask = Options[OptionMask].Value;
    if (Options[OptionCommand].Present)
        Command = Options[OptionCommand].Value;
    if (Options[OptionDate].Present && !ParseDate(Options[OptionDate].Value))
    {
        Fail(IDS_BAD_DATE);
        CmdPrintUsageHint(FORFILES_TOOL);
        return 1;
    }
    if (Path[0] == L'\\' && Path[1] == L'\\')
        return Fail(IDS_NO_UNC);
    if (wcspbrk(Path, L"\"<>|*?"))
        return FailSystem(ERROR_DIRECTORY);
    Attributes = GetFileAttributesW(Path);
    if (Attributes == INVALID_FILE_ATTRIBUTES || !(Attributes & FILE_ATTRIBUTE_DIRECTORY))
        return Fail(IDS_NO_FOLDER);
    Folder = FullFolder(Path);
    if (!Folder)
        return FailSystem(GetLastError());

    Error = SearchFolder(Folder, L".\\");
    free(Folder);
    if (Error != ERROR_SUCCESS)
        return FailSystem(Error);
    if (FoundCount)
        return Failed;
    if (Options[OptionDate].Present)
        return Fail(IDS_NONE_FOUND);
    if (!Options[OptionMask].Present)
        return FailSystem(ERROR_FILE_NOT_FOUND);
    CmdPrintResource(STD_ERROR_HANDLE, IDS_NONE_OF_TYPE, Mask);
    return 1;
}
