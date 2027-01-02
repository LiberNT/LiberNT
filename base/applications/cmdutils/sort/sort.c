/*
 * PROJECT:     LiberNT Sort Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sorts the lines of a file or of the standard input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <locale.h>

#include <libernt/lntcmd.h>
#include <wincon.h>
#include <winnls.h>

#include "resource.h"

#define SORT_FAILED 1
#define SORT_DEFAULT_RECORD 4096
#define SORT_MINIMUM_RECORD 128
#define SORT_MAXIMUM_RECORD 65535
#define SORT_MINIMUM_MEMORY 160
#define SORT_CHUNK (64 * 1024)
#define SORT_LARGEST_INPUT (MAXINT / 2)
#define SORT_END_OF_FILE 0x1A
#define SORT_BYTE_ORDER_MARK 0xFEFF

typedef enum _SORT_SWITCH
{
    SwitchReverse,
    SwitchRecord,
    SwitchMemory,
    SwitchLocale,
    SwitchTemporary,
    SwitchOutput,
    SwitchCase,
    SwitchUnicode,
    SwitchUnique,
    SwitchUnknown
} SORT_SWITCH;

typedef struct _SORT_SWITCH_NAME
{
    PCWSTR Name;
    SIZE_T Shortest;
    SORT_SWITCH Switch;
} SORT_SWITCH_NAME;

typedef struct _SORT_RECORD
{
    PCWSTR Text;
    SIZE_T Length;
} SORT_RECORD, *PSORT_RECORD;

typedef struct _SORT_WRITER
{
    HANDLE File;
    PBYTE Buffer;
    SIZE_T Used;
    SIZE_T Capacity;
    BOOL Failed;
} SORT_WRITER, *PSORT_WRITER;

static const SORT_SWITCH_NAME SwitchNames[] =
{
    { L"REVERSE", 1, SwitchReverse },
    { L"RECORD_MAXIMUM", 3, SwitchRecord },
    { L"MEMORY", 1, SwitchMemory },
    { L"LOCALE", 1, SwitchLocale },
    { L"TEMPORARY", 1, SwitchTemporary },
    { L"OUTPUT", 1, SwitchOutput },
    { L"CASE_SENSITIVE", 1, SwitchCase },
    { L"UNI", 1, SwitchUnicode },
    { L"UNIQUE", 4, SwitchUnique },
};

static struct
{
    PCWSTR Input;
    PCWSTR Output;
    SIZE_T Column;
    SIZE_T RecordMaximum;
    BOOL Reverse;
    BOOL CaseSensitive;
    BOOL Unique;
    BOOL Unicode;
    BOOL CodeOrder;
} Options = { NULL, NULL, 0, SORT_DEFAULT_RECORD };

/* The messages end with CRLF and get one more line break, as the reference tool writes them */
static BOOL
Report(_In_ UINT Id)
{
    PCWSTR Text = CmdLoadString(Id);

    CmdPrint(STD_ERROR_HANDLE, L"%ls\n", Text);
    free((PVOID)Text);
    return FALSE;
}

static int
ReportFile(_In_ PCWSTR Name, _In_ DWORD Error)
{
    PWSTR Text = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                       Error, 0, (PWSTR)&Text, 0, NULL) && Text)
    {
        CmdPrint(STD_ERROR_HANDLE, L"%ls%ls", Name, Text);
        LocalFree(Text);
    }
    else
    {
        CmdPrint(STD_ERROR_HANDLE, L"%ls0x%08lX\r\n", Name, Error);
    }
    return SORT_FAILED;
}

static int
ReportRead(_In_ DWORD Error)
{
    PCWSTR Name = Options.Input ? NULL : CmdLoadString(IDS_INPUT_FILE);

    /* FIXME: the report of a failed read from a named input file is not measured; it takes the standard input layout */
    CmdPrint(STD_ERROR_HANDLE, L"%ls\r\n", Options.Input ? Options.Input : Name);
    free((PVOID)Name);
    return ReportFile(L"", Error);
}

static SORT_SWITCH
FindSwitch(_In_ PCWSTR Name)
{
    SIZE_T Length = wcslen(Name);
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(SwitchNames); ++Index)
    {
        if (Length >= SwitchNames[Index].Shortest && Length <= wcslen(SwitchNames[Index].Name) &&
            !_wcsnicmp(Name, SwitchNames[Index].Name, Length))
        {
            return SwitchNames[Index].Switch;
        }
    }
    return SwitchUnknown;
}

static BOOL
TakesValue(_In_ SORT_SWITCH Switch)
{
    return Switch == SwitchRecord || Switch == SwitchMemory || Switch == SwitchLocale || Switch == SwitchTemporary ||
           Switch == SwitchOutput;
}

static BOOL
ApplySwitch(_In_ SORT_SWITCH Switch, _In_opt_ PCWSTR Value)
{
    int Number;

    switch (Switch)
    {
        case SwitchReverse:
            Options.Reverse = TRUE;
            return TRUE;
        case SwitchCase:
            Options.CaseSensitive = TRUE;
            return TRUE;
        case SwitchUnicode:
            Options.Unicode = TRUE;
            return TRUE;
        case SwitchUnique:
            Options.Unique = TRUE;
            return TRUE;
        case SwitchOutput:
            if (Options.Output)
                return Report(IDS_BAD_SWITCH);
            Options.Output = Value;
            return TRUE;
        case SwitchLocale:
            if (wcscmp(Value, L"C"))
                return Report(IDS_BAD_LOCALE);
            Options.CodeOrder = TRUE;
            return TRUE;
        case SwitchRecord:
            Number = _wtoi(Value);
            if (Number > SORT_MAXIMUM_RECORD)
                return Report(IDS_BAD_RECORD);
            Options.RecordMaximum = Number < SORT_MINIMUM_RECORD ? SORT_MINIMUM_RECORD : Number;
            return TRUE;
        case SwitchMemory:
            /* TODO: /M and /T size and place a temporary file for inputs that do not fit in memory; the whole input is sorted in memory */
            Number = _wtoi(Value);
            if (Number > 0 && Number < SORT_MINIMUM_MEMORY)
                Report(IDS_LOW_MEMORY);
            return TRUE;
        case SwitchTemporary:
            return TRUE;
        default:
            return Report(IDS_BAD_SWITCH);
    }
}

static BOOL
ParseArguments(_In_ int Count, _In_reads_(Count) PWSTR *Arguments, _Out_ PBOOL Help)
{
    PCWSTR Name, Value;
    SORT_SWITCH Switch;
    int Index, Number;

    *Help = FALSE;
    for (Index = 1; Index < Count; ++Index)
    {
        if (Arguments[Index][0] != L'/')
        {
            if (Options.Input)
                return Report(IDS_INPUT_TWICE);
            Options.Input = Arguments[Index];
            continue;
        }

        Name = Arguments[Index] + 1;
        if (!*Name)
            continue;
        if (!wcscmp(Name, L"?"))
        {
            *Help = TRUE;
            return TRUE;
        }
        if (*Name == L'+')
        {
            Number = _wtoi(Name + 1);
            if (Number <= 0)
                return Report(IDS_BAD_POSITION);
            Options.Column = Number - 1;
            continue;
        }

        Switch = FindSwitch(Name);
        Value = NULL;
        if (TakesValue(Switch))
        {
            if (Index + 1 >= Count)
                return Report(IDS_BAD_SWITCH);
            Value = Arguments[++Index];
        }
        if (!ApplySwitch(Switch, Value))
            return FALSE;
    }
    return TRUE;
}

static DWORD
ReadInput(_In_ HANDLE File, _Outptr_result_bytebuffer_(*Size) PBYTE *Data, _Out_ PSIZE_T Size)
{
    SIZE_T Capacity = 0, Used = 0;
    PBYTE Buffer = NULL, Larger;
    DWORD Read, Mode, Error;
    BOOL Console = GetConsoleMode(File, &Mode);

    *Data = NULL;
    *Size = 0;
    for (;;)
    {
        if (Capacity - Used < SORT_CHUNK)
        {
            if (Capacity > SORT_LARGEST_INPUT)
            {
                free(Buffer);
                return ERROR_NOT_ENOUGH_MEMORY;
            }
            Capacity = Capacity ? Capacity * 2 : SORT_CHUNK;
            Larger = realloc(Buffer, Capacity);
            if (!Larger)
            {
                free(Buffer);
                return ERROR_NOT_ENOUGH_MEMORY;
            }
            Buffer = Larger;
        }
        if (!ReadFile(File, Buffer + Used, SORT_CHUNK, &Read, NULL))
        {
            Error = GetLastError();
            if (Error == ERROR_BROKEN_PIPE || Error == ERROR_HANDLE_EOF)
                break;
            free(Buffer);
            return Error;
        }
        if (!Read)
            break;
        Used += Read;
        if (Console && memchr(Buffer + Used - Read, SORT_END_OF_FILE, Read))
            break;
    }
    *Data = Buffer;
    *Size = Used;
    return ERROR_SUCCESS;
}

static PWSTR
DecodeInput(_In_reads_bytes_(Size) const BYTE *Data, _In_ SIZE_T Size, _Out_ PSIZE_T Length)
{
    const WCHAR *Source = (const WCHAR *)Data;
    SIZE_T Characters;
    PWSTR Text;
    SIZE_T Index;
    BOOL Unicode;

    Unicode = Size >= sizeof(WCHAR) && IsTextUnicode(Data, (int)Size, NULL);
    if (Unicode && Source[0] != SORT_BYTE_ORDER_MARK)
    {
        for (Index = 0; Index < Size && !Data[Index]; ++Index);
        if (Index == Size)
            Unicode = FALSE;
    }

    if (Unicode)
    {
        Characters = Size / sizeof(WCHAR);
        if (Source[0] == SORT_BYTE_ORDER_MARK)
        {
            ++Source;
            --Characters;
        }
        Text = malloc((Characters + 1) * sizeof(WCHAR));
        if (!Text)
            return NULL;
        memcpy(Text, Source, Characters * sizeof(WCHAR));
    }
    else
    {
        Characters = Size ? MultiByteToWideChar(CP_OEMCP, 0, (LPCSTR)Data, (int)Size, NULL, 0) : 0;
        Text = malloc((Characters + 1) * sizeof(WCHAR));
        if (!Text)
            return NULL;
        if (Characters)
            MultiByteToWideChar(CP_OEMCP, 0, (LPCSTR)Data, (int)Size, Text, (int)Characters);
    }

    for (Index = 0; Index < Characters && Text[Index] != SORT_END_OF_FILE; ++Index);
    Text[Index] = UNICODE_NULL;
    *Length = Index;
    return Text;
}

static BOOL
IsRecordDelimiter(_In_ WCHAR Character)
{
    return Character == L'\n' || Character == UNICODE_NULL;
}

static SIZE_T
CountRecords(_In_reads_(Length) PCWSTR Text, _In_ SIZE_T Length)
{
    SIZE_T Index, Count = 0;

    for (Index = 0; Index < Length; ++Index)
    {
        if (IsRecordDelimiter(Text[Index]))
            ++Count;
    }
    if (Length && !IsRecordDelimiter(Text[Length - 1]))
        ++Count;
    return Count;
}

/* A record is what precedes a delimiter, carriage return included; the
 * records are listed last first, which decides the order of equal lines */
static BOOL
SplitRecords(_Inout_updates_(Length + 1) PWSTR Text, _In_ SIZE_T Length, _Out_writes_(Count) PSORT_RECORD Records,
             _Out_writes_(Count) PSORT_RECORD *Order, _In_ SIZE_T Count)
{
    SIZE_T Start = 0, Stop, Size, Record = 0;

    while (Start < Length)
    {
        for (Stop = Start; Stop < Length && !IsRecordDelimiter(Text[Stop]); ++Stop);
        Size = Stop - Start;
        if (Size >= Options.RecordMaximum)
            return Report(IDS_LONG_RECORD);
        if (Size && Text[Stop - 1] == L'\r')
            --Size;
        Text[Start + Size] = UNICODE_NULL;
        Records[Record].Text = Text + Start;
        Records[Record].Length = Size;
        Order[Count - 1 - Record] = &Records[Record];
        ++Record;
        Start = Stop + 1;
    }
    return Record == Count;
}

static int
Collate(_In_ PCWSTR Left, _In_ PCWSTR Right)
{
    int Result = Options.CaseSensitive ? wcscoll(Left, Right) : _wcsicoll(Left, Right);

    return (Result > 0) - (Result < 0);
}

static PCWSTR
KeyOf(_In_ const SORT_RECORD *Record)
{
    return Record->Length > Options.Column ? Record->Text + Options.Column : L"";
}

static int __cdecl
CompareRecords(_In_ const void *Left, _In_ const void *Right)
{
    const SORT_RECORD *First = *(const SORT_RECORD * const *)Left;
    const SORT_RECORD *Second = *(const SORT_RECORD * const *)Right;
    int Result = Collate(KeyOf(First), KeyOf(Second));

    if (!Result && Options.Column)
        Result = Collate(First->Text, Second->Text);
    return Options.Reverse ? -Result : Result;
}

static VOID
FlushOutput(_Inout_ PSORT_WRITER Writer)
{
    DWORD Written;

    if (Writer->Used && !Writer->Failed &&
        (!WriteFile(Writer->File, Writer->Buffer, (DWORD)Writer->Used, &Written, NULL) || Written != Writer->Used))
    {
        Writer->Failed = TRUE;
    }
    Writer->Used = 0;
}

static BOOL
ReserveOutput(_Inout_ PSORT_WRITER Writer, _In_ SIZE_T Size)
{
    PBYTE Larger;

    if (Writer->Capacity - Writer->Used >= Size)
        return TRUE;
    FlushOutput(Writer);
    if (Writer->Capacity >= Size)
        return TRUE;
    Larger = realloc(Writer->Buffer, Size);
    if (!Larger)
        return FALSE;
    Writer->Buffer = Larger;
    Writer->Capacity = Size;
    return TRUE;
}

static BOOL
WriteRecord(_Inout_ PSORT_WRITER Writer, _In_ const SORT_RECORD *Record)
{
    static const WCHAR LineEnd[] = { L'\r', L'\n' };
    SIZE_T Size;
    int Bytes = 0;

    if (Options.Unicode)
    {
        Size = Record->Length * sizeof(WCHAR);
        if (!ReserveOutput(Writer, Size + sizeof(LineEnd)))
            return FALSE;
        memcpy(Writer->Buffer + Writer->Used, Record->Text, Size);
        memcpy(Writer->Buffer + Writer->Used + Size, LineEnd, sizeof(LineEnd));
        Writer->Used += Size + sizeof(LineEnd);
        return TRUE;
    }

    if (Record->Length)
        Bytes = WideCharToMultiByte(CP_OEMCP, 0, Record->Text, (int)Record->Length, NULL, 0, NULL, NULL);
    if (!ReserveOutput(Writer, (SIZE_T)Bytes + 2))
        return FALSE;
    if (Bytes)
        WideCharToMultiByte(CP_OEMCP, 0, Record->Text, (int)Record->Length, (LPSTR)Writer->Buffer + Writer->Used, Bytes, NULL, NULL);
    Writer->Used += Bytes;
    Writer->Buffer[Writer->Used++] = '\r';
    Writer->Buffer[Writer->Used++] = '\n';
    return TRUE;
}

static int
WriteRecords(_In_ HANDLE File, _In_reads_(Count) PSORT_RECORD *Order, _In_ SIZE_T Count)
{
    SORT_WRITER Writer = { File };
    const SORT_RECORD *Previous = NULL;
    SIZE_T Index;
    BOOL Written = TRUE;

    /* If the batch allocation fails, WriteRecord can still reserve a single record. */
    if (Count > 1 && GetFileType(File) == FILE_TYPE_DISK)
        (void)ReserveOutput(&Writer, SORT_CHUNK);
    for (Index = 0; Index < Count && Written; ++Index)
    {
        if (Options.Unique && Previous && !CompareRecords(&Previous, &Order[Index]))
            continue;
        Written = WriteRecord(&Writer, Order[Index]);
        Previous = Order[Index];
    }
    FlushOutput(&Writer);
    free(Writer.Buffer);
    if (!Written)
    {
        Report(IDS_NO_MEMORY);
        return SORT_FAILED;
    }
    return Writer.Failed ? SORT_FAILED : 0;
}

static int
SortText(_Inout_updates_(Length + 1) PWSTR Text, _In_ SIZE_T Length)
{
    SIZE_T Count = CountRecords(Text, Length);
    PSORT_RECORD Records = calloc(Count ? Count : 1, sizeof(*Records));
    PSORT_RECORD *Order = calloc(Count ? Count : 1, sizeof(*Order));
    HANDLE Output = GetStdHandle(STD_OUTPUT_HANDLE);
    int Result = SORT_FAILED;

    if (!Records || !Order)
    {
        Report(IDS_NO_MEMORY);
    }
    else if (SplitRecords(Text, Length, Records, Order, Count))
    {
        qsort(Order, Count, sizeof(*Order), CompareRecords);
        if (Options.Output)
        {
            Output = CreateFileW(Options.Output, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (Output == INVALID_HANDLE_VALUE)
                Result = ReportFile(Options.Output, GetLastError());
        }
        if (Output != INVALID_HANDLE_VALUE)
            Result = WriteRecords(Output, Order, Count);
        if (Options.Output && Output != INVALID_HANDLE_VALUE)
            CloseHandle(Output);
    }
    free(Order);
    free(Records);
    return Result;
}

int
wmain(int argc, WCHAR **argv)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    PCWSTR Usage;
    PBYTE Data;
    PWSTR Text;
    SIZE_T Size, Length;
    BOOL Help;
    DWORD Read;
    int Result;

    if (!ParseArguments(argc, argv, &Help))
        return SORT_FAILED;
    if (Help)
    {
        Usage = CmdLoadString(IDS_USAGE);
        CmdWrite(STD_OUTPUT_HANDLE, Usage);
        free((PVOID)Usage);
        return 0;
    }
    if (!Options.CodeOrder)
        setlocale(LC_ALL, "");

    if (Options.Input)
    {
        Input = CreateFileW(Options.Input, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (Input == INVALID_HANDLE_VALUE)
            return ReportFile(Options.Input, GetLastError());
    }
    Read = ReadInput(Input, &Data, &Size);
    if (Options.Input)
        CloseHandle(Input);
    if (Read == ERROR_NOT_ENOUGH_MEMORY)
    {
        Report(IDS_NO_MEMORY);
        return SORT_FAILED;
    }
    if (Read != ERROR_SUCCESS)
        return ReportRead(Read);

    Text = DecodeInput(Data, Size, &Length);
    free(Data);
    if (!Text)
    {
        Report(IDS_NO_MEMORY);
        return SORT_FAILED;
    }
    Result = SortText(Text, Length);
    free(Text);
    return Result;
}
