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

/* the registry: one key */
static WCHAR KeyName[160], Address[64];
static ULONGLONG Seen, Seconds = 1000000;
#define ROOT ((HKEY)(ULONG_PTR)1)
#define SERVER ((HKEY)(ULONG_PTR)2)

VOID WINAPI GetSystemTimeAsFileTime(LPFILETIME Time)
{
    ULONGLONG Value = (Seconds + 11644473600ull) * 10000000;

    Time->dwLowDateTime = (DWORD)Value;
    Time->dwHighDateTime = (DWORD)(Value >> 32);
}

LONG WINAPI RegCreateKeyExW(HKEY Key, LPCWSTR Name, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                            const LPSECURITY_ATTRIBUTES Security, PHKEY Result, LPDWORD Disposition)
{
    HOST_CHECK(Access & KEY_WOW64_64KEY);
    if (Key == ROOT)
        wcscpy(KeyName, Name);
    *Result = Key == ROOT ? SERVER : ROOT;
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Result)
{
    /* the service writes the list, and a 32-bit program without this flag looks in a key of its own */
    HOST_CHECK(Access & KEY_WOW64_64KEY);
    *Result = SERVER;
    return KeyName[0] != 0 && wcscmp(wcsrchr(Name, '\\') + 1, KeyName) == 0 ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    HOST_CHECK(Key == SERVER);
    if (wcscmp(Name, L"Address") == 0)
        memcpy(Address, Data, Size);
    else if (wcscmp(Name, L"LastSeen") == 0)
        memcpy(&Seen, Data, Size);
    return ERROR_SUCCESS;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    BOOL IsAddress = wcscmp(Name, L"Address") == 0;

    if (!IsAddress && wcscmp(Name, L"LastSeen") != 0)
        return ERROR_FILE_NOT_FOUND;
    *Type = IsAddress ? REG_SZ : REG_QWORD;
    *Size = IsAddress ? (DWORD)(wcslen(Address) + 1) * sizeof(WCHAR) : sizeof(Seen);
    memcpy(Data, IsAddress ? (void *)Address : (void *)&Seen, *Size);
    return ERROR_SUCCESS;
}

LONG WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }
LONG WINAPI RegEnumKeyExW(HKEY Key, DWORD Index, LPWSTR Name, LPDWORD Chars, LPDWORD Reserved, LPWSTR Class,
                          LPDWORD ClassChars, PFILETIME Time) { return ERROR_NO_MORE_ITEMS; }
LONG WINAPI RegQueryInfoKeyW(HKEY Key, LPWSTR Class, LPDWORD ClassChars, LPDWORD Reserved, LPDWORD SubKeys,
                             LPDWORD MaxName, LPDWORD MaxClass, LPDWORD Values, LPDWORD MaxValueName, LPDWORD MaxValue,
                             LPDWORD Security, PFILETIME Time) { return ERROR_FILE_NOT_FOUND; }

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

static VOID
Reached(PCWSTR Name, PCWSTR At, const char *Expected)
{
    char Host[766] = "";

    KeyName[0] = Address[0] = 0;
    if (At != NULL)
        HOST_CHECK(SmbcServersRemember(Name, At, L"connect", NULL));
    HOST_CHECK(SmbcServersHost(Name, Host, sizeof(Host)));
    HOST_CHECK_MSG(strcmp(Host, Expected) == 0, "\"%s\", not \"%s\"", Host, Expected);
}

int main(void)
{
    WCHAR Plain[SMBC_SERVER_NAME_MAX];
    SMBC_SERVER_ENTRY Entry;
    char Small[8];
    ULONG Total;

    Reached(L"nas", NULL, "nas");
    Reached(L"nas", L"192.168.1.10", "192.168.1.10");
    Reached(L"192.168.1.10", L"192.168.1.10", "192.168.1.10");
    /* the library takes what follows a colon for the port */
    Reached(L"nas", L"fd77::10", "[fd77::10]");
    Reached(L"fd77--10.ipv6-literal.net", L"fd77::10", "[fd77::10]");
    Reached(L"nas", L"fe80::1%12", "[fe80::1%12]");
    Reached(L"nas", L"1111:2222:3333:4444:5555:6666:7777:8888%4294967295", "[1111:2222:3333:4444:5555:6666:7777:8888%4294967295]");
    /* somebody wrote these by hand */
    Reached(L"nas", L"[fd77::10]", "[fd77::10]");
    Reached(L"nas", L"[fd77::10]:4445", "[fd77::10]:4445");
    Reached(L"nas", L"192.168.1.10:4445", "192.168.1.10:4445");
    /* the others get the address as it was */
    SmbcServersRemember(L"nas", L"fd77::10", L"connect", NULL);
    HOST_CHECK(SmbcServersAddress(L"nas", Plain, ARRAYSIZE(Plain)) && wcscmp(Plain, L"fd77::10") == 0);

    /* a name that is too long for the cache is still the whole name */
    Reached(L"storage-of-the-second-floor.building-seven.campus.example.internal", NULL,
            "storage-of-the-second-floor.building-seven.campus.example.internal");
    HOST_CHECK(!SmbcServersHost(L"a-long-name", Small, sizeof(Small)));

    /* a server that was not seen for a week may have another address by now */
    Seconds += 8 * 86400;
    HOST_CHECK(!SmbcServersAddress(L"nas", Plain, ARRAYSIZE(Plain)));
    HOST_CHECK(SmbcServersSnapshot(&Entry, 1, &Total) == 0 && Total == 0);
    return HOST_CHECK_DONE();
}
