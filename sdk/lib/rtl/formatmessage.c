/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Formatting of message texts
 * COPYRIGHT:   Copyright 1996-1998 Marcus Meissner
 *              Copyright 2000 Alexandre Julliard
 *              Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTL_MESSAGE_FORMAT_LENGTH 32
#define RTL_MESSAGE_ARGUMENTS 200
#define RTL_MESSAGE_TAB 8

typedef struct _RTL_MESSAGE_OUTPUT
{
    PWCHAR Current;
    PWCHAR End;
    PWCHAR Start;
    PWCHAR Space;
    ULONG Column;
} RTL_MESSAGE_OUTPUT, *PRTL_MESSAGE_OUTPUT;

/* Where a call that ran out of buffer stopped; the caller passes it again with the first part in place */
typedef struct _RTL_MESSAGE_CONTEXT
{
    ULONG Flags;
    ULONG Column;
    SIZE_T SourceIndex;
    SIZE_T OutputIndex;
    SIZE_T SpaceIndex;
    va_list Arguments;
} RTL_MESSAGE_CONTEXT, *PRTL_MESSAGE_CONTEXT;

#define RTL_MESSAGE_CONTEXT_CONTINUE 0x1
#define RTL_MESSAGE_CONTEXT_NEW_LINE 0x2
#define RTL_MESSAGE_NO_SPACE ((SIZE_T)-1)

typedef struct _RTL_MESSAGE_ARGUMENTS
{
    PULONG_PTR Array;
    va_list *List;
    ULONG Count;
    ULONG64 Values[RTL_MESSAGE_ARGUMENTS];
} RTL_MESSAGE_ARGUMENTS_STATE, *PRTL_MESSAGE_ARGUMENTS_STATE;

static
NTSTATUS
RtlpAddMessageText(
    _Inout_ PRTL_MESSAGE_OUTPUT Output,
    _In_reads_(Length) PCWCH Text,
    _In_ ULONG Length)
{
    if (Output->Current > Output->End || (SIZE_T)(Output->End - Output->Current) < Length)
        return STATUS_BUFFER_OVERFLOW;

    RtlCopyMemory(Output->Current, Text, Length * sizeof(WCHAR));
    Output->Current += Length;
    Output->Column += Length;
    return STATUS_SUCCESS;
}

static
VOID
RtlpStartMessageLine(
    _Inout_ PRTL_MESSAGE_OUTPUT Output)
{
    Output->Space = NULL;
    Output->Column = 0;
}

/* Adds a space at which the line can be broken */
static
NTSTATUS
RtlpAddMessageSpace(
    _Inout_ PRTL_MESSAGE_OUTPUT Output)
{
    NTSTATUS Status = RtlpAddMessageText(Output, L" ", 1);

    if (Status == STATUS_SUCCESS)
        Output->Space = Output->Current - 1;

    return Status;
}

/* A line end of the message is only a space when the lines are wrapped */
static
NTSTATUS
RtlpAddMessageLineEnd(
    _Inout_ PRTL_MESSAGE_OUTPUT Output,
    _In_ BOOLEAN AsSpace)
{
    NTSTATUS Status;

    if (AsSpace)
    {
        Output->Space = Output->Current;
        return RtlpAddMessageText(Output, L" ", 1);
    }

    Status = RtlpAddMessageText(Output, L"\r\n", 2);
    if (Status == STATUS_SUCCESS)
        RtlpStartMessageLine(Output);
    return Status;
}

/* The output is always terminated, also when it does not fit */
static
NTSTATUS
RtlpPrintMessageText(
    _Inout_ PRTL_MESSAGE_OUTPUT Output,
    _In_z_ PCWSTR Format,
    ...)
{
    va_list Arguments;
    SIZE_T Room;
    INT Length;

    if (Output->Current >= Output->End)
        return STATUS_BUFFER_OVERFLOW;

    Room = Output->End - Output->Current;

    va_start(Arguments, Format);
    Length = _vsnwprintf(Output->Current, Room - 1, Format, Arguments);
    va_end(Arguments);

    if (Length < 0 || (SIZE_T)Length > Room - 1)
    {
        Output->Current[Room - 1] = UNICODE_NULL;
        return STATUS_BUFFER_OVERFLOW;
    }

    Output->Current += Length;
    Output->Column += Length;
    *Output->Current = UNICODE_NULL;
    return STATUS_SUCCESS;
}

/* Reads the list up to the argument, because a va_list only goes forward. Only a width or
   precision and the value that follows it can come after the last argument that is kept. */
static
ULONG64
RtlpGetMessageArgument(
    _Inout_ PRTL_MESSAGE_ARGUMENTS_STATE Arguments,
    _In_ ULONG Number,
    _In_ BOOLEAN Is64Bit)
{
    ULONG64 Value = 0;

    ASSERT(Number <= RTL_MESSAGE_ARGUMENTS || Number == Arguments->Count + 1);

    while (Arguments->Count < Number)
    {
        Value = Is64Bit ? va_arg(*Arguments->List, ULONG64) : va_arg(*Arguments->List, ULONG_PTR);
        if (Arguments->Count < RTL_MESSAGE_ARGUMENTS)
            Arguments->Values[Arguments->Count] = Value;
        Arguments->Count++;
    }

    return (Number != 0 && Number <= RTL_MESSAGE_ARGUMENTS) ? Arguments->Values[Number - 1] : Value;
}

/* Turns the text between the exclamation marks into a printf format */
static
NTSTATUS
RtlpGetMessageFormat(
    _In_reads_(Length) PCWCH Text,
    _In_ ULONG Length,
    _In_ BOOLEAN Ansi,
    _Out_writes_(RTL_MESSAGE_FORMAT_LENGTH) PWCHAR Format,
    _Out_ PULONG Stars,
    _Out_ PBOOLEAN Is64Bit)
{
    ULONG Index;
    ULONG Type;

    *Stars = 0;
    *Is64Bit = FALSE;

    if (Length > RTL_MESSAGE_FORMAT_LENGTH - 2)
        return STATUS_INVALID_PARAMETER;

    Format[0] = L'%';
    RtlCopyMemory(&Format[1], Text, Length * sizeof(WCHAR));
    Format[Length + 1] = UNICODE_NULL;

    for (Index = 1; Format[Index] != UNICODE_NULL && wcschr(L"0123456789 +-*#.", Format[Index]) != NULL; Index++)
    {
        if (Format[Index] == L'*')
            (*Stars)++;
    }

    if (*Stars > 2)
        return STATUS_INVALID_PARAMETER;

    Type = Format[Index] | 0x20;
    if (Ansi && (Type == L'c' || Type == L's'))
        Format[Index] ^= 0x20;

    if (sizeof(PVOID) == sizeof(ULONG) && wcsncmp(&Format[Index], L"I64", 3) == 0)
        *Is64Bit = TRUE;

    return STATUS_SUCCESS;
}

static
NTSTATUS
RtlpAddMessageInsert(
    _Inout_ PRTL_MESSAGE_OUTPUT Output,
    _In_z_ PCWSTR Format,
    _In_ ULONG Number,
    _In_ ULONG Stars,
    _In_ BOOLEAN Is64Bit,
    _Inout_ PRTL_MESSAGE_ARGUMENTS_STATE Arguments)
{
    ULONG_PTR Values[5] = { 0 };
    ULONG Count = 0;
    ULONG64 Value;

    ASSERT(Number != 0);
    if (Number + Stars > RTL_MESSAGE_ARGUMENTS)
        return STATUS_INVALID_PARAMETER;

    if (Arguments->Array != NULL)
    {
        /* The first value takes the room of a 64-bit one even when it is a width */
        Values[Count++] = Arguments->Array[Number - 1];
        if (Arguments->Count < Number)
            Arguments->Count = Number;
        if (Is64Bit)
            Count++;
        while (Stars-- > 0)
            Values[Count++] = Arguments->Array[Arguments->Count++];
    }
    else if (Arguments->List != NULL)
    {
        RtlpGetMessageArgument(Arguments, Number - 1, Is64Bit);
        for (;;)
        {
            Value = RtlpGetMessageArgument(Arguments, Number, Is64Bit && Count == Stars);
            Values[Count] = (ULONG_PTR)Value;

            /* The second value of an insert does not get a number of its own */
            if (Count == 1)
                Arguments->Count--;

            if (Count++ == Stars)
                break;

            Number = Arguments->Count + 1;
        }

        if (Is64Bit)
            Values[Count] = (ULONG_PTR)(Value >> 32);
    }
    else
    {
        return STATUS_INVALID_PARAMETER;
    }

    ASSERT(Count <= RTL_NUMBER_OF(Values));
    return RtlpPrintMessageText(Output, Format, Values[0], Values[1], Values[2], Values[3], Values[4]);
}

/* Handles %1 to %200 with an optional !format!, and moves Source behind it */
static
NTSTATUS
RtlpAddMessageNumber(
    _Inout_ PRTL_MESSAGE_OUTPUT Output,
    _Inout_ PCWSTR *Source,
    _In_ BOOLEAN IgnoreInserts,
    _In_ BOOLEAN Ansi,
    _Inout_ PRTL_MESSAGE_ARGUMENTS_STATE Arguments)
{
    WCHAR Format[RTL_MESSAGE_FORMAT_LENGTH];
    BOOLEAN Is64Bit = FALSE;
    PCWSTR Text = *Source;
    NTSTATUS Status;
    PCWSTR End;
    ULONG Number;
    ULONG Stars = 0;

    Number = *Text++ - L'0';
    while (*Text >= L'0' && *Text <= L'9')
    {
        if (Number > 99)
            return STATUS_INVALID_PARAMETER;
        Number = Number * 10 + (*Text++ - L'0');
    }

    if (*Text != L'!')
    {
        *Source = Text;
        if (IgnoreInserts)
            return RtlpPrintMessageText(Output, L"%%%u", Number);

        return RtlpAddMessageInsert(Output, Ansi ? L"%S" : L"%s", Number, 0, FALSE, Arguments);
    }

    Text++;
    End = wcschr(Text, L'!');
    if (End == NULL)
        return STATUS_INVALID_PARAMETER;

    *Source = End + 1;
    Status = RtlpGetMessageFormat(Text, (ULONG)(End - Text), Ansi && !IgnoreInserts, Format, &Stars, &Is64Bit);
    if (!NT_SUCCESS(Status))
        return Status;

    if (IgnoreInserts)
    {
        /* The default format is left out */
        if (wcscmp(Format, L"%s") == 0)
            return RtlpPrintMessageText(Output, L"%%%u", Number);

        return RtlpPrintMessageText(Output, L"%%%u!%s!", Number, &Format[1]);
    }

    return RtlpAddMessageInsert(Output, Format, Number, Stars, Is64Bit, Arguments);
}

/* Breaks the current line at its last space, or at its end when it has none */
static
NTSTATUS
RtlpWrapMessageLine(
    _Inout_ PRTL_MESSAGE_OUTPUT Output)
{
    PWCHAR Break = Output->Current;
    PWCHAR Rest = Output->Current;
    SIZE_T RestLength;

    if (Output->Space != NULL && Output->Space <= Output->Current)
    {
        Rest = min(Output->Space + 1, Output->Current);
        Break = Output->Space;
        while (Break > Output->Start && (Break[-1] == L' ' || Break[-1] == L'\t'))
            Break--;
        while (Rest < Output->Current && (*Rest == L' ' || *Rest == L'\t'))
            Rest++;
    }

    ASSERT(Break <= Rest);
    ASSERT(Rest <= Output->Current);

    RestLength = Output->Current - Rest;
    if (Output->End - Break < (LONG_PTR)RestLength + 2)
        return STATUS_BUFFER_OVERFLOW;

    RtlMoveMemory(Break + 2, Rest, RestLength * sizeof(WCHAR));
    Break[0] = L'\r';
    Break[1] = L'\n';
    Output->Current = Break + 2;
    RtlpStartMessageLine(Output);
    Output->Current += RestLength;
    Output->Column = (ULONG)RestLength;
    return STATUS_SUCCESS;
}

/* Handles the character after a percent sign that is not the number of an insert */
static
NTSTATUS
RtlpAddMessageEscape(
    _Inout_ PRTL_MESSAGE_OUTPUT Output,
    _In_ PCWCH Character,
    _In_ BOOLEAN IgnoreInserts)
{
    NTSTATUS Status;
    ULONG Column;

    switch (*Character)
    {
        case UNICODE_NULL:
            return STATUS_INVALID_PARAMETER;

        case L't':
            /* The width counts up to the next multiple of eight and one for the tab itself */
            Column = ALIGN_DOWN_BY(Output->Column + RTL_MESSAGE_TAB, RTL_MESSAGE_TAB) + 1;
            Status = RtlpAddMessageText(Output, L"\t", 1);
            if (Status == STATUS_SUCCESS)
            {
                Output->Space = Output->Current - 1;
                Output->Column = Column;
            }
            return Status;

        case L'b':
            return RtlpAddMessageSpace(Output);

        case L'n':
            return RtlpAddMessageLineEnd(Output, FALSE);

        case L'r':
            Status = RtlpAddMessageText(Output, L"\r", 1);
            if (Status == STATUS_SUCCESS)
                RtlpStartMessageLine(Output);
            return Status;

        default:
            if (IgnoreInserts)
                return RtlpAddMessageText(Output, Character - 1, 2);

            return RtlpAddMessageText(Output, Character, 1);
    }
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlFormatMessageEx(
    _In_ PCWSTR Message,
    _In_ ULONG MaxWidth,
    _In_ BOOLEAN IgnoreInserts,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN ArgumentIsArray,
    _In_opt_ va_list *Arguments,
    _Out_writes_bytes_to_(BufferSize, *ReturnLength) PWSTR Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnLength,
    _Inout_opt_ PRTL_MESSAGE_CONTEXT Context)
{
    RTL_MESSAGE_ARGUMENTS_STATE State;
    RTL_MESSAGE_OUTPUT Output;
    PCWSTR Source = Message;
    PCWSTR Element = Message;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN WrapPending = FALSE;

    State.Array = ArgumentIsArray ? (PULONG_PTR)Arguments : NULL;
    State.List = ArgumentIsArray ? NULL : Arguments;
    State.Count = 0;

    Output.Start = Buffer;
    Output.Current = Buffer;
    Output.End = Buffer + BufferSize / sizeof(WCHAR);
    RtlpStartMessageLine(&Output);

    if (Context != NULL && (Context->Flags & RTL_MESSAGE_CONTEXT_CONTINUE))
    {
        Source += Context->SourceIndex;
        Output.Current += Context->OutputIndex;
        Output.Column = Context->Column;
        if (Context->SpaceIndex != RTL_MESSAGE_NO_SPACE)
            Output.Space = Buffer + Context->SpaceIndex;
        if (State.List != NULL)
            va_copy(*State.List, Context->Arguments);
        WrapPending = (Context->Flags & RTL_MESSAGE_CONTEXT_NEW_LINE) != 0;
        Context->Flags = 0;
    }
    else if (Context != NULL && State.List != NULL)
    {
        va_copy(Context->Arguments, *State.List);
    }

    for (;;)
    {
        WCHAR Character;

        Element = Source;
        if (WrapPending)
        {
            Status = RtlpWrapMessageLine(&Output);
            if (Status != STATUS_SUCCESS)
                break;
        }

        WrapPending = FALSE;
        Character = *Source;
        if (Character == UNICODE_NULL || (Character == L'%' && Source[1] == L'0'))
        {
            Status = RtlpAddMessageText(&Output, L"", 1);
            break;
        }

        Source++;
        if (Character == L'%')
        {
            if (*Source >= L'1' && *Source <= L'9')
                Status = RtlpAddMessageNumber(&Output, &Source, IgnoreInserts, Ansi, &State);
            else
                Status = RtlpAddMessageEscape(&Output, Source++, IgnoreInserts);
        }
        else if (Character == L'\r' || Character == L'\n')
        {
            /* Both orders of a pair are one line end */
            if (*Source == (L'\r' ^ L'\n' ^ Character))
                Source++;

            Status = RtlpAddMessageLineEnd(&Output, MaxWidth != 0);
        }
        else
        {
            Status = (Character == L' ') ? RtlpAddMessageSpace(&Output) : RtlpAddMessageText(&Output, &Character, 1);
        }

        if (Status != STATUS_SUCCESS)
            break;

        WrapPending = (MaxWidth != 0 && Output.Column >= MaxWidth);
    }

    if (Status == STATUS_SUCCESS)
    {
        if (ReturnLength != NULL)
            *ReturnLength = (ULONG)((Output.Current - Buffer) * sizeof(WCHAR));
    }
    else if (Status == STATUS_BUFFER_OVERFLOW && Context != NULL)
    {
        Context->Flags |= RTL_MESSAGE_CONTEXT_CONTINUE;
        if (WrapPending)
            Context->Flags |= RTL_MESSAGE_CONTEXT_NEW_LINE;
        Context->Column = Output.Column;
        Context->SourceIndex = Element - Message;
        Context->OutputIndex = Output.Current - Buffer;
        Context->SpaceIndex = (Output.Space != NULL) ? (SIZE_T)(Output.Space - Buffer) : RTL_MESSAGE_NO_SPACE;
    }

    return Status;
}

/*
 * @implemented
 */
NTSTATUS
NTAPI
RtlFormatMessage(
    _In_ PCWSTR Message,
    _In_ ULONG MaxWidth,
    _In_ BOOLEAN IgnoreInserts,
    _In_ BOOLEAN Ansi,
    _In_ BOOLEAN ArgumentIsArray,
    _In_opt_ va_list *Arguments,
    _Out_writes_bytes_to_(BufferSize, *ReturnLength) PWSTR Buffer,
    _In_ ULONG BufferSize,
    _Out_opt_ PULONG ReturnLength)
{
    return RtlFormatMessageEx(Message, MaxWidth, IgnoreInserts, Ansi, ArgumentIsArray, Arguments, Buffer, BufferSize, ReturnLength, NULL);
}
