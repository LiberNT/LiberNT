/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what mpr hands to the network providers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#define WIN32_LEAN_AND_MEAN
#define WINE_NO_TRACE_MSGS
#define WINE_NO_DEBUG_MSGS
#include <stdlib.h>
#include <malloc.h>
#include <wchar.h>
#include <wctype.h>
#include <windef.h>
#include <hostcheck.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(Array) ARRAYSIZE(Array)
#endif
static void TestFree(void *Block);
#define free TestFree
#include "dll/win32/mpr/wnet.c"
#undef free

static const WCHAR Secret[] = L"open sesame";
static ULONG Leaks;
static DWORD LogicalDrives, Calls[2], Answers[2][8];
static WCHAR Letters[2][8], Names[2][64], Users[64], Passwords[64];
static BOOL Spoil;

static void
TestFree(void *Block)
{
    const BYTE *Bytes = Block;
    size_t Size = Block ? malloc_usable_size(Block) : 0, i;

    for (i = 0; i + sizeof(Secret) <= Size; i++)
        if (!memcmp(Bytes + i, Secret, sizeof(Secret) - sizeof(WCHAR)))
            Leaks++;
    free(Block);
}

DWORD WINAPI GetLogicalDrives(void) { return LogicalDrives; }
void WINAPI SetLastError(DWORD Error) { }
UINT WINAPI GetDriveTypeW(LPCWSTR Root) { return DRIVE_REMOTE; }

INT WINAPI lstrlenA(LPCSTR Text) { return strlen(Text); }

INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}

LPWSTR WINAPI lstrcpyW(LPWSTR Out, LPCWSTR Text) { return memcpy(Out, Text, (lstrlenW(Text) + 1) * sizeof(WCHAR)); }

INT WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Text, INT Length, LPWSTR Out, INT Size)
{
    INT i;

    if (Length == -1)
        Length = strlen(Text) + 1;
    if (!Size)
        return Length;
    HOST_CHECK(Length <= Size);
    for (i = 0; i < Length; i++)
        Out[i] = (UCHAR)Text[i];
    return Length;
}

INT WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Text, INT Length, LPSTR Out, INT Size, LPCSTR Default, LPBOOL Used)
{
    INT i;

    if (Length == -1)
        Length = lstrlenW(Text) + 1;
    if (!Size)
        return Length;
    HOST_CHECK(Length <= Size);
    for (i = 0; i < Length; i++)
        Out[i] = (CHAR)Text[i];
    return Length;
}

static BOOL
Same(const WCHAR *First, const WCHAR *Second)
{
    while (*First && *First == *Second)
        First++, Second++;
    return *First == *Second;
}

static DWORD APIENTRY GetCaps(DWORD Index) { return Index == WNNC_CONNECTION ? WNNC_CON_ADDCONNECTION3 | WNNC_CON_GETCONNECTIONS : 0; }

static DWORD
Add(ULONG Provider, NETRESOURCEW *Resource, WCHAR *Password, WCHAR *User)
{
    ULONG Call = Calls[Provider]++;
    INT Length = lstrlenW(Resource->lpRemoteName);

    HOST_CHECK(Call < 8);
    Letters[Provider][Call] = Resource->lpLocalName ? Resource->lpLocalName[0] : 0;
    memcpy(Names[Provider], Resource->lpRemoteName, (Length + 1) * sizeof(WCHAR));
    if (Password)
        memcpy(Passwords, Password, (lstrlenW(Password) + 1) * sizeof(WCHAR));
    if (User)
        memcpy(Users, User, (lstrlenW(User) + 1) * sizeof(WCHAR));
    if (Spoil)
    {
        HOST_CHECK(Resource->lpRemoteName[Length + 1] == 0);
        Resource->lpRemoteName[0] = L'/';
        Resource->lpRemoteName[Length] = L'\\';
    }
    return Answers[Provider][Call];
}

static DWORD APIENTRY AddFirst(HWND Owner, NETRESOURCEW *Resource, LPWSTR Password, LPWSTR User, DWORD Flags) { return Add(0, Resource, Password, User); }
static DWORD APIENTRY AddSecond(HWND Owner, NETRESOURCEW *Resource, LPWSTR Password, LPWSTR User, DWORD Flags) { return Add(1, Resource, Password, User); }

static DWORD APIENTRY NoName(LPWSTR Local, LPWSTR Remote, LPDWORD Size) { return WN_SUCCESS; }

static void
Reset(DWORD First, DWORD Second)
{
    ULONG i;

    memset(Calls, 0, sizeof(Calls));
    for (i = 0; i < 8; i++)
        Answers[0][i] = First, Answers[1][i] = Second;
    Leaks = 0;
    Spoil = FALSE;
    LogicalDrives = 1 << 2;
}

int
main(void)
{
    WCHAR Remote[] = L"\\\\nas\0x", Access[32], Empty[] = L"";
    char RemoteA[] = "\\\\nas\\data", LocalA[] = "X:";
    NETRESOURCEW Resource = { 0 };
    NETRESOURCEA ResourceA = { 0 };
    DWORD Size, Result;

    providerTable = calloc(1, sizeof(*providerTable) + sizeof(WNetProvider));
    providerTable->numAllocated = providerTable->numProviders = 2;
    providerTable->table[0].getCaps = providerTable->table[1].getCaps = GetCaps;
    providerTable->table[0].addConnection3 = AddFirst;
    providerTable->table[1].addConnection3 = AddSecond;
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Remote;

    /* what a provider writes into the name reaches neither the caller nor the next provider */
    Reset(WN_BAD_NETNAME, WN_SUCCESS);
    Spoil = TRUE;
    HOST_CHECK(WNetUseConnectionW(NULL, &Resource, NULL, NULL, 0, NULL, NULL, NULL) == WN_SUCCESS);
    HOST_CHECK(Calls[0] == 1 && Calls[1] == 1);
    HOST_CHECK(!memcmp(Remote, L"\\\\nas\0x", sizeof(Remote)));
    HOST_CHECK(Same(Names[0], L"\\\\nas") && Same(Names[1], L"\\\\nas"));

    /* a prompt belongs to one attempt, so a letter that is taken is not tried */
    Reset(WN_SUCCESS, WN_SUCCESS);
    LogicalDrives |= 1 << 25 | 1 << 24 | 1 << 22;
    Size = ARRAYSIZE(Access);
    HOST_CHECK(WNetUseConnectionW(NULL, &Resource, NULL, NULL, CONNECT_REDIRECT, Access, &Size, &Result) == WN_SUCCESS);
    HOST_CHECK(Calls[0] == 1 && Letters[0][0] == L'X' && Same(Access, L"X:") && Result == CONNECT_LOCALDRIVE);

    /* one that is taken in between is passed over, and so is the next that was taken before */
    Reset(WN_SUCCESS, WN_SUCCESS);
    LogicalDrives |= 1 << 25 | 1 << 23;
    Answers[0][0] = WN_ALREADY_CONNECTED;
    Size = ARRAYSIZE(Access);
    HOST_CHECK(WNetUseConnectionW(NULL, &Resource, NULL, NULL, CONNECT_REDIRECT, Access, &Size, &Result) == WN_SUCCESS);
    HOST_CHECK(Calls[0] == 2 && Letters[0][0] == L'Y' && Letters[0][1] == L'W' && Same(Access, L"W:"));

    Reset(WN_SUCCESS, WN_SUCCESS);
    LogicalDrives = ~0u;
    Size = ARRAYSIZE(Access);
    HOST_CHECK(WNetUseConnectionW(NULL, &Resource, NULL, NULL, CONNECT_REDIRECT, Access, &Size, &Result) == ERROR_NO_MORE_DEVICES);
    HOST_CHECK(Calls[0] == 0);

    /* an empty local name is none */
    Reset(WN_SUCCESS, WN_SUCCESS);
    Resource.lpLocalName = Empty;
    HOST_CHECK(WNetUseConnectionW(NULL, &Resource, NULL, NULL, CONNECT_UPDATE_PROFILE, NULL, NULL, NULL) == WN_SUCCESS);
    HOST_CHECK(Calls[0] == 1 && Letters[0][0] == 0);

    /* the copies of a password do not stay in the memory of the process */
    Reset(WN_SUCCESS, WN_SUCCESS);
    ResourceA.dwType = RESOURCETYPE_DISK;
    ResourceA.lpRemoteName = RemoteA;
    ResourceA.lpLocalName = LocalA;
    HOST_CHECK(WNetUseConnectionA(NULL, &ResourceA, "open sesame", "ann", 0, NULL, NULL, NULL) == WN_SUCCESS);
    HOST_CHECK(Same(Passwords, Secret) && Same(Users, L"ann") && Same(Names[0], L"\\\\nas\\data") && Letters[0][0] == L'X');
    HOST_CHECK(Leaks == 0);

    /* a provider that says success to a question for the size has given no name */
    providerTable->table[0].getConnection = NoName;
    Size = sizeof(Access);
    HOST_CHECK(WNetGetUniversalNameW(L"X:\\file", UNIVERSAL_NAME_INFO_LEVEL, Access, &Size) == WN_BAD_PROVIDER);
    Size = sizeof(Access);
    HOST_CHECK(WNetGetUniversalNameA("X:\\file", UNIVERSAL_NAME_INFO_LEVEL, Access, &Size) == WN_BAD_PROVIDER);
    return HOST_CHECK_DONE();
}
