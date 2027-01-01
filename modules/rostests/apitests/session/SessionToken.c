/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the first processes of a session have a token of that session, and what a service can start with it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <wtsapi32.h>
#include <tlhelp32.h>

#define CHILD_RAN 0x5E550000
#define CHILD_INTERACTIVE 0x01
#define CHILD_INPUT_DESKTOP 0x02
#define CHILD_CURSOR 0x04
#define CHILD_USER 0x08
#define CHILD_LOGON_DESKTOP 0x10
#define CHILD_MOVED_TOKEN 0x20

#define INPUT_DESKTOP_ACCESS (DESKTOP_CREATEMENU | DESKTOP_CREATEWINDOW | DESKTOP_ENUMERATE | DESKTOP_HOOKCONTROL | \
                              DESKTOP_WRITEOBJECTS | DESKTOP_READOBJECTS | DESKTOP_SWITCHDESKTOP | GENERIC_WRITE)

static BOOL
SessionHasUser(DWORD Session)
{
    WCHAR *Name;
    DWORD Size;
    BOOL Found;

    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, Session, WTSUserName, &Name, &Size))
        return FALSE;
    Found = Name[0] != 0;
    WTSFreeMemory(Name);
    return Found;
}

static BOOL
MoveTokenCopy(VOID)
{
    HANDLE Own, Copy = NULL;
    DWORD Session = 0;
    BOOL Moved = FALSE;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &Own))
        return FALSE;
    if (DuplicateTokenEx(Own, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Copy))
    {
        Moved = SetTokenInformation(Copy, TokenSessionId, &Session, sizeof(Session));
        CloseHandle(Copy);
    }
    CloseHandle(Own);
    return Moved;
}

static DWORD
ChildReport(VOID)
{
    CURSORINFO Cursor = { sizeof(Cursor) };
    WCHAR Name[64] = L"";
    DWORD Report = CHILD_RAN, Session, Size;
    HDESK Input;

    if (GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, Name, sizeof(Name), &Size) &&
        !_wcsicmp(Name, L"WinSta0"))
    {
        Report |= CHILD_INTERACTIVE;
    }
    Input = OpenInputDesktop(0, FALSE, INPUT_DESKTOP_ACCESS);
    if (Input)
    {
        Report |= CHILD_INPUT_DESKTOP;
        if (SetThreadDesktop(Input) && GetCursorInfo(&Cursor))
            Report |= CHILD_CURSOR;
    }
    if (ProcessIdToSessionId(GetCurrentProcessId(), &Session) && SessionHasUser(Session))
        Report |= CHILD_USER;
    if (OpenDesktopW(L"Winlogon", 0, FALSE, DESKTOP_READOBJECTS))
        Report |= CHILD_LOGON_DESKTOP;
    if (MoveTokenCopy())
        Report |= CHILD_MOVED_TOKEN;
    return Report;
}

static DWORD
FindInSession(PCWSTR Image, DWORD Session)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot;
    DWORD Owner, Found = 0;
    BOOL More;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    for (More = Process32FirstW(Snapshot, &Entry); More && !Found; More = Process32NextW(Snapshot, &Entry))
    {
        if (!_wcsicmp(Entry.szExeFile, Image) && ProcessIdToSessionId(Entry.th32ProcessID, &Owner) && Owner == Session)
            Found = Entry.th32ProcessID;
    }
    CloseHandle(Snapshot);
    return Found;
}

static BOOL
RunChild(HANDLE Token, DWORD *Session, DWORD *Report)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    BOOL Started;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%ls\" SessionToken child", Path);
    Started = CreateProcessAsUserW(Token, NULL, Command, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &Startup, &Info);
    ok(Started, "CreateProcessAsUserW failed with error %lu\n", GetLastError());
    if (!Started)
        return FALSE;

    ok(ProcessIdToSessionId(Info.dwProcessId, Session), "ProcessIdToSessionId failed with error %lu\n", GetLastError());
    WaitForSingleObject(Info.hProcess, INFINITE);
    ok(GetExitCodeProcess(Info.hProcess, Report), "GetExitCodeProcess failed with error %lu\n", GetLastError());
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    ok((*Report & 0xFFFF0000) == CHILD_RAN, "the child ended with 0x%lx\n", *Report);
    return (*Report & 0xFFFF0000) == CHILD_RAN;
}

static VOID
TestSystemInConsole(HANDLE Token, DWORD Console, PCSTR What)
{
    DWORD Session = ~0ul, Report = 0;

    if (!RunChild(Token, &Session, &Report))
        return;
    ok(Session == Console, "%s: the child runs in session %lu, not %lu\n", What, Session, Console);
    ok(Report & CHILD_INTERACTIVE, "%s: the child is not on the interactive window station\n", What);
    ok(Report & CHILD_INPUT_DESKTOP, "%s: the child cannot open the input desktop\n", What);
    ok(Report & CHILD_CURSOR, "%s: the child cannot read the cursor on the input desktop\n", What);
    ok(!(Report & CHILD_USER) == !SessionHasUser(Console), "%s: the child does not see who is signed in\n", What);
}

static VOID
TestUnmoved(HANDLE Token)
{
    DWORD Session = ~0ul, Report = 0;

    if (!RunChild(Token, &Session, &Report))
        return;
    ok(Session == 0, "a service's own child runs in session %lu\n", Session);
    ok(!(Report & CHILD_INTERACTIVE), "a service's own child is on the interactive window station\n");
    ok(!(Report & CHILD_INPUT_DESKTOP), "a service's own child opened the input desktop\n");
}

static VOID
TestUser(DWORD Console)
{
    DWORD Session = ~0ul, Report = 0;
    HANDLE Token;

    if (!WTSQueryUserToken(Console, &Token))
    {
        skip("Nobody is signed in at the console session %lu (error %lu)\n", Console, GetLastError());
        return;
    }
    if (RunChild(Token, &Session, &Report))
    {
        ok(Session == Console, "the user's child runs in session %lu, not %lu\n", Session, Console);
        ok(Report & CHILD_INTERACTIVE, "the user's child is not on the interactive window station\n");
        ok(!(Report & CHILD_LOGON_DESKTOP), "the user's child opened the Winlogon desktop\n");
        ok(!(Report & CHILD_MOVED_TOKEN), "the user's child moved a token to another session\n");
    }
    CloseHandle(Token);
}

/* Runs as SYSTEM in session 0 */
START_TEST(SessionToken)
{
    DWORD Console, Own, Winlogon, Session = ~0ul, Size;
    HANDLE Process, Token = NULL, OwnToken, Moved;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3 && !strcmp(Arguments[2], "child"))
        ExitProcess(ChildReport());

    Console = WTSGetActiveConsoleSessionId();
    Winlogon = FindInSession(L"winlogon.exe", Console);
    ok(Winlogon != 0, "no winlogon.exe in the console session %lu\n", Console);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Winlogon);
    if (!Process || !OpenProcessToken(Process, TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, &Token))
    {
        skip("The token of winlogon.exe cannot be opened (error %lu)\n", GetLastError());
        if (Process)
            CloseHandle(Process);
        return;
    }
    CloseHandle(Process);
    ok(GetTokenInformation(Token, TokenSessionId, &Session, sizeof(Session), &Size),
       "GetTokenInformation failed with error %lu\n", GetLastError());
    ok(Session == Console, "winlogon.exe runs in session %lu with a token of session %lu\n", Console, Session);

    if (!ProcessIdToSessionId(GetCurrentProcessId(), &Own) || Own != 0)
    {
        skip("The test runs in session %lu\n", Own);
        CloseHandle(Token);
        return;
    }
    TestSystemInConsole(Token, Console, "token of winlogon.exe");
    CloseHandle(Token);

    ok(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY, &OwnToken),
       "OpenProcessToken failed with error %lu\n", GetLastError());
    TestUnmoved(OwnToken);
    ok(DuplicateTokenEx(OwnToken, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Moved),
       "DuplicateTokenEx failed with error %lu\n", GetLastError());
    ok(SetTokenInformation(Moved, TokenSessionId, &Console, sizeof(Console)),
       "SetTokenInformation failed with error %lu\n", GetLastError());
    TestSystemInConsole(Moved, Console, "moved token");
    CloseHandle(Moved);
    CloseHandle(OwnToken);

    TestUser(Console);
}
