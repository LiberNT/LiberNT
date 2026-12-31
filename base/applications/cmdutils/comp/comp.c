/*
 * PROJECT:     LiberNT Comp Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare two files or two sets of files byte by byte
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <winnls.h>
#include <winuser.h>

#include "resource.h"

#define COMP_PATH_LENGTH 32768
#define COMP_FORMAT_LENGTH 2048
#define COMP_MESSAGE_LENGTH (2 * COMP_PATH_LENGTH + COMP_FORMAT_LENGTH)
#define COMP_BUFFER_SIZE 65536
#define COMP_MISMATCH_LIMIT 10
#define COMP_LONG_MAX 0x7FFFFFFFUL

#define COMP_SAME 0
#define COMP_DIFFERENT 1
#define COMP_FAILED 2

#define COMP_BYTE_END (-1)
#define COMP_BYTE_FAILED (-2)

#define COMP_SEEN_DECIMAL 0x0001
#define COMP_SEEN_ASCII 0x0002
#define COMP_SEEN_LINES 0x0004
#define COMP_SEEN_CASE 0x0008
#define COMP_SEEN_NO_PROMPT 0x0010
#define COMP_SEEN_OFF 0x0020
#define COMP_SEEN_OFFLINE 0x0040
#define COMP_SEEN_FORMAT 0x0080
#define COMP_SEEN_COUNT 0x0100

typedef struct _COMP_OPTIONS
{
    BOOL Decimal;
    BOOL Ascii;
    BOOL Lines;
    BOOL IgnoreCase;
    BOOL NoPrompt;
    BOOL Offline;
    ULONG LineCount;
} COMP_OPTIONS, *PCOMP_OPTIONS;

typedef struct _COMP_SWITCH
{
    PCWSTR Name;
    ULONG Seen;
} COMP_SWITCH;

typedef struct _COMP_READER
{
    HANDLE File;
    DWORD Used;
    DWORD Filled;
    BYTE Buffer[COMP_BUFFER_SIZE];
} COMP_READER, *PCOMP_READER;

typedef enum _COMP_ANSWER
{
    CompAnswerLine,
    CompAnswerLast,
    CompAnswerEnd
} COMP_ANSWER;

static const COMP_SWITCH Switches[] =
{
    { L"/D", COMP_SEEN_DECIMAL },
    { L"/A", COMP_SEEN_ASCII },
    { L"/L", COMP_SEEN_LINES },
    { L"/C", COMP_SEEN_CASE },
    { L"/M", COMP_SEEN_NO_PROMPT },
    { L"/OFF", COMP_SEEN_OFF },
    { L"/OFFLINE", COMP_SEEN_OFFLINE },
    { L"/N", COMP_SEEN_FORMAT },
};

static WCHAR Format[COMP_FORMAT_LENGTH];
static WCHAR Message[COMP_MESSAGE_LENGTH];
static CHAR Bytes[3 * COMP_MESSAGE_LENGTH];
static CHAR Typed[COMP_PATH_LENGTH];
static WCHAR Answer[COMP_PATH_LENGTH];
static WCHAR First[COMP_PATH_LENGTH];
static WCHAR Second[COMP_PATH_LENGTH];
static WCHAR Pattern[COMP_PATH_LENGTH];
static WCHAR Name1[COMP_PATH_LENGTH];
static WCHAR Name2[COMP_PATH_LENGTH];
static WCHAR CaseFold[256];
static COMP_READER Reader1;
static COMP_READER Reader2;

static int
Worst(int Result, int Other)
{
    return Other > Result ? Other : Result;
}

static VOID
WriteText(DWORD StdHandle, PCWSTR Text, size_t Length)
{
    HANDLE Handle = GetStdHandle(StdHandle);
    DWORD Mode, Written;
    int Size;

    assert(Length <= COMP_MESSAGE_LENGTH);
    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Length)
        return;
    if (GetConsoleMode(Handle, &Mode))
    {
        WriteConsoleW(Handle, Text, (DWORD)Length, &Written, NULL);
        return;
    }
    Size = WideCharToMultiByte(CP_ACP, 0, Text, (int)Length, Bytes, sizeof(Bytes), NULL, NULL);
    if (Size > 0)
        WriteFile(Handle, Bytes, (DWORD)Size, &Written, NULL);
}

static PCWSTR
LoadText(UINT Id)
{
    if (LoadStringW(GetModuleHandleW(NULL), Id, Format, ARRAYSIZE(Format)) <= 0)
        Format[0] = UNICODE_NULL;
    return Format;
}

static VOID
Print(DWORD StdHandle, UINT Id, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Id);
    Length = _vsnwprintf(Message, ARRAYSIZE(Message) - 1, LoadText(Id), Arguments);
    va_end(Arguments);
    if (Length < 0)
        Length = ARRAYSIZE(Message) - 1;
    Message[Length] = UNICODE_NULL;
    WriteText(StdHandle, Message, (size_t)Length);
}

static BOOL
IsSeparator(WCHAR Character)
{
    return Character == L'\\' || Character == L'/' || Character == L':';
}

static size_t
FolderLength(PCWSTR Path)
{
    size_t Length = wcslen(Path);

    while (Length && !IsSeparator(Path[Length - 1]))
        --Length;
    return Length;
}

static BOOL
HasWildcard(PCWSTR Path)
{
    return wcspbrk(Path + FolderLength(Path), L"*?") != NULL;
}

static BOOL
IsFolder(PCWSTR Path)
{
    DWORD Attributes = GetFileAttributesW(Path);

    return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL
Append(PWSTR Target, size_t *Used, PCWSTR Text, size_t Length)
{
    if (*Used + Length >= COMP_PATH_LENGTH)
        return FALSE;
    memcpy(Target + *Used, Text, Length * sizeof(WCHAR));
    *Used += Length;
    Target[*Used] = UNICODE_NULL;
    return TRUE;
}

static BOOL
AppendInFolder(PWSTR Target, PCWSTR Folder, PCWSTR Name)
{
    size_t Used = 0, Length = wcslen(Folder);

    if (!Append(Target, &Used, Folder, Length))
        return FALSE;
    if (Length && !IsSeparator(Folder[Length - 1]) && !Append(Target, &Used, L"\\", 1))
        return FALSE;
    return Append(Target, &Used, Name, wcslen(Name));
}

static BOOL
ExpandPart(PWSTR Target, size_t *Used, PCWSTR Mask, size_t MaskLength, PCWSTR Source, size_t SourceLength)
{
    size_t Index;

    for (Index = 0; Index < MaskLength; ++Index)
    {
        if (Mask[Index] == L'*')
            return Index >= SourceLength || Append(Target, Used, Source + Index, SourceLength - Index);
        if (Mask[Index] == L'?')
        {
            if (Index >= SourceLength || !Append(Target, Used, Source + Index, 1))
                return FALSE;
            continue;
        }
        if (!Append(Target, Used, Mask + Index, 1))
            return FALSE;
    }
    return TRUE;
}

static BOOL
ExpandName(PWSTR Target, size_t Used, PCWSTR Mask, PCWSTR Source)
{
    PCWSTR MaskDot = wcschr(Mask, L'.'), SourceDot;
    size_t NameLength, Dot;

    if (!MaskDot)
        return ExpandPart(Target, &Used, Mask, wcslen(Mask), Source, wcslen(Source));
    SourceDot = wcsrchr(Source, L'.');
    NameLength = SourceDot ? (size_t)(SourceDot - Source) : wcslen(Source);
    if (!ExpandPart(Target, &Used, Mask, (size_t)(MaskDot - Mask), Source, NameLength))
        return FALSE;
    Dot = Used;
    if (!Append(Target, &Used, L".", 1))
        return FALSE;
    if (!SourceDot)
        SourceDot = Source + NameLength;
    else
        ++SourceDot;
    if (!ExpandPart(Target, &Used, MaskDot + 1, wcslen(MaskDot + 1), SourceDot, wcslen(SourceDot)))
        return FALSE;
    if (Used == Dot + 1)
        Target[Dot] = UNICODE_NULL;
    return TRUE;
}

static BOOL
BuildSecondName(PCWSTR Typed2, BOOL Folder, PCWSTR Found)
{
    size_t Used = 0, Prefix;

    if (Folder)
        return AppendInFolder(Name2, Typed2, Found);
    if (!HasWildcard(Typed2))
        return Append(Name2, &Used, Typed2, wcslen(Typed2));
    Prefix = FolderLength(Typed2);
    return Append(Name2, &Used, Typed2, Prefix) && ExpandName(Name2, Used, Typed2 + Prefix, Found);
}

static int
NextByte(PCOMP_READER Reader)
{
    assert(Reader->Used <= Reader->Filled);
    if (Reader->Used == Reader->Filled)
    {
        Reader->Used = 0;
        Reader->Filled = 0;
        if (!ReadFile(Reader->File, Reader->Buffer, sizeof(Reader->Buffer), &Reader->Filled, NULL))
            return COMP_BYTE_FAILED;
        if (!Reader->Filled)
            return COMP_BYTE_END;
    }
    return Reader->Buffer[Reader->Used++];
}

static VOID
PrepareCaseFold(VOID)
{
    static BOOL Prepared;
    BOOL FoldExtended;
    UINT Byte;

    if (Prepared)
        return;

    FoldExtended = GetOEMCP() == 437;
    for (Byte = 0; Byte < ARRAYSIZE(CaseFold); ++Byte)
    {
        WCHAR Key = (WCHAR)Byte;

        if (Byte >= 'a' && Byte <= 'z')
            Key -= 'a' - 'A';
        else if (FoldExtended && Byte > 0x7F)
        {
            CHAR Character = (CHAR)Byte;
            WCHAR Wide;

            if (MultiByteToWideChar(CP_OEMCP, MB_ERR_INVALID_CHARS, &Character, 1, &Wide, 1) == 1 &&
                Wide > 0xFF)
            {
                CharUpperBuffW(&Wide, 1);
                Key = Wide;
            }
        }
        CaseFold[Byte] = Key;
    }
    Prepared = TRUE;
}

static VOID
ShowByte(const COMP_OPTIONS *Options, int Byte, PWSTR Text)
{
    CHAR Character = (CHAR)Byte;

    assert(Byte >= 0 && Byte <= 0xFF);
    Text[0] = UNICODE_NULL;
    if (Options->Ascii)
    {
        if (Byte && MultiByteToWideChar(CP_OEMCP, 0, &Character, 1, Text, 1) != 1)
            Text[0] = (WCHAR)Byte;
        Text[1] = UNICODE_NULL;
        return;
    }
    _ultow((ULONG)Byte, Text, Options->Decimal ? 10 : 16);
    _wcsupr(Text);
}

static VOID
ReportMismatch(const COMP_OPTIONS *Options, ULONGLONG Offset, ULONGLONG Line, int Byte1, int Byte2)
{
    WCHAR Unit[16], Position[24], Value1[8], Value2[8];
    BOOL ByLine = Options->Lines || Options->LineCount;

    wcsncpy(Unit, LoadText(ByLine ? IDS_LINE : IDS_OFFSET), ARRAYSIZE(Unit) - 1);
    Unit[ARRAYSIZE(Unit) - 1] = UNICODE_NULL;
    if (ByLine)
    {
        _ui64tow(Line, Position, 10);
    }
    else
    {
        _ui64tow(Offset, Position, 16);
        _wcsupr(Position);
    }
    ShowByte(Options, Byte1, Value1);
    ShowByte(Options, Byte2, Value2);
    Print(STD_OUTPUT_HANDLE, IDS_COMPARE_ERROR, Unit, Position, Value1, Value2);
}

static VOID
PrintLineTotal(UINT Id, ULONGLONG Line)
{
    WCHAR Number[24];

    assert(Line >= 1);
    _ui64tow(Line - 1, Number, 10);
    Print(STD_OUTPUT_HANDLE, Id, Number);
}

static int
CompareContents(const COMP_OPTIONS *Options)
{
    ULONGLONG Offset = 0, Line = 1;
    ULONG Mismatches = 0;
    int Byte1, Byte2;

    if (Options->IgnoreCase)
        PrepareCaseFold();

    for (;;)
    {
        Byte1 = NextByte(&Reader1);
        if (Byte1 == COMP_BYTE_FAILED)
        {
            Print(STD_OUTPUT_HANDLE, IDS_CANT_READ, Name1);
            return COMP_FAILED;
        }
        Byte2 = NextByte(&Reader2);
        if (Byte2 == COMP_BYTE_FAILED)
        {
            Print(STD_OUTPUT_HANDLE, IDS_CANT_READ, Name2);
            return COMP_FAILED;
        }
        if (Byte1 == COMP_BYTE_END && Byte2 == COMP_BYTE_END)
            break;
        if (Byte1 == COMP_BYTE_END || Byte2 == COMP_BYTE_END)
        {
            if (!Options->LineCount)
            {
                /* The sizes matched when the comparison started: one of the files changed since */
                Print(STD_OUTPUT_HANDLE, IDS_DIFFERENT_SIZES);
                return COMP_DIFFERENT;
            }
            PrintLineTotal(Byte1 == COMP_BYTE_END ? IDS_FILE1_SHORT : IDS_FILE2_SHORT, Line);
            return COMP_FAILED;
        }
        if (Byte1 != Byte2 &&
            (!Options->IgnoreCase || CaseFold[Byte1] != CaseFold[Byte2]))
        {
            ReportMismatch(Options, Offset, Line, Byte1, Byte2);
            if (++Mismatches == COMP_MISMATCH_LIMIT)
            {
                Print(STD_OUTPUT_HANDLE, IDS_TOO_MANY);
                return COMP_DIFFERENT;
            }
        }
        ++Offset;
        if (Byte1 == '\r')
        {
            ++Line;
            if (Options->LineCount && Line > Options->LineCount)
                break;
        }
    }
    if (Mismatches)
        return COMP_DIFFERENT;
    Print(STD_OUTPUT_HANDLE, IDS_COMPARE_OK);
    return COMP_SAME;
}

static HANDLE
OpenForCompare(PCWSTR Name)
{
    return CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, NULL);
}

static int
CompareFiles(const COMP_OPTIONS *Options, ULONG *Skipped)
{
    LARGE_INTEGER Size1, Size2;
    DWORD Attributes;
    int Result;

    Attributes = GetFileAttributesW(Name2);
    if (Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_OFFLINE) && !Options->Offline)
    {
        ++*Skipped;
        return COMP_SAME;
    }
    Reader1.File = OpenForCompare(Name1);
    if (Reader1.File == INVALID_HANDLE_VALUE)
    {
        Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Name1);
        return COMP_FAILED;
    }
    Reader2.File = OpenForCompare(Name2);
    if (Reader2.File == INVALID_HANDLE_VALUE)
    {
        CloseHandle(Reader1.File);
        Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Name2);
        return COMP_FAILED;
    }
    Reader1.Used = Reader1.Filled = 0;
    Reader2.Used = Reader2.Filled = 0;
    if (!Options->LineCount && GetFileSizeEx(Reader1.File, &Size1) && GetFileSizeEx(Reader2.File, &Size2) &&
        Size1.QuadPart != Size2.QuadPart)
    {
        Print(STD_OUTPUT_HANDLE, IDS_DIFFERENT_SIZES);
        Result = COMP_DIFFERENT;
    }
    else
    {
        Result = CompareContents(Options);
    }
    CloseHandle(Reader2.File);
    CloseHandle(Reader1.File);
    return Result;
}

static BOOL
BuildPattern(PCWSTR Typed1)
{
    size_t Used = 0;

    if (!HasWildcard(Typed1) && IsFolder(Typed1))
        return AppendInFolder(Pattern, Typed1, L"*.*");
    return Append(Pattern, &Used, Typed1, wcslen(Typed1));
}

static int
CompareSets(PCWSTR Typed1, PCWSTR Typed2, const COMP_OPTIONS *Options)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    ULONG Found = 0, Skipped = 0;
    size_t Prefix, Used;
    BOOL SecondFolder;
    int Result = COMP_SAME;

    if (!*Typed2)
    {
        Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Typed2);
        return COMP_FAILED;
    }
    if (!BuildPattern(Typed1))
    {
        Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Typed1);
        return COMP_FAILED;
    }
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
    {
        Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Pattern);
        return COMP_FAILED;
    }
    Prefix = FolderLength(Pattern);
    SecondFolder = !HasWildcard(Typed2) && IsFolder(Typed2);
    do
    {
        if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        ++Found;
        Used = 0;
        if (!Append(Name1, &Used, Pattern, Prefix) || !Append(Name1, &Used, Data.cFileName, wcslen(Data.cFileName)))
        {
            Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Pattern);
            Result = Worst(Result, COMP_FAILED);
            continue;
        }
        if ((Data.dwFileAttributes & FILE_ATTRIBUTE_OFFLINE) && !Options->Offline)
        {
            ++Skipped;
            continue;
        }
        if (!BuildSecondName(Typed2, SecondFolder, Data.cFileName))
        {
            Print(STD_OUTPUT_HANDLE, IDS_CANT_EXPAND, Name1, Typed2);
            Result = COMP_FAILED;
            break;
        }
        Print(STD_OUTPUT_HANDLE, IDS_COMPARING, Name1, Name2);
        Result = Worst(Result, CompareFiles(Options, &Skipped));
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    if (!Found)
    {
        Print(STD_OUTPUT_HANDLE, IDS_CANT_OPEN, Pattern);
        Result = COMP_FAILED;
    }
    if (Skipped)
    {
        Print(STD_OUTPUT_HANDLE, IDS_OFFLINE_SKIPPED);
        Result = COMP_FAILED;
    }
    return Result;
}

static COMP_ANSWER
ReadAnswer(VOID)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD Mode, Read, Count = 0;
    BOOL Ended = FALSE;
    CHAR Character;
    int Length;

    if (GetConsoleMode(Input, &Mode))
    {
        if (!ReadConsoleW(Input, Answer, ARRAYSIZE(Answer) - 1, &Read, NULL) || !Read)
            return CompAnswerEnd;
        Answer[Read] = UNICODE_NULL;
        Answer[wcscspn(Answer, L"\r\n")] = UNICODE_NULL;
        return CompAnswerLine;
    }
    for (;;)
    {
        if (!ReadFile(Input, &Character, 1, &Read, NULL) || !Read)
            break;
        if (Character == '\n')
        {
            Ended = TRUE;
            break;
        }
        if (Count < sizeof(Typed))
            Typed[Count++] = Character;
    }
    if (!Ended && !Count)
        return CompAnswerEnd;
    if (Count && Typed[Count - 1] == '\r')
        --Count;
    Length = Count ? MultiByteToWideChar(CP_OEMCP, 0, Typed, (int)Count, Answer, ARRAYSIZE(Answer) - 1) : 0;
    Answer[Length > 0 ? Length : 0] = UNICODE_NULL;
    if (!Ended)
        return CompAnswerLast;
    WriteText(STD_OUTPUT_HANDLE, Answer, wcslen(Answer));
    WriteText(STD_OUTPUT_HANDLE, L"\r\n", 2);
    return CompAnswerLine;
}

static BOOL
Ask(UINT Prompt)
{
    Print(STD_ERROR_HANDLE, Prompt);
    return ReadAnswer() != CompAnswerEnd;
}

static BOOL
AskName(UINT Prompt, PCWSTR Given, PWSTR Buffer, PCWSTR *Name)
{
    if (Given)
    {
        *Name = Given;
        return TRUE;
    }
    if (!Ask(Prompt))
        return FALSE;
    wcscpy(Buffer, Answer);
    *Name = Buffer;
    return TRUE;
}

static BOOL
AskMore(VOID)
{
    WCHAR Yes = LoadText(IDS_ANSWER_YES)[0], No = LoadText(IDS_ANSWER_NO)[0];
    WCHAR Letter;

    for (;;)
    {
        if (!Ask(IDS_MORE_PROMPT))
            return TRUE;
        Letter = towupper(Answer[0]);
        if (Letter == towupper(Yes))
            return TRUE;
        if (Letter == towupper(No))
            return FALSE;
    }
}

static BOOL
ParseDigits(PCWSTR Digits, ULONG *Number)
{
    ULONGLONG Value = 0;

    for (; *Digits >= L'0' && *Digits <= L'9'; ++Digits)
    {
        Value = Value * 10 + (ULONG)(*Digits - L'0');
        if (Value > COMP_LONG_MAX)
            return FALSE;
    }
    *Number = (ULONG)Value;
    return TRUE;
}

static BOOL
ParseCountArgument(PCWSTR Argument, PCOMP_OPTIONS Options)
{
    PCWSTR Value = Argument + 3;
    ULONG Number;

    if (!*Value || Value[wcsspn(Value, L"0123456789+-")] ||
        !ParseDigits(Value + (*Value == L'+' || *Value == L'-'), &Number))
    {
        Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Argument);
        return FALSE;
    }
    if (*Value == L'+' || *Value == L'-')
    {
        Print(STD_OUTPUT_HANDLE, IDS_BAD_NUMBER, Argument);
        return FALSE;
    }
    Options->LineCount = Number;
    return TRUE;
}

static BOOL
ParseCountAnswer(PCWSTR Value, PCOMP_OPTIONS Options)
{
    PCWSTR Digits = Value + (*Value == L'+' || *Value == L'-');
    ULONG Number;

    if (!*Digits || Digits[wcsspn(Digits, L"0123456789")] || !ParseDigits(Digits, &Number))
    {
        Print(STD_OUTPUT_HANDLE, IDS_BAD_NUMBER, Value);
        return FALSE;
    }
    if (*Value == L'-')
    {
        Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Value);
        return FALSE;
    }
    Options->LineCount = Number;
    return TRUE;
}

static BOOL
ParseOptionAnswer(PCWSTR Cursor, PCOMP_OPTIONS Options)
{
    size_t Length;
    WCHAR Letter;

    if (*Cursor != L'/')
    {
        Print(STD_OUTPUT_HANDLE, IDS_SYNTAX);
        return FALSE;
    }
    while (*Cursor == L'/')
    {
        Letter = towupper(Cursor[1]);
        if (Letter == L'N' && Cursor[2] == L'=')
            return ParseCountAnswer(Cursor + 3, Options);
        if (Letter == L'O')
        {
            Length = wcscspn(Cursor + 1, L" /");
            if ((Length != 3 || _wcsnicmp(Cursor + 1, L"OFF", 3) != 0) &&
                (Length != 7 || _wcsnicmp(Cursor + 1, L"OFFLINE", 7) != 0))
            {
                Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Cursor + 1);
                return FALSE;
            }
            Options->Offline = TRUE;
            Cursor += 1 + Length;
            continue;
        }
        if (Letter == L'N')
            Print(STD_OUTPUT_HANDLE, IDS_LINE_FORMAT);
        else if (Letter == L'D')
            Options->Decimal = TRUE;
        else if (Letter == L'A')
            Options->Ascii = TRUE;
        else if (Letter == L'L')
            Options->Lines = TRUE;
        else if (Letter == L'C')
            Options->IgnoreCase = TRUE;
        else if (Letter == L'M')
            Options->NoPrompt = TRUE;
        else
        {
            Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Cursor);
            return FALSE;
        }
        Cursor += 2;
    }
    return TRUE;
}

static int
AskOptions(PCOMP_OPTIONS Options)
{
    for (;;)
    {
        if (!Ask(IDS_OPTION_PROMPT))
        {
            Print(STD_OUTPUT_HANDLE, IDS_UNEXPECTED_END);
            return COMP_FAILED;
        }
        if (!Answer[0])
            return COMP_SAME;
        if (!ParseOptionAnswer(Answer, Options))
            return COMP_FAILED;
    }
}

static VOID
ApplySwitch(ULONG Seen, PCOMP_OPTIONS Options)
{
    if (Seen == COMP_SEEN_DECIMAL)
        Options->Decimal = TRUE;
    else if (Seen == COMP_SEEN_ASCII)
        Options->Ascii = TRUE;
    else if (Seen == COMP_SEEN_LINES)
        Options->Lines = TRUE;
    else if (Seen == COMP_SEEN_CASE)
        Options->IgnoreCase = TRUE;
    else if (Seen == COMP_SEEN_NO_PROMPT)
        Options->NoPrompt = TRUE;
    else if (Seen == COMP_SEEN_OFF || Seen == COMP_SEEN_OFFLINE)
        Options->Offline = TRUE;
    else if (Seen == COMP_SEEN_FORMAT)
        Print(STD_OUTPUT_HANDLE, IDS_LINE_FORMAT);
}

static PCWSTR
SkipArgument(PCWSTR Text, PBOOL HasQuote)
{
    BOOL InQuotes = FALSE, Escaped = FALSE;

    *HasQuote = FALSE;
    while (*Text && (InQuotes || (*Text != L' ' && *Text != L'\t')))
    {
        if (*Text == L'"')
        {
            *HasQuote = TRUE;
            if (!Escaped)
            {
                if (InQuotes && Text[1] == L'"')
                    ++Text;
                InQuotes = !InQuotes;
            }
        }
        Escaped = *Text == L'\\' && !Escaped;
        ++Text;
    }
    return Text;
}

static int
ReportQuotedSwitch(PCWSTR Text, size_t Length)
{
    PWSTR Switch = malloc((Length + 1) * sizeof(WCHAR));

    if (Switch)
    {
        memcpy(Switch, Text, Length * sizeof(WCHAR));
        Switch[Length] = UNICODE_NULL;
        Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Switch);
        free(Switch);
    }
    return COMP_FAILED;
}

static int
ParseCommandLine(int Count, WCHAR **Arguments, PCOMP_OPTIONS Options, PCWSTR *Names, ULONG *NameCount,
                 BOOL *AnySwitch)
{
    ULONG Seen = 0, Index, Switch;
    BOOL HasQuote;
    PCWSTR Raw = SkipArgument(GetCommandLineW(), &HasQuote);
    int Argument;

    for (Argument = 1; Argument < Count; ++Argument)
    {
        PCWSTR Text = Arguments[Argument];
        PCWSTR Start = Raw + wcsspn(Raw, L" \t");

        Raw = SkipArgument(Start, &HasQuote);

        if (Text[0] != L'/')
        {
            if (*NameCount == 2)
            {
                Print(STD_OUTPUT_HANDLE, IDS_SYNTAX);
                return COMP_FAILED;
            }
            Names[(*NameCount)++] = Text;
            continue;
        }
        if (HasQuote)
        {
            if (*Start == L'/')
                return ReportQuotedSwitch(Start, Raw - Start);
            Print(STD_OUTPUT_HANDLE, IDS_SYNTAX);
            return COMP_FAILED;
        }
        *AnySwitch = TRUE;
        if (!wcscmp(Text, L"/?"))
        {
            Print(STD_OUTPUT_HANDLE, IDS_HELP);
            return COMP_FAILED;
        }
        if (!_wcsnicmp(Text, L"/N=", 3))
        {
            if (Seen & COMP_SEEN_COUNT)
            {
                Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Text);
                return COMP_FAILED;
            }
            if (!ParseCountArgument(Text, Options))
                return COMP_FAILED;
            Seen |= COMP_SEEN_COUNT;
            continue;
        }
        Switch = 0;
        for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
        {
            if (!_wcsicmp(Text, Switches[Index].Name))
            {
                Switch = Switches[Index].Seen;
                break;
            }
        }
        if (!Switch || (Seen & Switch))
        {
            Print(STD_OUTPUT_HANDLE, IDS_INVALID_SWITCH, Text);
            return COMP_FAILED;
        }
        Seen |= Switch;
        ApplySwitch(Switch, Options);
    }
    return -1;
}

int
wmain(int argc, WCHAR **argv)
{
    COMP_OPTIONS Options = { 0 };
    PCWSTR Names[2] = { NULL, NULL };
    PCWSTR Typed1, Typed2;
    ULONG NameCount = 0;
    BOOL AnySwitch = FALSE, Again = FALSE;
    int Result = COMP_SAME, Status;

    Status = ParseCommandLine(argc, argv, &Options, Names, &NameCount, &AnySwitch);
    if (Status >= 0)
        return Status;
    for (;;)
    {
        if (!AskName(IDS_FIRST_PROMPT, Again ? NULL : Names[0], First, &Typed1) ||
            !AskName(IDS_SECOND_PROMPT, Again ? NULL : Names[1], Second, &Typed2))
        {
            Print(STD_OUTPUT_HANDLE, IDS_UNEXPECTED_END);
            return COMP_FAILED;
        }
        if ((Again || (NameCount < 2 && !AnySwitch)) && AskOptions(&Options) != COMP_SAME)
            return COMP_FAILED;
        Result = Worst(Result, CompareSets(Typed1, Typed2, &Options));
        if (Options.NoPrompt || !AskMore())
            return Result;
        Again = TRUE;
    }
}
