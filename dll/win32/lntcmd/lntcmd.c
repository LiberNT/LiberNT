/*
 * PROJECT:     LiberNT Command Line Tool Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Options, messages and reports shared by the command line tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>

#include <winnls.h>
#include <wincon.h>
#include <winuser.h>
#include <winnetwk.h>
#include <lmcons.h>

#include "resource.h"

#define CMD_STACK_CHARS 512

static HINSTANCE Library;
static BOOL OutputCodePageSet;
static UINT OutputCodePage;

VOID
CmdSetOutputCodePage(_In_ UINT CodePage)
{
    OutputCodePage = CodePage;
    OutputCodePageSet = TRUE;
}

static VOID
CmdWriteBytes(_In_ HANDLE Handle, _In_ PCWSTR Text, _In_ int Length)
{
    UINT CodePage = OutputCodePage;
    CHAR *Bytes;
    DWORD Written;
    int Size;

    if (!OutputCodePageSet)
    {
        CodePage = GetConsoleOutputCP();
        if (!CodePage)
            CodePage = GetOEMCP();
    }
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

static PWSTR
CmdCopyString(_In_ HINSTANCE Module, _In_ UINT Id)
{
    PCWSTR Resource;
    PWSTR Text;
    int Length = LoadStringW(Module, Id, (PWSTR)&Resource, 0);

    Text = malloc((Length + 1) * sizeof(WCHAR));
    if (!Text)
        ExitProcess(ERROR_NOT_ENOUGH_MEMORY);
    if (Length)
        memcpy(Text, Resource, Length * sizeof(WCHAR));
    Text[Length] = UNICODE_NULL;
    return Text;
}

PCWSTR
CmdLoadString(_In_ UINT Id)
{
    return CmdCopyString(GetModuleHandleW(NULL), Id);
}

static VOID
CmdPrintShared(_In_ DWORD StdHandle, _In_ UINT Id, ...)
{
    PWSTR Format = CmdCopyString(Library, Id);
    va_list Arguments;

    va_start(Arguments, Id);
    CmdPrintV(StdHandle, Format, Arguments);
    va_end(Arguments);
    free(Format);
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
    WCHAR Number[16];
    PWSTR Text = NULL;

    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                       Error, 0, (PWSTR)&Text, 0, NULL) && Text)
    {
        Text[wcscspn(Text, L"\r\n")] = UNICODE_NULL;
        CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_ERROR_PREFIX, Text);
        LocalFree(Text);
        return;
    }
    _snwprintf(Number, ARRAYSIZE(Number), L"0x%08lX", Error);
    CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_ERROR_PREFIX, Number);
}

VOID
CmdPrintUsageHint(_In_ PCWSTR Tool)
{
    CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_USAGE_HINT, Tool);
}

BOOL
CmdFailSyntax(_In_ PCWSTR Tool)
{
    CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_INVALID_SYNTAX);
    CmdPrintUsageHint(Tool);
    return FALSE;
}

/* An option is named in a message the way it was typed */
static BOOL
CmdFailOption(_In_ PCWSTR Tool, _In_ UINT Id, _In_ PCWSTR Argument)
{
    CmdPrintShared(STD_ERROR_HANDLE, Id, (int)wcscspn(Argument, L":"), Argument);
    CmdPrintUsageHint(Tool);
    return FALSE;
}

static PCMD_OPTION
CmdFindOption(_In_ PCWSTR Argument, _Inout_updates_(OptionCount) PCMD_OPTION Options, _In_ ULONG OptionCount)
{
    size_t Length = wcscspn(Argument, L":");
    ULONG Index;

    if (Argument[0] != L'/' && Argument[0] != L'-')
        return NULL;
    for (Index = 0; Index < OptionCount; ++Index)
    {
        if (wcslen(Options[Index].Name) == Length && !_wcsnicmp(Argument + 1, Options[Index].Name + 1, Length - 1))
            return &Options[Index];
    }
    return NULL;
}

static BOOL
CmdStoreValue(_In_ PCWSTR Tool, _Inout_ PCMD_OPTION Option, _In_ PCWSTR Argument, _In_ PCWSTR Value)
{
    ULONG Index;

    if (!*Value && Option->Kind != CmdOptionOptionalValue && !Option->AllowEmpty)
        return CmdFailOption(Tool, IDS_CMD_VALUE_EMPTY, Argument);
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
    CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_BAD_VALUE, Value, (int)wcscspn(Argument, L":"), Argument);
    CmdPrintUsageHint(Tool);
    return FALSE;
}

static BOOL
CmdStoreOperand(_In_ PCWSTR Tool, _In_ PCWSTR Argument, _Inout_opt_ PCMD_OPERANDS Operands)
{
    if (!Operands)
    {
        CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_UNKNOWN_OPTION, Argument);
        CmdPrintUsageHint(Tool);
        return FALSE;
    }
    if (Operands->Count >= min(Operands->Maximum, CMD_MAX_OPERANDS))
    {
        CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_TOO_MANY, Operands->Maximum);
        CmdPrintUsageHint(Tool);
        return FALSE;
    }
    Operands->Values[Operands->Count++] = Argument;
    return TRUE;
}

BOOL
CmdParseOptions(_In_ PCWSTR Tool, _In_ int Count, _In_reads_(Count) PWSTR *Arguments,
                _Inout_updates_(OptionCount) PCMD_OPTION Options, _In_ ULONG OptionCount,
                _Inout_opt_ PCMD_OPERANDS Operands)
{
    PCWSTR Argument, Separator;
    PCMD_OPTION Option;
    int Current;

    for (Current = 1; Current < Count; ++Current)
    {
        Argument = Arguments[Current];
        Option = CmdFindOption(Argument, Options, OptionCount);
        if (!Option)
        {
            if (!CmdStoreOperand(Tool, Argument, Operands))
                return FALSE;
            continue;
        }
        if (Option->Present)
            return CmdFailOption(Tool, IDS_CMD_REPEATED, Argument);
        Option->Present = TRUE;

        Separator = wcschr(Argument, L':');
        if (Option->Kind == CmdOptionSwitch)
        {
            if (Separator)
                return CmdFailOption(Tool, IDS_CMD_VALUE_UNEXPECTED, Argument);
        }
        else if (Separator)
        {
            if (!CmdStoreValue(Tool, Option, Argument, Separator + 1))
                return FALSE;
        }
        else if (Current + 1 < Count && !CmdFindOption(Arguments[Current + 1], Options, OptionCount))
        {
            if (!CmdStoreValue(Tool, Option, Argument, Arguments[++Current]))
                return FALSE;
        }
        else if (Option->Kind == CmdOptionValue)
        {
            return CmdFailOption(Tool, IDS_CMD_VALUE_EXPECTED, Argument);
        }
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

static BOOL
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

BOOL
CmdAskPassword(_In_ PCWSTR User, _Out_writes_(Size) PWSTR Password, _In_ ULONG Size)
{
    PWSTR Format = CmdCopyString(Library, IDS_CMD_PASSWORD_PROMPT);
    WCHAR Prompt[UNLEN + DNLEN + 128];

    _snwprintf(Prompt, ARRAYSIZE(Prompt), Format, User);
    Prompt[ARRAYSIZE(Prompt) - 1] = UNICODE_NULL;
    free(Format);
    return CmdReadPassword(Prompt, Password, Size);
}

BOOL
CmdCheckLogon(_In_ PCWSTR Tool, _In_ const CMD_OPTION *System, _In_ const CMD_OPTION *User,
              _In_ const CMD_OPTION *Password)
{
    UINT Message = 0;

    if (User->Present && !System->Present)
        Message = IDS_CMD_USER_ALONE;
    else if (Password->Present && !User->Present)
        Message = IDS_CMD_PASSWORD_ALONE;
    if (!Message)
        return TRUE;
    CmdPrintShared(STD_ERROR_HANDLE, Message);
    CmdPrintUsageHint(Tool);
    return FALSE;
}

VOID
CmdWarnLocalLogon(VOID)
{
    CmdPrintShared(STD_ERROR_HANDLE, IDS_CMD_LOCAL_LOGON);
}

BOOL
CmdIsLocalSystem(_In_ PCWSTR System)
{
    static const COMPUTER_NAME_FORMAT Names[] = { ComputerNameNetBIOS, ComputerNameDnsHostname, ComputerNameDnsFullyQualified };
    WCHAR Name[256];
    DWORD Size;
    ULONG Index;

    System += wcsspn(System, L"\\");
    if (!_wcsicmp(System, L"localhost") || !wcscmp(System, L"127.0.0.1") || !wcscmp(System, L"::1") || !wcscmp(System, L"."))
        return TRUE;
    for (Index = 0; Index < ARRAYSIZE(Names); ++Index)
    {
        Size = ARRAYSIZE(Name);
        if (GetComputerNameExW(Names[Index], Name, &Size) && !_wcsicmp(System, Name))
            return TRUE;
    }
    return FALSE;
}

DWORD
CmdConnect(_In_ PCWSTR System, _In_ PCWSTR Share, _In_opt_ PCWSTR User, _In_opt_ PCWSTR Password,
           _Out_writes_(Size) PWSTR Name, _In_ ULONG Size)
{
    NETRESOURCEW Resource = { 0 };
    WCHAR Typed[PWLEN + 1];
    DWORD Error;
    int Length;

    Length = _snwprintf(Name, Size, L"\\\\%s\\%s", System + wcsspn(System, L"\\"), Share);
    if (Length < 0 || (ULONG)Length >= Size)
    {
        Name[0] = UNICODE_NULL;
        return ERROR_FILENAME_EXCED_RANGE;
    }
    if (User && (!Password || !wcscmp(Password, L"*")))
    {
        CmdAskPassword(User, Typed, ARRAYSIZE(Typed));
        Password = Typed;
    }
    Resource.dwType = RESOURCETYPE_ANY;
    Resource.lpRemoteName = Name;
    Error = WNetAddConnection2W(&Resource, Password, User, 0);
    SecureZeroMemory(Typed, sizeof(Typed));
    return Error;
}

VOID
CmdDisconnect(_In_ PCWSTR Name)
{
    WNetCancelConnection2W(Name, 0, FALSE);
}

BOOL WINAPI
DllMain(_In_ HINSTANCE Instance, _In_ DWORD Reason, _In_opt_ PVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        Library = Instance;
        DisableThreadLibraryCalls(Instance);
    }
    return TRUE;
}
