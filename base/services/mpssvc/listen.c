/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ask the user about programs that listen without a rule
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <iphlpapi.h>
#include <objbase.h>
#include <oleauto.h>
#include <netfw.h>
#include <userenv.h>
#include <wtsapi32.h>

#include "mpssvc_policy.h"

#define MPS_MAX_ASKED 128

static WCHAR MpsAsked[MPS_MAX_ASKED][MAX_PATH];
static ULONG MpsAskedCount;
static WCHAR MpsPendingPath[MAX_PATH];
static BOOL MpsPendingAdministrator;
static HANDLE MpsPendingProcess;

static BOOL
MpsWasAsked(
    _In_ PCWSTR Path)
{
    ULONG Index;

    for (Index = 0; Index < MpsAskedCount; Index++)
    {
        if (!_wcsicmp(MpsAsked[Index], Path))
            return TRUE;
    }
    return FALSE;
}

static BOOL
MpsIsAdministrator(
    _In_ HANDLE Token)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD SidSize = sizeof(Sid);
    DWORD Size = 0, Index;
    TOKEN_GROUPS *Groups;
    BOOL Result = FALSE;

    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &SidSize))
        return FALSE;
    GetTokenInformation(Token, TokenGroups, NULL, 0, &Size);
    Groups = malloc(Size);
    if (Groups != NULL && GetTokenInformation(Token, TokenGroups, Groups, Size, &Size))
    {
        for (Index = 0; Index < Groups->GroupCount && !Result; Index++)
            Result = EqualSid(Groups->Groups[Index].Sid, Sid);
    }
    free(Groups);
    return Result;
}

static BOOL
MpsStartPrompt(
    _In_ DWORD Session,
    _In_ PCWSTR Path,
    _In_ ULONG Profiles)
{
    WCHAR Module[MAX_PATH];
    WCHAR Command[2 * MAX_PATH + 32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    PVOID Environment = NULL;
    HANDLE Token;
    DWORD Length;
    BOOL Started;

    Length = GetModuleFileNameW(NULL, Module, ARRAYSIZE(Module));
    if (Length == 0 || Length == ARRAYSIZE(Module) || !WTSQueryUserToken(Session, &Token))
        return FALSE;

    if (!CreateEnvironmentBlock(&Environment, Token, FALSE))
        Environment = NULL;
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%s\" /prompt %lu \"%s\"", Module, Profiles, Path);
    Command[ARRAYSIZE(Command) - 1] = UNICODE_NULL;
    Startup.lpDesktop = (LPWSTR)L"winsta0\\default";

    Started = CreateProcessAsUserW(Token, Module, Command, NULL, NULL, FALSE,
                                   DETACHED_PROCESS | CREATE_UNICODE_ENVIRONMENT,
                                   Environment, NULL, &Startup, &Process);
    if (Started)
    {
        CloseHandle(Process.hThread);
        MpsPendingProcess = Process.hProcess;
        MpsPendingAdministrator = MpsIsAdministrator(Token);
        lstrcpynW(MpsPendingPath, Path, ARRAYSIZE(MpsPendingPath));
    }

    if (Environment != NULL)
        DestroyEnvironmentBlock(Environment);
    CloseHandle(Token);
    return Started;
}

static BOOL
MpsExamineProgram(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Path,
    _In_ DWORD Session,
    _In_ ULONG Profiles)
{
    WCHAR Windows[MAX_PATH];
    UINT WindowsLength;
    ULONG Ask;

    if (Session == 0 || MpsWasAsked(Path))
        return FALSE;

    WindowsLength = GetSystemWindowsDirectoryW(Windows, ARRAYSIZE(Windows));
    if (WindowsLength != 0 && WindowsLength < ARRAYSIZE(Windows) &&
        !_wcsnicmp(Path, Windows, WindowsLength) && Path[WindowsLength] == L'\\')
        return FALSE;

    Ask = MpsGetNotificationProfiles(PolicyKey, Path, Profiles);
    return Ask != 0 && MpsStartPrompt(Session, Path, Ask);
}

static BOOL
MpsExamineProcess(
    _In_ HKEY PolicyKey,
    _In_ DWORD ProcessId,
    _In_ ULONG Profiles)
{
    WCHAR Path[MAX_PATH];
    DWORD Size = ARRAYSIZE(Path);
    DWORD Session;
    HANDLE Process;
    BOOL Found;

    if (!ProcessIdToSessionId(ProcessId, &Session))
        return FALSE;
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (Process == NULL)
        return FALSE;
    Found = QueryFullProcessImageNameW(Process, 0, Path, &Size);
    CloseHandle(Process);
    return Found && MpsExamineProgram(PolicyKey, Path, Session, Profiles);
}

VOID
MpsAskAboutProgram(
    _In_ HKEY PolicyKey,
    _In_ PCWSTR Path,
    _In_ DWORD Session,
    _In_ ULONG Profiles)
{
    if (Session == 0xFFFFFFFF)
        Session = WTSGetActiveConsoleSessionId();

    if (MpsPendingProcess == NULL && Session != 0xFFFFFFFF)
        MpsExamineProgram(PolicyKey, Path, Session, Profiles);
}

static PVOID
MpsReadListeners(
    _In_ ULONG Family)
{
    PVOID Table = NULL;
    DWORD Size = 0, Error, Attempt;

    for (Attempt = 0; Attempt < 4; Attempt++)
    {
        Error = GetExtendedTcpTable(Table, &Size, FALSE, Family, TCP_TABLE_OWNER_PID_LISTENER, 0);
        if (Error == NO_ERROR && Table != NULL)
            return Table;
        if (Error != ERROR_INSUFFICIENT_BUFFER)
            break;
        free(Table);
        Table = malloc(Size);
        if (Table == NULL)
            return NULL;
    }
    free(Table);
    return NULL;
}

HANDLE
MpsScanListeners(
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles)
{
    static const UCHAR Loopback6[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    MIB_TCPTABLE_OWNER_PID *Table4;
    MIB_TCP6TABLE_OWNER_PID *Table6;
    DWORD Index;

    if (MpsPendingProcess != NULL)
        return MpsPendingProcess;

    Table4 = MpsReadListeners(AF_INET);
    for (Index = 0; Table4 != NULL && Index < Table4->dwNumEntries && MpsPendingProcess == NULL; Index++)
    {
        if ((Table4->table[Index].dwLocalAddr & 0xff) != 127)
            MpsExamineProcess(PolicyKey, Table4->table[Index].dwOwningPid, Profiles);
    }
    free(Table4);

    Table6 = MpsReadListeners(AF_INET6);
    for (Index = 0; Table6 != NULL && Index < Table6->dwNumEntries && MpsPendingProcess == NULL; Index++)
    {
        if (memcmp(Table6->table[Index].ucLocalAddr, Loopback6, sizeof(Loopback6)) != 0)
            MpsExamineProcess(PolicyKey, Table6->table[Index].dwOwningPid, Profiles);
    }
    free(Table6);

    return MpsPendingProcess;
}

static BOOL
MpsAddProgramRule(
    _In_ INetFwRules *Rules,
    _In_ PCWSTR Path,
    _In_ NET_FW_ACTION Action,
    _In_ LONG Protocol,
    _In_ ULONG Profiles)
{
    PCWSTR Leaf = wcsrchr(Path, L'\\');
    BSTR Name = SysAllocString(Leaf != NULL ? Leaf + 1 : Path);
    BSTR Application = SysAllocString(Path);
    INetFwRule *Rule;
    BOOL Added = FALSE;

    if (Name != NULL && Application != NULL &&
        SUCCEEDED(CoCreateInstance(&CLSID_NetFwRule, NULL, CLSCTX_INPROC_SERVER, &IID_INetFwRule, (void **)&Rule)))
    {
        if (SUCCEEDED(INetFwRule_put_Name(Rule, Name)) &&
            SUCCEEDED(INetFwRule_put_ApplicationName(Rule, Application)) &&
            SUCCEEDED(INetFwRule_put_Protocol(Rule, Protocol)) &&
            SUCCEEDED(INetFwRule_put_Direction(Rule, NET_FW_RULE_DIR_IN)) &&
            SUCCEEDED(INetFwRule_put_Action(Rule, Action)) &&
            SUCCEEDED(INetFwRule_put_Profiles(Rule, Profiles)) &&
            SUCCEEDED(INetFwRule_put_Enabled(Rule, VARIANT_TRUE)))
        {
            Added = SUCCEEDED(INetFwRules_Add(Rules, Rule));
        }
        INetFwRule_Release(Rule);
    }

    SysFreeString(Name);
    SysFreeString(Application);
    return Added;
}

static VOID
MpsRemember(
    _In_ PCWSTR Path)
{
    if (MpsAskedCount < MPS_MAX_ASKED && !MpsWasAsked(Path))
        lstrcpynW(MpsAsked[MpsAskedCount++], Path, MAX_PATH);
}

VOID
MpsFinishPrompt(VOID)
{
    INetFwPolicy2 *Policy;
    INetFwRules *Rules;
    DWORD Answer = 0;
    ULONG Allow, Block;
    BOOL Recorded = FALSE;

    if (MpsPendingProcess == NULL)
        return;
    if (!GetExitCodeProcess(MpsPendingProcess, &Answer))
        Answer = 0;
    CloseHandle(MpsPendingProcess);
    MpsPendingProcess = NULL;

    MpsGetAnswerProfiles(Answer, MpsPendingAdministrator, &Allow, &Block);
    if ((Allow | Block) == 0 ||
        FAILED(CoCreateInstance(&CLSID_NetFwPolicy2, NULL, CLSCTX_INPROC_SERVER,
                                &IID_INetFwPolicy2, (void **)&Policy)))
    {
        MpsRemember(MpsPendingPath);
        return;
    }

    if (SUCCEEDED(INetFwPolicy2_get_Rules(Policy, &Rules)))
    {
        static const LONG Protocols[] = { IPPROTO_TCP, IPPROTO_UDP };
        ULONG Index;

        Recorded = TRUE;
        for (Index = 0; Index < ARRAYSIZE(Protocols); Index++)
        {
            if (Allow != 0)
                Recorded &= MpsAddProgramRule(Rules, MpsPendingPath, NET_FW_ACTION_ALLOW, Protocols[Index], Allow);
            if (Block != 0)
                Recorded &= MpsAddProgramRule(Rules, MpsPendingPath, NET_FW_ACTION_BLOCK, Protocols[Index], Block);
        }
        INetFwRules_Release(Rules);
    }
    INetFwPolicy2_Release(Policy);
    if (!Recorded)
        MpsRemember(MpsPendingPath);
}
