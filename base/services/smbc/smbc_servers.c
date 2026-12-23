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
 * so a server learned in one session is listed in the next. A server not seen for a week is
 * not listed (a device that left); an entry without a LastSeen (written by hand) always is.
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
#define SMBC_SERVER_STALE_SECONDS  (7 * 86400)
#define SMBC_SERVER_PATH_MAX       160
#define SMBC_SERVER_KEYS_MAX       4096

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

BOOL
SmbcServersRemember(const WCHAR *Name, const WCHAR *Address, const WCHAR *Learned, const WCHAR *Comment)
{
    HKEY Root = NULL, Key = NULL;
    ULONGLONG Now;
    LONG Status;

    if (!SmbcServersValidName(Name))
        return FALSE;
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, SMBC_SERVERS_KEY, 0, NULL, 0, KEY_WRITE | KEY_WOW64_64KEY, NULL, &Root, NULL);
    if (Status == ERROR_SUCCESS)
        Status = RegCreateKeyExW(Root, Name, 0, NULL, 0, KEY_WRITE | KEY_WOW64_64KEY, NULL, &Key, NULL);
    if (Root != NULL)
        RegCloseKey(Root);
    if (Status != ERROR_SUCCESS)
        return FALSE;
    Now = SmbcServersNow();
    Status = RegSetValueExW(Key, SMBC_SERVER_VALUE_LASTSEEN, 0, REG_QWORD, (const BYTE *)&Now, sizeof(Now));
    if (Address != NULL && Address[0] != 0)
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_ADDRESS, Address);
    if (Learned != NULL && Learned[0] != 0)
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_LEARNED, Learned);
    if (Comment != NULL && Comment[0] != 0)
        SmbcServersSetString(Key, SMBC_SERVER_VALUE_COMMENT, Comment);
    RegCloseKey(Key);
    return Status == ERROR_SUCCESS;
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
    RegCloseKey(Key);
    return Entry->LastSeen == 0 || Entry->LastSeen + SMBC_SERVER_STALE_SECONDS > Now;
}

BOOL
SmbcServersAddress(const WCHAR *Name, WCHAR *Address, ULONG Chars)
{
    SMBC_SERVER_ENTRY Entry;

    if (Chars == 0)
        return FALSE;
    Address[0] = 0;
    if (!SmbcServersRead(Name, SmbcServersNow(), &Entry) || Entry.Address[0] == 0)
        return FALSE;
    wcsncpy(Address, Entry.Address, Chars - 1);
    Address[Chars - 1] = 0;
    return TRUE;
}

BOOL
SmbcServersHost(const WCHAR *Name, PSTR Host, ULONG Size)
{
    WCHAR Address[1 + SMBC_SERVER_NAME_MAX + 1] = L"[";
    const WCHAR *Target = Name, *Colon;

    if (SmbcServersAddress(Name, Address + 1, SMBC_SERVER_NAME_MAX))
    {
        Target = Address + 1;
        Colon = wcschr(Target, L':');
        /* libsmb2 takes what follows a colon for the port, so an IPv6 address goes in brackets */
        if (Target[0] != L'[' && Colon != NULL && wcschr(Colon + 1, L':') != NULL)
        {
            wcscat(Address, L"]");
            Target = Address;
        }
    }
    return WideCharToMultiByte(CP_UTF8, 0, Target, -1, Host, Size, NULL, NULL) != 0;
}

ULONG
SmbcServersSnapshot(PSMBC_SERVER_ENTRY Entries, ULONG Count, PULONG Total)
{
    HKEY Root;
    DWORD SubKeys = 0, MaxName = 0, Index, Found = 0, Written = 0, i;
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
    if (SubKeys > SMBC_SERVER_KEYS_MAX)
        SubKeys = SMBC_SERVER_KEYS_MAX;
    All = (PSMBC_SERVER_ENTRY)calloc(SubKeys, sizeof(SMBC_SERVER_ENTRY));
    Name = (PWCHAR)malloc((MaxName + 1) * sizeof(WCHAR));
    if (All != NULL && Name != NULL)
    {
        for (Index = 0; Index < SubKeys; Index++)
        {
            DWORD Length = MaxName + 1;

            if (RegEnumKeyExW(Root, Index, Name, &Length, NULL, NULL, NULL, NULL) == ERROR_SUCCESS &&
                SmbcServersRead(Name, Now, &All[Found]))
                Found++;
        }
        /* the most recently seen first (a handful of servers: an insertion sort) */
        for (i = 1; i < Found; i++)
        {
            SMBC_SERVER_ENTRY Entry = All[i];
            DWORD j = i;

            while (j > 0 && All[j - 1].LastSeen < Entry.LastSeen)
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
    *Total = Found;
    return Written;
}
