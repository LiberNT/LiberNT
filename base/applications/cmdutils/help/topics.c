/*
 * PROJECT:     LiberNT Command Help
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Look up built-in and external command help
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <strsafe.h>
#include <libernt/lntcmd.h>
#include "resource.h"

typedef struct _TOPIC
{
    PCWSTR Name;
    PCWSTR Program;
    UINT Summary;
} TOPIC;

static const TOPIC Topics[] =
{
    { L"ASSOC", NULL, IDS_ASSOC },
    { L"ATTRIB", L"attrib.exe", IDS_ATTRIB },
    { L"BCDEDIT", L"bcdedit.exe", IDS_BCDEDIT },
    { L"BREAK", NULL, IDS_BREAK },
    { L"CACLS", L"cacls.exe", IDS_CACLS },
    { L"CALL", NULL, IDS_CALL },
    { L"CD", NULL, IDS_CD },
    { L"CHCP", L"chcp.com", IDS_CHCP },
    { L"CHDIR", NULL, IDS_CHDIR },
    { L"CHKDSK", L"chkdsk.exe", IDS_CHKDSK },
    { L"CHOICE", L"choice.exe", IDS_CHOICE },
    { L"CLIP", L"clip.exe", IDS_CLIP },
    { L"CLS", NULL, IDS_CLS },
    { L"CMD", L"cmd.exe", IDS_CMD },
    { L"COLOR", NULL, IDS_COLOR },
    { L"COMP", L"comp.exe", IDS_COMP },
    { L"COPY", NULL, IDS_COPY },
    { L"DATE", NULL, IDS_DATE },
    { L"DEL", NULL, IDS_DEL },
    { L"DIR", NULL, IDS_DIR },
    { L"DISKPART", L"diskpart.exe", IDS_DISKPART },
    { L"DOSKEY", L"doskey.exe", IDS_DOSKEY },
    { L"DRIVERQUERY", L"driverquery.exe", IDS_DRIVERQUERY },
    { L"ECHO", NULL, IDS_ECHO },
    { L"ENDLOCAL", NULL, IDS_ENDLOCAL },
    { L"ERASE", NULL, IDS_ERASE },
    { L"EXIT", NULL, IDS_EXIT },
    { L"FC", L"fc.exe", IDS_FC },
    { L"FIND", L"find.exe", IDS_FIND },
    { L"FINDSTR", L"findstr.exe", IDS_FINDSTR },
    { L"FOR", NULL, IDS_FOR },
    { L"FORMAT", L"format.com", IDS_FORMAT },
    { L"FSUTIL", L"fsutil.exe", IDS_FSUTIL },
    { L"FTYPE", NULL, IDS_FTYPE },
    { L"GOTO", NULL, IDS_GOTO },
    { L"HELP", NULL, IDS_HELP },
    { L"ICACLS", L"icacls.exe", IDS_ICACLS },
    { L"IF", NULL, IDS_IF },
    { L"LABEL", L"label.exe", IDS_LABEL },
    { L"MD", NULL, IDS_MD },
    { L"MKDIR", NULL, IDS_MKDIR },
    { L"MKLINK", NULL, IDS_MKLINK },
    { L"MODE", L"mode.com", IDS_MODE },
    { L"MORE", L"more.com", IDS_MORE },
    { L"MOVE", NULL, IDS_MOVE },
    { L"PATH", NULL, IDS_PATH },
    { L"PAUSE", NULL, IDS_PAUSE },
    { L"POPD", NULL, IDS_POPD },
    { L"PROMPT", NULL, IDS_PROMPT },
    { L"PUSHD", NULL, IDS_PUSHD },
    { L"RD", NULL, IDS_RD },
    { L"REM", NULL, IDS_REM },
    { L"REN", NULL, IDS_REN },
    { L"RENAME", NULL, IDS_RENAME },
    { L"REPLACE", L"replace.exe", IDS_REPLACE },
    { L"RMDIR", NULL, IDS_RMDIR },
    { L"ROBOCOPY", L"robocopy.exe", IDS_ROBOCOPY },
    { L"SC", L"sc.exe", IDS_SC },
    { L"SCHTASKS", L"schtasks.exe", IDS_SCHTASKS },
    { L"SET", NULL, IDS_SET },
    { L"SETLOCAL", NULL, IDS_SETLOCAL },
    { L"SHIFT", NULL, IDS_SHIFT },
    { L"SHUTDOWN", L"shutdown.exe", IDS_SHUTDOWN },
    { L"SORT", L"sort.exe", IDS_SORT },
    { L"START", NULL, IDS_START },
    { L"SUBST", L"subst.exe", IDS_SUBST },
    { L"SYSTEMINFO", L"systeminfo.exe", IDS_SYSTEMINFO },
    { L"TASKKILL", L"taskkill.exe", IDS_TASKKILL },
    { L"TASKLIST", L"tasklist.exe", IDS_TASKLIST },
    { L"TIME", NULL, IDS_TIME },
    { L"TIMEOUT", L"timeout.exe", IDS_TIMEOUT },
    { L"TITLE", NULL, IDS_TITLE },
    { L"TREE", L"tree.com", IDS_TREE },
    { L"TYPE", NULL, IDS_TYPE },
    { L"VER", NULL, IDS_VER },
    { L"VERIFY", NULL, IDS_VERIFY },
    { L"VOL", NULL, IDS_VOL },
    { L"WHERE", L"where.exe", IDS_WHERE },
    { L"XCOPY", L"xcopy.exe", IDS_XCOPY },
};

static VOID
ListTopics(VOID)
{
    WCHAR Summary[512];
    ULONG Index;

    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
    CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    for (Index = 0; Index < ARRAYSIZE(Topics); ++Index)
    {
        const TOPIC *Topic = &Topics[Index];

        if (LoadStringW(GetModuleHandleW(NULL), Topic->Summary, Summary, ARRAYSIZE(Summary)))
            CmdPrint(STD_OUTPUT_HANDLE, L"%-12ls%ls\n", Topic->Name, Summary);
        else
            CmdPrint(STD_OUTPUT_HANDLE, L"%ls\n", Topic->Name);
    }
}

static BOOL
ShowTopic(const TOPIC *Topic)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    WCHAR Program[MAX_PATH], Command[MAX_PATH + 64];
    UINT Length = GetSystemDirectoryW(Program, ARRAYSIZE(Program));
    HRESULT Status;
    BOOL Completed;

    if (!Length || Length >= ARRAYSIZE(Program))
        return FALSE;
    if (FAILED(StringCchCatW(Program, ARRAYSIZE(Program), L"\\")) ||
        FAILED(StringCchCatW(Program, ARRAYSIZE(Program), Topic->Program ? Topic->Program : L"cmd.exe")))
        return FALSE;

    if (Topic->Program)
        Status = StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%ls\" /?", Program);
    else
        Status = StringCchPrintfW(Command, ARRAYSIZE(Command), L"\"%ls\" /d /c help %ls", Program, Topic->Name);
    if (FAILED(Status))
        return FALSE;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (!CreateProcessW(Program, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
        return FALSE;
    CloseHandle(Process.hThread);
    Completed = WaitForSingleObject(Process.hProcess, INFINITE) == WAIT_OBJECT_0;
    CloseHandle(Process.hProcess);
    return Completed;
}

int
wmain(int Count, PWSTR *Arguments)
{
    ULONG Index;

    if (Count == 1)
    {
        ListTopics();
        return 1;
    }
    if (Count != 2 || !wcscmp(Arguments[1], L"/?") || !_wcsicmp(Arguments[1], L"HELP"))
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 1;
    }
    for (Index = 0; Index < ARRAYSIZE(Topics); ++Index)
    {
        if (!_wcsicmp(Arguments[1], Topics[Index].Name))
        {
            if (ShowTopic(&Topics[Index]))
                return 1;
            break;
        }
    }
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_NO_ENTRY, Arguments[1]);
    return 0;
}
