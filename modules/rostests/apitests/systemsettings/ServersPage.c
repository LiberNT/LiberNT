/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Network folders page of the Settings app: connected and remembered drives, and saved accounts
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#include <windows.h>
#include <ntstatus.h>
#include <winnetwk.h>
#include <wincred.h>

#define TARGET L"lnt-saved-server"
#define ACCOUNT L"account|" TARGET
#define ABSENT L"\\\\192.0.2.55\\share"

/* Runs the page of the Settings app; Detail gets what the row Title of that kind says. */
static DWORD
RunPage(PCWSTR Arguments, PCWSTR Kind, PCWSTR Title, PWSTR Detail, SIZE_T Chars, PBOOL Found)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 3], Text[1024], Row[512];
    STARTUPINFOW Startup = { sizeof(Startup) };
    DWORD Code = MAXDWORD, Status;
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL Exited = FALSE;
    SIZE_T Bytes, Read;
    PWSTR Place;

    *Found = FALSE;
    wsprintfW(Row, L" | %s | %s | ", Kind, Title);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest %s", Path, Arguments);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
        return GetLastError();
    /* only a test that fails waits this long */
    while (!Exited && WaitForDebugEventEx(&Event, 300000))
    {
        Status = DBG_CONTINUE;
        switch (Event.dwDebugEventCode)
        {
            case OUTPUT_DEBUG_STRING_EVENT:
                Bytes = min(Event.u.DebugString.nDebugStringLength, _countof(Text) - 1) * sizeof(WCHAR);
                if (!Event.u.DebugString.fUnicode ||
                    !ReadProcessMemory(Info.hProcess, Event.u.DebugString.lpDebugStringData, Text, Bytes, &Read))
                    break;
                Text[Read / sizeof(WCHAR)] = UNICODE_NULL;
                Place = wcsncmp(Text, L"SETROWS: ", 9) && wcsncmp(Text, L"SETTRAIL: ", 10) ? NULL : wcsstr(Text, Row);
                if (!Place)
                    break;
                *Found = TRUE;
                lstrcpynW(Detail, Place + lstrlenW(Row), (int)Chars);
                Place = wcspbrk(Detail, L"\r\n");
                if (Place)
                    *Place = UNICODE_NULL;
                break;
            case EXCEPTION_DEBUG_EVENT:
                if (Event.u.Exception.ExceptionRecord.ExceptionCode != EXCEPTION_BREAKPOINT)
                    Status = DBG_EXCEPTION_NOT_HANDLED;
                break;
            case CREATE_PROCESS_DEBUG_EVENT:
                if (Event.u.CreateProcessInfo.hFile)
                    CloseHandle(Event.u.CreateProcessInfo.hFile);
                break;
            case LOAD_DLL_DEBUG_EVENT:
                if (Event.u.LoadDll.hFile)
                    CloseHandle(Event.u.LoadDll.hFile);
                break;
            case EXIT_PROCESS_DEBUG_EVENT:
                Exited = TRUE;
                Code = Event.u.ExitProcess.dwExitCode;
                break;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Status);
    }
    if (!Exited)
        TerminateProcess(Info.hProcess, Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL
PageHas(PCWSTR Page, PCWSTR Kind, PCWSTR Title, PWSTR Detail, SIZE_T Chars)
{
    WCHAR Arguments[512];
    DWORD Code;
    BOOL Found;

    Detail[0] = UNICODE_NULL;
    wsprintfW(Arguments, L"settings-rows network-folders \"%s\"", Page);
    Code = RunPage(Arguments, Kind, Title, Detail, Chars, &Found);
    ok(Code == 0, "The page '%ls' ended with %lu\n", Page, Code);
    return Found;
}

/* Detail gets what the row says afterwards */
static BOOL
Press(PCWSTR Page, PCWSTR Kind, PCWSTR Title, PWSTR Detail, SIZE_T Chars)
{
    WCHAR Arguments[512];
    DWORD Code;
    BOOL Found;

    Detail[0] = UNICODE_NULL;
    wsprintfW(Arguments, L"settings-press network-folders \"%s\" \"%s\"", Title, Page);
    Code = RunPage(Arguments, Kind, Title, Detail, Chars, &Found);
    ok(Code == 0, "'%ls' on '%ls' was not pressed: %lu\n", Title, Page, Code);
    return Found;
}

static WCHAR
FreeLetter(VOID)
{
    DWORD Used = GetLogicalDrives();
    WCHAR Letter, Key[] = L"Network\\?";
    HKEY Network;

    for (Letter = L'T'; Letter > L'F'; Letter--)
    {
        Key[8] = Letter;
        if (Used & (1 << (Letter - L'A')))
            continue;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, Key, 0, KEY_READ, &Network) != ERROR_SUCCESS)
            return Letter;
        RegCloseKey(Network);
    }
    return UNICODE_NULL;
}

static BOOL
IsRemembered(WCHAR Letter)
{
    WCHAR Key[] = L"Network\\?";
    HKEY Network;

    Key[8] = Letter;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, Key, 0, KEY_READ, &Network) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Network);
    return TRUE;
}

static VOID
CheckAccount(VOID)
{
    CREDENTIALW Credential = { 0 };
    PCREDENTIALW Saved;
    WCHAR Detail[256];
    DWORD Error;

    Credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    Credential.TargetName = (PWSTR)TARGET;
    Credential.UserName = (PWSTR)TARGET L"\\someone";
    Credential.CredentialBlob = (PBYTE)L"secret";
    Credential.CredentialBlobSize = 6 * sizeof(WCHAR);
    Credential.Persist = CRED_PERSIST_SESSION;
    ok(!PageHas(L"", L"Navigate", TARGET, Detail, _countof(Detail)), "An account that is not saved is listed\n");
    ok(CredWriteW(&Credential, 0), "CredWriteW failed: %lu\n", GetLastError());
    ok(PageHas(L"", L"Navigate", TARGET, Detail, _countof(Detail)), "A saved account is not listed\n");
    ok(!lstrcmpW(Detail, TARGET L"\\someone"), "The row says '%ls'\n", Detail);
    ok(!wcsstr(Detail, L"secret"), "The row shows the password\n");
    ok(PageHas(ACCOUNT, L"Info", L"User name", Detail, _countof(Detail)), "The account has no user name\n");
    ok(!lstrcmpW(Detail, TARGET L"\\someone"), "The user name is '%ls'\n", Detail);
    ok(PageHas(ACCOUNT, L"Button", L"Change password", Detail, _countof(Detail)), "The password cannot be changed\n");
    ok(!wcsstr(Detail, L"secret"), "The account shows the password\n");
    ok(!Press(ACCOUNT, L"Button", L"Remove account", Detail, _countof(Detail)), "The account can be removed twice\n");
    Error = CredReadW(TARGET, CRED_TYPE_DOMAIN_PASSWORD, 0, &Saved) ? NO_ERROR : GetLastError();
    ok(Error == ERROR_NOT_FOUND, "The account is still saved: %lu\n", Error);
    if (Error == NO_ERROR)
    {
        CredFree(Saved);
        CredDeleteW(TARGET, CRED_TYPE_DOMAIN_PASSWORD, 0);
    }
    ok(!PageHas(L"", L"Navigate", TARGET, Detail, _countof(Detail)), "A removed account is still listed\n");
}

static VOID
CheckRemembered(WCHAR Letter)
{
    WCHAR Key[] = L"Network\\?", Title[64], Page[64], Detail[256];
    DWORD Disk = RESOURCETYPE_DISK;
    HKEY Network;
    LONG Error;

    Key[8] = Letter;
    wsprintfW(Title, L"%c:  " ABSENT, Letter);
    wsprintfW(Page, L"connection|%c:|" ABSENT, Letter);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Key, 0, NULL, 0, KEY_WRITE, NULL, &Network, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    RegSetValueExW(Network, L"RemotePath", 0, REG_SZ, (const BYTE *)ABSENT, sizeof(ABSENT));
    RegSetValueExW(Network, L"ConnectionType", 0, REG_DWORD, (const BYTE *)&Disk, sizeof(Disk));
    RegCloseKey(Network);
    ok(PageHas(L"", L"Navigate", Title, Detail, _countof(Detail)), "A remembered drive is not listed\n");
    ok(!lstrcmpW(Detail, L"Not connected"), "The row says '%ls'\n", Detail);
    ok(!PageHas(Page, L"Info", L"SMB version", Detail, _countof(Detail)), "A drive without a connection has a version\n");
    ok(!PageHas(Page, L"Toggle", L"Reconnect at sign-in", Detail, _countof(Detail)),
       "Windows cannot switch this for a drive without a connection\n");
    ok(!Press(Page, L"Button", L"Disconnect", Detail, _countof(Detail)), "The drive can be disconnected twice\n");
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, Key, 0, KEY_READ, &Network);
    ok(Error == ERROR_FILE_NOT_FOUND, "The drive is still remembered: %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Network);
    RegDeleteKeyW(HKEY_CURRENT_USER, Key);
    ok(!PageHas(L"", L"Navigate", Title, Detail, _countof(Detail)), "A forgotten drive is still listed\n");
}

/* LNT_SMB_SERVER is a server that knows LNT_SMB_USER with LNT_SMB_PASSWORD and has the share "data". */
static VOID
CheckConnected(WCHAR Letter)
{
    WCHAR Server[128], User[128], Password[128], Remote[160], Title[200], Page[200], Detail[256], Local[] = { Letter, L':', 0 };
    WCHAR Second[200];
    NETRESOURCEW Resource = { 0 };
    DWORD Error, Chars = _countof(Remote);

    if (!GetEnvironmentVariableW(L"LNT_SMB_SERVER", Server, _countof(Server)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_USER", User, _countof(User)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password)))
    {
        skip("LNT_SMB_SERVER, LNT_SMB_USER and LNT_SMB_PASSWORD name no server\n");
        return;
    }
    wsprintfW(Remote, L"\\\\%s\\data", Server);
    wsprintfW(Title, L"%s  %s", Local, Remote);
    wsprintfW(Page, L"connection|%s|%s", Local, Remote);
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Local;
    Resource.lpRemoteName = Remote;
    Error = WNetAddConnection2W(&Resource, Password, User, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W failed: %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    ok(PageHas(L"", L"Navigate", Title, Detail, _countof(Detail)), "A connected drive is not listed\n");
    ok(!wcsncmp(Detail, L"SMB ", 4), "The row says '%ls'\n", Detail);
    ok(PageHas(L"", L"Trail", L"Network & internet", Detail, _countof(Detail)), "The list is not below the network page\n");
    ok(PageHas(Page, L"Trail", L"Network & internet > Network folders", Detail, _countof(Detail)), "The connection is not below the list\n");
    trace("%ls: %ls\n", Title, Detail);
    ok(PageHas(Page, L"Info", L"SMB version", Detail, _countof(Detail)), "The connection has no version\n");
    ok(!wcsncmp(Detail, L"SMB ", 4) && !wcspbrk(Detail + 4, L" "), "The version is '%ls'\n", Detail);
    ok(PageHas(Page, L"Info", L"Protection", Detail, _countof(Detail)), "The connection has no protection\n");
    ok(!lstrcmpW(Detail, L"Encrypted") || !lstrcmpW(Detail, L"Signed") || !lstrcmpW(Detail, L"Not protected"),
       "The protection is '%ls'\n", Detail);
    ok(PageHas(Page, L"Info", L"Account", Detail, _countof(Detail)), "The connection has no account\n");
    ok(wcsstr(Detail, User) != NULL, "The account is '%ls'\n", Detail);
    /* a folder without an account of its own uses the one of the server */
    Resource.lpLocalName = NULL;
    Error = WNetAddConnection2W(&Resource, NULL, NULL, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W without an account failed: %lu\n", Error);
    wsprintfW(Second, L"connection||%s", Remote);
    ok(PageHas(Second, L"Info", L"Account", Detail, _countof(Detail)), "The folder has no account\n");
    ok(wcsstr(Detail, User) != NULL, "The account of the folder is '%ls'\n", Detail);
    WNetCancelConnection2W(Remote, 0, TRUE);
    ok(PageHas(Page, L"Info", L"Speed of this server now", Detail, _countof(Detail)), "The connection has no speed\n");
    ok(!wcsncmp(Detail, L"Receiving ", 10) && wcsstr(Detail, L"/s, sending "), "The speed is '%ls'\n", Detail);

    ok(PageHas(Page, L"Toggle", L"Reconnect at sign-in", Detail, _countof(Detail)), "The switch is missing\n");
    ok(!lstrcmpW(Detail, L"off") && !IsRemembered(Letter), "At first: %ls, %d\n", Detail, IsRemembered(Letter));
    Press(Page, L"Toggle", L"Reconnect at sign-in", Detail, _countof(Detail));
    ok(!lstrcmpW(Detail, L"on") && IsRemembered(Letter), "Switched on: %ls, %d\n", Detail, IsRemembered(Letter));
    Press(Page, L"Toggle", L"Reconnect at sign-in", Detail, _countof(Detail));
    ok(!lstrcmpW(Detail, L"off") && !IsRemembered(Letter), "Switched off: %ls, %d\n", Detail, IsRemembered(Letter));

    Press(Page, L"Button", L"Test connection", Detail, _countof(Detail));
    ok(!wcsncmp(Detail, L"The server answered in ", 23), "The test says '%ls'\n", Detail);
    ok(!Press(Page, L"Button", L"Disconnect", Detail, _countof(Detail)), "The drive can be disconnected twice\n");
    Error = WNetGetConnectionW(Local, Remote, &Chars);
    ok(Error == ERROR_NOT_CONNECTED, "The drive is still connected: %lu\n", Error);
    WNetCancelConnection2W(Local, 0, TRUE);
    ok(!PageHas(L"", L"Navigate", Title, Detail, _countof(Detail)), "A disconnected drive is still listed\n");
}

START_TEST(ServersPage)
{
    WCHAR Letter = FreeLetter();
    BOOL Emulated = FALSE;

    if (!is_reactos())
    {
        skip("The Settings app of Windows has no such page\n");
        return;
    }
    if (IsWow64Process(GetCurrentProcess(), &Emulated) && Emulated)
    {
        skip("A 32-bit program cannot debug the 64-bit Settings app\n");
        return;
    }
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_ENGLISH)
    {
        skip("The texts are expected in English\n");
        return;
    }
    CheckAccount();
    ok(Letter != UNICODE_NULL, "No drive letter is free\n");
    if (Letter == UNICODE_NULL)
        return;
    CheckRemembered(Letter);
    CheckConnected(Letter);
}
