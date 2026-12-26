/*
 * PROJECT:     LiberNT Find Command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Print the lines of files or of standard input that contain a string
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <wincon.h>
#include <winnls.h>
#include <winuser.h>

#include "../textinput.h"
#include "resource.h"

#define FIND_FOUND 0
#define FIND_NOT_FOUND 1
#define FIND_FAILED 2

#define FIND_FORMAT_LENGTH 2048
#define FIND_PATH_LENGTH 32768
#define FIND_MESSAGE_LENGTH (FIND_PATH_LENGTH + FIND_FORMAT_LENGTH)
#define FIND_READ_SIZE 65536
#define FIND_OUTPUT_SIZE 65536

#define FIND_SEEN_INVERT 0x0001
#define FIND_SEEN_COUNT 0x0002
#define FIND_SEEN_NUMBERS 0x0004
#define FIND_SEEN_IGNORE_CASE 0x0008
#define FIND_SEEN_OFF 0x0010
#define FIND_SEEN_OFFLINE 0x0020
#define FIND_SEEN_HELP 0x0040

typedef enum _FIND_WORD_KIND
{
    FindWordSwitch,
    FindWordQuoted,
    FindWordPlain
} FIND_WORD_KIND;

typedef struct _FIND_WORD
{
    FIND_WORD_KIND Kind;
    PCWSTR Start;
    size_t Length;
} FIND_WORD, *PFIND_WORD;
typedef const FIND_WORD *PCFIND_WORD;

typedef struct _FIND_SWITCH
{
    PCWSTR Name;
    ULONG Seen;
} FIND_SWITCH;

typedef struct _FIND_ENTRY
{
    PWSTR Path;
    BOOL Expanded;
    DWORD Attributes;
} FIND_ENTRY, *PFIND_ENTRY;

typedef struct _FIND_OPTIONS
{
    ULONG Seen;
    BOOL Invert;
    BOOL Count;
    BOOL Numbers;
    BOOL IgnoreCase;
    BOOL Offline;
    PWSTR String;
    size_t StringLength;
} FIND_OPTIONS, *PFIND_OPTIONS;

typedef struct _FIND_READER
{
    HANDLE File;
    BOOL Pipe;
    BOOL PipeTerminator;
    BOOL Unicode;
    BOOL Failed;
    BOOL Ended;
    DWORD Used;
    DWORD Filled;
    BYTE Buffer[FIND_READ_SIZE];
} FIND_READER, *PFIND_READER;

typedef struct _FIND_LINE
{
    PBYTE Bytes;
    size_t Size;
    size_t Capacity;
    PWSTR Text;
    size_t TextLength;
    size_t TextCapacity;
} FIND_LINE, *PFIND_LINE;

static const FIND_SWITCH Switches[] =
{
    { L"V", FIND_SEEN_INVERT },
    { L"C", FIND_SEEN_COUNT },
    { L"N", FIND_SEEN_NUMBERS },
    { L"I", FIND_SEEN_IGNORE_CASE },
    { L"OFF", FIND_SEEN_OFF },
    { L"OFFLINE", FIND_SEEN_OFFLINE },
    { L"?", FIND_SEEN_HELP },
};

static WCHAR Format[FIND_FORMAT_LENGTH];
static WCHAR Message[FIND_MESSAGE_LENGTH];
static CHAR MessageBytes[3 * FIND_MESSAGE_LENGTH];
static WCHAR Display[FIND_PATH_LENGTH];
static BYTE Output[FIND_OUTPUT_SIZE];
static DWORD OutputUsed;
static HANDLE StdOut;
static BOOL StdOutConsole;
static FIND_READER Reader;
static FIND_LINE Line;
static PWSTR Folded;
static size_t FoldedCapacity;

static BOOL
IsConsole(HANDLE Handle)
{
    DWORD Mode;

    return Handle && Handle != INVALID_HANDLE_VALUE && GetConsoleMode(Handle, &Mode);
}

static VOID
FlushOutput(VOID)
{
    DWORD Written;

    if (OutputUsed && StdOut && StdOut != INVALID_HANDLE_VALUE)
        WriteFile(StdOut, Output, OutputUsed, &Written, NULL);
    OutputUsed = 0;
}

static VOID
WriteBytes(const VOID *Data, size_t Size)
{
    const BYTE *Next = Data;
    DWORD Written;

    assert(!StdOutConsole);
    if (!StdOut || StdOut == INVALID_HANDLE_VALUE)
        return;
    while (Size)
    {
        size_t Part;

        if (OutputUsed == sizeof(Output))
            FlushOutput();
        if (!OutputUsed && Size >= sizeof(Output))
        {
            Part = Size > MAXDWORD ? MAXDWORD : Size;
            WriteFile(StdOut, Next, (DWORD)Part, &Written, NULL);
        }
        else
        {
            Part = sizeof(Output) - OutputUsed;
            if (Part > Size)
                Part = Size;
            memcpy(Output + OutputUsed, Next, Part);
            OutputUsed += (DWORD)Part;
        }
        Next += Part;
        Size -= Part;
    }
}

static VOID
WriteText(DWORD StdHandle, PCWSTR Text, size_t Length)
{
    HANDLE Handle = GetStdHandle(StdHandle);
    DWORD Written;
    int Size;

    assert(Length <= FIND_MESSAGE_LENGTH);
    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Length)
        return;
    if (StdHandle == STD_ERROR_HANDLE)
        FlushOutput();
    if (IsConsole(Handle))
    {
        WriteConsoleW(Handle, Text, (DWORD)Length, &Written, NULL);
        return;
    }
    Size = WideCharToMultiByte(CP_ACP, 0, Text, (int)Length, MessageBytes, sizeof(MessageBytes), NULL, NULL);
    if (Size <= 0)
        return;
    if (StdHandle == STD_OUTPUT_HANDLE)
        WriteBytes(MessageBytes, (size_t)Size);
    else
        WriteFile(Handle, MessageBytes, (DWORD)Size, &Written, NULL);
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

static PCWSTR
ShownName(PCWSTR Path)
{
    size_t Length = wcslen(Path);

    if (Length >= ARRAYSIZE(Display))
        Length = ARRAYSIZE(Display) - 1;
    memcpy(Display, Path, Length * sizeof(WCHAR));
    Display[Length] = UNICODE_NULL;
    CharUpperBuffW(Display, (DWORD)Length);
    return Display;
}

static BOOL
IsBlank(WCHAR Character)
{
    return Character == L' ' || Character == L'\t';
}

static PCWSTR
SkipProgramName(PCWSTR Line)
{
    if (*Line == L'"')
    {
        ++Line;
        while (*Line && *Line != L'"')
            ++Line;
        if (*Line)
            ++Line;
    }
    while (*Line && !IsBlank(*Line))
        ++Line;
    return Line;
}

/* A quote opening after unquoted text starts a new word: x"ab" is the path x and the string "ab". */
static ULONG
SplitWords(PCWSTR Line, PFIND_WORD Words, PBOOL Unclosed)
{
    ULONG Count = 0;

    *Unclosed = FALSE;
    while (*Line)
    {
        PCWSTR Start;
        BOOL Quoted = FALSE;

        while (IsBlank(*Line))
            ++Line;
        if (!*Line)
            break;
        Start = Line;
        while (*Line)
        {
            if (Quoted)
            {
                if (*Line == L'"' && Line[1] == L'"')
                    Line += 2;
                else
                {
                    Quoted = *Line != L'"';
                    ++Line;
                }
                continue;
            }
            if (IsBlank(*Line) || (*Line == L'"' && Line != Start))
                break;
            Quoted = *Line == L'"';
            ++Line;
        }
        if (Quoted)
            *Unclosed = TRUE;
        Words[Count].Start = Start;
        Words[Count].Length = (size_t)(Line - Start);
        if (*Start == L'/')
            Words[Count].Kind = FindWordSwitch;
        else if (*Start == L'"' && Line[-1] == L'"' && Line - Start >= 2)
            Words[Count].Kind = FindWordQuoted;
        else
            Words[Count].Kind = FindWordPlain;
        ++Count;
    }
    return Count;
}

static BOOL
IsWholeString(PCFIND_WORD Word)
{
    size_t Index = 1;

    assert(Word->Kind == FindWordQuoted);
    while (Index < Word->Length)
    {
        if (Word->Start[Index] != L'"')
        {
            ++Index;
            continue;
        }
        if (Index + 1 < Word->Length && Word->Start[Index + 1] == L'"')
        {
            Index += 2;
            continue;
        }
        return Index + 1 == Word->Length;
    }
    return FALSE;
}

static PWSTR
StringValue(PCFIND_WORD Word, size_t *Length)
{
    PWSTR Value = malloc(Word->Length * sizeof(WCHAR));
    size_t Index, Used = 0;

    if (!Value)
        return NULL;
    for (Index = 1; Index + 1 < Word->Length; ++Index)
    {
        Value[Used++] = Word->Start[Index];
        if (Word->Start[Index] == L'"')
            ++Index;
    }
    Value[Used] = UNICODE_NULL;
    *Length = Used;
    return Value;
}

static PWSTR
PathValue(PCFIND_WORD Word)
{
    PWSTR Value = malloc((Word->Length + 1) * sizeof(WCHAR));
    size_t Index, Used = 0;

    if (!Value)
        return NULL;
    for (Index = 0; Index < Word->Length; ++Index)
    {
        if (Word->Start[Index] != L'"')
            Value[Used++] = Word->Start[Index];
    }
    Value[Used] = UNICODE_NULL;
    return Value;
}

static BOOL
ParseSwitch(PCFIND_WORD Word, PFIND_OPTIONS Options)
{
    ULONG Index;

    assert(Word->Kind == FindWordSwitch);
    for (Index = 0; Index < ARRAYSIZE(Switches); ++Index)
    {
        size_t NameLength = wcslen(Switches[Index].Name);

        if (Word->Length - 1 != NameLength || _wcsnicmp(Word->Start + 1, Switches[Index].Name, NameLength) != 0)
            continue;
        if (Options->Seen & Switches[Index].Seen)
            return FALSE;
        Options->Seen |= Switches[Index].Seen;
        return TRUE;
    }
    return FALSE;
}

static BOOL
HasWildcard(PCWSTR Path)
{
    return wcspbrk(Path, L"*?") != NULL;
}

static BOOL
AddEntry(PFIND_ENTRY *Entries, ULONG *Count, ULONG *Capacity, PWSTR Path, BOOL Expanded, DWORD Attributes)
{
    if (*Count == *Capacity)
    {
        ULONG Grown = *Capacity ? *Capacity * 2 : 16;
        PFIND_ENTRY Larger;

        if (Grown <= *Capacity)
            return FALSE;
        Larger = realloc(*Entries, Grown * sizeof(**Entries));
        if (!Larger)
            return FALSE;
        *Entries = Larger;
        *Capacity = Grown;
    }
    (*Entries)[*Count].Path = Path;
    (*Entries)[*Count].Expanded = Expanded;
    (*Entries)[*Count].Attributes = Attributes;
    ++*Count;
    return TRUE;
}

static PWSTR
JoinFound(PCWSTR Pattern, PCWSTR Name)
{
    PCWSTR Last = NULL, Scan;
    size_t Prefix, NameLength = wcslen(Name);
    PWSTR Path;

    for (Scan = Pattern; *Scan; ++Scan)
    {
        if (*Scan == L'\\' || *Scan == L'/' || *Scan == L':')
            Last = Scan;
    }
    Prefix = Last ? (size_t)(Last + 1 - Pattern) : 0;
    Path = malloc((Prefix + NameLength + 1) * sizeof(WCHAR));
    if (!Path)
        return NULL;
    memcpy(Path, Pattern, Prefix * sizeof(WCHAR));
    memcpy(Path + Prefix, Name, (NameLength + 1) * sizeof(WCHAR));
    return Path;
}

static int
ExpandPattern(PCWSTR Pattern, PFIND_ENTRY *Entries, ULONG *Count, ULONG *Capacity, PBOOL NoMemory)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    DWORD Error;

    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
    {
        Error = GetLastError();
        if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_NO_MORE_FILES)
        {
            Print(STD_ERROR_HANDLE, IDS_NOT_FOUND, Pattern);
            return FIND_FAILED;
        }
        return FIND_FOUND;
    }
    do
    {
        PWSTR Path;

        if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L".."))
            continue;
        Path = JoinFound(Pattern, Data.cFileName);
        if (!Path || !AddEntry(Entries, Count, Capacity, Path, TRUE, Data.dwFileAttributes))
        {
            free(Path);
            *NoMemory = TRUE;
            break;
        }
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
    return FIND_FOUND;
}

static BOOL
Fill(PFIND_READER Reader)
{
    DWORD Read = 0;

    assert(Reader->Used == Reader->Filled);
    Reader->Used = 0;
    Reader->Filled = 0;
    if (Reader->Ended)
        return FALSE;
    if (!ReadFile(Reader->File, Reader->Buffer, sizeof(Reader->Buffer), &Read, NULL))
    {
        if (GetLastError() != ERROR_BROKEN_PIPE && GetLastError() != ERROR_HANDLE_EOF)
            Reader->Failed = TRUE;
        Read = 0;
    }
    if (!Read)
    {
        Reader->Ended = TRUE;
        return FALSE;
    }
    Reader->Filled = Read;
    return TRUE;
}

static VOID
StartReader(PFIND_READER Reader, HANDLE File)
{
    INT Tests = IS_TEXT_UNICODE_UNICODE_MASK | IS_TEXT_UNICODE_REVERSE_MASK | IS_TEXT_UNICODE_NOT_UNICODE_MASK;

    Reader->File = File;
    Reader->Pipe = GetFileType(File) == FILE_TYPE_PIPE;
    Reader->PipeTerminator = FALSE;
    Reader->Unicode = FALSE;
    Reader->Failed = FALSE;
    Reader->Ended = FALSE;
    Reader->Used = 0;
    Reader->Filled = 0;
    if (!Fill(Reader) || Reader->Filled < 2)
        return;
    if (Reader->Buffer[0] == 0xFF && Reader->Buffer[1] == 0xFE)
    {
        Reader->Unicode = TRUE;
        Reader->PipeTerminator = Reader->Pipe;
        Reader->Used = 2;
    }
    else
        Reader->Unicode = IsUnmarkedUnicode(Reader->Buffer, Reader->Filled, Reader->Pipe, &Tests);
}

static BOOL
AtEnd(PFIND_READER Reader)
{
    return Reader->Used == Reader->Filled && !Fill(Reader);
}

static BOOL
NextUnit(PFIND_READER Reader, PWCHAR Unit)
{
    BYTE Low;

    if (AtEnd(Reader))
    {
        /* A BOM-marked pipe supplies one implicit UTF-16 terminator at EOF. */
        if (!Reader->PipeTerminator || Reader->Failed)
            return FALSE;
        Reader->PipeTerminator = FALSE;
        *Unit = UNICODE_NULL;
        return TRUE;
    }
    Low = Reader->Buffer[Reader->Used++];
    if (!Reader->Unicode)
    {
        *Unit = Low;
        return TRUE;
    }
    if (AtEnd(Reader))
    {
        Reader->PipeTerminator = FALSE;
        return FALSE;
    }
    *Unit = (WCHAR)(Low | (Reader->Buffer[Reader->Used++] << 8));
    return TRUE;
}

static BOOL
GrowBytes(PFIND_LINE Line, size_t Size)
{
    PBYTE Larger;
    size_t Capacity;

    if (Size <= Line->Capacity)
        return TRUE;
    Capacity = Line->Capacity ? Line->Capacity : 256;
    while (Capacity < Size)
    {
        if (Capacity > ((size_t)-1) / 2)
            return FALSE;
        Capacity *= 2;
    }
    Larger = realloc(Line->Bytes, Capacity);
    if (!Larger)
        return FALSE;
    Line->Bytes = Larger;
    Line->Capacity = Capacity;
    return TRUE;
}

static BOOL
GrowText(PWSTR *Text, size_t *Capacity, size_t Length)
{
    PWSTR Larger;
    size_t Grown;

    if (Length < *Capacity)
        return TRUE;
    Grown = *Capacity ? *Capacity : 256;
    while (Grown <= Length)
    {
        if (Grown > ((size_t)-1) / (2 * sizeof(WCHAR)))
            return FALSE;
        Grown *= 2;
    }
    Larger = realloc(*Text, Grown * sizeof(WCHAR));
    if (!Larger)
        return FALSE;
    *Text = Larger;
    *Capacity = Grown;
    return TRUE;
}

/* A NUL ends a line as LF does. */
static BOOL
ReadLine(PFIND_READER Reader, PFIND_LINE Line, PBOOL NoMemory)
{
    BOOL Delimited = FALSE;
    WCHAR Unit;

    Line->Size = 0;
    Line->TextLength = 0;
    while (NextUnit(Reader, &Unit))
    {
        if (Unit == L'\n' || Unit == UNICODE_NULL)
        {
            Delimited = TRUE;
            break;
        }
        if (Reader->Unicode)
        {
            if (!GrowText(&Line->Text, &Line->TextCapacity, Line->TextLength + 1))
            {
                *NoMemory = TRUE;
                return FALSE;
            }
            Line->Text[Line->TextLength++] = Unit;
        }
        else
        {
            if (!GrowBytes(Line, Line->Size + 1))
            {
                *NoMemory = TRUE;
                return FALSE;
            }
            Line->Bytes[Line->Size++] = (BYTE)Unit;
        }
    }
    if (Reader->Unicode && Line->TextLength && Line->Text[Line->TextLength - 1] == L'\r')
        --Line->TextLength;
    else if (!Reader->Unicode && Line->Size && Line->Bytes[Line->Size - 1] == '\r')
        --Line->Size;
    if (Line->TextLength || Line->Size)
        return TRUE;
    return Delimited && (Reader->Pipe || !AtEnd(Reader));
}

static BOOL
DecodeLine(PFIND_READER Reader, PFIND_LINE Line)
{
    int Length = 0;

    if (Reader->Unicode)
    {
        if (!GrowText(&Line->Text, &Line->TextCapacity, Line->TextLength))
            return FALSE;
        Line->Text[Line->TextLength] = UNICODE_NULL;
        return TRUE;
    }
    if (Line->Size)
    {
        if (Line->Size > INT_MAX)
            return FALSE;
        Length = MultiByteToWideChar(CP_OEMCP, 0, (LPCSTR)Line->Bytes, (int)Line->Size, NULL, 0);
        if (Length <= 0)
            return FALSE;
    }
    if (!GrowText(&Line->Text, &Line->TextCapacity, (size_t)Length))
        return FALSE;
    if (Length)
    {
        Length = MultiByteToWideChar(CP_OEMCP, 0, (LPCSTR)Line->Bytes, (int)Line->Size, Line->Text, Length);
        if (Length <= 0)
            return FALSE;
    }
    Line->Text[Length] = UNICODE_NULL;
    Line->TextLength = (size_t)Length;
    return TRUE;
}

static BOOL
Contains(PFIND_OPTIONS Options, PFIND_LINE Line, PBOOL NoMemory)
{
    if (!Options->StringLength || Line->TextLength < Options->StringLength)
        return FALSE;
    if (!Options->IgnoreCase)
        return wcsstr(Line->Text, Options->String) != NULL;
    if (!GrowText(&Folded, &FoldedCapacity, Line->TextLength))
    {
        *NoMemory = TRUE;
        return FALSE;
    }
    memcpy(Folded, Line->Text, (Line->TextLength + 1) * sizeof(WCHAR));
    CharUpperBuffW(Folded, (DWORD)Line->TextLength);
    return wcsstr(Folded, Options->String) != NULL;
}

static VOID
WriteLine(PFIND_READER Reader, PFIND_LINE Line, ULONG Number, BOOL Numbered)
{
    WCHAR WidePrefix[16];
    CHAR Prefix[16];
    int PrefixLength = 0, Index;
    DWORD Written;

    if (Numbered)
    {
        PrefixLength = _snprintf(Prefix, sizeof(Prefix), "[%lu]", Number);
        assert(PrefixLength > 0 && PrefixLength < (int)sizeof(Prefix));
    }
    if (StdOutConsole)
    {
        for (Index = 0; Index < PrefixLength; ++Index)
            WidePrefix[Index] = (WCHAR)Prefix[Index];
        if (PrefixLength > 0)
            WriteConsoleW(StdOut, WidePrefix, (DWORD)PrefixLength, &Written, NULL);
        WriteConsoleW(StdOut, Line->Text, (DWORD)Line->TextLength, &Written, NULL);
        WriteConsoleW(StdOut, L"\r\n", 2, &Written, NULL);
        return;
    }
    if (PrefixLength > 0)
        WriteBytes(Prefix, (size_t)PrefixLength);
    if (!Reader->Unicode)
    {
        WriteBytes(Line->Bytes, Line->Size);
    }
    else if (Line->TextLength && Line->TextLength <= INT_MAX)
    {
        int Size = WideCharToMultiByte(CP_OEMCP, 0, Line->Text, (int)Line->TextLength, NULL, 0, NULL, NULL);

        if (Size > 0 && GrowBytes(Line, (size_t)Size))
        {
            Size = WideCharToMultiByte(CP_OEMCP, 0, Line->Text, (int)Line->TextLength, (LPSTR)Line->Bytes, Size,
                                       NULL, NULL);
            if (Size > 0)
                WriteBytes(Line->Bytes, (size_t)Size);
        }
    }
    WriteBytes("\r\n", 2);
}

static ULONG
SearchStream(PFIND_OPTIONS Options, HANDLE File, PBOOL NoMemory)
{
    ULONG Number = 0, Selected = 0;

    StartReader(&Reader, File);
    while (!*NoMemory && ReadLine(&Reader, &Line, NoMemory))
    {
        BOOL Found;

        ++Number;
        if (!DecodeLine(&Reader, &Line))
        {
            *NoMemory = TRUE;
            break;
        }
        Found = Contains(Options, &Line, NoMemory);
        if (Found == Options->Invert)
            continue;
        ++Selected;
        if (!Options->Count)
            WriteLine(&Reader, &Line, Number, Options->Numbers);
    }
    if (Reader.Failed)
        Print(STD_ERROR_HANDLE, IDS_READ_FAILED);
    return Selected;
}

static int
SearchEntry(PFIND_OPTIONS Options, PFIND_ENTRY Entry, PBOOL SkippedOffline, PBOOL NoMemory)
{
    DWORD Attributes = Entry->Attributes;
    ULONG Selected;
    HANDLE File;

    if (!Entry->Expanded)
    {
        Attributes = GetFileAttributesW(Entry->Path);
        if (Attributes == INVALID_FILE_ATTRIBUTES)
        {
            Print(STD_ERROR_HANDLE, IDS_NOT_FOUND, ShownName(Entry->Path));
            return FIND_NOT_FOUND;
        }
    }
    if (Attributes & FILE_ATTRIBUTE_DIRECTORY)
    {
        Print(STD_ERROR_HANDLE, IDS_ACCESS_DENIED, ShownName(Entry->Path));
        return FIND_NOT_FOUND;
    }
    if ((Attributes & FILE_ATTRIBUTE_OFFLINE) && !Options->Offline)
    {
        *SkippedOffline = TRUE;
        return FIND_NOT_FOUND;
    }
    File = CreateFileW(Entry->Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                       FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        Print(STD_ERROR_HANDLE, GetLastError() == ERROR_ACCESS_DENIED ? IDS_ACCESS_DENIED : IDS_NOT_FOUND,
              ShownName(Entry->Path));
        return FIND_NOT_FOUND;
    }
    if (GetFileType(File) != FILE_TYPE_DISK)
    {
        CloseHandle(File);
        Print(STD_ERROR_HANDLE, IDS_NOT_FOUND, ShownName(Entry->Path));
        return FIND_NOT_FOUND;
    }
    if (!Options->Count)
        Print(STD_OUTPUT_HANDLE, IDS_HEADER, ShownName(Entry->Path));
    Selected = SearchStream(Options, File, NoMemory);
    CloseHandle(File);
    if (Options->Count)
        Print(STD_OUTPUT_HANDLE, IDS_HEADER_COUNT, ShownName(Entry->Path), Selected);
    return Selected ? FIND_FOUND : FIND_NOT_FOUND;
}

static int
Search(PFIND_OPTIONS Options, PFIND_ENTRY Entries, ULONG EntryCount, BOOL AnyPath)
{
    BOOL SkippedOffline = FALSE, NoMemory = FALSE;
    int Result = FIND_NOT_FOUND;
    ULONG Index;

    if (Options->Seen & FIND_SEEN_HELP)
    {
        Print(STD_OUTPUT_HANDLE, IDS_HELP);
        return FIND_FOUND;
    }
    if (!Options->String)
    {
        Print(STD_ERROR_HANDLE, IDS_FORMAT);
        return FIND_FAILED;
    }
    if (Options->IgnoreCase)
        CharUpperBuffW(Options->String, (DWORD)Options->StringLength);
    if (!AnyPath)
    {
        ULONG Selected = SearchStream(Options, GetStdHandle(STD_INPUT_HANDLE), &NoMemory);

        if (Options->Count && !NoMemory)
        {
            int Length = _snwprintf(Message, ARRAYSIZE(Message) - 1, L"%lu\r\n", Selected);

            assert(Length > 0);
            WriteText(STD_OUTPUT_HANDLE, Message, (size_t)Length);
        }
        Result = Selected ? FIND_FOUND : FIND_NOT_FOUND;
    }
    for (Index = 0; Index < EntryCount && !NoMemory; ++Index)
    {
        if (SearchEntry(Options, &Entries[Index], &SkippedOffline, &NoMemory) == FIND_FOUND)
            Result = FIND_FOUND;
    }
    if (SkippedOffline)
        Print(STD_ERROR_HANDLE, IDS_OFFLINE_SKIPPED);
    if (NoMemory)
    {
        Print(STD_ERROR_HANDLE, IDS_NO_MEMORY);
        Result = FIND_FAILED;
    }
    return Result;
}

static int
Run(VOID)
{
    PCWSTR CommandLine = SkipProgramName(GetCommandLineW());
    FIND_OPTIONS Options = { 0 };
    PFIND_ENTRY Entries = NULL;
    ULONG WordCount, Index, EntryCount = 0, EntryCapacity = 0;
    BOOL Unclosed, NoMemory = FALSE, AnyPath = FALSE;
    PFIND_WORD Words;
    int Result = FIND_NOT_FOUND;

    Words = malloc((wcslen(CommandLine) + 1) * sizeof(*Words));
    if (!Words)
    {
        Print(STD_ERROR_HANDLE, IDS_NO_MEMORY);
        return FIND_FAILED;
    }
    WordCount = SplitWords(CommandLine, Words, &Unclosed);
    if (Unclosed)
    {
        Print(STD_ERROR_HANDLE, IDS_FORMAT);
        free(Words);
        return FIND_FAILED;
    }
    for (Index = 0; Index < WordCount; ++Index)
    {
        if (Words[Index].Kind == FindWordSwitch && !ParseSwitch(&Words[Index], &Options))
        {
            Print(STD_ERROR_HANDLE, IDS_INVALID_SWITCH);
            free(Words);
            return FIND_FAILED;
        }
    }
    Options.Invert = (Options.Seen & FIND_SEEN_INVERT) != 0;
    Options.Count = (Options.Seen & FIND_SEEN_COUNT) != 0;
    Options.Numbers = (Options.Seen & FIND_SEEN_NUMBERS) != 0;
    Options.IgnoreCase = (Options.Seen & FIND_SEEN_IGNORE_CASE) != 0;
    Options.Offline = (Options.Seen & (FIND_SEEN_OFF | FIND_SEEN_OFFLINE)) != 0;

    for (Index = 0; Index < WordCount && !NoMemory && Result != FIND_FAILED; ++Index)
    {
        PFIND_WORD Word = &Words[Index];
        PWSTR Path;

        if (Word->Kind == FindWordSwitch)
            continue;
        if (Word->Kind == FindWordQuoted && !Options.String && IsWholeString(Word))
        {
            Options.String = StringValue(Word, &Options.StringLength);
            NoMemory = !Options.String;
            continue;
        }
        AnyPath = TRUE;
        Path = PathValue(Word);
        if (!Path)
        {
            NoMemory = TRUE;
        }
        else if (!HasWildcard(Path))
        {
            if (!AddEntry(&Entries, &EntryCount, &EntryCapacity, Path, FALSE, 0))
            {
                free(Path);
                NoMemory = TRUE;
            }
        }
        else
        {
            if (ExpandPattern(Path, &Entries, &EntryCount, &EntryCapacity, &NoMemory) == FIND_FAILED)
                Result = FIND_FAILED;
            free(Path);
        }
    }
    free(Words);

    if (NoMemory)
    {
        Print(STD_ERROR_HANDLE, IDS_NO_MEMORY);
        Result = FIND_FAILED;
    }
    else if (Result != FIND_FAILED)
    {
        Result = Search(&Options, Entries, EntryCount, AnyPath);
    }

    for (Index = 0; Index < EntryCount; ++Index)
        free(Entries[Index].Path);
    free(Entries);
    free(Options.String);
    return Result;
}

int
wmain(int argc, WCHAR *argv[])
{
    int Result;

    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    StdOut = GetStdHandle(STD_OUTPUT_HANDLE);
    StdOutConsole = IsConsole(StdOut);
    Result = Run();
    FlushOutput();
    free(Line.Bytes);
    free(Line.Text);
    free(Folded);
    return Result;
}
