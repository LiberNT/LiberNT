/*
 * PROJECT:     LiberNT mpr.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names and errors of a connection, for callers of both character sets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnls.h>
#include <winreg.h>
#include <winnetwk.h>
#include <winerror.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <stdio.h>
#include <wchar.h>
#include <strsafe.h>

typedef LONG NTSTATUS;

static WCHAR Root[MAX_PATH], Account[64], Password[64];
static WCHAR Local[3] = L"?:";

static DWORD Connect(PCWSTR LocalName, PCWSTR Remote, DWORD Flags)
{
    NETRESOURCEW Resource = { 0 };

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = (PWSTR)LocalName;
    Resource.lpRemoteName = (PWSTR)Remote;
    return WNetAddConnection2W(&Resource, Password[0] ? Password : NULL, Account[0] ? Account : NULL, Flags);
}

/* The answer fits a buffer of the size that a smaller one was told, and only that */
static VOID Test_Universal(DWORD Level, PCSTR Path, PCSTR Whole, PCSTR Connection, PCSTR Rest)
{
    CHAR Buffer[2048];
    DWORD Size = 1, Error, Needed;
    REMOTE_NAME_INFOA *Info = (REMOTE_NAME_INFOA *)Buffer;

    Error = WNetGetUniversalNameA(Path, Level, Buffer, &Size);
    ok(Error == ERROR_MORE_DATA && Size > 1 && Size <= sizeof(Buffer), "level %lu: error %lu, size %lu\n", Level, Error, Size);
    Needed = Size;
    memset(Buffer, 0xCC, sizeof(Buffer));
    Error = WNetGetUniversalNameA(Path, Level, Buffer, &Size);
    ok(Error == NO_ERROR, "level %lu: error %lu with the %lu bytes it asked for\n", Level, Error, Needed);
    ok(Needed >= sizeof(Buffer) || (UCHAR)Buffer[Needed] == 0xCC, "level %lu: written past the buffer\n", Level);
    if (Error != NO_ERROR)
        return;
    ok(!_stricmp(Info->lpUniversalName, Whole), "level %lu: \"%s\", expected \"%s\"\n", Level, Info->lpUniversalName, Whole);
    if (Level == REMOTE_NAME_INFO_LEVEL)
    {
        ok(!_stricmp(Info->lpConnectionName, Connection), "connection \"%s\"\n", Info->lpConnectionName);
        ok(!_stricmp(Info->lpRemainingPath, Rest), "remaining path \"%s\"\n", Info->lpRemainingPath);
    }
}

static VOID Test_Ansi(VOID)
{
    CHAR RootA[MAX_PATH], LocalA[3], Path[MAX_PATH], Whole[MAX_PATH], Buffer[1024];
    NETRESOURCEA Resource = { 0 }, *Parent = (NETRESOURCEA *)Buffer;
    DWORD Size, Error, Needed;

    WideCharToMultiByte(CP_ACP, 0, Root, -1, RootA, sizeof(RootA), NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, Local, -1, LocalA, sizeof(LocalA), NULL, NULL);
    StringCchPrintfA(Path, sizeof(Path), "%s\\some folder\\a file.txt", LocalA);
    StringCchPrintfA(Whole, sizeof(Whole), "%s\\some folder\\a file.txt", RootA);
    Test_Universal(UNIVERSAL_NAME_INFO_LEVEL, Path, Whole, NULL, NULL);
    Test_Universal(REMOTE_NAME_INFO_LEVEL, Path, Whole, RootA, "\\some folder\\a file.txt");
    Size = sizeof(Buffer);
    Error = WNetGetUniversalNameA("C:\\Windows", UNIVERSAL_NAME_INFO_LEVEL, Buffer, &Size);
    ok(Error == ERROR_NOT_CONNECTED, "a local drive: %lu\n", Error);
    Error = WNetGetUniversalNameA(Path, 77, Buffer, &Size);
    ok(Error == ERROR_INVALID_LEVEL, "level 77: %lu\n", Error);

    Size = 0;
    Error = WNetGetConnectionW(Local, NULL, &Size);
    ok(Error == ERROR_MORE_DATA && Size == wcslen(Root) + 1, "WNetGetConnectionW without a buffer: error %lu, size %lu\n", Error, Size);
    Size = 1;
    Error = WNetGetConnectionA(LocalA, Buffer, &Size);
    ok(Error == ERROR_MORE_DATA && Size == strlen(RootA) + 1, "WNetGetConnectionA: error %lu, size %lu\n", Error, Size);
    Error = WNetGetConnectionA(LocalA, Buffer, &Size);
    ok(Error == NO_ERROR && !_stricmp(Buffer, RootA), "WNetGetConnectionA: error %lu, \"%s\"\n", Error, Buffer);

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = RootA;
    Resource.lpProvider = "Microsoft Windows Network";
    Size = 1;
    Error = WNetGetResourceParentA(&Resource, Buffer, &Size);
    ok(Error == ERROR_MORE_DATA && Size > sizeof(NETRESOURCEA) && Size <= sizeof(Buffer), "the parent: error %lu, size %lu\n", Error, Size);
    Needed = Size;
    Error = WNetGetResourceParentA(&Resource, Buffer, &Size);
    ok(Error == NO_ERROR, "the parent: error %lu with the %lu bytes it asked for\n", Error, Needed);
    if (Error == NO_ERROR)
        ok(Parent->lpRemoteName != NULL && !_strnicmp(Parent->lpRemoteName, RootA, strlen(Parent->lpRemoteName)), "the parent is \"%s\"\n",
           Parent->lpRemoteName);
}

/* A drive for a folder deep below the share */
static VOID Test_Long(VOID)
{
    static WCHAR Folder[2][700], Remote[800], Answer[800], Deep[3] = L"?:";
    static CHAR AnswerA[800], RemoteA[800], DeepA[3];
    DWORD Error, Size, i;
    WCHAR Letter = UncFreeLetter();

    if (Letter == 0)
        return;
    Deep[0] = Letter;
    DeepA[0] = (CHAR)Letter;
    DeepA[1] = ':';
    StringCchPrintfW(Remote, _countof(Remote), L"%s\\", Root);
    for (i = 0; i < 2; i++)
    {
        size_t Length = wcslen(Remote);

        wmemset(Remote + Length, L'a' + i, 200);
        Remote[Length + 200] = 0;
        StringCchPrintfW(Folder[i], _countof(Folder[i]), L"\\\\?\\UNC\\%s", Remote + 2);
        if (!CreateDirectoryW(Folder[i], NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        {
            skip("no deep folder: %lu\n", GetLastError());
            break;
        }
        if (i == 0)
            wcscat(Remote, L"\\");
    }
    if (i == 2)
    {
        Error = Connect(Deep, Remote, 0);
        trace("a remote name of %u characters: %lu\n", (UINT)wcslen(Remote), Error);
        if (Error == NO_ERROR)
        {
            WideCharToMultiByte(CP_ACP, 0, Remote, -1, RemoteA, sizeof(RemoteA), NULL, NULL);
            Size = _countof(Answer);
            Error = WNetGetConnectionW(Deep, Answer, &Size);
            ok(Error == NO_ERROR && !_wcsicmp(Answer, Remote), "WNetGetConnectionW: %lu, %u characters\n", Error, (UINT)wcslen(Answer));
            Size = 300;
            memset(AnswerA, 0xCC, sizeof(AnswerA));
            Error = WNetGetConnectionA(DeepA, AnswerA, &Size);
            ok(Error == ERROR_MORE_DATA && Size == wcslen(Remote) + 1, "WNetGetConnectionA: %lu, size %lu\n", Error, Size);
            Error = WNetGetConnectionA(DeepA, AnswerA, &Size);
            ok(Error == NO_ERROR && !_stricmp(AnswerA, RemoteA), "WNetGetConnectionA: %lu\n", Error);
            Size = sizeof(Answer);
            Error = WNetGetUniversalNameW(Deep, UNIVERSAL_NAME_INFO_LEVEL, Answer, &Size);
            ok(Error == NO_ERROR && !_wcsicmp(((UNIVERSAL_NAME_INFOW *)Answer)->lpUniversalName, Remote), "WNetGetUniversalNameW: %lu\n", Error);
            Error = WNetCancelConnection2W(Deep, 0, TRUE);
            ok(Error == NO_ERROR, "the end of the deep drive: %lu\n", Error);
        }
    }
    RemoveDirectoryW(Folder[1]);
    RemoveDirectoryW(Folder[0]);
}

/* An empty local name is none, and there is no letter to remember */
static VOID Test_NoLetter(VOID)
{
    WCHAR Access[MAX_PATH] = L"?";
    DWORD Error, Size = _countof(Access), Result = 0xdead;
    NETRESOURCEW Resource = { 0 };
    HKEY Key;

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpLocalName = L"";
    Resource.lpRemoteName = Root;
    Error = WNetUseConnectionW(NULL, &Resource, Password[0] ? Password : NULL, Account[0] ? Account : NULL, CONNECT_UPDATE_PROFILE,
                               Access, &Size, &Result);
    ok(Error == NO_ERROR, "an empty local name: %lu\n", Error);
    ok(!_wcsicmp(Access, Root), "the access name is \"%ls\"\n", Access);
    if (Error == NO_ERROR)
        WNetCancelConnection2W(Root, 0, FALSE);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Network", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        Error = RegQueryValueExW(Key, L"RemotePath", NULL, NULL, NULL, NULL);
        ok(Error == ERROR_FILE_NOT_FOUND, "a connection without a letter is remembered: %lu\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            static const PCWSTR Values[] = { L"RemotePath", L"UserName", L"ProviderName", L"ProviderType", L"ConnectionType", L"ConnectFlags", L"DeferFlags" };
            ULONG i;

            for (i = 0; i < _countof(Values); i++)
                RegDeleteValueW(Key, Values[i]);
        }
        RegCloseKey(Key);
    }
}

/* The caller's name stays as it is, whatever a provider makes of it */
static VOID Test_ServerOnly(VOID)
{
    PWSTR Page = VirtualAlloc(NULL, 2 * 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE), Name;
    WCHAR Server[MAX_PATH], Free[3] = L"?:";
    DWORD Error, Old;

    Free[0] = UncFreeLetter();
    if (Page == NULL || Free[0] == 0 || !UncServer(Server, _countof(Server)))
        return;
    Name = Page + 4096 / sizeof(WCHAR) - wcslen(Server) - 1;
    wcscpy(Name, Server);
    VirtualProtect(Page + 4096 / sizeof(WCHAR), 4096, PAGE_NOACCESS, &Old);
    VirtualProtect(Page, 4096, PAGE_READONLY, &Old);
    Error = 0xdead;
    StartSeh()
        Error = Connect(Free, Name, 0);
    EndSeh(STATUS_SUCCESS);
    ok(Error == ERROR_BAD_NET_NAME || Error == ERROR_BAD_NETPATH, "a drive for a server without a share: %lu\n", Error);
    ok(!wcscmp(Name, Server), "the caller's name changed\n");
    VirtualFree(Page, 0, MEM_RELEASE);
}

/* No server has a name this long */
static VOID Test_LongServer(VOID)
{
    WCHAR Name[900] = L"\\\\", Free[3] = L"?:";
    DWORD Error;

    Free[0] = UncFreeLetter();
    wmemset(Name + 2, L's', 800);
    wcscpy(Name + 802, L"\\data");
    Error = Connect(Free, Name, 0);
    ok(Error == ERROR_BAD_NET_NAME || Error == ERROR_BAD_NETPATH, "a server name of 800 characters: %lu\n", Error);
}

/* Every letter is taken */
static VOID Test_NoneFree(VOID)
{
    WCHAR Drive[] = L"A:", Access[MAX_PATH];
    DWORD Error, Size = _countof(Access), Result, Taken = 0, Drives = GetLogicalDrives();
    NETRESOURCEW Resource = { 0 };
    UINT i;

    for (i = 0; i < 26; i++)
    {
        Drive[0] = L'A' + i;
        if (!(Drives & (1 << i)) && DefineDosDeviceW(DDD_NO_BROADCAST_SYSTEM, Drive, L"C:\\"))
            Taken |= 1 << i;
    }
    ok(GetLogicalDrives() == 0x3FFFFFF, "the drives are %lx\n", GetLogicalDrives());
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Root;
    Error = WNetUseConnectionW(NULL, &Resource, NULL, NULL, CONNECT_REDIRECT, Access, &Size, &Result);
    ok(Error == ERROR_NO_MORE_DEVICES, "no free letter: %lu\n", Error);
    for (i = 0; i < 26; i++)
    {
        Drive[0] = L'A' + i;
        if (Taken & (1 << i))
            DefineDosDeviceW(DDD_REMOVE_DEFINITION | DDD_EXACT_MATCH_ON_REMOVE | DDD_NO_BROADCAST_SYSTEM, Drive, L"C:\\");
    }
}

/* A connection stays when the same one is refused later */
static VOID Test_Twice(VOID)
{
    WCHAR Folder[MAX_PATH];
    DWORD Error;

    StringCchPrintfW(Folder, _countof(Folder), L"%s\\twice-%lu", Root, GetCurrentProcessId());
    if (!CreateDirectoryW(Folder, NULL))
    {
        skip("no folder: %lu\n", GetLastError());
        return;
    }
    Error = Connect(NULL, Folder, 0);
    ok(Error == NO_ERROR, "the first time: %lu\n", Error);
    ok(RemoveDirectoryW(Folder), "the folder stays: %lu\n", GetLastError());
    Error = Connect(NULL, Folder, 0);
    trace("the second time: %lu\n", Error);
    Error = WNetCancelConnection2W(Folder, 0, FALSE);
    ok(Error == NO_ERROR, "the end of the first: %lu\n", Error);
}

static VOID Test_LastError(VOID)
{
    WCHAR Missing[MAX_PATH], Text[256], Name[256], Short[6], ShortName[6];
    DWORD Error, Code;

    StringCchPrintfW(Missing, _countof(Missing), L"%s-none-%lu", Root, GetCurrentProcessId());
    Error = Connect(NULL, Missing, 0);
    ok(Error == ERROR_BAD_NET_NAME, "a missing share: %lu\n", Error);
    Code = 0xdead;
    Text[0] = Name[0] = L'?';
    Text[1] = Name[1] = 0;
    Error = WNetGetLastErrorW(&Code, Text, _countof(Text), Name, _countof(Name));
    ok(Error == NO_ERROR && Code == 0 && !Text[0] && !Name[0], "the last error: %lu, code %lu, \"%ls\", \"%ls\"\n", Error, Code, Text, Name);
    memset(Short, 0xCC, sizeof(Short));
    memset(ShortName, 0xCC, sizeof(ShortName));
    Code = 0xdead;
    Error = WNetGetLastErrorW(&Code, Short, 5, ShortName, 5);
    ok(Error == NO_ERROR && Code == 0 && !Short[0] && !ShortName[0], "short buffers: %lu, code %lu\n", Error, Code);
    ok(Short[5] == 0xCCCC && ShortName[5] == 0xCCCC, "written past the buffer\n");
}

START_TEST(WNetNames)
{
    DWORD Error;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    GetEnvironmentVariableW(L"LNT_SMB_USER", Account, _countof(Account));
    GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password));
    Local[0] = UncFreeLetter();
    if (Local[0] == 0)
    {
        skip("No free drive letter\n");
        return;
    }
    Error = Connect(Local, Root, 0);
    if (Error != NO_ERROR)
    {
        skip("%ls: %lu\n", Local, Error);
        return;
    }
    Test_Ansi();
    Test_Long();
    Test_NoLetter();
    Test_LongServer();
    Test_NoneFree();
    Test_Twice();
    Test_LastError();
    Test_ServerOnly();
    Error = WNetCancelConnection2W(Local, 0, TRUE);
    ok(Error == NO_ERROR, "the end of the drive: %lu\n", Error);
}
