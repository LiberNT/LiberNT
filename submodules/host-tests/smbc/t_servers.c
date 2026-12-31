/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A server is reached again at its last address, of any kind, and 32-bit programs see the same list
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windows.h>
#include <string.h>
#include <stdlib.h>
#include <hostcheck.h>

/* the one of the host has wider characters */
static PCWSTR FindAny(PCWSTR Text, PCWSTR Any)
{
    for (; *Text != 0; Text++)
        if (wcschr(Any, *Text) != NULL)
            return Text;
    return NULL;
}
#define wcspbrk FindAny

#include "base/services/smbc/smbc_servers.c"
#include "base/services/smbc/resolve.c"

/* the registry: one key with the servers in it */
#define ROOT ((HKEY)(ULONG_PTR)1)
static struct { BOOL Used, HasSeen; WCHAR Name[160], Address[64], Learned[16], Found[64]; ULONGLONG Seen; DWORD Search; } Servers[600];
static DWORD LastSearch, LastSearch6;   /* the values of the key itself */
static ULONGLONG Seconds = 1000000;
static BOOL Resolves;                   /* DNS or LLMNR knows every name */
static ULONG Asked;

VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time)
{
    ULONGLONG Value = (Seconds + 11644473600ull) * 10000000;

    Time->dwLowDateTime = (DWORD)Value;
    Time->dwHighDateTime = (DWORD)(Value >> 32);
}

INT WSAAPI getaddrinfo(PCSTR Name, PCSTR Service, const ADDRINFOA *Hints, PADDRINFOA *Result)
{
    static ADDRINFOA Info;

    Asked++;
    *Result = &Info;
    return Resolves ? 0 : WSAHOST_NOT_FOUND;
}

VOID WSAAPI freeaddrinfo(PADDRINFOA Info) { }

static ULONG Slot(PCWSTR Name)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Servers); i++)
        if (Servers[i].Used && wcscmp(Servers[i].Name, Name) == 0)
            break;
    return i;
}

static ULONG Count(void)
{
    ULONG i, Used = 0;

    for (i = 0; i < ARRAYSIZE(Servers); i++)
        Used += Servers[i].Used;
    return Used;
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                            const LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    ULONG i;

    HOST_CHECK(Access & KEY_WOW64_64KEY);
    *Result = ROOT;
    if (Key != ROOT)
        return ERROR_SUCCESS;
    i = Slot(Name);
    if (i == ARRAYSIZE(Servers))
    {
        for (i = 0; i < ARRAYSIZE(Servers) - 1 && Servers[i].Used; i++)
            ;
        memset(&Servers[i], 0, sizeof(Servers[i]));
        Servers[i].Used = TRUE;
        wcscpy(Servers[i].Name, Name);
    }
    *Result = (HKEY)&Servers[i];
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    ULONG i;

    /* the service writes the list, and a 32-bit program without this flag looks in a key of its own */
    HOST_CHECK(Access & KEY_WOW64_64KEY);
    *Result = ROOT;
    if (wcscmp(Name, SMBC_SERVERS_KEY) == 0)
        return ERROR_SUCCESS;
    i = Slot(Key == ROOT ? Name : wcsrchr(Name, '\\') + 1);
    if (i == ARRAYSIZE(Servers))
        return ERROR_FILE_NOT_FOUND;
    *Result = (HKEY)&Servers[i];
    return ERROR_SUCCESS;
}

LONG WINAPI RegDeleteKeyExW(HKEY Key, LPCWSTR Name, REGSAM Access, DWORD Reserved)
{
    ULONG i = Slot(Name);

    HOST_CHECK(Key == ROOT && (Access & KEY_WOW64_64KEY) && i != ARRAYSIZE(Servers));
    Servers[i].Used = FALSE;
    return ERROR_SUCCESS;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    __typeof__(&Servers[0]) Server = (void *)Key;

    if (wcscmp(Name, L"Search") == 0 || (Key == ROOT && wcscmp(Name, L"Search6") == 0))
    {
        HOST_CHECK(Type == REG_DWORD && Size == sizeof(DWORD));
        memcpy(Key != ROOT ? &Server->Search : Name[6] ? &LastSearch6 : &LastSearch, Data, Size);
        return ERROR_SUCCESS;
    }
    if (wcscmp(Name, L"Address") == 0)
        memcpy(Server->Address, Data, Size);
    else if (wcscmp(Name, L"Learned") == 0)
        memcpy(Server->Learned, Data, Size);
    else if (wcscmp(Name, L"Found") == 0)
        memcpy(Server->Found, Data, Size);
    else if (wcscmp(Name, L"LastSeen") == 0)
    {
        memcpy(&Server->Seen, Data, Size);
        Server->HasSeen = TRUE;
    }
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    __typeof__(&Servers[0]) Server = (void *)Key;
    DWORD Number;
    PCWSTR Text;

    if (wcscmp(Name, L"Search") == 0 || (Key == ROOT && wcscmp(Name, L"Search6") == 0))
    {
        if ((Number = Key != ROOT ? Server->Search : Name[6] ? LastSearch6 : LastSearch) == 0)
            return ERROR_FILE_NOT_FOUND;
        *Type = REG_DWORD;
        *Size = sizeof(Number);
        memcpy(Data, &Number, sizeof(Number));
        return ERROR_SUCCESS;
    }
    Text = wcscmp(Name, L"Address") == 0 ? Server->Address : wcscmp(Name, L"Learned") == 0 ? Server->Learned :
                  wcscmp(Name, L"Found") == 0 && Server->Found[0] != 0 ? Server->Found : NULL;

    if (Text == NULL && (wcscmp(Name, L"LastSeen") != 0 || !Server->HasSeen))
        return ERROR_FILE_NOT_FOUND;
    *Type = Text != NULL ? REG_SZ : REG_QWORD;
    *Size = Text != NULL ? (DWORD)(wcslen(Text) + 1) * sizeof(WCHAR) : sizeof(Server->Seen);
    memcpy(Data, Text != NULL ? (void *)Text : (void *)&Server->Seen, *Size);
    return ERROR_SUCCESS;
}

LONG WINAPI RegDeleteValueW(HKEY Key, LPCWSTR Name)
{
    HOST_CHECK(wcscmp(Name, L"Found") == 0);
    ((__typeof__(&Servers[0]))(void *)Key)->Found[0] = 0;
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

LONG WINAPI RegEnumKeyExW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Chars, LPDWORD Reserved, LPWSTR Class,
                          LPDWORD ClassChars, PFILETIME Time)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Servers); i++)
        if (Servers[i].Used && Index-- == 0)
        {
            if (wcslen(Servers[i].Name) >= *Chars)
                return ERROR_MORE_DATA;
            wcscpy(Name, Servers[i].Name);
            *Chars = (DWORD)wcslen(Name);
            return ERROR_SUCCESS;
        }
    return ERROR_NO_MORE_ITEMS;
}

LONG WINAPI RegQueryInfoKeyW(HKEY Key, LPWSTR Class, LPDWORD ClassChars, LPDWORD Reserved, LPDWORD SubKeys,
                             LPDWORD MaxName, LPDWORD MaxClass, LPDWORD Values, LPDWORD MaxValueName, LPDWORD MaxValue,
                             LPDWORD Security, PFILETIME Time)
{
    *SubKeys = Count();
    *MaxName = 159;
    return ERROR_SUCCESS;
}

LPWSTR WINAPI lstrcpynW(LPWSTR To, LPCWSTR From, int Chars)
{
    int i;

    for (i = 0; i < Chars - 1 && From[i] != 0; i++)
        To[i] = From[i];
    To[i] = 0;
    return To;
}

int WINAPI WideCharToMultiByte(UINT CodePage, DWORD Flags, LPCWCH Wide, int WideChars, LPSTR Text, int Size,
                               LPCCH Default, LPBOOL Used)
{
    int i;

    HOST_CHECK(CodePage == CP_UTF8 && WideChars == -1);
    for (i = 0; i < Size; i++)
        if ((Text[i] = (char)Wide[i]) == 0)
            return i + 1;
    return 0;
}

/* the last resort: a server that answers a search only */
static ULONG Finds;
static PCWSTR FoundAt;

VOID SmbcDiscoveryFind(PCWSTR Name)
{
    Finds++;
    if (FoundAt != NULL)
        HOST_CHECK(SmbcServersRemember(Name, FoundAt, L"wsd", NULL));
}

static VOID
Reached(PCWSTR Name, PCWSTR At, const char *Expected)
{
    char Host[766] = "";

    memset(Servers, 0, sizeof(Servers));
    if (At != NULL)
        HOST_CHECK(SmbcServersRemember(Name, At, L"connect", NULL));
    HOST_CHECK(SmbcResolveServer(Name, Host, sizeof(Host)));
    HOST_CHECK_MSG(strcmp(Host, Expected) == 0, "\"%s\", not \"%s\"", Host, Expected);
}

static VOID ByHand(PCWSTR Name, PCWSTR At)
{
    memset(Servers, 0, sizeof(Servers));
    Servers[0].Used = TRUE;
    wcscpy(Servers[0].Name, Name);
    wcscpy(Servers[0].Address, At);
}

static VOID ReachedByHand(PCWSTR At, const char *Expected)
{
    char Host[766] = "";

    ByHand(L"nas", At);
    Asked = 0;
    HOST_CHECK(SmbcResolveServer(L"nas", Host, sizeof(Host)) && Asked == 0);
    HOST_CHECK_MSG(strcmp(Host, Expected) == 0, "\"%s\", not \"%s\"", Host, Expected);
    /* the logon that worked, and what a device of the network says, leave it alone */
    HOST_CHECK(SmbcServersRemember(L"nas", L"192.0.2.66", L"connect", NULL) && SmbcServersRemember(L"nas", L"192.0.2.66", L"wsd", NULL));
    HOST_CHECK(SmbcResolveServer(L"nas", Host, sizeof(Host)) && Asked == 0);
    HOST_CHECK_MSG(strcmp(Host, Expected) == 0, "after a logon \"%s\", not \"%s\"", Host, Expected);
}

/* the network can be full of devices that say they are servers */
static VOID TestCrowd(VOID)
{
    static SMBC_SERVER_ENTRY Entries[8];
    WCHAR Name[16];
    ULONG i, Total;

    memset(Servers, 0, sizeof(Servers));
    HOST_CHECK(SmbcServersRemember(L"nas", L"192.0.2.10", L"connect", NULL));
    Seconds += 60;
    for (i = 0; i < 590; i++)
    {
        _snwprintf(Name, ARRAYSIZE(Name), L"fake%u", i);
        SmbcServersRemember(Name, L"192.0.2.66", L"wsd", NULL);
    }
    HOST_CHECK_MSG(Count() <= SMBC_SERVER_FOUND_MAX, "%u servers in the registry", Count());
    /* the real one that comes after them is learned, and it is one of them that goes */
    Seconds += 60;
    HOST_CHECK_MSG(SmbcServersRemember(L"real", L"192.0.2.20", L"wsd", NULL) && Slot(L"real") != ARRAYSIZE(Servers),
                   "no room for a new server");
    HOST_CHECK(Count() <= SMBC_SERVER_FOUND_MAX && Slot(L"nas") != ARRAYSIZE(Servers));
    for (i = 0; i < 100; i++)
    {
        _snwprintf(Name, ARRAYSIZE(Name), L"more%u", i);
        SmbcServersRemember(Name, L"192.0.2.66", L"wsd", NULL);
    }
    HOST_CHECK_MSG(Slot(L"real") != ARRAYSIZE(Servers), "a newer server went before an older one");
    HOST_CHECK(SmbcServersSnapshot(Entries, ARRAYSIZE(Entries), &Total) == ARRAYSIZE(Entries) && Total == Count());
    HOST_CHECK_MSG(wcscmp(Entries[0].Name, L"nas") == 0, "the server in use is not listed first");
    HOST_CHECK(SmbcServersRemember(L"new", L"192.0.2.11", L"connect", NULL) && Slot(L"new") != ARRAYSIZE(Servers));
    HOST_CHECK(Count() <= SMBC_SERVER_FOUND_MAX);
    HOST_CHECK(SmbcServersRemember(L"nas", L"192.0.2.12", L"wsd", NULL));
    /* a week later they are gone */
    Seconds += 8 * 86400;
    HOST_CHECK(SmbcServersRemember(L"other", L"192.0.2.13", L"wsd", NULL));
    HOST_CHECK_MSG(Count() == 1, "%u servers are left", Count());
}

/* no device takes the place of the server that a logon reached, and one that really moved is still found */
static VOID TestMoved(VOID)
{
    WCHAR Address[SMBC_SERVER_NAME_MAX];
    SMBC_SERVER_ENTRY Entry;
    char Host[766];
    ULONG Total, i;

    Resolves = FALSE;
    FoundAt = L"192.0.2.77";
    Reached(L"nas", L"192.0.2.10", "192.0.2.10");
    HOST_CHECK(SmbcServersSnapshot(&Entry, 1, &Total) == 1 && wcscmp(Entry.Learned, L"connect") == 0);
    HOST_CHECK(!SmbcResolveMoved(L"nas", "nas", Host, sizeof(Host)) && !SmbcResolveMoved(L"other", "192.0.2.10", Host, sizeof(Host)));
    strcpy(Host, "192.0.2.10");
    HOST_CHECK(SmbcResolveMoved(L"nas", Host, Host, sizeof(Host)) && strcmp(Host, "192.0.2.77") == 0);
    /* the claim does not keep the entry alive */
    Seconds += 6 * 86400;
    HOST_CHECK(SmbcServersRemember(L"nas", L"192.0.2.77", L"wsd", NULL));
    Seconds += 2 * 86400;
    HOST_CHECK(!SmbcServersAddress(L"nas", Address, ARRAYSIZE(Address), NULL) && !SmbcServersFound(L"nas", Address, ARRAYSIZE(Address)));
    HOST_CHECK(SmbcResolveServer(L"nas", Host, sizeof(Host)) && strcmp(Host, "192.0.2.77") == 0);
    HOST_CHECK(!SmbcResolveMoved(L"nas", Host, Host, sizeof(Host)));

    /* a logon that worked there makes it the address of the server, and the device that says the same agrees with it */
    for (i = 0; i < 2; i++)
    {
        Reached(L"nas", L"192.0.2.10", "192.0.2.10");
        HOST_CHECK(SmbcServersRemember(L"nas", i ? L"192.0.2.10" : L"192.0.2.77", i ? L"wsd" : L"connect", NULL));
        HOST_CHECK(!SmbcServersFound(L"nas", Address, ARRAYSIZE(Address)));
        HOST_CHECK(SmbcServersAddress(L"nas", Address, ARRAYSIZE(Address), NULL) && wcscmp(Address, i ? L"192.0.2.10" : L"192.0.2.77") == 0);
        HOST_CHECK(SmbcServersSnapshot(&Entry, 1, &Total) == 1 && wcscmp(Entry.Learned, L"connect") == 0);
    }
    /* what only the network told of follows it */
    memset(Servers, 0, sizeof(Servers));
    HOST_CHECK(SmbcServersRemember(L"nas", L"192.0.2.10", L"wsd", NULL) && SmbcServersRemember(L"nas", L"192.0.2.11", L"wsd", NULL));
    HOST_CHECK(SmbcServersAddress(L"nas", Address, ARRAYSIZE(Address), NULL) && wcscmp(Address, L"192.0.2.11") == 0);
    HOST_CHECK(!SmbcServersFound(L"nas", Address, ARRAYSIZE(Address)));
    /* an address of IPv6 gets its brackets */
    FoundAt = L"fe80::77%4";
    Reached(L"nas", L"fd77::10", "[fd77::10]");
    HOST_CHECK(SmbcResolveMoved(L"nas", "[fd77::10]", Host, sizeof(Host)) && strcmp(Host, "[fe80::77%4]") == 0);
    FoundAt = NULL;
}

static BOOL Listed(PCWSTR Names, ULONG Known)
{
    SMBC_SERVER_ENTRY Entries[8];
    WCHAR List[128] = L"";
    ULONG Total, Count = SmbcServersSnapshot(Entries, ARRAYSIZE(Entries), &Total), i;

    for (i = 0; i < Count; i++)
        wcscat(wcscat(List, Entries[i].Name), L" ");
    HOST_CHECK_MSG(wcscmp(List, Names) == 0 && Total == Known, "listed: %ls, known: %u", List, Total);
    return Count != 0;
}

/* Windows 11 lists a server as long as a search finds it, and one that is off is still reached by its name at once later */
static VOID TestListed(VOID)
{
    WCHAR Address[SMBC_SERVER_NAME_MAX];

    memset(Servers, 0, sizeof(Servers));
    SmbcServersRemember(L"opened", L"192.0.2.30", L"connect", NULL);
    Listed(L"opened ", 1);
    SmbcServersSearchBegin();
    SmbcServersRemember(L"nas", L"192.0.2.10", L"wsd", NULL);
    Seconds++;
    SmbcServersRemember(L"pc", L"192.0.2.11", L"wsd", NULL);
    /* the last list counts until the search is over */
    Listed(L"opened pc nas ", 3);
    SmbcServersSearchEnd(TRUE, FALSE);
    Listed(L"pc nas ", 3);
    /* a logon does not make it one that is found, and one that is found somewhere else is found */
    Seconds++;
    SmbcServersRemember(L"nas", L"192.0.2.10", L"connect", NULL);
    SmbcServersRemember(L"opened", L"192.0.2.30", L"connect", NULL);
    Listed(L"nas pc ", 3);
    SmbcServersSearchBegin();
    SmbcServersRemember(L"nas", L"192.0.2.77", L"wsd", NULL);
    SmbcServersSearchEnd(TRUE, FALSE);
    Listed(L"nas ", 3);
    HOST_CHECK(SmbcServersAddress(L"opened", Address, ARRAYSIZE(Address), NULL) && wcscmp(Address, L"192.0.2.30") == 0);
    HOST_CHECK(SmbcServersAddress(L"pc", Address, ARRAYSIZE(Address), NULL) && wcscmp(Address, L"192.0.2.11") == 0);
    /* a search for one name, after the service was started again too */
    g_ServersSearch = 0;
    SmbcServersRemember(L"pc", L"192.0.2.11", L"wsd", NULL);
    Listed(L"nas pc ", 3);
    /* a search that was given up counts for nothing in the next one */
    SmbcServersSearchBegin();
    SmbcServersRemember(L"pc", L"192.0.2.11", L"wsd", NULL);
    SmbcServersSearchBegin();
    SmbcServersRemember(L"nas", NULL, L"wsd", NULL);
    SmbcServersSearchEnd(TRUE, FALSE);
    Listed(L"nas ", 3);
    /* a search that could not ask changes nothing, and one over a single protocol nothing for the other one */
    SmbcServersSearchBegin();
    SmbcServersSearchEnd(FALSE, FALSE);
    Listed(L"nas ", 3);
    SmbcServersRemember(L"six", L"fe80::10%4", L"wsd", NULL);
    Listed(L"nas six ", 4);
    SmbcServersSearchBegin();
    SmbcServersSearchEnd(TRUE, FALSE);
    Listed(L"six ", 4);
    SmbcServersSearchBegin();
    SmbcServersRemember(L"nas", L"192.0.2.10", L"wsd", NULL);
    SmbcServersSearchEnd(FALSE, TRUE);
    Listed(L"nas ", 4);
    /* they answered, and their names could not be read this time: at the address of the logon, and at the other one */
    SmbcServersRemember(L"nas", L"192.0.2.77", L"wsd", NULL);
    SmbcServersSearchBegin();
    SmbcServersAnswered(L"192.0.2.77");
    SmbcServersAnswered(L"FE80::10%4");
    SmbcServersAnswered(L"192.0.2.99");
    SmbcServersSearchEnd(TRUE, TRUE);
    Listed(L"nas six ", 4);
    /* somebody wrote this one */
    Servers[Slot(L"opened")].HasSeen = FALSE;
    SmbcServersSearchBegin();
    SmbcServersSearchEnd(TRUE, TRUE);
    Listed(L"opened ", 4);
}

int main(void)
{
    WCHAR Plain[SMBC_SERVER_NAME_MAX];
    SMBC_SERVER_ENTRY Entry;
    char Small[8], Host[766];
    ULONG Total;

    Resolves = TRUE;
    Reached(L"nas", NULL, "nas");
    Resolves = FALSE;
    /* the last address is for a name that nobody knows any more */
    Reached(L"nas", L"192.168.1.10", "192.168.1.10");
    Resolves = TRUE;
    Reached(L"nas", L"192.168.1.10", "nas");
    Reached(L"files.example.com", L"192.168.1.10", "files.example.com");
    Resolves = FALSE;
    Reached(L"192.168.1.10", L"192.168.1.10", "192.168.1.10");
    /* the library takes what follows a colon for the port */
    Reached(L"nas", L"fd77::10", "[fd77::10]");
    Reached(L"fd77--10.ipv6-literal.net", L"fd77::10", "[fd77::10]");
    Reached(L"nas", L"fe80::1%12", "[fe80::1%12]");
    Reached(L"nas", L"1111:2222:3333:4444:5555:6666:7777:8888%4294967295", "[1111:2222:3333:4444:5555:6666:7777:8888%4294967295]");
    /* somebody wrote these by hand */
    Resolves = TRUE;
    ReachedByHand(L"[fd77::10]", "[fd77::10]");
    ReachedByHand(L"[fd77::10]:4445", "[fd77::10]:4445");
    ReachedByHand(L"192.168.1.10:4445", "192.168.1.10:4445");
    Resolves = FALSE;
    /* the others get the address as it was */
    memset(Servers, 0, sizeof(Servers));
    SmbcServersRemember(L"nas", L"fd77::10", L"connect", NULL);
    HOST_CHECK(SmbcServersAddress(L"nas", Plain, ARRAYSIZE(Plain), NULL) && wcscmp(Plain, L"fd77::10") == 0);

    /* a name that is too long for the cache is still the whole name */
    Resolves = TRUE;
    Reached(L"storage-of-the-second-floor.building-seven.campus.example.internal", NULL,
            "storage-of-the-second-floor.building-seven.campus.example.internal");
    HOST_CHECK(!SmbcResolveServer(L"a-long-name", Small, sizeof(Small)));
    Resolves = FALSE;

    /* a search is for the names that nothing else knows */
    Finds = 0;
    Resolves = TRUE;
    FoundAt = L"192.0.2.77";
    Reached(L"nas", NULL, "nas");
    Reached(L"nas", L"192.168.1.10", "nas");
    ReachedByHand(L"192.168.1.10", "192.168.1.10");
    Resolves = FALSE;
    ReachedByHand(L"192.168.1.10", "192.168.1.10");
    HOST_CHECK(Finds == 0);
    Reached(L"nas", NULL, "192.0.2.77");
    Reached(L"nas", L"192.168.1.10", "192.168.1.10");
    HOST_CHECK(Finds == 2);
    FoundAt = NULL;
    /* whoever connects by a name that is nowhere would ask for it all over again */
    memset(Servers, 0, sizeof(Servers));
    Asked = 0;
    HOST_CHECK(!SmbcResolveServer(L"nowhere", Host, sizeof(Host)) && Asked == 1 && Finds == 3);
    memset(Servers, 0, sizeof(Servers));
    SmbcServersRemember(L"nas", L"fd77::10", L"connect", NULL);

    /* a server that was not seen for a week may have another address by now */
    Seconds += 8 * 86400;
    HOST_CHECK(!SmbcServersAddress(L"nas", Plain, ARRAYSIZE(Plain), NULL));
    HOST_CHECK(SmbcServersSnapshot(&Entry, 1, &Total) == 0 && Total == 0);
    TestCrowd();
    TestMoved();
    TestListed();
    return HOST_CHECK_DONE();
}
