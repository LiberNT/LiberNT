/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The known-servers cache: HKLM\SOFTWARE\LiberNT\SmbClient\Servers\<name>
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Every server the client learns of is one subkey named as a UNC names it: WS-Discovery feeds
 * it from the GetResponse of a device (learned = wsd), the engine's CONNECT from a successful
 * session (learned = connect). The values are the last transport address, when one is known,
 * the time it was last seen and how it was learned, and an optional comment. The registry only:
 * the snapshot reads it back for any module (WNetEnumResource, `smbc --servers`, `net view`),
 * so a server learned in one session is known in the next. Listed is what the last search found,
 * like Windows 11 does it; an entry without a LastSeen (written by hand) always is. A server not
 * seen for a week is forgotten (a device that left).
 * The key is the one of 64-bit programs, for 32-bit ones too: that is where the service writes.
 */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include "servers.h"

#define SMBC_SERVER_VALUE_ADDRESS  L"Address"
#define SMBC_SERVER_VALUE_LASTSEEN L"LastSeen"
#define SMBC_SERVER_VALUE_LEARNED  L"Learned"
#define SMBC_SERVER_VALUE_COMMENT  L"Comment"
#define SMBC_SERVER_VALUE_FOUND    L"Found"
#define SMBC_SERVER_VALUE_SEARCH   L"Search"
#define SMBC_SERVER_VALUE_SEARCH6  L"Search6"
#define SMBC_SERVER_STALE_SECONDS  (7 * 86400)
#define SMBC_SERVER_PATH_MAX       160
#define SMBC_SERVER_KEYS_MAX       4096
#define SMBC_SERVER_FOUND_MAX      512      /* more are not learned from the network */

static ULONG g_ServersSearch;   /* the number of the last search of this process, 0 before the first */

/* the time as Unix seconds */
static ULONGLONG
SmbcServersNow(VOID)
{
    FILETIME Now;
    ULARGE_INTEGER Value;

    GetSystemTimeAsFileTime(&Now);
    Value.u.LowPart = Now.dwLowDateTime;
    Value.u.HighPart = Now.dwHighDateTime;
    return Value.QuadPart / 10000000 - 11644473600;
}

/* the name is a key name: plain characters, no separators, bounded */
static BOOL
SmbcServersValidName(const WCHAR *Name)
{
    ULONG Length = (ULONG)wcslen(Name);

    return Length != 0 && Length < SMBC_SERVER_NAME_MAX && wcspbrk(Name, L"\\/") == NULL;
}

static BOOL
SmbcServersPath(const WCHAR *Name, PWSTR Path, ULONG Chars)
{
    ULONG Length = (ULONG)wcslen(SMBC_SERVERS_KEY);

    if (Length + 1 + wcslen(Name) + 1 > Chars)
        return FALSE;
    memcpy(Path, SMBC_SERVERS_KEY, Length * sizeof(WCHAR));
    Path[Length] = L'\\';
    wcscpy(Path + Length + 1, Name);
    return TRUE;
}

static VOID
SmbcServersSetString(HKEY Key, const WCHAR *Value, const WCHAR *Text)
{
    RegSetValueExW(Key, Value, 0, REG_SZ, (const BYTE *)Text, (DWORD)((wcslen(Text) + 1) * sizeof(WCHAR)));
}

static VOID
SmbcServersGetString(HKEY Key, const WCHAR *Value, PWSTR Out, ULONG Chars)
{
    DWORD Size = Chars * sizeof(WCHAR);
    DWORD Type = 0;

    Out[0] = 0;
    if (RegQueryValueExW(Key, Value, NULL, &Type, (LPBYTE)Out, &Size) != ERROR_SUCCESS ||
        (Type != REG_SZ && Type != REG_EXPAND_SZ) || Size < sizeof(WCHAR))
    {
        Out[0] = 0;
        return;
    }
    Out[Size / sizeof(WCHAR) - 1] = 0;
}

static DWORD
SmbcServersGetNumber(HKEY Key, const WCHAR *Value)
{
    DWORD Number = 0, Size = sizeof(Number), Type = 0;

    if (RegQueryValueExW(Key, Value, NULL, &Type, (LPBYTE)&Number, &Size) != ERROR_SUCCESS || Type != REG_DWORD ||
        Size != sizeof(Number))
        return 0;
    return Number;
}

static DWORD
SmbcServersLastSearch(VOID)
{
    DWORD Number;
    HKEY Root;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_SERVERS_KEY, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &Root) != ERROR_SUCCESS)
        return 0;
    Number = max(SmbcServersGetNumber(Root, SMBC_SERVER_VALUE_SEARCH), SmbcServersGetNumber(Root, SMBC_SERVER_VALUE_SEARCH6));
    RegCloseKey(Root);
    return Number;
}

/* the number of the search that runs, or of the last one */
static VOID
SmbcServersSetSearch(HKEY Key, const WCHAR *Value)
{
    if (g_ServersSearch == 0)
        g_ServersSearch = SmbcServersLastSearch();
    RegSetValueExW(Key, Value, 0, REG_DWORD, (const BYTE *)&g_ServersSearch, sizeof(g_ServersSearch));
}

VOID
SmbcServersSearchBegin(VOID)
{
    g_ServersSearch = max(g_ServersSearch, SmbcServersLastSearch()) + 1;
}

VOID
SmbcServersSearchEnd(BOOL Asked4, BOOL Asked6)
{
    HKEY Root;

    if ((!Asked4 && !Asked6) ||
        RegCreateKeyExW(HKEY_LOCAL_MACHINE, SMBC_SERVERS_KEY, 0, NULL, 0, KEY_WRITE | KEY_WOW64_64KEY, NULL, &Root, NULL) !=
        ERROR_SUCCESS)
        return;
    if (Asked4)
        SmbcServersSetSearch(Root, SMBC_SERVER_VALUE_SEARCH);
    if (Asked6)
        SmbcServersSetSearch(Root, SMBC_SERVER_VALUE_SEARCH6);
    RegCloseKey(Root);
}

/* one key read into an entry; FALSE when its name does not fit or it is stale */
static BOOL
SmbcServersRead(const WCHAR *Name, ULONGLONG Now, PSMBC_SERVER_ENTRY Entry)
{
    WCHAR Path[SMBC_SERVER_PATH_MAX];
    HKEY Key;
    DWORD Size = sizeof(Entry->LastSeen), Type = 0;

    memset(Entry, 0, sizeof(*Entry));
    if (!SmbcServersValidName(Name) || !SmbcServersPath(Name, Path, ARRAYSIZE(Path)))
        return FALSE;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &Key) != ERROR_SUCCESS)
        return FALSE;
    wcscpy(Entry->Name, Name);
    SmbcServersGetString(Key, SMBC_SERVER_VALUE_ADDRESS, Entry->Address, ARRAYSIZE(Entry->Address));
    SmbcServersGetString(Key, SMBC_SERVER_VALUE_LEARNED, Entry->Learned, ARRAYSIZE(Entry->Learned));
    SmbcServersGetString(Key, SMBC_SERVER_VALUE_COMMENT, Entry->Comment, ARRAYSIZE(Entry->Comment));
    if (RegQueryValueExW(Key, SMBC_SERVER_VALUE_LASTSEEN, NULL, &Type, (LPBYTE)&Entry->LastSeen, &Size) != ERROR_SUCCESS ||
        Type != REG_QWORD || Size != sizeof(Entry->LastSeen))
        Entry->LastSeen = 0;
    Entry->Search = SmbcServersGetNumber(Key, SMBC_SERVER_VALUE_SEARCH);
    RegCloseKey(Key);
    return Entry->LastSeen == 0 || Entry->LastSeen + SMBC_SERVER_STALE_SECONDS > Now;
}

VOID
SmbcServersAnswered(const WCHAR *Address)
{
    WCHAR Name[SMBC_SERVER_NAME_MAX], Found[SMBC_SERVER_NAME_MAX];
    SMBC_SERVER_ENTRY Entry;
    DWORD Index, Length;
    LONG Status = ERROR_SUCCESS;
    HKEY Root, Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_SERVERS_KEY, 0, KEY_READ | KEY_WOW64_64KEY, &Root) != ERROR_SUCCESS)
        return;
    for (Index = 0; Status != ERROR_NO_MORE_ITEMS && Index < SMBC_SERVER_KEYS_MAX; Index++)
    {
        Length = ARRAYSIZE(Name);
        Status = RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Status != ERROR_SUCCESS || !SmbcServersRead(Name, SmbcServersNow(), &Entry) ||
            RegOpenKeyExW(Root, Name, 0, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, &Key) != ERROR_SUCCESS)
            continue;
        SmbcServersGetString(Key, SMBC_SERVER_VALUE_FOUND, Found, ARRAYSIZE(Found));
        if (_wcsicmp(Entry.Address, Address) == 0 || _wcsicmp(Found, Address) == 0)
            SmbcServersSetSearch(Key, SMBC_SERVER_VALUE_SEARCH);
        RegCloseKey(Key);
    }
    RegCloseKey(Root);
}

BOOL
SmbcServersAddress(const WCHAR *Name, WCHAR *Address, ULONG Chars, PBOOL ByHand)
{
    SMBC_SERVER_ENTRY Entry;

    if (Chars == 0)
        return FALSE;
    Address[0] = 0;
    if (!SmbcServersRead(Name, SmbcServersNow(), &Entry) || Entry.Address[0] == 0)
        return FALSE;
    wcsncpy(Address, Entry.Address, Chars - 1);
    Address[Chars - 1] = 0;
    if (ByHand != NULL)
        *ByHand = Entry.LastSeen == 0;
    return TRUE;
}

BOOL
SmbcServersFound(const WCHAR *Name, WCHAR *Address, ULONG Chars)
{
    WCHAR Path[SMBC_SERVER_PATH_MAX];
    SMBC_SERVER_ENTRY Entry;
    HKEY Key;

    if (Chars == 0)
        return FALSE;
    Address[0] = 0;
    if (!SmbcServersRead(Name, SmbcServersNow(), &Entry) || !SmbcServersPath(Name, Path, ARRAYSIZE(Path)) ||
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &Key) != ERROR_SUCCESS)
        return FALSE;
    SmbcServersGetString(Key, SMBC_SERVER_VALUE_FOUND, Address, Chars);
    RegCloseKey(Key);
    return Address[0] != 0;
}

static BOOL
SmbcServersKnown(HKEY Root, const WCHAR *Name)
{
    HKEY Key;

    if (RegOpenKeyExW(Root, Name, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &Key) != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

/* the servers that were not seen for a week leave the registry; returns how many are left */
static ULONG
SmbcServersPrune(HKEY Root, ULONGLONG Now)
{
    WCHAR Name[SMBC_SERVER_NAME_MAX];
    SMBC_SERVER_ENTRY Entry;
    DWORD Index = 0, Length;
    LONG Status;

    for (;;)
    {
        Length = ARRAYSIZE(Name);
        Status = RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Status != ERROR_SUCCESS && Status != ERROR_MORE_DATA)
            return Index;
        if (Status == ERROR_MORE_DATA || SmbcServersRead(Name, Now, &Entry) || Entry.LastSeen == 0 ||
            RegDeleteKeyExW(Root, Name, KEY_WOW64_64KEY, 0) != ERROR_SUCCESS)
        {
            Index++;
        }
    }
}

/* the server that only the network told of, the longest ago, makes room for a new one; FALSE when there is none */
static BOOL
SmbcServersEvict(HKEY Root, ULONGLONG Now)
{
    WCHAR Name[SMBC_SERVER_NAME_MAX], Oldest[SMBC_SERVER_NAME_MAX] = L"";
    SMBC_SERVER_ENTRY Entry;
    ULONGLONG Seen = 0;
    DWORD Index, Length;
    LONG Status = ERROR_SUCCESS;

    for (Index = 0; Status != ERROR_NO_MORE_ITEMS && Index < SMBC_SERVER_KEYS_MAX; Index++)
    {
        Length = ARRAYSIZE(Name);
        Status = RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL);
        if (Status != ERROR_SUCCESS || !SmbcServersRead(Name, Now, &Entry) || Entry.LastSeen == 0 ||
            wcscmp(Entry.Learned, L"wsd") != 0 || (Oldest[0] != 0 && Entry.LastSeen >= Seen))
            continue;
        wcscpy(Oldest, Name);
        Seen = Entry.LastSeen;
    }
    return Oldest[0] != 0 && RegDeleteKeyExW(Root, Oldest, KEY_WOW64_64KEY, 0) == ERROR_SUCCESS;
}

BOOL
SmbcServersRemember(const WCHAR *Name, const WCHAR *Address, const WCHAR *Learned, const WCHAR *Comment)
{
    BOOL FromLogon = wcscmp(Learned, L"connect") == 0, Kept;
    ULONGLONG Now = SmbcServersNow();
    HKEY Root = NULL, Key = NULL;
    SMBC_SERVER_ENTRY Entry;
    LONG Status;

    if (!SmbcServersValidName(Name))
        return FALSE;
    if (!SmbcServersRead(Name, Now, &Entry))
        memset(&Entry, 0, sizeof(Entry));
    else if (Entry.Address[0] != 0 && Entry.LastSeen == 0)
        return TRUE;
    /* anybody on the network can take the name of a server, but not the place of the one that a logon reached */
    Kept = !FromLogon && Entry.Address[0] != 0 && wcscmp(Entry.Learned, L"connect") == 0;
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, SMBC_SERVERS_KEY, 0, NULL, 0, KEY_READ | KEY_WRITE | KEY_WOW64_64KEY, NULL, &Root, NULL);
    if (Status == ERROR_SUCCESS && !SmbcServersKnown(Root, Name) && SmbcServersPrune(Root, Now) >= SMBC_SERVER_FOUND_MAX &&
        !SmbcServersEvict(Root, Now) && !FromLogon)
    {
        Status = ERROR_TOO_MANY_NAMES;
    }
    if (Status == ERROR_SUCCESS)
        Status = RegCreateKeyExW(Root, Name, 0, NULL, 0, KEY_WRITE | KEY_WOW64_64KEY, NULL, &Key, NULL);
    if (Root != NULL)
        RegCloseKey(Root);
    if (Status != ERROR_SUCCESS)
        return FALSE;
    if (!FromLogon)
        SmbcServersSetSearch(Key, SMBC_SERVER_VALUE_SEARCH);
    if (Kept && (Address == NULL || Address[0] == 0))
    {
        RegCloseKey(Key);
        return TRUE;
    }
    if (Kept && _wcsicmp(Entry.Address, Address) != 0)
    {
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_FOUND, Address);
        RegCloseKey(Key);
        return TRUE;
    }
    RegDeleteValueW(Key, SMBC_SERVER_VALUE_FOUND);
    Status = RegSetValueExW(Key, SMBC_SERVER_VALUE_LASTSEEN, 0, REG_QWORD, (const BYTE *)&Now, sizeof(Now));
    if (Address != NULL && Address[0] != 0)
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_ADDRESS, Address);
    if (!Kept)
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_LEARNED, Learned);
    if (Comment != NULL && Comment[0] != 0)
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_COMMENT, Comment);
    RegCloseKey(Key);
    return Status == ERROR_SUCCESS;
}

static BOOL
SmbcServersBefore(const SMBC_SERVER_ENTRY *First, const SMBC_SERVER_ENTRY *Second)
{
    BOOL Found = wcscmp(First->Learned, L"wsd") == 0, OtherFound = wcscmp(Second->Learned, L"wsd") == 0;

    return Found != OtherFound ? OtherFound : First->LastSeen > Second->LastSeen;
}

ULONG
SmbcServersSnapshot(PSMBC_SERVER_ENTRY Entries, ULONG Count, PULONG Total)
{
    HKEY Root;
    DWORD SubKeys = 0, MaxName = 0, Index, Found = 0, Written = 0, Known = 0, Search, Search6, i;
    PWCHAR Name;
    PSMBC_SERVER_ENTRY All;
    ULONGLONG Now = SmbcServersNow();

    *Total = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_SERVERS_KEY, 0, KEY_READ | KEY_WOW64_64KEY, &Root) != ERROR_SUCCESS)
        return 0;
    if (RegQueryInfoKeyW(Root, NULL, NULL, NULL, &SubKeys, &MaxName, NULL, NULL, NULL, NULL, NULL, NULL) != ERROR_SUCCESS ||
        SubKeys == 0)
    {
        RegCloseKey(Root);
        return 0;
    }
    Search = SmbcServersGetNumber(Root, SMBC_SERVER_VALUE_SEARCH);
    Search6 = SmbcServersGetNumber(Root, SMBC_SERVER_VALUE_SEARCH6);
    if (SubKeys > SMBC_SERVER_KEYS_MAX)
        SubKeys = SMBC_SERVER_KEYS_MAX;
    All = (PSMBC_SERVER_ENTRY)calloc(SubKeys, sizeof(SMBC_SERVER_ENTRY));
    Name = (PWCHAR)malloc((MaxName + 1) * sizeof(WCHAR));
    if (All != NULL && Name != NULL)
    {
        for (Index = 0; Index < SubKeys; Index++)
        {
            DWORD Length = MaxName + 1;

            if (RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS ||
                !SmbcServersRead(Name, Now, &All[Found]))
                continue;
            Known++;
            if (All[Found].LastSeen == 0 ||
                All[Found].Search >= (wcschr(All[Found].Address, L':') != NULL ? Search6 : Search))
                Found++;
        }
        /* those that a logon reached first, whatever else calls itself a server, and the most recently seen first */
        for (i = 1; i < Found; i++)
        {
            SMBC_SERVER_ENTRY Entry = All[i];
            DWORD j = i;

            while (j > 0 && SmbcServersBefore(&Entry, &All[j - 1]))
            {
                All[j] = All[j - 1];
                j--;
            }
            All[j] = Entry;
        }
        for (Written = 0; Written < Found && Written < Count; Written++)
            Entries[Written] = All[Written];
    }
    free(Name);
    free(All);
    RegCloseKey(Root);
    *Total = Known;
    return Written;
}
