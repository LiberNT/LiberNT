/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Run a command line tool and compare what it wrote
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <apitest.h>
#include <winnls.h>
#include <wincon.h>
#include <winuser.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct _TOOL_TEST
{
    PCWSTR Arguments;
    DWORD Result;
    PCSTR Output;
    PCSTR Errors;
} TOOL_TEST, *PTOOL_TEST;

typedef struct _CLOSED_OUTPUT_TEST
{
    PCWSTR Arguments;
    DWORD Result;
    PCSTR Errors;
} CLOSED_OUTPUT_TEST;

typedef struct _REDIRECT_TEST
{
    PCWSTR Arguments;
    PCSTR Input;
    DWORD Size;
    DWORD PipeResult;
    PCSTR PipeOutput;
    DWORD FileResult;
    PCSTR FileOutput;
    PCSTR PipeErrors;
} REDIRECT_TEST;

extern CHAR Output[64 * 1024];
extern DWORD OutputLength;
extern CHAR Errors[16 * 1024];

BOOL IsEnglish(VOID);
DWORD RunTool(PCWSTR Tool, PCWSTR Arguments, PCSTR Input);
BOOL RunToolBounded(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, BOOL InputPipe, PDWORD Result);
BOOL RunToolBoundedBytes(PCWSTR Tool, PCWSTR Arguments, const VOID *Input, DWORD Size, PDWORD Result);
BOOL RunToolBoundedKeys(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, PCWSTR Keys, PDWORD Result);
BOOL RunToolBoundedScreen(PCWSTR Tool, PCWSTR Arguments, PCSTR Input, PCWSTR Keys, HANDLE Screen, PDWORD Result);
DWORD RunToolBytesWithFlags(PCWSTR Tool, const VOID *Input, DWORD Size, DWORD Flags);
DWORD RunToolWithStdin(PCWSTR Tool, PCWSTR Arguments, HANDLE Input);
BOOL RunToolWithKeys(PCWSTR Tool, PCWSTR Arguments, PCWSTR EarlyKeys, PCWSTR Keys, PDWORD Result);
BOOL RunToolWithKeysAfter(PCWSTR Tool, PCWSTR Arguments, PCWSTR EarlyKeys, CHAR PromptEnd, PCWSTR Keys, PDWORD Result);
VOID CheckTool(PCWSTR Tool, const TOOL_TEST *Tests, ULONG Count);
BOOL RunToolClosedOutput(PCWSTR Tool, PCWSTR Arguments, PDWORD Result);
VOID CheckClosedOutput(PCWSTR Tool, const CLOSED_OUTPUT_TEST *Tests, ULONG Count);
VOID CheckRedirectedInput(PCWSTR Tool, const REDIRECT_TEST *Tests, ULONG Count);
BOOL CreateTestFolderWithPrefix(PWSTR Folder, PCWSTR Prefix);
BOOL CreateShortTestFolder(PWSTR Folder);
BOOL CreateTestFolder(PWSTR Folder);
VOID CreateTestFile(PCWSTR Folder, PCWSTR Name, PCSTR Text);
VOID DeleteTestFolder(PCWSTR Folder);
BOOL EnterTestFolder(PCWSTR Folder);
BOOL TryEnterTestFolder(PCWSTR Folder);
VOID LeaveTestFolder(VOID);
