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
#define ABSENT L"\\\\192.0.2.55\\share"

/* Runs the page of the Settings app; Detail gets what the button row Title says. */
static DWORD
RunPage(PCWSTR Arguments, PCWSTR Title, PWSTR Detail, SIZE_T Chars, PBOOL Found)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 3], Text[1024], Row[512];
    STARTUPINFOW Startup = { sizeof(Startup) };
    DWORD Code = MAXDWORD, Status;
    PROCESS_INFORMATION Info;
    DEBUG_EVENT Event;
    BOOL Exited = FALSE;
    SIZE_T Bytes, Read;
    PWSTR Place;

    if (Found)
        *Found = FALSE;
    wsprintfW(Row, L" | Button | %s | ", Title ? Title : L"");
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\SystemSettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest %s", Path, Arguments);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Info))
        return GetLastError();
    while (!Exited && WaitForDebugEvent(&Event, INFINITE))
    {
        Status = DBG_CONTINUE;
        switch (Event.dwDebugEventCode)
        {
            case OUTPUT_DEBUG_STRING_EVENT:
                Bytes = min(Event.u.DebugString.nDebugStringLength, _countof(Text) - 1) * sizeof(WCHAR);
                if (!Found || !Event.u.DebugString.fUnicode ||
                    !ReadProcessMemory(Info.hProcess, Event.u.DebugString.lpDebugStringData, Text, Bytes, &Read))
                    break;
                Text[Read / sizeof(WCHAR)] = UNICODE_NULL;
                Place = wcsncmp(Text, L"SETROWS: ", 9) ? NULL : wcsstr(Text, Row);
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
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static BOOL
PageHas(PCWSTR Title, PWSTR Detail, SIZE_T Chars)
{
    DWORD Code;
    BOOL Found;

    Detail[0] = UNICODE_NULL;
    Code = RunPage(L"settings-rows network-folders", Title, Detail, Chars, &Found);
    ok(Code == 0, "The Network folders page ended with %lu\n", Code);
    return Found;
}

static VOID
Press(PCWSTR Title)
{
    WCHAR Arguments[512];
    DWORD Code;

    wsprintfW(Arguments, L"settings-press network-folders \"%s\"", Title);
    Code = RunPage(Arguments, NULL, NULL, 0, NULL);
    ok(Code == 0, "The button of %ls was not pressed: %lu\n", Title, Code);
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

static VOID
CheckAccount(VOID)
{
    CREDENTIALW Credential = { 0 };
    WCHAR Detail[256];

    Credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    Credential.TargetName = (PWSTR)TARGET;
    Credential.UserName = (PWSTR)TARGET L"\\someone";
    Credential.CredentialBlob = (PBYTE)L"secret";
    Credential.CredentialBlobSize = 6 * sizeof(WCHAR);
    Credential.Persist = CRED_PERSIST_SESSION;
    ok(!PageHas(TARGET, Detail, _countof(Detail)), "An account that is not saved is listed\n");
    ok(CredWriteW(&Credential, 0), "CredWriteW failed: %lu\n", GetLastError());
    ok(PageHas(TARGET, Detail, _countof(Detail)), "A saved account is not listed\n");
    ok(!lstrcmpW(Detail, TARGET L"\\someone"), "The row says '%ls'\n", Detail);
    ok(!wcsstr(Detail, L"secret"), "The row shows the password\n");
    ok(CredDeleteW(TARGET, CRED_TYPE_DOMAIN_PASSWORD, 0), "CredDeleteW failed: %lu\n", GetLastError());
    ok(!PageHas(TARGET, Detail, _countof(Detail)), "A removed account is still listed\n");
}

static VOID
CheckRemembered(WCHAR Letter)
{
    WCHAR Key[] = L"Network\\?", Title[64], Detail[256];
    HKEY Network;
    LONG Error;

    Key[8] = Letter;
    wsprintfW(Title, L"%c:  " ABSENT, Letter);
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Key, 0, NULL, 0, KEY_WRITE, NULL, &Network, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW failed: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    RegSetValueExW(Network, L"RemotePath", 0, REG_SZ, (const BYTE *)ABSENT, sizeof(ABSENT));
    RegCloseKey(Network);
    ok(PageHas(Title, Detail, _countof(Detail)), "A remembered drive is not listed\n");
    ok(!lstrcmpW(Detail, L"Not connected"), "The row says '%ls'\n", Detail);
    Press(Title);
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, Key, 0, KEY_READ, &Network);
    ok(Error == ERROR_FILE_NOT_FOUND, "The drive is still remembered: %ld\n", Error);
    if (Error == ERROR_SUCCESS)
        RegCloseKey(Network);
    RegDeleteKeyW(HKEY_CURRENT_USER, Key);
    ok(!PageHas(Title, Detail, _countof(Detail)), "A forgotten drive is still listed\n");
}

/* LNT_SMB_SERVER is a server that knows LNT_SMB_USER with LNT_SMB_PASSWORD and has the share "data". */
static VOID
CheckConnected(WCHAR Letter)
{
    WCHAR Server[128], User[128], Password[128], Remote[160], Title[200], Detail[256], Local[] = { Letter, L':', 0 };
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
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = Local;
    Resource.lpRemoteName = Remote;
    Error = WNetAddConnection2W(&Resource, Password, User, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W failed: %lu\n", Error);
    if (Error != NO_ERROR)
        return;
    ok(PageHas(Title, Detail, _countof(Detail)), "A connected drive is not listed\n");
    ok(!wcsncmp(Detail, L"SMB ", 4), "The row says '%ls'\n", Detail);
    trace("%ls: %ls\n", Title, Detail);
    Press(Title);
    Error = WNetGetConnectionW(Local, Remote, &Chars);
    ok(Error == ERROR_NOT_CONNECTED, "The drive is still connected: %lu\n", Error);
    WNetCancelConnection2W(Local, 0, TRUE);
    ok(!PageHas(Title, Detail, _countof(Detail)), "A disconnected drive is still listed\n");
}

START_TEST(ServersPage)
{
    WCHAR Letter = FreeLetter();

    if (!is_reactos())
    {
        skip("The Settings app of Windows has no such page\n");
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
