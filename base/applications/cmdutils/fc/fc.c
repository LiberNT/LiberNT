/*
 * PROJECT:     LiberNT File Compare Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Compare two files or sets of files and show where they differ
 * COPYRIGHT:   Copyright 2026 LiberNT
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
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

#include "resource.h"

#define FC_PATH_LENGTH 32768
#define FC_FORMAT_LENGTH 4096
#define FC_MESSAGE_LENGTH (2 * FC_PATH_LENGTH + FC_FORMAT_LENGTH)
#define FC_READ_SIZE 65536
#define FC_LINE_LIMIT 127
#define FC_TAB_WIDTH 8
#define FC_DEFAULT_BUFFER 100
#define FC_DEFAULT_MATCH 2

#define FC_SAME 0x0
#define FC_DIFFERENT 0x1
#define FC_FAILED 0x2
#define FC_SKIPPED 0x4
#define FC_ERROR (-1)

#define FC_SEEN_A 0x0001
#define FC_SEEN_B 0x0002
#define FC_SEEN_C 0x0004
#define FC_SEEN_L 0x0008
#define FC_SEEN_N 0x0010
#define FC_SEEN_T 0x0020
#define FC_SEEN_U 0x0040
#define FC_SEEN_W 0x0080
#define FC_SEEN_OFF 0x0100
#define FC_SEEN_OFFLINE 0x0200
#define FC_SEEN_HELP 0x0400
#define FC_SEEN_LB 0x0800

typedef enum _FC_WORD_KIND
{
    FcWordPlain,
    FcWordSwitch,
    FcWordQuotedSwitch
} FC_WORD_KIND;

typedef struct _FC_WORD
{
    FC_WORD_KIND Kind;
    PWSTR Value;
} FC_WORD, *PFC_WORD;

typedef struct _FC_SWITCH
{
    PCWSTR Name;
    ULONG Seen;
} FC_SWITCH;

typedef struct _FC_OPTIONS
{
    ULONG Seen;
    LONG Buffer;
    LONG Match;
    PCWSTR Other;
    PCWSTR Names[2];
} FC_OPTIONS, *PFC_OPTIONS;

typedef struct _FC_LINE
{
    ULONG Number;
    PWSTR Text;
    PWSTR Key;
} FC_LINE, *PFC_LINE;

typedef struct _FC_FILE
{
    HANDLE Handle;
    PCWSTR Shown;
    BOOL Unicode;
    BOOL Ended;
    BOOL Failed;
    BOOL Pushed;
    WCHAR PushedCharacter;
    DWORD Used;
    DWORD Filled;
    ULONG Number;
    PFC_LINE *Lines;
    ULONG Count;
    BYTE Buffer[FC_READ_SIZE];
} FC_FILE, *PFC_FILE;

static const FC_SWITCH Switches[] =
{
    { L"/A", FC_SEEN_A }, { L"/B", FC_SEEN_B }, { L"/C", FC_SEEN_C }, { L"/L", FC_SEEN_L },
    { L"/N", FC_SEEN_N }, { L"/T", FC_SEEN_T }, { L"/U", FC_SEEN_U }, { L"/W", FC_SEEN_W },
    { L"/OFF", FC_SEEN_OFF }, { L"/OFFLINE", FC_SEEN_OFFLINE }, { L"/?", FC_SEEN_HELP },
};

static const PCWSTR BinaryExtensions[] = { L".EXE", L".COM", L".SYS", L".OBJ", L".LIB", L".BIN" };

static WCHAR Format[FC_FORMAT_LENGTH];
static WCHAR Message[FC_MESSAGE_LENGTH];
static CHAR Bytes[3 * FC_MESSAGE_LENGTH];
static WCHAR Path1[FC_PATH_LENGTH];
static WCHAR Shown1[FC_PATH_LENGTH];
static WCHAR Shown2[FC_PATH_LENGTH];
static WCHAR Upper1[FC_PATH_LENGTH];
static WCHAR Upper2[FC_PATH_LENGTH];
static WCHAR Raw[FC_LINE_LIMIT + 1];
static WCHAR OemTable[256];
static BOOL OemDoubleByte;
static FC_FILE Files[2];

static VOID
WriteText(DWORD StdHandle, PCWSTR Text, size_t Length)
{
    HANDLE Handle = GetStdHandle(StdHandle);
    const CHAR *Next = Bytes;
    DWORD Mode, Written;
    int Size;

    assert(Length <= FC_MESSAGE_LENGTH);
    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Length)
        return;
    if (GetConsoleMode(Handle, &Mode))
    {
        WriteConsoleW(Handle, Text, (DWORD)Length, &Written, NULL);
        return;
    }
    Size = WideCharToMultiByte(CP_ACP, 0, Text, (int)Length, Bytes, sizeof(Bytes), NULL, NULL);
    while (Size > 0)
    {
        if (!WriteFile(Handle, Next, (DWORD)Size, &Written, NULL) || !Written)
            return;
        assert(Written <= (DWORD)Size);
        Next += Written;
        Size -= (int)Written;
    }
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

static VOID
PrintFormatted(PCWSTR Text, ...)
{
    va_list Arguments;
    int Length;

    va_start(Arguments, Text);
    Length = _vsnwprintf(Message, ARRAYSIZE(Message) - 1, Text, Arguments);
    va_end(Arguments);
    if (Length < 0)
        Length = ARRAYSIZE(Message) - 1;
    Message[Length] = UNICODE_NULL;
    WriteText(STD_OUTPUT_HANDLE, Message, (size_t)Length);
}

static BOOL
IsBlank(WCHAR Character)
{
    return Character == L' ' || Character == L'\t';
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
Append(PWSTR Target, size_t *Used, PCWSTR Text, size_t Length)
{
    if (*Used + Length >= FC_PATH_LENGTH)
        return FALSE;
    memcpy(Target + *Used, Text, Length * sizeof(WCHAR));
    *Used += Length;
    Target[*Used] = UNICODE_NULL;
    return TRUE;
}

static BOOL
CopyUpper(PWSTR Target, PCWSTR Text, size_t Length)
{
    size_t Used = 0;

    if (!Append(Target, &Used, Text, Length))
        return FALSE;
    if (Length)
        CharUpperBuffW(Target, (DWORD)Length);
    return TRUE;
}

/* A star takes the rest of the matching part of the found name; what follows it is dropped. */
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

static PWSTR
WordValue(PCWSTR Start, size_t Length)
{
    PWSTR Value = malloc((Length + 1) * sizeof(WCHAR));
    size_t Index, Used = 0;

    if (!Value)
        return NULL;
    for (Index = 0; Index < Length; ++Index)
    {
        if (Start[Index] != L'"')
            Value[Used++] = Start[Index];
    }
    Value[Used] = UNICODE_NULL;
    return Value;
}

/* Blanks outside quotes split words and quotes are dropped; an unclosed quote sets Unclosed. */
static ULONG
SplitWords(PCWSTR Line, PFC_WORD Words, PBOOL Unclosed, PBOOL NoMemory)
{
    ULONG Count = 0;
    BOOL Quoted = FALSE;

    while (*Line)
    {
        PCWSTR Start;

        while (IsBlank(*Line))
            ++Line;
        if (!*Line)
            break;
        Start = Line;
        while (*Line && (Quoted || !IsBlank(*Line)))
        {
            if (*Line == L'"')
                Quoted = !Quoted;
            ++Line;
        }
        Words[Count].Value = WordValue(Start, (size_t)(Line - Start));
        if (!Words[Count].Value)
        {
            *NoMemory = TRUE;
            break;
        }
        if (*Start == L'/')
            Words[Count].Kind = FcWordSwitch;
        else if (Words[Count].Value[0] == L'/')
            Words[Count].Kind = FcWordQuotedSwitch;
        else
            Words[Count].Kind = FcWordPlain;
        ++Count;
    }
    *Unclosed = Quoted;
    return Count;
}

static BOOL
ParseNumber(PCWSTR Text, PLONG Value)
{
    LONGLONG Number = 0;
    BOOL Negative = FALSE;

    if (*Text == L'+' || *Text == L'-')
        Negative = *Text++ == L'-';
    if (!*Text)
        return FALSE;
    for (; *Text; ++Text)
    {
        if (*Text < L'0' || *Text > L'9')
            return FALSE;
        Number = Number * 10 + (*Text - L'0');
        if (Number > (LONGLONG)LONG_MAX + Negative)
            return FALSE;
    }
    *Value = (LONG)(Negative ? -Number : Number);
    return TRUE;
}

/* Each switch is taken once; one other /word is kept aside and must turn out to be the /nnnn count. */
static BOOL
TakeSwitch(PFC_OPTIONS Options, const FC_WORD *Words, ULONG Count, ULONG *Index)
{
    PCWSTR Text = Words[*Index].Value;
    LONG Value;
    ULONG Switch;

    for (Switch = 0; Switch < ARRAYSIZE(Switches); ++Switch)
    {
        if (!_wcsicmp(Text, Switches[Switch].Name) && !(Options->Seen & Switches[Switch].Seen))
        {
            Options->Seen |= Switches[Switch].Seen;
            return TRUE;
        }
    }
    if (!(Options->Seen & FC_SEEN_LB) && !_wcsnicmp(Text, L"/LB", 3))
    {
        if (!Text[3])
        {
            Options->Seen |= FC_SEEN_LB;
            if (*Index + 1 < Count && Words[*Index + 1].Kind == FcWordPlain &&
                ParseNumber(Words[*Index + 1].Value, &Value))
            {
                Options->Buffer = Value;
                ++*Index;
            }
            return TRUE;
        }
        if (ParseNumber(Text + 3, &Value))
        {
            Options->Seen |= FC_SEEN_LB;
            Options->Buffer = Value;
            return TRUE;
        }
    }
    if (Options->Other)
        return FALSE;
    Options->Other = Text;
    return TRUE;
}

static VOID
ParseWords(PFC_OPTIONS Options, const FC_WORD *Words, ULONG Count)
{
    ULONG Index, Names = 0;
    BOOL Taken;

    for (Index = 0; Index < Count; ++Index)
    {
        if (Words[Index].Kind == FcWordSwitch)
        {
            Taken = TakeSwitch(Options, Words, Count, &Index);
        }
        else if (Words[Index].Kind == FcWordPlain && Names < ARRAYSIZE(Options->Names))
        {
            Options->Names[Names++] = Words[Index].Value;
            Taken = TRUE;
        }
        else
        {
            Taken = FALSE;
        }
        if (!Taken)
        {
            Print(STD_ERROR_HANDLE, IDS_INVALID_SWITCH);
            return;
        }
    }
}

static BOOL
IsBinaryName(PCWSTR Name)
{
    PCWSTR Dot = wcsrchr(Name, L'.');
    ULONG Index;

    if (!Dot)
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(BinaryExtensions); ++Index)
    {
        if (!_wcsicmp(Dot, BinaryExtensions[Index]))
            return TRUE;
    }
    return FALSE;
}

static BOOL
Fill(PFC_FILE File)
{
    DWORD Read = 0;

    assert(File->Used == File->Filled);
    File->Used = 0;
    File->Filled = 0;
    if (File->Ended)
        return FALSE;
    if (!ReadFile(File->Handle, File->Buffer, sizeof(File->Buffer), &Read, NULL))
    {
        if (GetLastError() != ERROR_HANDLE_EOF)
            File->Failed = TRUE;
        Read = 0;
    }
    if (!Read)
    {
        File->Ended = TRUE;
        return FALSE;
    }
    File->Filled = Read;
    return TRUE;
}

static BOOL
NextByte(PFC_FILE File, PBYTE Byte)
{
    if (File->Used == File->Filled && !Fill(File))
        return FALSE;
    *Byte = File->Buffer[File->Used++];
    return TRUE;
}

static VOID
LoadOemTable(VOID)
{
    CPINFO Info;
    ULONG Index;

    OemDoubleByte = GetCPInfo(CP_OEMCP, &Info) && Info.MaxCharSize > 1;
    for (Index = 0; Index < ARRAYSIZE(OemTable); ++Index)
    {
        CHAR Byte = (CHAR)Index;

        if (MultiByteToWideChar(CP_OEMCP, 0, &Byte, 1, &OemTable[Index], 1) != 1)
            OemTable[Index] = (WCHAR)Index;
    }
}

static BOOL
NextCharacter(PFC_FILE File, PWCHAR Character)
{
    BYTE Low, High;
    CHAR Pair[2];

    if (File->Pushed)
    {
        File->Pushed = FALSE;
        *Character = File->PushedCharacter;
        return TRUE;
    }
    if (!NextByte(File, &Low))
        return FALSE;
    if (File->Unicode)
    {
        if (!NextByte(File, &High))
        {
            *Character = UNICODE_NULL;
            return !File->Failed;
        }
        *Character = (WCHAR)(Low | (High << 8));
        return TRUE;
    }
    *Character = OemTable[Low];
    if (!OemDoubleByte || !IsDBCSLeadByteEx(CP_OEMCP, Low) || !NextByte(File, &High))
        return TRUE;
    /* FIXME: the piece length of lines in double-byte OEM code pages was not measured; a pair counts as one column */
    Pair[0] = (CHAR)Low;
    Pair[1] = (CHAR)High;
    if (MultiByteToWideChar(CP_OEMCP, 0, Pair, 2, Character, 1) != 1)
        *Character = OemTable[Low];
    return TRUE;
}

static VOID
PushBack(PFC_FILE File, WCHAR Character)
{
    assert(!File->Pushed);
    File->Pushed = TRUE;
    File->PushedCharacter = Character;
}

/* LF, NUL, or a CR before either, ends a line and takes no column; a line is cut after FC_LINE_LIMIT columns, less a CR in the last one. */
static BOOL
ReadPiece(PFC_OPTIONS Options, PFC_FILE File, size_t *Length)
{
    WCHAR Character, Next;
    size_t Used = 0;
    BOOL Any = FALSE;

    while (Used < FC_LINE_LIMIT && NextCharacter(File, &Character))
    {
        if (!Any && !File->Number && File->Unicode && Character == 0xFEFF)
        {
            Any = TRUE;
            continue;
        }
        Any = TRUE;
        if (Character == L'\n' || Character == UNICODE_NULL)
            break;
        if (Character == L'\r')
        {
            if (!NextCharacter(File, &Next) || Next == L'\n' || Next == UNICODE_NULL)
                break;
            PushBack(File, Next);
        }
        if (Character == L'\t' && !(Options->Seen & FC_SEEN_T))
        {
            do
            {
                Raw[Used++] = L' ';
            } while ((Used % FC_TAB_WIDTH) && Used < FC_LINE_LIMIT);
            continue;
        }
        Raw[Used++] = Character;
    }
    assert(Used <= FC_LINE_LIMIT);
    if (!Any)
        return FALSE;
    if (Used == FC_LINE_LIMIT && Raw[Used - 1] == L'\r')
        --Used;
    Raw[Used] = UNICODE_NULL;
    *Length = Used;
    return TRUE;
}

static PWSTR
Duplicate(PCWSTR Text, size_t Length)
{
    PWSTR Copy = malloc((Length + 1) * sizeof(WCHAR));

    if (!Copy)
        return NULL;
    memcpy(Copy, Text, Length * sizeof(WCHAR));
    Copy[Length] = UNICODE_NULL;
    return Copy;
}

static BOOL
IsTextSpace(WCHAR Character)
{
    WORD Type;

    if (Character < 0x80)
        return Character == L' ' || (Character >= L'\t' && Character <= L'\r');
    if (Character == 0x180E)
        return TRUE;
    return Character != 0x0085 &&
           GetStringTypeW(CT_CTYPE1, &Character, 1, &Type) && (Type & C1_SPACE);
}

static size_t
Compress(PCWSTR Text, PWSTR Key)
{
    size_t Used = 0;
    WCHAR Space = UNICODE_NULL;

    for (; *Text; ++Text)
    {
        if (IsTextSpace(*Text))
        {
            Space = *Text;
            continue;
        }
        if (Used && Space)
            Key[Used++] = Space;
        Key[Used++] = *Text;
        Space = UNICODE_NULL;
    }
    Key[Used] = UNICODE_NULL;
    return Used;
}

static VOID
FreeLine(PFC_LINE Line)
{
    if (!Line)
        return;
    if (Line->Key != Line->Text)
        free(Line->Key);
    free(Line->Text);
    free(Line);
}

static PFC_LINE
ReadLine(PFC_OPTIONS Options, PFC_FILE File, PBOOL NoMemory, PULONG Remaining)
{
    PFC_LINE Line;
    WCHAR Key[FC_LINE_LIMIT + 1];
    size_t Length, KeyLength = 0;
    BOOL IgnoreWhitespace = (Options->Seen & FC_SEEN_W) != 0;

    do
    {
        if (!*Remaining || !ReadPiece(Options, File, &Length))
            return NULL;
        --*Remaining;
        ++File->Number;
        if (IgnoreWhitespace)
            KeyLength = Compress(Raw, Key);
    } while (IgnoreWhitespace && !KeyLength);
    Line = calloc(1, sizeof(*Line));
    if (!Line)
    {
        *NoMemory = TRUE;
        return NULL;
    }
    Line->Number = File->Number;
    Line->Text = Duplicate(Raw, Length);
    Line->Key = Line->Text;
    if (Line->Text && IgnoreWhitespace)
        Line->Key = Duplicate(Key, KeyLength);
    else if (Line->Text && (Options->Seen & FC_SEEN_C))
        Line->Key = Duplicate(Line->Text, wcslen(Line->Text));
    if (!Line->Text || !Line->Key)
    {
        FreeLine(Line);
        *NoMemory = TRUE;
        return NULL;
    }
    if ((Options->Seen & FC_SEEN_C) && *Line->Key)
        CharUpperBuffW(Line->Key, (DWORD)wcslen(Line->Key));
    return Line;
}

static BOOL
FillLines(PFC_OPTIONS Options, PFC_FILE File, PBOOL NoMemory)
{
    ULONG Remaining = (ULONG)Options->Buffer - File->Count;

    while (Remaining)
    {
        PFC_LINE Line = ReadLine(Options, File, NoMemory, &Remaining);

        if (!Line)
            return !*NoMemory;
        File->Lines[File->Count++] = Line;
    }
    return TRUE;
}

static VOID
DropLines(PFC_FILE File, ULONG Count)
{
    ULONG Index;

    assert(Count <= File->Count);
    if (!Count)
        return;
    assert(File->Lines);
    for (Index = 0; Index < Count; ++Index)
        FreeLine(File->Lines[Index]);
    File->Count -= Count;
    memmove(File->Lines, File->Lines + Count, File->Count * sizeof(PFC_LINE));
}

static BOOL
SameLine(const FC_LINE *Line1, const FC_LINE *Line2)
{
    return !wcscmp(Line1->Key, Line2->Key);
}

static VOID
ShowLine(PFC_OPTIONS Options, const FC_LINE *Line)
{
    if (Options->Seen & FC_SEEN_N)
        PrintFormatted(L"%5lu:  %ls\r\n", Line->Number, Line->Text);
    else
        PrintFormatted(L"%ls\r\n", Line->Text);
}

static VOID
ShowLines(PFC_OPTIONS Options, const FC_FILE *File, ULONG Count)
{
    ULONG Index;

    assert(Count <= File->Count);
    Print(STD_OUTPUT_HANDLE, IDS_CAPTION, File->Shown);
    if (!(Options->Seen & FC_SEEN_A) || Count <= 3)
    {
        for (Index = 0; Index < Count; ++Index)
            ShowLine(Options, File->Lines[Index]);
        return;
    }
    ShowLine(Options, File->Lines[0]);
    Print(STD_OUTPUT_HANDLE, IDS_DOTS);
    ShowLine(Options, File->Lines[Count - 1]);
}

static VOID
ShowBlock(PFC_OPTIONS Options, ULONG Count1, ULONG Count2)
{
    ShowLines(Options, &Files[0], Count1);
    ShowLines(Options, &Files[1], Count2);
    Print(STD_OUTPUT_HANDLE, IDS_BLOCK_END);
}

/* A run cut short by the end of either buffer still counts; a count of zero or below never matches. */
static BOOL
IsResync(PFC_OPTIONS Options, ULONG Index1, ULONG Index2)
{
    LONG Step;

    for (Step = 0; Step < Options->Match; ++Step)
    {
        if (Index1 + (ULONG)Step >= Files[0].Count || Index2 + (ULONG)Step >= Files[1].Count)
            break;
        if (!SameLine(Files[0].Lines[Index1 + (ULONG)Step], Files[1].Lines[Index2 + (ULONG)Step]))
            return FALSE;
    }
    return Step > 0;
}

/* Tries the pairs ring by ring, the farther line of the first file first. */
static BOOL
FindResync(PFC_OPTIONS Options, PULONG Index1, PULONG Index2)
{
    ULONG Ring, Step, Last = max(Files[0].Count, Files[1].Count);

    for (Ring = 1; Ring < Last; ++Ring)
    {
        for (Step = 1; Step < Ring; ++Step)
        {
            if (IsResync(Options, Ring, Step))
            {
                *Index1 = Ring;
                *Index2 = Step;
                return TRUE;
            }
            if (IsResync(Options, Step, Ring))
            {
                *Index1 = Step;
                *Index2 = Ring;
                return TRUE;
            }
        }
        if (IsResync(Options, Ring, Ring))
        {
            *Index1 = *Index2 = Ring;
            return TRUE;
        }
    }
    return FALSE;
}

static int
CompareText(PFC_OPTIONS Options)
{
    BOOL Different = FALSE, NoMemory = FALSE;
    BOOL IgnoreWhitespace = (Options->Seen & FC_SEEN_W) != 0;
    ULONG Matched, Index1, Index2;

    for (;;)
    {
        if (!FillLines(Options, &Files[0], &NoMemory) || !FillLines(Options, &Files[1], &NoMemory))
            break;
        if (!Files[0].Count && !Files[1].Count)
            break;
        for (Matched = 0; Matched < Files[0].Count && Matched < Files[1].Count; ++Matched)
        {
            if (!SameLine(Files[0].Lines[Matched], Files[1].Lines[Matched]))
                break;
        }
        if (Matched && (Matched == Files[0].Count || Matched == Files[1].Count))
        {
            DropLines(&Files[0], Matched);
            DropLines(&Files[1], Matched);
            if (!IgnoreWhitespace || (!Files[0].Count && !Files[1].Count))
                continue;
            Matched = 0;
        }
        Different = TRUE;
        if (Matched)
        {
            DropLines(&Files[0], Matched - 1);
            DropLines(&Files[1], Matched - 1);
        }
        if ((Matched || IgnoreWhitespace) &&
            (!FillLines(Options, &Files[0], &NoMemory) || !FillLines(Options, &Files[1], &NoMemory)))
        {
            break;
        }
        if (FindResync(Options, &Index1, &Index2))
        {
            ShowBlock(Options, Index1 + 1, Index2 + 1);
            DropLines(&Files[0], Index1);
            DropLines(&Files[1], Index2);
            continue;
        }
        if (Files[0].Count == (ULONG)Options->Buffer || Files[1].Count == (ULONG)Options->Buffer)
            Print(STD_OUTPUT_HANDLE, IDS_RESYNC_FAILED);
        ShowBlock(Options, Files[0].Count, Files[1].Count);
        break;
    }
    if (NoMemory)
    {
        Print(STD_ERROR_HANDLE, IDS_OUT_OF_MEMORY);
        return FC_ERROR;
    }
    if (Files[0].Failed || Files[1].Failed)
    {
        /* FIXME: the message Windows 11 prints for a read failure after the open was not observed */
        Print(STD_ERROR_HANDLE, IDS_CANT_READ, Files[Files[0].Failed ? 0 : 1].Shown);
        return FC_FAILED;
    }
    if (Different)
        return FC_DIFFERENT;
    Print(STD_OUTPUT_HANDLE, IDS_NO_DIFFERENCES);
    return FC_SAME;
}

static int
CompareBytes(VOID)
{
    LARGE_INTEGER Size1, Size2;
    ULONGLONG Offset = 0;
    BOOL Different = FALSE;

    if (!GetFileSizeEx(Files[0].Handle, &Size1) || !GetFileSizeEx(Files[1].Handle, &Size2))
    {
        Print(STD_ERROR_HANDLE, IDS_CANT_READ, Files[0].Shown);
        return FC_FAILED;
    }
    for (;;)
    {
        BYTE Byte1, Byte2;
        BOOL More1 = NextByte(&Files[0], &Byte1), More2 = NextByte(&Files[1], &Byte2);

        if (!More1 || !More2)
            break;
        if (Byte1 != Byte2)
        {
            Different = TRUE;
            /* FIXME: how Windows 11 writes offsets past 4 GB was not observed; they get more digits here */
            PrintFormatted(L"%08I64X: %02X %02X\r\n", Offset, Byte1, Byte2);
        }
        ++Offset;
    }
    if (Files[0].Failed || Files[1].Failed)
    {
        /* FIXME: the message Windows 11 prints for a read failure after the open was not observed */
        Print(STD_ERROR_HANDLE, IDS_CANT_READ, Files[Files[0].Failed ? 0 : 1].Shown);
        return FC_FAILED;
    }
    if (Size1.QuadPart != Size2.QuadPart)
    {
        BOOL FirstLonger = Size1.QuadPart > Size2.QuadPart;

        Print(STD_OUTPUT_HANDLE, IDS_LONGER, Files[FirstLonger ? 0 : 1].Shown, Files[FirstLonger ? 1 : 0].Shown);
        return FC_DIFFERENT;
    }
    if (Different)
        return FC_DIFFERENT;
    Print(STD_OUTPUT_HANDLE, IDS_NO_DIFFERENCES);
    return FC_SAME;
}

static VOID
CloseFiles(VOID)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Files); ++Index)
    {
        DropLines(&Files[Index], Files[Index].Count);
        free(Files[Index].Lines);
        Files[Index].Lines = NULL;
        if (Files[Index].Handle != INVALID_HANDLE_VALUE)
            CloseHandle(Files[Index].Handle);
        Files[Index].Handle = INVALID_HANDLE_VALUE;
    }
}

static BOOL
OpenSide(PFC_FILE File, PCWSTR Path, PCWSTR Shown, BOOL Unicode)
{
    File->Handle = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                               FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    File->Shown = Shown;
    File->Unicode = Unicode;
    File->Ended = FALSE;
    File->Failed = FALSE;
    File->Pushed = FALSE;
    File->Used = 0;
    File->Filled = 0;
    File->Number = 0;
    File->Count = 0;
    if (File->Handle != INVALID_HANDLE_VALUE && GetFileType(File->Handle) == FILE_TYPE_DISK)
        return TRUE;
    if (File->Handle != INVALID_HANDLE_VALUE)
        CloseHandle(File->Handle);
    File->Handle = INVALID_HANDLE_VALUE;
    Print(STD_ERROR_HANDLE, IDS_CANT_OPEN, Shown);
    return FALSE;
}

static int
CompareOpened(PFC_OPTIONS Options, BOOL Binary)
{
    ULONG Index;

    if (Binary)
        return CompareBytes();
    if ((ULONG)Options->Buffer > MAXLONG / sizeof(PFC_LINE))
    {
        Print(STD_ERROR_HANDLE, IDS_OUT_OF_MEMORY);
        return FC_ERROR;
    }
    for (Index = 0; Index < ARRAYSIZE(Files); ++Index)
    {
        Files[Index].Lines = malloc(max((ULONG)Options->Buffer, 1) * sizeof(PFC_LINE));
        if (!Files[Index].Lines)
        {
            Print(STD_ERROR_HANDLE, IDS_OUT_OF_MEMORY);
            return FC_ERROR;
        }
    }
    return CompareText(Options);
}

/* The name shown and searched for the second file: its typed text in upper case, wildcards filled from Found. */
static BOOL
SecondName(PCWSTR Found)
{
    size_t Used = 0, Prefix;

    if (!HasWildcard(Upper2))
        return Append(Shown2, &Used, Upper2, wcslen(Upper2));
    Prefix = FolderLength(Upper2);
    return Append(Shown2, &Used, Upper2, Prefix) && ExpandName(Shown2, Used, Upper2 + Prefix, Found);
}

static int
ComparePair(PFC_OPTIONS Options, const WIN32_FIND_DATAW *First, size_t Prefix1)
{
    WIN32_FIND_DATAW Second;
    HANDLE Find;
    size_t Used = 0;
    BOOL Binary, Unicode;
    int Result;

    if (!SecondName(First->cFileName))
    {
        Print(STD_ERROR_HANDLE, IDS_CANT_EXPAND, First->cFileName, Upper2 + FolderLength(Upper2));
        return FC_ERROR;
    }
    if (!Append(Path1, &Used, Options->Names[0], Prefix1) || !Append(Path1, &Used, First->cFileName, wcslen(First->cFileName)))
        return FC_FAILED;
    Used = 0;
    if (!Append(Shown1, &Used, Upper1, Prefix1) || !Append(Shown1, &Used, First->cFileName, wcslen(First->cFileName)))
        return FC_FAILED;
    Print(STD_OUTPUT_HANDLE, IDS_COMPARING, Shown1, Shown2);
    Find = FindFirstFileW(Shown2, &Second);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);
    if (Find == INVALID_HANDLE_VALUE || (Second.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
    {
        Print(STD_ERROR_HANDLE, IDS_CANT_OPEN, Shown2);
        return FC_FAILED;
    }
    if (((First->dwFileAttributes | Second.dwFileAttributes) & FILE_ATTRIBUTE_OFFLINE) &&
        !(Options->Seen & (FC_SEEN_OFF | FC_SEEN_OFFLINE)))
    {
        return FC_SKIPPED;
    }
    Binary = (Options->Seen & FC_SEEN_B) || IsBinaryName(First->cFileName);
    Unicode = !Binary && (Options->Seen & FC_SEEN_U);
    if (!OpenSide(&Files[0], Path1, Shown1, Unicode) || !OpenSide(&Files[1], Shown2, Shown2, Unicode))
    {
        CloseFiles();
        return FC_FAILED;
    }
    Result = CompareOpened(Options, Binary);
    CloseFiles();
    return Result;
}

/* A device such as NUL is found by name but is not a file to compare. */
static BOOL
IsDevice(PCWSTR Path)
{
    HANDLE Handle = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    BOOL Device;

    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Device = GetFileType(Handle) != FILE_TYPE_DISK;
    CloseHandle(Handle);
    return Device;
}

static int
CompareSets(PFC_OPTIONS Options)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    size_t Prefix1 = FolderLength(Options->Names[0]);
    BOOL Found = FALSE;
    DWORD Error;
    int Result = FC_SAME;

    if (!CopyUpper(Upper1, Options->Names[0], wcslen(Options->Names[0])) ||
        !CopyUpper(Upper2, Options->Names[1], wcslen(Options->Names[1])))
    {
        Print(STD_ERROR_HANDLE, IDS_OUT_OF_MEMORY);
        return FC_ERROR;
    }
    Find = INVALID_HANDLE_VALUE;
    if (HasWildcard(Options->Names[0]) || !IsDevice(Options->Names[0]))
        Find = FindFirstFileW(Options->Names[0], &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            int Pair;

            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            Found = TRUE;
            Pair = ComparePair(Options, &Data, Prefix1);
            if (Pair == FC_ERROR)
            {
                FindClose(Find);
                return FC_ERROR;
            }
            Result |= Pair;
        } while (FindNextFileW(Find, &Data));
        Error = GetLastError();
        FindClose(Find);
        /* FIXME: an enumeration that fails part way is reported by the exit code only, with no message */
        if (Error != ERROR_NO_MORE_FILES)
            Result |= FC_FAILED;
    }
    if (!Found)
    {
        Print(STD_ERROR_HANDLE, IDS_CANT_OPEN, Upper1);
        Result |= FC_FAILED;
    }
    return Result;
}

static int
Run(PFC_OPTIONS Options)
{
    int Result;

    if (Options->Seen & FC_SEEN_HELP)
    {
        Print(STD_OUTPUT_HANDLE, IDS_HELP);
        return FC_ERROR;
    }
    if ((Options->Seen & FC_SEEN_B) && (Options->Seen & (FC_SEEN_L | FC_SEEN_N)))
    {
        Print(STD_ERROR_HANDLE, IDS_INCOMPATIBLE);
        return FC_ERROR;
    }
    if (!Options->Names[1])
    {
        Print(STD_ERROR_HANDLE, IDS_INSUFFICIENT);
        return FC_ERROR;
    }
    if (Options->Other && !ParseNumber(Options->Other + 1, &Options->Match))
        Print(STD_ERROR_HANDLE, IDS_INVALID_SWITCH);
    Result = CompareSets(Options);
    if (Result != FC_ERROR && (Result & FC_SKIPPED))
        Print(STD_ERROR_HANDLE, IDS_OFFLINE_SKIPPED);
    return Result;
}

int
wmain(int argc, WCHAR *argv[])
{
    FC_OPTIONS Options = { 0, FC_DEFAULT_BUFFER, FC_DEFAULT_MATCH, NULL, { NULL, NULL } };
    PCWSTR Line = SkipProgramName(GetCommandLineW());
    PFC_WORD Words;
    ULONG Count, Index;
    BOOL NoMemory = FALSE, Unclosed = FALSE;
    int Result;

    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);
    Files[0].Handle = Files[1].Handle = INVALID_HANDLE_VALUE;
    Words = calloc(wcslen(Line) / 2 + 1, sizeof(*Words));
    if (!Words)
    {
        Print(STD_ERROR_HANDLE, IDS_OUT_OF_MEMORY);
        return FC_ERROR;
    }
    LoadOemTable();
    Count = SplitWords(Line, Words, &Unclosed, &NoMemory);
    if (NoMemory)
    {
        Print(STD_ERROR_HANDLE, IDS_OUT_OF_MEMORY);
        Result = FC_ERROR;
    }
    else if (Unclosed)
    {
        Result = FC_ERROR;
    }
    else
    {
        ParseWords(&Options, Words, Count);
        Result = Run(&Options);
    }
    for (Index = 0; Index < Count; ++Index)
        free(Words[Index].Value);
    free(Words);
    return Result;
}
