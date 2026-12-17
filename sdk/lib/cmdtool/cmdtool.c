/*
 * PROJECT:     LiberNT Command Line Tool Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Options, messages and reports shared by the command line tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "cmdtool.h"

#include <winnls.h>
#include <wincon.h>
#include <winuser.h>

#define CMD_STACK_CHARS 512

static VOID
CmdWriteBytes(_In_ HANDLE Handle, _In_ PCWSTR Text, _In_ int Length)
{
    UINT CodePage = GetConsoleOutputCP();
    CHAR *Bytes;
    DWORD Written;
    int Size;

    if (!CodePage)
        CodePage = GetOEMCP();
    Size = WideCharToMultiByte(CodePage, 0, Text, Length, NULL, 0, NULL, NULL);
    if (Size <= 0 || !(Bytes = malloc(Size)))
        return;
    WideCharToMultiByte(CodePage, 0, Text, Length, Bytes, Size, NULL, NULL);
    WriteFile(Handle, Bytes, Size, &Written, NULL);
    free(Bytes);
}

VOID
CmdWrite(_In_ DWORD StdHandle, _In_ PCWSTR Text)
{
    HANDLE Handle = GetStdHandle(StdHandle);
    size_t Length = wcslen(Text), Index, Used = 0;
    PWSTR Expanded;
    DWORD Mode, Written;

    if (!Handle || Handle == INVALID_HANDLE_VALUE || !Length || Length > MAXLONG / (2 * sizeof(WCHAR)))
        return;
    Expanded = malloc(2 * Length * sizeof(WCHAR));
    if (!Expanded)
        return;
    for (Index = 0; Index < Length; ++Index)
    {
        if (Text[Index] == L'\n')
            Expanded[Used++] = L'\r';
        Expanded[Used++] = Text[Index];
    }
    if (GetConsoleMode(Handle, &Mode))
        WriteConsoleW(Handle, Expanded, (DWORD)Used, &Written, NULL);
    else
        CmdWriteBytes(Handle, Expanded, (int)Used);
    free(Expanded);
}

static VOID
CmdPrintV(_In_ DWORD StdHandle, _In_ PCWSTR Format, _In_ va_list Arguments)
{
    WCHAR Stack[CMD_STACK_CHARS];
    PWSTR Text = Stack;
    ULONG Size = CMD_STACK_CHARS;
    va_list Copy;
    int Length;

    for (;;)
    {
        va_copy(Copy, Arguments);
        Length = _vsnwprintf(Text, Size, Format, Copy);
        va_end(Copy);
        if (Length >= 0 && (ULONG)Length < Size)
            break;
        if (Text != Stack)
            free(Text);
        if (Size >= 1024 * 1024)
            return;
        Size *= 4;
        Text = malloc(Size * sizeof(WCHAR));
        if (!Text)
            return;
    }
    CmdWrite(StdHandle, Text);
    if (Text != Stack)
        free(Text);
}

VOID
CmdPrint(_In_ DWORD StdHandle, _In_ PCWSTR Format, ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    CmdPrintV(StdHandle, Format, Arguments);
    va_end(Arguments);
}

PCWSTR
CmdLoadString(_In_ UINT Id)
{
    PCWSTR Resource;
    PWSTR Text;
    int Length = LoadStringW(GetModuleHandleW(NULL), Id, (PWSTR)&Resource, 0);

    Text = malloc((Length + 1) * sizeof(WCHAR));
    if (!Text)
        ExitProcess(ERROR_NOT_ENOUGH_MEMORY);
    if (Length)
        memcpy(Text, Resource, Length * sizeof(WCHAR));
    Text[Length] = UNICODE_NULL;
    return Text;
}

VOID
CmdPrintResource(_In_ DWORD StdHandle, _In_ UINT Id, ...)
{
    PCWSTR Format = CmdLoadString(Id);
    va_list Arguments;

    va_start(Arguments, Id);
    CmdPrintV(StdHandle, Format, Arguments);
    va_end(Arguments);
    free((PVOID)Format);
}

VOID
CmdPrintSystemError(_In_ DWORD Error)
{
    PWSTR Text = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                       Error, 0, (PWSTR)&Text, 0, NULL) && Text)
    {
        Text[wcscspn(Text, L"\r\n")] = UNICODE_NULL;
        CmdPrintResource(STD_ERROR_HANDLE, IDS_CMD_ERROR_PREFIX, Text);
        CmdWrite(STD_ERROR_HANDLE, L"\n\n");
        LocalFree(Text);
    }
    else
    {
        WCHAR Number[16];

        _snwprintf(Number, ARRAYSIZE(Number), L"0x%08lX\n", Error);
        CmdPrintResource(STD_ERROR_HANDLE, IDS_CMD_ERROR_PREFIX, Number);
    }
}

static BOOL
CmdFail(_In_ PCWSTR Tool, _In_ UINT Id, _In_opt_ PCWSTR First, _In_opt_ PCWSTR Second)
{
    CmdPrintResource(STD_ERROR_HANDLE, Id, First, Second);
    CmdPrintResource(STD_ERROR_HANDLE, IDS_CMD_USAGE_HINT, Tool);
    return FALSE;
}

static BOOL
CmdIsOption(_In_ PCWSTR Argument)
{
    return Argument[0] == L'/' || Argument[0] == L'-';
}

static BOOL
CmdStoreValue(_In_ PCWSTR Tool, _Inout_ PCMD_OPTION Option, _In_ PCWSTR Value)
{
    ULONG Index;

    if (!*Value && Option->Kind != CmdOptionOptionalValue)
        return CmdFail(Tool, IDS_CMD_VALUE_EMPTY, Option->Name, NULL);
    Option->Value = Value;
    if (!Option->Choices)
        return TRUE;
    for (Index = 0; Index < Option->ChoiceCount; ++Index)
    {
        if (!_wcsicmp(Value, Option->Choices[Index]))
        {
            Option->Choice = Index;
            return TRUE;
        }
    }
    return CmdFail(Tool, IDS_CMD_BAD_VALUE, Value, Option->Name);
}

BOOL
CmdParseOptions(_In_ PCWSTR Tool, _In_ int Count, _In_reads_(Count) PWSTR *Arguments,
                _Inout_updates_(OptionCount) PCMD_OPTION Options, _In_ ULONG OptionCount)
{
    PCMD_OPTION Option;
    PCWSTR Argument, Separator;
    size_t Length;
    ULONG Index;
    int Current;

    for (Current = 1; Current < Count; ++Current)
    {
        Argument = Arguments[Current];
        if (!CmdIsOption(Argument))
            return CmdFail(Tool, IDS_CMD_UNKNOWN_OPTION, Argument, NULL);
        Separator = wcschr(Argument, L':');
        Length = Separator ? (size_t)(Separator - Argument) : wcslen(Argument);

        Option = NULL;
        for (Index = 0; Index < OptionCount && !Option; ++Index)
        {
            if (wcslen(Options[Index].Name) == Length && !_wcsnicmp(Argument + 1, Options[Index].Name + 1, Length - 1))
                Option = &Options[Index];
        }
        if (!Option)
            return CmdFail(Tool, IDS_CMD_UNKNOWN_OPTION, Argument, NULL);
        if (Option->Present)
            return CmdFail(Tool, IDS_CMD_REPEATED, Option->Name, NULL);
        Option->Present = TRUE;

        if (Option->Kind == CmdOptionSwitch)
        {
            if (Separator)
                return CmdFail(Tool, IDS_CMD_VALUE_UNEXPECTED, Option->Name, NULL);
            continue;
        }
        if (Separator)
        {
            if (!CmdStoreValue(Tool, Option, Separator + 1))
                return FALSE;
            continue;
        }
        if (Current + 1 < Count && !CmdIsOption(Arguments[Current + 1]))
        {
            if (!CmdStoreValue(Tool, Option, Arguments[++Current]))
                return FALSE;
            continue;
        }
        if (Option->Kind == CmdOptionValue)
            return CmdFail(Tool, IDS_CMD_VALUE_EXPECTED, Option->Name, NULL);
    }
    return TRUE;
}

static VOID
CmdWriteCsv(_In_reads_(Count) const PCWSTR *Values, _In_ ULONG Count)
{
    ULONG Index;
    PCWSTR Value, Quote;

    for (Index = 0; Index < Count; ++Index)
    {
        CmdWrite(STD_OUTPUT_HANDLE, Index ? L",\"" : L"\"");
        for (Value = Values[Index]; (Quote = wcschr(Value, L'"')) != NULL; Value = Quote + 1)
            CmdPrint(STD_OUTPUT_HANDLE, L"%.*s\"\"", (int)(Quote - Value), Value);
        CmdPrint(STD_OUTPUT_HANDLE, L"%s\"", Value);
    }
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
}

VOID
CmdReportHeader(_In_ CMD_FORMAT Format, _In_reads_(ColumnCount) const CMD_COLUMN *Columns, _In_ ULONG ColumnCount,
                _In_ BOOL NoHeader)
{
    ULONG Index, Fill;

    if (Format == CmdFormatTable)
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    if (NoHeader || Format == CmdFormatList)
        return;
    for (Index = 0; Index < ColumnCount; ++Index)
    {
        if (Format == CmdFormatCsv)
            CmdPrint(STD_OUTPUT_HANDLE, L"%s\"%s\"", Index ? L"," : L"", Columns[Index].Title);
        else
            CmdPrint(STD_OUTPUT_HANDLE, L"%s%-*.*s", Index ? L" " : L"", (int)Columns[Index].Width,
                     (int)Columns[Index].Width, Columns[Index].Title);
    }
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    if (Format == CmdFormatCsv)
        return;
    for (Index = 0; Index < ColumnCount; ++Index)
    {
        if (Index)
            CmdWrite(STD_OUTPUT_HANDLE, L" ");
        for (Fill = 0; Fill < Columns[Index].Width; ++Fill)
            CmdWrite(STD_OUTPUT_HANDLE, L"=");
    }
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
}

VOID
CmdReportRow(_In_ CMD_FORMAT Format, _In_reads_(ColumnCount) const CMD_COLUMN *Columns, _In_ ULONG ColumnCount,
             _In_reads_(ColumnCount) const PCWSTR *Values)
{
    size_t Widest = 0;
    ULONG Index;

    if (Format == CmdFormatCsv)
    {
        CmdWriteCsv(Values, ColumnCount);
        return;
    }
    if (Format == CmdFormatTable)
    {
        for (Index = 0; Index < ColumnCount; ++Index)
            CmdPrint(STD_OUTPUT_HANDLE, L"%s%-*.*s", Index ? L" " : L"", (int)Columns[Index].Width,
                     (int)Columns[Index].Width, Values[Index]);
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        return;
    }
    for (Index = 0; Index < ColumnCount; ++Index)
        Widest = max(Widest, wcslen(Columns[Index].Title));
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    for (Index = 0; Index < ColumnCount; ++Index)
        CmdPrint(STD_OUTPUT_HANDLE, L"%s:%*s%s\n", Columns[Index].Title,
                 (int)(Widest + 1 - wcslen(Columns[Index].Title)), L"", Values[Index]);
}

BOOL
CmdReadPassword(_In_ PCWSTR Prompt, _Out_writes_(Size) PWSTR Password, _In_ ULONG Size)
{
    HANDLE Input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD Mode, Read = 0;
    BOOL Success;

    Password[0] = UNICODE_NULL;
    if (!GetConsoleMode(Input, &Mode))
        return FALSE;
    CmdWrite(STD_ERROR_HANDLE, Prompt);
    SetConsoleMode(Input, (Mode | ENABLE_LINE_INPUT | ENABLE_PROCESSED_INPUT) & ~ENABLE_ECHO_INPUT);
    Success = ReadConsoleW(Input, Password, Size - 1, &Read, NULL);
    SetConsoleMode(Input, Mode);
    CmdWrite(STD_ERROR_HANDLE, L"\n");
    Password[Success ? Read : 0] = UNICODE_NULL;
    Password[wcscspn(Password, L"\r\n")] = UNICODE_NULL;
    return Success;
}
