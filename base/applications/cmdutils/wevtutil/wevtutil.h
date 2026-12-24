/*
 * PROJECT:     LiberNT Event Log Utility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winuser.h>
#include <wincon.h>
#include <winevt.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "resource.h"

typedef enum _OPTION_ID
{
    OptionRemote,
    OptionUser,
    OptionPassword,
    OptionAuthentication,
    OptionUnicode,
    OptionFormat,
    OptionLogFile,
    OptionStructuredQuery,
    OptionQuery,
    OptionBookmark,
    OptionSaveBookmark,
    OptionReverse,
    OptionLocale,
    OptionCount,
    OptionElement,
    OptionOverwrite,
    OptionBackup,
    OptionGetEvents,
    OptionGetMessage,
    OptionEnabled,
    OptionQuiet,
    OptionFileMax,
    OptionIsolation,
    OptionLogFileName,
    OptionRetention,
    OptionAutoBackup,
    OptionMaxSize,
    OptionLevel,
    OptionKeywords,
    OptionChannelAccess,
    OptionConfig,
    OptionResourceFile,
    OptionMessageFile,
    OptionParameterFile,
    OptionCountOf
} OPTION_ID;

#define OPTION_BIT(Id) (1ULL << (Id))

typedef struct _COMMAND_LINE
{
    PCWSTR Values[OptionCountOf];
    PCWSTR Names[OptionCountOf];
    PCWSTR Arguments[2];
    EVT_HANDLE Session;
} COMMAND_LINE, *PCOMMAND_LINE;

typedef DWORD (*PCOMMAND_ROUTINE)(const COMMAND_LINE *Line);

typedef struct _COMMAND
{
    PCWSTR Short;
    PCWSTR Long;
    UINT Help;
    int MinArguments;
    int MaxArguments;
    ULONGLONG Options;
    PCOMMAND_ROUTINE Run;
} COMMAND;

VOID SetUnicodeOutput(VOID);
VOID Write(PCWSTR Text, SIZE_T Length);
VOID Print(PCWSTR Format, ...);
VOID PrintXml(PCWSTR Text);
VOID PrintResource(UINT Id);
VOID PrintMessage(UINT Id, ...);
VOID ReportText(PCWSTR Text);
VOID ReportResource(UINT Id, ...);
VOID ReportSystem(DWORD Error);
DWORD Report(DWORD Error, UINT Id, PCWSTR Name);
DWORD ReportQuery(DWORD Error);
PWSTR LoadText(UINT Id, ...);

DWORD ParseCommandLine(const COMMAND *Command, int Count, WCHAR **Arguments, PCOMMAND_LINE Line);
BOOL IsHelpOption(PCWSTR Argument);
DWORD GetBooleanOption(const COMMAND_LINE *Line, OPTION_ID Id, PBOOL Value);
DWORD GetNumberOption(const COMMAND_LINE *Line, OPTION_ID Id, PCWSTR Property, PULONGLONG Value);
DWORD GetFormatOption(const COMMAND_LINE *Line, const PCWSTR *Names, ULONG Count, PULONG Format);
DWORD GetLocaleOption(const COMMAND_LINE *Line, LCID *Locale);

DWORD ListChannels(const COMMAND_LINE *Line);
DWORD ShowChannel(const COMMAND_LINE *Line);
DWORD ChangeChannel(const COMMAND_LINE *Line);
DWORD ShowLogStatus(const COMMAND_LINE *Line);
DWORD ClearLog(const COMMAND_LINE *Line);
DWORD QueryEvents(const COMMAND_LINE *Line);
DWORD ExportLog(const COMMAND_LINE *Line);
DWORD ArchiveLog(const COMMAND_LINE *Line);
DWORD ListPublishers(const COMMAND_LINE *Line);
DWORD ShowPublisher(const COMMAND_LINE *Line);
DWORD InstallManifest(const COMMAND_LINE *Line);
DWORD UninstallManifest(const COMMAND_LINE *Line);
