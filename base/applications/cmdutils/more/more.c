/*
 * PROJECT:     LiberNT More Command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Show text one screen at a time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <errno.h>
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
#include <winreg.h>
#include <winuser.h>

#include "../textinput.h"
#include "resource.h"

#define MORE_READ_SIZE 65536
#define MORE_MESSAGE_LENGTH 4096
#define MORE_PENDING_LENGTH 16384
#define MORE_SPACES 256
#define MORE_DEFAULT_TAB 8

#define MORE_SEEN_E 0x0001
#define MORE_SEEN_C 0x0002
#define MORE_SEEN_P 0x0004
#define MORE_SEEN_S 0x0008
#define MORE_SEEN_HELP 0x0010
#define MORE_SEEN_T 0x0020
#define MORE_SEEN_START 0x0040
#define MORE_SEEN_FILES 0x0080
#define MORE_EXTENDED (MORE_SEEN_C | MORE_SEEN_P | MORE_SEEN_S | MORE_SEEN_T | MORE_SEEN_START | MORE_SEEN_FILES)

#define MORE_SHOWN 0
#define MORE_NEXT_FILE 1
#define MORE_QUIT 2

typedef struct _MORE_OPTIONS
{
    ULONG Seen;
    ULONG TabWidth;
    ULONG Start;
    PWSTR *Files;
    ULONG Count;
    ULONG Capacity;
    PWSTR Invalid;
} MORE_OPTIONS, *PMORE_OPTIONS;

typedef struct _MORE_INPUT
{
    HANDLE Handle;
    BOOL Pipe;
    BOOL PendingBlank;
    BOOL Detected;
    BOOL Unicode;
    BOOL Ended;
    DWORD Used;
    DWORD Filled;
    ULONGLONG Size;
    ULONGLONG Consumed;
    ULONGLONG Shown;
    ULONG Lines;
    BYTE Buffer[MORE_READ_SIZE];
} MORE_INPUT, *PMORE_INPUT;

typedef struct _MORE_SCREEN
{
    HANDLE Out;
    BOOL Console;
    HANDLE Keys;
    BOOL KeysOpened;
    ULONG Rows;
    ULONG Width;
    ULONG Left;
    BOOL NewPage;
    ULONG Skip;
} MORE_SCREEN;

typedef struct _MORE_BUFFER
{
    PVOID Data;
    size_t Size;
} MORE_BUFFER;

static MORE_OPTIONS Options;
static MORE_SCREEN Screen;
static MORE_INPUT Input;
static MORE_BUFFER Bytes, RawLine, Line;
static UINT CodePage;
static WCHAR Format[MORE_MESSAGE_LENGTH];
static WCHAR Message[MORE_MESSAGE_LENGTH];
static WCHAR Pending[MORE_PENDING_LENGTH];
static size_t PendingLength;
static const WCHAR Spaces[MORE_SPACES + 1] =
    L"                                                                                                                "
    L"                                                                                                                "
    L"                                ";

static BOOL
Reserve(MORE_BUFFER *Buffer, size_t Size)
{
    PVOID Data;

    if (Size <= Buffer->Size)
        return TRUE;
    if (Size < 2 * Buffer->Size)
        Size = 2 * Buffer->Size;
    Data = Buffer->Data ? HeapReAlloc(GetProcessHeap(), 0, Buffer->Data, Size) : HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Data)
        return FALSE;
    Buffer->Data = Data;
    Buffer->Size = Size;
    return TRUE;
}

static VOID
WriteBytes(HANDLE Handle, const CHAR *Data, DWORD Size)
{
    DWORD Written;

    while (Size)
    {
        if (!WriteFile(Handle, Data, Size, &Written, NULL) || !Written)
            return;
        assert(Written <= Size);
        Data += Written;
        Size -= Written;
    }
}

static VOID
WriteText(HANDLE Handle, PCWSTR Text, size_t Length)
{
    DWORD Mode, Written;
    int Size;

    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Length)
        return;
    assert(Length <= INT_MAX);
    if (GetConsoleMode(Handle, &Mode))
    {
        while (Length)
        {
            DWORD Chunk = Length > MORE_PENDING_LENGTH ? MORE_PENDING_LENGTH : (DWORD)Length;

            if (!WriteConsoleW(Handle, Text, Chunk, &Written, NULL) || !Written)
                return;
            assert(Written <= Chunk);
            Text += Written;
            Length -= Written;
        }
        return;
    }
    Size = WideCharToMultiByte(CodePage, 0, Text, (int)Length, NULL, 0, NULL, NULL);
    if (Size <= 0 || !Reserve(&Bytes, (size_t)Size))
        return;
    Size = WideCharToMultiByte(CodePage, 0, Text, (int)Length, Bytes.Data, Size, NULL, NULL);
    if (Size > 0)
        WriteBytes(Handle, Bytes.Data, (DWORD)Size);
}

static VOID
Flush(VOID)
{
    WriteText(Screen.Out, Pending, PendingLength);
    PendingLength = 0;
}

static VOID
Show(PCWSTR Text, size_t Length)
{
    if (Screen.Console)
    {
        WriteText(Screen.Out, Text, Length);
        return;
    }
    while (Length)
    {
        size_t Chunk = MORE_PENDING_LENGTH - PendingLength;

        assert(PendingLength < MORE_PENDING_LENGTH);
        if (Chunk > Length)
            Chunk = Length;
        else if (Chunk < Length && IS_SURROGATE_PAIR(Text[Chunk - 1], Text[Chunk]))
            --Chunk;
        wmemcpy(Pending + PendingLength, Text, Chunk);
        PendingLength += Chunk;
        Text += Chunk;
        Length -= Chunk;
        if (Length || PendingLength == MORE_PENDING_LENGTH)
            Flush();
    }
}

static VOID
ShowSpaces(ULONGLONG Count)
{
    while (Count)
    {
        ULONG Chunk = Count > MORE_SPACES ? MORE_SPACES : (ULONG)Count;

        Show(Spaces, Chunk);
        Count -= Chunk;
    }
}

static PCWSTR
LoadText(UINT Id)
{
    if (!LoadStringW(GetModuleHandleW(NULL), Id, Format, ARRAYSIZE(Format)))
        Format[0] = 0;
    return Format;
}

static size_t
FormatMessageText(UINT Id, va_list Arguments)
{
    int Length = _vsnwprintf(Message, ARRAYSIZE(Message) - 1, LoadText(Id), Arguments);

    if (Length < 0)
        Length = ARRAYSIZE(Message) - 1;
    Message[Length] = 0;
    return (size_t)Length;
}

static VOID
Print(DWORD StdHandle, UINT Id, ...)
{
    va_list Arguments;
    size_t Length;

    Flush();
    va_start(Arguments, Id);
    Length = FormatMessageText(Id, Arguments);
    va_end(Arguments);
    WriteText(GetStdHandle(StdHandle), Message, Length);
}

static BOOL
IsBlank(WCHAR Character)
{
    return Character == L' ' || Character == L'\t';
}

static BOOL
ParseNumber(PCWSTR Text, LONG *Value)
{
    PWSTR End;
    long Number;

    if (!((Text[0] >= L'0' && Text[0] <= L'9') ||
          ((Text[0] == L'+' || Text[0] == L'-') && Text[1] >= L'0' && Text[1] <= L'9')))
    {
        return FALSE;
    }
    errno = 0;
    Number = wcstol(Text, &End, 10);
    if (*End || errno == ERANGE)
        return FALSE;
    *Value = Number;
    return TRUE;
}

static PWSTR
CopyText(PCWSTR Text)
{
    size_t Length = wcslen(Text) + 1;
    PWSTR Copy = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));

    if (Copy)
        wmemcpy(Copy, Text, Length);
    return Copy;
}

static BOOL
AddFile(PCWSTR Value)
{
    PWSTR Copy;

    if (Options.Count == Options.Capacity)
    {
        ULONG Capacity = Options.Capacity ? 2 * Options.Capacity : 8;
        PVOID Files = Options.Files ? HeapReAlloc(GetProcessHeap(), 0, Options.Files, Capacity * sizeof(PWSTR))
                                    : HeapAlloc(GetProcessHeap(), 0, Capacity * sizeof(PWSTR));

        if (!Files)
            return FALSE;
        Options.Files = Files;
        Options.Capacity = Capacity;
    }
    Copy = CopyText(Value);
    if (!Copy)
        return FALSE;
    Options.Files[Options.Count++] = Copy;
    Options.Seen |= MORE_SEEN_FILES;
    return TRUE;
}

static ULONG
LetterFlag(WCHAR Letter)
{
    switch (towupper(Letter))
    {
        case L'E':
            return MORE_SEEN_E;
        case L'C':
            return MORE_SEEN_C;
        case L'P':
            return MORE_SEEN_P;
        case L'S':
            return MORE_SEEN_S;
        case L'H':
        case L'?':
            return MORE_SEEN_HELP;
        default:
            return 0;
    }
}

static BOOL
Reject(PCWSTR Raw)
{
    Options.Invalid = CopyText(Raw);
    return FALSE;
}

/* Returns FALSE when the parse stops: at the first invalid word, or when memory runs out. */
static BOOL
TakeWord(PCWSTR Raw, PCWSTR Value)
{
    LONG Number;
    PCWSTR Letter;

    if (Raw[0] == L'/')
    {
        if (towupper(Raw[1]) == L'T')
        {
            if ((Options.Seen & MORE_SEEN_T) || !ParseNumber(Raw + 2, &Number))
                return Reject(Raw);
            Options.Seen |= MORE_SEEN_T;
            Options.TabWidth = (ULONG)Number;
            return TRUE;
        }
        if (!Raw[1])
            return Reject(Raw);
        for (Letter = Raw + 1; *Letter; ++Letter)
        {
            if (!LetterFlag(*Letter))
                return Reject(Raw);
        }
        for (Letter = Raw + 1; *Letter; ++Letter)
        {
            WCHAR Single[3] = { L'/', *Letter, 0 };
            ULONG Flag = LetterFlag(*Letter);

            if ((Options.Seen & Flag) && Flag != MORE_SEEN_HELP)
                return Reject(Single);
            Options.Seen |= Flag;
        }
        return TRUE;
    }
    if (Value[0] == L'/')
        return Reject(Raw);
    if (Raw[0] == L'+' && !(Options.Seen & MORE_SEEN_START) && ParseNumber(Raw + 1, &Number))
    {
        Options.Seen |= MORE_SEEN_START;
        Options.Start = (ULONG)Number;
        return TRUE;
    }
    return AddFile(Value);
}

/* Blanks outside quotes end a word, and a slash outside quotes starts one; quotes stay in the raw word only. */
static BOOL
ParseText(PCWSTR Text)
{
    size_t Size = wcslen(Text) + 1;
    PWSTR Raw = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR));
    PWSTR Value = HeapAlloc(GetProcessHeap(), 0, Size * sizeof(WCHAR));
    BOOL Going = Raw && Value;

    while (Going)
    {
        size_t RawLength = 0, ValueLength = 0;
        BOOL Quoted = FALSE;

        while (IsBlank(*Text))
            ++Text;
        if (!*Text)
            break;
        for (; *Text; ++Text)
        {
            if (!Quoted && (IsBlank(*Text) || (*Text == L'/' && RawLength)))
                break;
            if (*Text == L'"')
                Quoted = !Quoted;
            else
                Value[ValueLength++] = *Text;
            Raw[RawLength++] = *Text;
        }
        Raw[RawLength] = 0;
        Value[ValueLength] = 0;
        Going = TakeWord(Raw, Value);
    }
    if (Raw)
        HeapFree(GetProcessHeap(), 0, Raw);
    if (Value)
        HeapFree(GetProcessHeap(), 0, Value);
    return Raw && Value && !Options.Invalid;
}

static PCWSTR
SkipProgramName(PCWSTR Line)
{
    BOOL Quoted = FALSE;

    for (; *Line; ++Line)
    {
        if (*Line == L'"')
            Quoted = !Quoted;
        else if (!Quoted && IsBlank(*Line))
            break;
    }
    return Line;
}

static VOID
ReadSetting(HKEY Root, PBOOL Enabled)
{
    DWORD Type, Data, Size = sizeof(Data);
    HKEY Key;

    if (RegOpenKeyExW(Root, L"Software\\Microsoft\\Command Processor", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(Key, L"EnableExtensions", NULL, &Type, (PBYTE)&Data, &Size) == ERROR_SUCCESS &&
        Type == REG_DWORD && Size == sizeof(Data))
    {
        *Enabled = Data != 0;
    }
    RegCloseKey(Key);
}

static BOOL
ExtensionsEnabled(VOID)
{
    BOOL Enabled = FALSE;

    if (Options.Seen & MORE_SEEN_E)
        return TRUE;
    ReadSetting(HKEY_LOCAL_MACHINE, &Enabled);
    ReadSetting(HKEY_CURRENT_USER, &Enabled);
    return Enabled;
}

static BOOL
FillInput(VOID)
{
    DWORD Read = 0;

    if (Input.Used < Input.Filled)
        return TRUE;
    if (Input.Ended)
        return FALSE;
    /* FIXME: a read error ends the file as its end would, with no message */
    if (!ReadFile(Input.Handle, Input.Buffer, sizeof(Input.Buffer), &Read, NULL))
    {
        DWORD Error = GetLastError();

        if (Error != ERROR_BROKEN_PIPE && Error != ERROR_HANDLE_EOF)
        {
            Input.Pipe = FALSE;
            Input.PendingBlank = FALSE;
        }
        Read = 0;
    }
    if (!Read)
    {
        Input.Ended = TRUE;
        return FALSE;
    }
    Input.Used = 0;
    Input.Filled = Read;
    if (!Input.Detected)
    {
        Input.Detected = TRUE;
        if (Read >= 2 && Input.Buffer[0] == 0xFF && Input.Buffer[1] == 0xFE)
        {
            Input.Unicode = TRUE;
            Input.PendingBlank = Input.Pipe;
            Input.Used = 2;
            Input.Consumed = 2;
        }
        else
        {
            Input.Unicode = IsUnmarkedUnicode(Input.Buffer, Read, Input.Pipe, NULL);
        }
    }
    return Input.Used < Input.Filled || FillInput();
}

/* A line ends at LF or NUL; one CR before its end is dropped. */
static BOOL
ReadLine(size_t *Length)
{
    ULONGLONG Start = Input.Consumed;
    size_t Raw = 0;
    BOOL Ended = FALSE;
    PBYTE Bytes;
    PWSTR Text;
    int Converted;

    /* A pipe ends the current line at EOF, with one more blank line for a UTF-16 BOM. */
    if (Input.Ended)
    {
        if (!Input.PendingBlank)
            return FALSE;
        Input.PendingBlank = FALSE;
    }
    while (!Ended && FillInput())
    {
        while (Input.Used < Input.Filled)
        {
            BYTE Byte = Input.Buffer[Input.Used++];

            ++Input.Consumed;
            if (!Reserve(&RawLine, Raw + 1))
                return FALSE;
            Bytes = RawLine.Data;
            Bytes[Raw++] = Byte;
            if (Input.Unicode)
            {
                if (!(Raw & 1) && Bytes[Raw - 1] == 0 && (Bytes[Raw - 2] == '\n' || Bytes[Raw - 2] == 0))
                {
                    Raw -= 2;
                    Ended = TRUE;
                    break;
                }
            }
            else if (Byte == '\n' || Byte == 0)
            {
                --Raw;
                Ended = TRUE;
                break;
            }
        }
    }
    if (Input.Consumed == Start && !Input.Pipe)
        return FALSE;
    Bytes = RawLine.Data;
    if (Input.Unicode)
    {
        /* FIXME: an odd byte left at the end of a UTF-16 line is dropped */
        if (Raw & 1)
            Input.PendingBlank = FALSE;
        *Length = Raw / 2;
        if (!Reserve(&Line, (*Length + 1) * sizeof(WCHAR)))
            return FALSE;
        Text = Line.Data;
        if (*Length)
            memcpy(Text, Bytes, *Length * sizeof(WCHAR));
    }
    else
    {
        Converted = Raw ? MultiByteToWideChar(CodePage, 0, (LPCSTR)Bytes, (int)Raw, NULL, 0) : 0;
        if (!Reserve(&Line, ((size_t)Converted + 1) * sizeof(WCHAR)))
            return FALSE;
        Text = Line.Data;
        if (Converted)
            Converted = MultiByteToWideChar(CodePage, 0, (LPCSTR)Bytes, (int)Raw, Text, Converted);
        *Length = Converted > 0 ? (size_t)Converted : 0;
    }
    if (*Length && Text[*Length - 1] == L'\r')
        --*Length;
    Text[*Length] = 0;
    return TRUE;
}

static VOID
OpenKeys(VOID)
{
    if (Screen.KeysOpened)
        return;
    Screen.KeysOpened = TRUE;
    Screen.Keys = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                              OPEN_EXISTING, 0, NULL);
}

static WCHAR
ReadKey(VOID)
{
    INPUT_RECORD Record;
    DWORD Count;

    OpenKeys();
    /* FIXME: with no console input the prompt goes on as for the space key */
    if (Screen.Keys == INVALID_HANDLE_VALUE)
        return L' ';
    for (;;)
    {
        if (!ReadConsoleInputW(Screen.Keys, &Record, 1, &Count) || !Count)
            return L' ';
        if (Record.EventType == KEY_EVENT && Record.Event.KeyEvent.bKeyDown && Record.Event.KeyEvent.uChar.UnicodeChar)
            return Record.Event.KeyEvent.uChar.UnicodeChar;
    }
}

static size_t
WritePrompt(BOOL Percent, BOOL ShowLine, BOOL ShowOptions, BOOL AskLines)
{
    WCHAR Share[32] = L"", Number[64] = L"", List[64] = L"", Lines[32] = L"";
    size_t Length;

    if (Percent)
    {
        ULONG Done = Input.Size ? (ULONG)(Input.Shown * 100 / Input.Size) : 100;

        _snwprintf(Share, ARRAYSIZE(Share) - 1, LoadText(IDS_PERCENT), Done);
    }
    if (ShowLine)
        _snwprintf(Number, ARRAYSIZE(Number) - 1, LoadText(IDS_LINE), Input.Lines);
    if (ShowOptions)
        wcsncpy(List, LoadText(IDS_OPTIONS), ARRAYSIZE(List) - 1);
    if (AskLines)
        wcsncpy(Lines, LoadText(IDS_LINES), ARRAYSIZE(Lines) - 1);
    Length = (size_t)_snwprintf(Message, ARRAYSIZE(Message) - 1, LoadText(IDS_PROMPT), Share, Number, List, Lines);
    if (Length >= ARRAYSIZE(Message))
        Length = ARRAYSIZE(Message) - 1;
    Message[Length] = 0;
    Show(Message, Length);
    Flush();
    return Length;
}

static VOID
ErasePrompt(size_t Length)
{
    if (!Screen.Console)
        return;
    Show(L"\r", 1);
    ShowSpaces(Length);
    Show(L"\r", 1);
}

static ULONG
ReadCount(size_t *Shown)
{
    ULONGLONG Count = 0;
    WCHAR Key;

    for (;;)
    {
        Key = ReadKey();
        if (Key == L'\r')
            return (ULONG)Count;
        if (Key >= L'0' && Key <= L'9')
        {
            Count = Count * 10 + (Key - L'0');
            if (Count > ULONG_MAX)
                Count = ULONG_MAX;
            Show(&Key, 1);
            Flush();
            ++*Shown;
        }
    }
}

/* TODO: take the prompt keys from the string table for translations */
static int
Prompt(BOOL Percent)
{
    BOOL ShowLine, ShowOptions;
    size_t Length = WritePrompt(Percent, FALSE, FALSE, FALSE);
    ULONG Count;
    WCHAR Key;

    for (;;)
    {
        Key = towlower(ReadKey());
        ShowLine = Key == L'=';
        ShowOptions = Key == L'?' || Key == L'h';
        switch (Key)
        {
            case L' ':
                ErasePrompt(Length);
                Screen.Left = Screen.Rows;
                Screen.NewPage = TRUE;
                return MORE_SHOWN;
            case L'\r':
                ErasePrompt(Length);
                Screen.Left = 1;
                return MORE_SHOWN;
            case L'q':
                ErasePrompt(Length);
                return MORE_QUIT;
            case L'f':
                ErasePrompt(Length);
                Screen.Left = Screen.Rows;
                Screen.NewPage = TRUE;
                return MORE_NEXT_FILE;
            case L'p':
            case L's':
                ErasePrompt(Length);
                Length = WritePrompt(Percent, FALSE, FALSE, TRUE);
                Count = ReadCount(&Length);
                ErasePrompt(Length);
                if (Key == L'p')
                {
                    Screen.Left = Count;
                }
                else
                {
                    Screen.Skip = Count;
                    Screen.Left = Screen.Rows;
                    Screen.NewPage = TRUE;
                }
                return MORE_SHOWN;
            default:
                break;
        }
        ErasePrompt(Length);
        Length = WritePrompt(Percent, ShowLine, ShowOptions, FALSE);
    }
}

static VOID
ClearScreen(VOID)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    COORD Origin = { 0, 0 };
    DWORD Cells, Done;

    if (!GetConsoleScreenBufferInfo(Screen.Out, &Info))
        return;
    Cells = (DWORD)Info.dwSize.X * (DWORD)Info.dwSize.Y;
    FillConsoleOutputCharacterW(Screen.Out, L' ', Cells, Origin, &Done);
    FillConsoleOutputAttribute(Screen.Out, Info.wAttributes, Cells, Origin, &Done);
    SetConsoleCursorPosition(Screen.Out, Origin);
}

static ULONGLONG
ShowExpanded(PCWSTR Text, size_t Length)
{
    ULONGLONG Column = 0;
    size_t Start = 0, Index;

    for (Index = 0; Index < Length; ++Index)
    {
        if (Text[Index] != L'\t')
            continue;
        Show(Text + Start, Index - Start);
        Column += Index - Start;
        if (Options.TabWidth)
        {
            ULONGLONG Count = Options.TabWidth - Column % Options.TabWidth;

            ShowSpaces(Count);
            Column += Count;
        }
        Start = Index + 1;
    }
    Show(Text + Start, Length - Start);
    return Column + (Length - Start);
}

static VOID
CountRows(ULONGLONG Columns)
{
    /* FIXME: rows are counted from the expanded width; double-width characters count as one column */
    ULONGLONG Rows = Screen.Width ? Columns / Screen.Width + 1 : 1;

    Screen.Left = Rows >= Screen.Left ? 0 : Screen.Left - (ULONG)Rows;
}

static int
ShowLine(BOOL Percent, size_t Length, PBOOL Blank, PBOOL Shown)
{
    PWSTR Text = Line.Data;
    BOOL FormFeed = FALSE, Empty = TRUE;
    size_t Index;
    int Action;

    if (Screen.Skip)
    {
        --Screen.Skip;
        return MORE_SHOWN;
    }
    for (Index = 0; Index < Length && Empty; ++Index)
        Empty = IsBlank(Text[Index]);
    if (Options.Seen & MORE_SEEN_S)
    {
        if (Empty && *Blank)
            return MORE_SHOWN;
        *Blank = Empty;
        if (Empty)
            Length = 0;
    }
    if (Options.Seen & MORE_SEEN_P)
    {
        for (Index = 0; Index < Length; ++Index)
        {
            if (Text[Index] == L'\f')
            {
                Length = Index;
                FormFeed = TRUE;
                break;
            }
        }
    }
    while (Screen.Console && !Screen.Left)
    {
        Action = Prompt(Percent);
        if (Action != MORE_SHOWN)
            return Action;
    }
    if (Screen.Skip)
    {
        --Screen.Skip;
        return MORE_SHOWN;
    }
    if (Screen.Console && Screen.NewPage && (Options.Seen & MORE_SEEN_C))
        ClearScreen();
    Screen.NewPage = FALSE;
    CountRows(ShowExpanded(Text, Length));
    Show(L"\r\n", 2);
    *Shown = TRUE;
    /* FIXME: a form feed on redirected output only ends the line; Windows writes empty lines without end there */
    if (FormFeed && Screen.Console)
    {
        for (; Screen.Left; --Screen.Left)
            Show(L"\r\n", 2);
    }
    return MORE_SHOWN;
}

/* Shows the stream from its current position; the first Skip lines are read but not shown. */
static int
ShowStream(BOOL Percent, ULONG Skip, PBOOL Shown)
{
    BOOL Blank = FALSE;
    size_t Length;
    int Action;

    Screen.Skip = Skip;
    for (;;)
    {
        Input.Shown = Input.Consumed;
        if (!ReadLine(&Length))
            return MORE_SHOWN;
        Action = ShowLine(Percent, Length, &Blank, Shown);
        if (Action != MORE_SHOWN)
            return Action;
        ++Input.Lines;
    }
}

static VOID
ReportAccess(PCWSTR Name)
{
    Print(STD_ERROR_HANDLE, IDS_NO_ACCESS, Name);
}

static int
ShowFile(PCWSTR Path, PULONG Skip, PBOOL Shown)
{
    LARGE_INTEGER Size;
    HANDLE File;
    int Action;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        ReportAccess(Path);
        return -1;
    }
    if (GetFileType(File) != FILE_TYPE_DISK)
    {
        CloseHandle(File);
        ReportAccess(Path);
        return -1;
    }
    memset(&Input, 0, FIELD_OFFSET(MORE_INPUT, Buffer));
    Input.Handle = File;
    Input.Size = GetFileSizeEx(File, &Size) ? (ULONGLONG)Size.QuadPart : 0;
    Action = ShowStream(TRUE, *Skip, Shown);
    *Skip = 0;
    CloseHandle(File);
    return Action;
}

/* Before each file but the first, a file that showed lines asks for a key. */
static int
NextFile(PCWSTR Path, PULONG Skip, PBOOL Shown)
{
    int Action;

    if (*Shown)
    {
        *Shown = FALSE;
        Action = Prompt(TRUE);
        if (Action == MORE_QUIT)
            return MORE_QUIT;
        Screen.Skip = 0;
    }
    return ShowFile(Path, Skip, Shown);
}

static BOOL
HasWildcard(PCWSTR Name)
{
    return wcspbrk(Name, L"*?") != NULL;
}

static PWSTR
JoinPath(PCWSTR Pattern, PCWSTR Name)
{
    size_t Folder = wcslen(Pattern), Length;
    PWSTR Path;

    while (Folder && Pattern[Folder - 1] != L'\\' && Pattern[Folder - 1] != L'/' && Pattern[Folder - 1] != L':')
        --Folder;
    Length = wcslen(Name);
    Path = HeapAlloc(GetProcessHeap(), 0, (Folder + Length + 1) * sizeof(WCHAR));
    if (!Path)
        return NULL;
    wmemcpy(Path, Pattern, Folder);
    wmemcpy(Path + Folder, Name, Length + 1);
    return Path;
}

static int
ShowFiles(VOID)
{
    ULONG Index, Skip = Options.Start;
    BOOL Shown = FALSE;
    int Action;

    for (Index = 0; Index < Options.Count; ++Index)
    {
        PCWSTR Name = Options.Files[Index];

        if (HasWildcard(Name))
        {
            WIN32_FIND_DATAW Data;
            HANDLE Find = FindFirstFileW(Name, &Data);
            BOOL Matched = FALSE;

            if (Find == INVALID_HANDLE_VALUE)
            {
                ReportAccess(Name);
                return 1;
            }
            do
            {
                PWSTR Path;

                if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    continue;
                Matched = TRUE;
                Path = JoinPath(Name, Data.cFileName);
                if (!Path)
                {
                    FindClose(Find);
                    Print(STD_ERROR_HANDLE, IDS_NO_MEMORY);
                    return 1;
                }
                Action = NextFile(Path, &Skip, &Shown);
                HeapFree(GetProcessHeap(), 0, Path);
                if (Action == MORE_QUIT || Action < 0)
                {
                    FindClose(Find);
                    return Action < 0 ? 1 : 0;
                }
            } while (FindNextFileW(Find, &Data));
            FindClose(Find);
            if (!Matched)
            {
                ReportAccess(Name);
                return 1;
            }
        }
        else
        {
            DWORD Length = GetFullPathNameW(Name, 0, NULL, NULL);
            PWSTR Path = Length ? HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR)) : NULL;

            if (!Path || !GetFullPathNameW(Name, Length, Path, NULL))
            {
                if (Path)
                    HeapFree(GetProcessHeap(), 0, Path);
                ReportAccess(Name);
                return 1;
            }
            Action = NextFile(Path, &Skip, &Shown);
            HeapFree(GetProcessHeap(), 0, Path);
            if (Action == MORE_QUIT || Action < 0)
                return Action < 0 ? 1 : 0;
        }
    }
    return 0;
}

static VOID
OpenScreen(VOID)
{
    CONSOLE_SCREEN_BUFFER_INFO Info;
    HANDLE Out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD Mode;

    Screen.Out = Out;
    Screen.Keys = INVALID_HANDLE_VALUE;
    Screen.NewPage = TRUE;
    if (!Out || Out == INVALID_HANDLE_VALUE || !GetConsoleMode(Out, &Mode))
        return;
    if (!GetConsoleScreenBufferInfo(Out, &Info))
        return;
    Screen.Console = TRUE;
    Screen.Rows = (ULONG)(Info.srWindow.Bottom - Info.srWindow.Top);
    if (!Screen.Rows)
        Screen.Rows = 1;
    Screen.Width = (ULONG)Info.dwSize.X;
    Screen.Left = Screen.Rows;
}

int
wmain(int argc, WCHAR *argv[])
{
    WCHAR Variable[MORE_MESSAGE_LENGTH];
    DWORD Length;
    HANDLE In;
    BOOL Shown = FALSE, Parsed;
    int Result;

    (void)argc;
    (void)argv;
    CodePage = GetConsoleCP();
    Options.TabWidth = MORE_DEFAULT_TAB;
    Length = GetEnvironmentVariableW(L"MORE", Variable, ARRAYSIZE(Variable));
    /* FIXME: a MORE variable longer than the buffer is ignored */
    Parsed = !Length || Length >= ARRAYSIZE(Variable) || ParseText(Variable);
    if (Parsed)
    {
        ULONG Seen = Options.Seen;

        Options.Seen = 0;
        Parsed = ParseText(SkipProgramName(GetCommandLineW()));
        Options.Seen |= Seen;
    }
    if (!Parsed)
    {
        if (!Options.Invalid)
        {
            Print(STD_ERROR_HANDLE, IDS_NO_MEMORY);
            return 1;
        }
        Print(STD_OUTPUT_HANDLE, IDS_INVALID, Options.Invalid);
        return 0;
    }
    if (Options.Seen & MORE_SEEN_HELP)
    {
        Print(STD_OUTPUT_HANDLE, IDS_HELP);
        return 0;
    }
    In = GetStdHandle(STD_INPUT_HANDLE);
    if (!In || In == INVALID_HANDLE_VALUE)
        return 0;
    if ((Options.Seen & MORE_EXTENDED) && !ExtensionsEnabled())
    {
        Print(STD_ERROR_HANDLE, IDS_TOO_MANY);
        return 1;
    }
    OpenScreen();
    if (Options.Count)
    {
        Result = ShowFiles();
    }
    else
    {
        memset(&Input, 0, FIELD_OFFSET(MORE_INPUT, Buffer));
        Input.Handle = In;
        Input.Pipe = GetFileType(In) == FILE_TYPE_PIPE;
        ShowStream(FALSE, Options.Start, &Shown);
        Result = 0;
    }
    Flush();
    return Result;
}
