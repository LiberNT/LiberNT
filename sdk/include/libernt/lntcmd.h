/*
 * PROJECT:     LiberNT Command Line Tool Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Options, messages and reports shared by the command line tools
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CMD_MAX_OPERANDS 4

typedef enum _CMD_OPTION_KIND
{
    CmdOptionSwitch,
    CmdOptionValue,
    CmdOptionOptionalValue
} CMD_OPTION_KIND;

typedef struct _CMD_OPTION
{
    PCWSTR Name;
    CMD_OPTION_KIND Kind;
    const PCWSTR *Choices;
    ULONG ChoiceCount;
    BOOL AllowEmpty;
    BOOL Present;
    PCWSTR Value;
    ULONG Choice;
} CMD_OPTION, *PCMD_OPTION;

typedef struct _CMD_OPERANDS
{
    ULONG Maximum;
    ULONG Count;
    PCWSTR Values[CMD_MAX_OPERANDS];
} CMD_OPERANDS, *PCMD_OPERANDS;

typedef enum _CMD_FORMAT
{
    CmdFormatTable,
    CmdFormatList,
    CmdFormatCsv
} CMD_FORMAT;

typedef struct _CMD_COLUMN
{
    PCWSTR Title;
    ULONG Width;
} CMD_COLUMN, *PCMD_COLUMN;

VOID CmdSetOutputCodePage(_In_ UINT CodePage);
VOID CmdWrite(_In_ DWORD StdHandle, _In_ PCWSTR Text);
VOID CmdPrint(_In_ DWORD StdHandle, _In_ PCWSTR Format, ...);
VOID CmdPrintResource(_In_ DWORD StdHandle, _In_ UINT Id, ...);
PCWSTR CmdLoadString(_In_ UINT Id);
VOID CmdPrintSystemError(_In_ DWORD Error);

BOOL CmdParseOptions(_In_ PCWSTR Tool, _In_ int Count, _In_reads_(Count) PWSTR *Arguments,
                     _Inout_updates_(OptionCount) PCMD_OPTION Options, _In_ ULONG OptionCount,
                     _Inout_opt_ PCMD_OPERANDS Operands);
BOOL CmdFailSyntax(_In_ PCWSTR Tool);
VOID CmdPrintUsageHint(_In_ PCWSTR Tool);

VOID CmdReportHeader(_In_ CMD_FORMAT Format, _In_reads_(ColumnCount) const CMD_COLUMN *Columns, _In_ ULONG ColumnCount,
                     _In_ BOOL NoHeader);
VOID CmdReportRow(_In_ CMD_FORMAT Format, _In_reads_(ColumnCount) const CMD_COLUMN *Columns, _In_ ULONG ColumnCount,
                  _In_reads_(ColumnCount) const PCWSTR *Values);

BOOL CmdCheckLogon(_In_ PCWSTR Tool, _In_ const CMD_OPTION *System, _In_ const CMD_OPTION *User,
                   _In_ const CMD_OPTION *Password);
BOOL CmdIsLocalSystem(_In_ PCWSTR System);
VOID CmdWarnLocalLogon(VOID);
BOOL CmdAskPassword(_In_ PCWSTR User, _Out_writes_(Size) PWSTR Password, _In_ ULONG Size);
DWORD CmdConnect(_In_ PCWSTR System, _In_ PCWSTR Share, _In_opt_ PCWSTR User, _In_opt_ PCWSTR Password,
                 _Out_writes_(Size) PWSTR Name, _In_ ULONG Size);
VOID CmdDisconnect(_In_ PCWSTR Name);

#ifdef __cplusplus
}
#endif
