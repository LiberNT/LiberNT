/*
 * PROJECT:     LiberNT Linux subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows argument reference and lxrun interop child and parent checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <shellapi.h>
#include <sddl.h>
#include <lm.h>
#include <objbase.h>
#include <stdio.h>
#include <wchar.h>

static int Checks, Failures;

static void
Check(int Passed, const char *Name)
{
    Checks++;
    if (!Passed)
    {
        printf("FAIL %s (%lu)\n", Name, GetLastError());
        Failures++;
    }
}

static void
QuoteTable(void)
{
    static const struct
    {
        const WCHAR *Line;
        const WCHAR *Argument;
    } Cases[] = {
        {L"\"p\" \"\"", L""},
        {L"\"p\" \"a b\"", L"a b"},
        {L"\"p\" \"a\tb\"", L"a\tb"},
        {L"\"p\" \"a\\\"b\"", L"a\"b"},
        {L"\"p\" \"x\\\\\"", L"x\\"},
        {L"\"p\" \"x\\\\\\\"y\"", L"x\\\"y"},
        {L"\"p\" \"a\\\\b\"", L"a\\\\b"},
        {L"\"p\" \"&|<>^%\"", L"&|<>^%"},
        {L"\"p\" \"\x03bb\"", L"\x03bb"}
    };
    unsigned i;
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        int Count = 0;
        WCHAR **Argv = CommandLineToArgvW(Cases[i].Line, &Count);
        Check(Argv && Count == 2 && !wcscmp(Argv[0], L"p") && !wcscmp(Argv[1], Cases[i].Argument), "CommandLineToArgvW");
        if (Argv)
            LocalFree(Argv);
    }
}

static BOOL
Identity(HANDLE Token, char *Buffer, DWORD Capacity)
{
    TOKEN_STATISTICS Statistics;
    DWORD Size, Session;
    TOKEN_ELEVATION Elevation;
    BYTE User[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    BYTE Integrity[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
    LPSTR Sid = NULL;
    BOOL Ok;

    Ok = GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Size) &&
         GetTokenInformation(Token, TokenUser, User, sizeof(User), &Size) &&
         GetTokenInformation(Token, TokenIntegrityLevel, Integrity, sizeof(Integrity), &Size) &&
         GetTokenInformation(Token, TokenSessionId, &Session, sizeof(Session), &Size) &&
         GetTokenInformation(Token, TokenElevation, &Elevation, sizeof(Elevation), &Size) &&
         ConvertSidToStringSidA(((TOKEN_USER *)User)->User.Sid, &Sid);
    if (Ok)
    {
        PSID Label = ((TOKEN_MANDATORY_LABEL *)Integrity)->Label.Sid;
        snprintf(Buffer, Capacity, "%s session=%lu elevation=%lu integrity=%lu restricted=%d logon=%lx-%lx", Sid, Session,
                 Elevation.TokenIsElevated, *GetSidSubAuthority(Label, *GetSidSubAuthorityCount(Label) - 1), IsTokenRestricted(Token),
                 Statistics.AuthenticationId.HighPart, Statistics.AuthenticationId.LowPart);
        LocalFree(Sid);
    }
    return Ok;
}

static BOOL
StartLauncher(HANDLE Token, WCHAR *Cmd, STARTUPINFOW *Start, PROCESS_INFORMATION *Process)
{
    if (Token)
        return CreateProcessAsUserW(Token, NULL, Cmd, NULL, NULL, TRUE, 0, NULL, NULL, Start, Process);
    return CreateProcessW(NULL, Cmd, NULL, NULL, TRUE, 0, NULL, NULL, Start, Process);
}

static BOOL
RunJoined(const WCHAR *Root, HANDLE Token)
{
    WCHAR Cmd[MAX_PATH + 64];
    STARTUPINFOW Start = {sizeof(Start)};
    PROCESS_INFORMATION Process;
    DWORD Exit = 0;

    char User[256];
    WCHAR Path[32768];
    DWORD Size = GetEnvironmentVariableW(L"Path", Path, ARRAYSIZE(Path));
    BOOL Started;

    swprintf(Cmd, ARRAYSIZE(Cmd), L"lxrun.exe -j -r \"%ls\" /interop joined", Root);
    if (!Size || Size >= ARRAYSIZE(Path) || !Identity(Token ? Token : GetCurrentProcessToken(), User, sizeof(User)) ||
        !SetEnvironmentVariableA("LX_JOIN", User) || !SetEnvironmentVariableW(L"Path", Root))
        return FALSE;
    Started = StartLauncher(Token, Cmd, &Start, &Process);
    SetEnvironmentVariableW(L"Path", Path);
    SetEnvironmentVariableA("LX_JOIN", NULL);
    if (!Started)
        return FALSE;
    CloseHandle(Process.hThread);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Exit);
    CloseHandle(Process.hProcess);
    printf("join expected %s exit=%lu\n", User, Exit);
    return Exit == 43;
}

static BOOL
RunRelay(const WCHAR *Root, BOOL Terminal, BOOL Join, HANDLE First, HANDLE Second)
{
    WCHAR Cmd[MAX_PATH * 2 + 64];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    SECURITY_ATTRIBUTES Attr = {sizeof(Attr), NULL, TRUE};
    HANDLE Input, Output, Child;
    DWORD Result, Size, Pid;
    BOOL Ok;
    char Text[16];

    if (!CreatePipe(&Input, &Output, &Attr, 0))
        return FALSE;
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = Output;
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    swprintf(Cmd, ARRAYSIZE(Cmd), L"lxrun.exe -n %ls -r \"%ls\" /interop \"%ls\" %ls",
             Terminal ? L"-t" : L"", Root, Root, Terminal ? L"tty" : L"hold");
    Ok = SetHandleInformation(Input, HANDLE_FLAG_INHERIT, 0) &&
         StartLauncher(First, Cmd, &Startup, &Process);
    CloseHandle(Output);
    if (Ok)
    {
        CloseHandle(Process.hThread);
        if (Terminal)
        {
            Ok = ReadFile(Input, Text, sizeof(Text), &Size, NULL) && Size >= 3 && !memcmp(Text, "tty", 3);
            WaitForSingleObject(Process.hProcess, INFINITE);
            Ok = Ok && GetExitCodeProcess(Process.hProcess, &Result) && Result == 43;
        }
        else
        {
            Ok = ReadFile(Input, &Pid, sizeof(Pid), &Size, NULL) && Size == sizeof(Pid);
            Child = Ok ? OpenProcess(SYNCHRONIZE, FALSE, Pid) : NULL;
            Ok = Child && WaitForSingleObject(Child, 0) == WAIT_TIMEOUT;
            if (Ok && Join)
                Ok = RunJoined(Root, Second);
            if (TerminateProcess(Process.hProcess, 17))
            {
                WaitForSingleObject(Process.hProcess, INFINITE);
                Ok = Ok && WaitForSingleObject(Child, INFINITE) == WAIT_OBJECT_0;
            }
            else
                Ok = FALSE;
            if (Child)
                CloseHandle(Child);
        }
        CloseHandle(Process.hProcess);
    }
    CloseHandle(Input);
    return Ok;
}

static BOOL
RunLimited(BOOL Low, BOOL Restricted, BOOL Disabled)
{
    HANDLE Token, Limited = NULL;
    BYTE Admin[SECURITY_MAX_SID_SIZE], Label[SECURITY_MAX_SID_SIZE];
    BYTE User[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    BYTE Logon[sizeof(TOKEN_GROUPS) + SECURITY_MAX_SID_SIZE];
    BYTE World[SECURITY_MAX_SID_SIZE], Users[SECURITY_MAX_SID_SIZE], Auth[SECURITY_MAX_SID_SIZE];
    SID_AND_ATTRIBUTES Deny = {Admin, 0}, Restrict[] = {{World, 0}, {Users, 0}, {Auth, 0}, {NULL, 0}, {NULL, 0}};
    DWORD WorldSize = sizeof(World), UsersSize = sizeof(Users), AuthSize = sizeof(Auth);
    TOKEN_MANDATORY_LABEL Level = {{Label, SE_GROUP_INTEGRITY}};
    DWORD Size = sizeof(Admin), Exit = 1;
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    WCHAR Cmd[64];
    BOOL Ok;

    wcscpy(Cmd, Restricted ? L"lxinterop_apitest.exe restricted" : L"lxinterop_apitest.exe limited");
    if (Disabled)
        wcscpy(Cmd, L"lxinterop_apitest.exe disabled");
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &Token))
        return FALSE;
    if (!GetTokenInformation(Token, TokenUser, User, sizeof(User), &Size) ||
        !GetTokenInformation(Token, TokenLogonSid, Logon, sizeof(Logon), &Size) ||
        ((TOKEN_GROUPS *)Logon)->GroupCount != 1)
    {
        CloseHandle(Token);
        return FALSE;
    }
    Restrict[3].Sid = ((TOKEN_USER *)User)->User.Sid;
    Restrict[4].Sid = ((TOKEN_GROUPS *)Logon)->Groups[0].Sid;
    Size = sizeof(Admin);
    Ok = CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Admin, &Size) &&
         CreateWellKnownSid(WinWorldSid, NULL, World, &WorldSize) &&
         CreateWellKnownSid(WinBuiltinUsersSid, NULL, Users, &UsersSize) &&
         CreateWellKnownSid(WinAuthenticatedUserSid, NULL, Auth, &AuthSize) &&
         CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 1, &Deny, 0, NULL, Restricted ? ARRAYSIZE(Restrict) : 0,
                               Restricted ? Restrict : NULL, &Limited);
    Size = sizeof(Label);
    Startup.dwFlags = STARTF_USESTDHANDLES;
    Startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    if (Ok && CreateWellKnownSid(Low ? WinLowLabelSid : WinMediumLabelSid, NULL, Label, &Size) &&
        SetTokenInformation(Limited, TokenIntegrityLevel, &Level, sizeof(Level) + Size) &&
        CreateProcessAsUserW(Limited, NULL, Cmd, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Exit);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    else
        printf("limited launch error=%lu\n", GetLastError());
    if (!Exit && !Disabled && !Low && !Restricted)
    {
        WCHAR Root[MAX_PATH];
        GetCurrentDirectoryW(ARRAYSIZE(Root), Root);
        Check(RunRelay(Root, FALSE, TRUE, NULL, Limited), "filtered join to elevated instance");
        Check(RunRelay(Root, FALSE, TRUE, Limited, NULL), "elevated join to filtered instance");
    }
    printf("limited exit=%lx\n", Exit);
    if (Limited)
        CloseHandle(Limited);
    CloseHandle(Token);
    return Exit == 0;
}

static BOOL
BatchFixture(void)
{
    static const char Script[] = "@exit /b %1\r\n";
    DWORD Size;
    HANDLE File;
    BOOL Ok;

    File = CreateFileW(L"interop.cmd", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Script, sizeof(Script) - 1, &Size, NULL) && Size == sizeof(Script) - 1;
    CloseHandle(File);
    if (!Ok)
        DeleteFileW(L"interop.cmd");
    return Ok;
}

static BOOL
RunDisabled(void)
{
    static const char Config[] = "[interop]\nenabled=false\n";
    DWORD Size;
    HANDLE File;
    BOOL Ok;

    if (!CreateDirectoryW(L"etc", NULL))
        return FALSE;
    File = CreateFileW(L"etc\\wsl.conf", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    Ok = File != INVALID_HANDLE_VALUE;
    if (Ok)
    {
        Ok = WriteFile(File, Config, sizeof(Config) - 1, &Size, NULL) && Size == sizeof(Config) - 1;
        CloseHandle(File);
        Ok = Ok && RunLimited(FALSE, FALSE, TRUE);
        Ok = DeleteFileW(L"etc\\wsl.conf") && Ok;
    }
    return RemoveDirectoryW(L"etc") && Ok;
}

static BOOL
RunStandard(void)
{
    WCHAR Name[20], Password[64], Cmd[] = L"lxinterop_apitest.exe standard";
    GUID Id;
    USER_INFO_1 Account = {0};
    WCHAR Path[MAX_PATH], Directory[MAX_PATH];
    STARTUPINFOW Start = {sizeof(Start)};
    PROCESS_INFORMATION Process;
    DWORD Status, Exit = 1;

    if (FAILED(CoCreateGuid(&Id)))
        return FALSE;
    swprintf(Name, ARRAYSIZE(Name), L"LxTest%08lx", Id.Data1);
    wcscpy(Password, L"Lx9!");
    if (!StringFromGUID2(&Id, Password + 4, ARRAYSIZE(Password) - 4))
        return FALSE;
    Account.usri1_name = Name;
    Account.usri1_password = Password;
    Account.usri1_priv = USER_PRIV_USER;
    Account.usri1_flags = UF_SCRIPT;
    Status = NetUserAdd(NULL, 1, (BYTE *)&Account, NULL);
    if (Status)
    {
        printf("test user creation error=%lu\n", Status);
        return FALSE;
    }
    Start.dwFlags = STARTF_USESTDHANDLES;
    Start.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    Start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    Start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    GetCurrentDirectoryW(ARRAYSIZE(Directory), Directory);
    if (CreateProcessWithLogonW(Name, L".", Password, 0, Path, Cmd, 0, NULL, Directory, &Start, &Process))
    {
        WaitForSingleObject(Process.hProcess, INFINITE);
        GetExitCodeProcess(Process.hProcess, &Exit);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
        printf("normal test exit=%lu\n", Exit);
    }
    else
        printf("standard launch error=%lu\n", GetLastError());
    SecureZeroMemory(Password, sizeof(Password));
    Status = NetUserDel(NULL, Name);
    Check(!Status, "remove temporary account");
    return Exit == 0;
}

static int
Child(int Argc, WCHAR **Argv)
{
    DWORD i, Flags, Inherited = 0;
    char User[256] = {0}, Value[MAX_PATH], Line[32];
    WCHAR *Env = GetEnvironmentStringsW(), *Entry;

    for (i = 0; i < 3; i++)
    {
        if (GetFileType(GetStdHandle(STD_INPUT_HANDLE - i)) != FILE_TYPE_PIPE)
            return 60 + i;
        Check(TRUE, "stream type");
    }
    HANDLE Directory = NULL;
    for (i = 4; i < 65536; i += 4)
    {
        HANDLE Handle = (HANDLE)(ULONG_PTR)i;
        if (!GetHandleInformation(Handle, &Flags) || !(Flags & HANDLE_FLAG_INHERIT))
            continue;
        if (Handle == GetStdHandle(STD_INPUT_HANDLE) || Handle == GetStdHandle(STD_OUTPUT_HANDLE) ||
            Handle == GetStdHandle(STD_ERROR_HANDLE))
            Inherited++;
        else
        {
            Check(!Directory && GetFileType(Handle) == FILE_TYPE_DISK, "extra inheritable handle");
            Directory = Handle;
        }
    }
    Check(Inherited == 3, "standard handle count");
    printf("handles=%lu cwd=%u\n", Inherited, Directory != NULL);
    Check(Identity(GetCurrentProcessToken(), User, sizeof(User)), "identity");
    Check(GetEnvironmentVariableA("LX_EXPECT", Value, sizeof(Value)) && !strcmp(Value, User), "owner");
    printf("child %s\n", User);
    Check(!wcscmp(Argv[0], L"alias/with spaces"), "preserve custom argv[0]");
    Check(Argc == 6 && !wcscmp(Argv[2], L"") && !wcscmp(Argv[3], L"a b") &&
          !wcscmp(Argv[4], L"x\\\"y") && !wcscmp(Argv[5], L"z\\"), "arguments");
    for (i = 0; i < (DWORD)Argc; ++i)
        printf("arg[%lu]=%ls\n", i, Argv[i]);
    if (Env)
    {
        for (Entry = Env; *Entry; Entry += wcslen(Entry) + 1)
        {
            WCHAR *End = wcschr(Entry, '=');
            if (End && End > Entry)
                printf("env=%.*ls\n", (int)(End - Entry), Entry);
        }
        FreeEnvironmentStringsW(Env);
    }
    Check(GetEnvironmentVariableA("LX_SENT", Value, sizeof(Value)) == 3 && !strcmp(Value, "yes"), "WSLENV /w");
    Check(!GetEnvironmentVariableA("LX_PRIVATE", Value, sizeof(Value)), "unlisted");
    Check(!GetEnvironmentVariableA("LX_IN", Value, sizeof(Value)), "WSLENV /u");
    {
        char Cwd[MAX_PATH] = {0}, Paths[MAX_PATH * 2 + 2] = {0}, Expected[MAX_PATH * 2 + 2];
        Check(GetCurrentDirectoryA(sizeof(Cwd), Cwd) && GetEnvironmentVariableA("LX_CWD", Value, sizeof(Value)) &&
              !_stricmp(Cwd, Value), "working directory");
        snprintf(Expected, sizeof(Expected), "%s;%.*s", Cwd, (int)strlen(Cwd) - 5, Cwd);
        Check(GetEnvironmentVariableA("LX_PATH", Paths, sizeof(Paths)) && !_stricmp(Paths, Expected), "WSLENV /plw");
        if (_stricmp(Paths, Expected))
            printf("expected %s, received %s\n", Expected, Paths);
    }
    if (Directory)
    {
        WCHAR System[MAX_PATH];
        Check(GetSystemDirectoryW(System, ARRAYSIZE(System)) && SetCurrentDirectoryW(System) &&
              !GetHandleInformation(Directory, &Flags) && GetLastError() == ERROR_INVALID_HANDLE, "RTL cwd handle lifetime");
    }
    Check(fgets(Line, sizeof(Line), stdin) && !strcmp(Line, "hello\n"), "stdin");
    fprintf(stderr, "stderr-ok\n");
    printf("child checks=%d failures=%d\n", Checks, Failures);
    return Failures ? 1 : 293;
}

int
wmain(int Argc, WCHAR **Argv)
{
    WCHAR Cmd[MAX_PATH * 2 + 64];
    STARTUPINFOW Startup = {sizeof(Startup)};
    PROCESS_INFORMATION Process;
    WCHAR Root[MAX_PATH];
    char User[256] = {0};
    DWORD Exit = 0;
    HANDLE Canary;
    SECURITY_ATTRIBUTES Attr = {sizeof(Attr), NULL, TRUE};

    if (Argc == 2 && !wcscmp(Argv[1], L"quote"))
        QuoteTable();
    else if (Argc == 2 && !wcscmp(Argv[1], L"hold"))
    {
        HANDLE Event = CreateEventW(NULL, FALSE, FALSE, NULL);
        DWORD Pid = GetCurrentProcessId(), Size;
        if (Event && WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), &Pid, sizeof(Pid), &Size, NULL) && Size == sizeof(Pid))
            WaitForSingleObject(Event, INFINITE);
        if (Event)
            CloseHandle(Event);
        return 42;
    }
    else if (Argc == 2 && !wcscmp(Argv[1], L"joined"))
    {
        char Expected[256];
        return Identity(GetCurrentProcessToken(), User, sizeof(User)) &&
               GetEnvironmentVariableA("LX_JOIN", Expected, sizeof(Expected)) &&
               !strcmp(Expected, User) ? 43 : 45;
    }
    else if (Argc == 2 && !wcscmp(Argv[1], L"tty"))
    {
        DWORD Size;
        return WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "tty\n", 4, &Size, NULL) && Size == 4 ? 43 : 44;
    }
    else if (Argc == 2 && !wcscmp(Argv[1], L"block"))
    {
        DWORD Size;
        char Byte;
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), "R", 1, &Size, NULL) || Size != 1)
            return 2;
        ReadFile(GetStdHandle(STD_INPUT_HANDLE), &Byte, 1, &Size, NULL);
        return 3;
    }
    else if (Argc > 1 && !wcscmp(Argv[1], L"child"))
        return Child(Argc, Argv);
    else
    {
        if (Argc == 2 && !wcscmp(Argv[1], L"vm") && !BatchFixture())
        {
            Check(FALSE, "batch fixture");
            return 1;
        }
        Check(Identity(GetCurrentProcessToken(), User, sizeof(User)), "parent identity");
        if (Argc == 2 && !wcscmp(Argv[1], L"standard"))
            Check(strstr(User, " elevation=0 ") != NULL && !strstr(User, "-500 session="), "standard account");
        if (Argc == 2 && !wcscmp(Argv[1], L"restricted"))
            Check(strstr(User, " restricted=1") != NULL, "restricting SID");
        printf("parent %s\n", User);
        SetEnvironmentVariableA("LX_EXPECT", User);
        GetCurrentDirectoryW(ARRAYSIZE(Root), Root);
        Canary = CreateEventW(&Attr, TRUE, FALSE, NULL);
        Check(Canary != NULL, "inheritable canary");
        WCHAR Subdir[MAX_PATH + 8];
        swprintf(Subdir, ARRAYSIZE(Subdir), L"%ls\\host", Root);
        SetEnvironmentVariableW(L"LX_CWD", Subdir);
        SetEnvironmentVariableW(L"LX_FROM", L"host");
        SetEnvironmentVariableW(L"WSLENV", L"LX_FROM/u");
        swprintf(Cmd, ARRAYSIZE(Cmd), L"lxrun.exe -n -r \"%ls\" /interop \"%ls\"", Root, Root);
        if (CreateProcessW(NULL, Cmd, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
        {
            WaitForSingleObject(Process.hProcess, INFINITE);
            GetExitCodeProcess(Process.hProcess, &Exit);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
            printf("lxrun exit=%lu\n", Exit);
            if (Argc == 2 && !wcscmp(Argv[1], L"disabled"))
                Check(Exit == 12 && strstr(User, " elevation=0 "), "wsl.conf disabled");
            else
                Check(Exit == 37, "lxrun round trip");
        }
        else
            Check(FALSE, "start lxrun");
        if (Argc == 2 && !wcscmp(Argv[1], L"limited") && strstr(User, " integrity=8192 "))
        {
            Check(RunRelay(Root, TRUE, FALSE, NULL, NULL), "terminal relay");
            Check(RunRelay(Root, FALSE, FALSE, NULL, NULL), "broker exit kills running child");
        }
        if (Argc == 2 && !wcscmp(Argv[1], L"standard"))
            Check(RunRelay(Root, FALSE, TRUE, NULL, NULL), "joined PATH and broker loss");
        CloseHandle(Canary);
        fflush(stdout);
        if (Argc == 2 && !wcscmp(Argv[1], L"vm") && strstr(User, " elevation=1 "))
        {
            Check(RunDisabled(), "disabled policy");
            Check(RunLimited(FALSE, FALSE, FALSE), "limited token");
            Check(RunLimited(TRUE, FALSE, FALSE), "low integrity token");
            Check(RunLimited(FALSE, TRUE, FALSE), "restricted token");
            Check(RunStandard(), "normal user");
            Check(DeleteFileW(L"interop.cmd"), "remove batch fixture");
        }
    }
    printf("lxinterop checks=%d failures=%d\n", Checks, Failures);
    return !!Failures;
}
