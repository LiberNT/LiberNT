/*
 * PROJECT:     LiberNT mpr.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WNetOpenEnumW and WNetEnumResourceW
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. The share comes from
 * APITEST_UNC_SHARE (see uncshare.h). Lane needed for each check group:
 *   - lane B (M1c, drive letters): RESOURCE_CONNECTED lists the share with
 *     its drive letter once a letter is mapped. The checks skip with a logged
 *     reason when drive letters are not integrated.
 *   - lane E (M1f, discovery): RESOURCE_GLOBALNET lists the network with one
 *     RESOURCEDISPLAYTYPE_SERVER entry per known server, including the test
 *     server. The server-level checks skip with a logged reason when the
 *     enumeration yields nothing.
 *   - the buffer semantics of WNetEnumResourceW (ERROR_MORE_DATA, the needed
 *     size, ERROR_NO_MORE_ITEMS) are M1a.
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <winerror.h>
#include <strsafe.h>

/* Counts the entries a top-level enumeration returns and checks their shape */
static
BOOL
Enumerate(
    _In_ DWORD Scope,
    _In_ DWORD Type,
    _In_ LPNETRESOURCEW Parent,
    _In_ DWORD ExpectedDisplayType,
    _In_z_ PCWSTR Display,
    _Out_ LPDWORD Count)
{
    BYTE Buffer[16384];
    LPNETRESOURCEW Resource;
    HANDLE Enum;
    DWORD Size, i, Error, Entries;
    BOOL Result = FALSE;

    *Count = 0;
    SetLastError(0xdeadbeef);
    Error = WNetOpenEnumW(Scope, Type, 0, Parent, &Enum);
    ok(Error == NO_ERROR, "WNetOpenEnumW(%ls) returned %lu, expected NO_ERROR\n", Display, Error);
    if (Error != NO_ERROR)
        return FALSE;

    for (;;)
    {
        Size = sizeof(Buffer);
        Entries = 1;
        Error = WNetEnumResourceW(Enum, &Entries, Buffer, &Size);
        if (Error == ERROR_NO_MORE_ITEMS)
        {
            trace("%ls: %lu entries\n", Display, *Count);
            Result = TRUE;
            break;
        }
        ok(Error == NO_ERROR, "WNetEnumResourceW(%ls) returned %lu\n", Display, Error);
        if (Error != NO_ERROR)
            break;
        Resource = (LPNETRESOURCEW)Buffer;
        for (i = 0; i < Entries; i++)
        {
            trace("%ls: scope %lu type %lu display %lu usage %lu local \"%ls\" remote \"%ls\" provider \"%ls\"\n", Display,
                  Resource[i].dwScope, Resource[i].dwType, Resource[i].dwDisplayType, Resource[i].dwUsage,
                  Resource[i].lpLocalName ? Resource[i].lpLocalName : L"",
                  Resource[i].lpRemoteName ? Resource[i].lpRemoteName : L"",
                  Resource[i].lpProvider ? Resource[i].lpProvider : L"");
            ok(Resource[i].dwScope == Scope, "%ls: entry %lu has scope %lu, expected %lu\n", Display, i, Resource[i].dwScope, Scope);
            if (ExpectedDisplayType != (DWORD)-1)
                ok(Resource[i].dwDisplayType == ExpectedDisplayType, "%ls: entry %lu has display type %lu, expected %lu\n", Display, i, Resource[i].dwDisplayType, ExpectedDisplayType);
            if (ExpectedDisplayType == RESOURCEDISPLAYTYPE_SERVER)
            {
                ok(Resource[i].lpRemoteName != NULL && Resource[i].lpRemoteName[0] == L'\\' && Resource[i].lpRemoteName[1] == L'\\' && wcschr(Resource[i].lpRemoteName + 2, L'\\') == NULL,
                   "%ls: entry %lu remote name \"%ls\", expected \\\\SERVER\n", Display, i, Resource[i].lpRemoteName ? Resource[i].lpRemoteName : L"(null)");
                ok((Resource[i].dwUsage & RESOURCEUSAGE_CONTAINER) != 0, "%ls: entry %lu usage %lu, expected RESOURCEUSAGE_CONTAINER\n", Display, i, Resource[i].dwUsage);
            }
            (*Count)++;
        }
    }
    WNetCloseEnum(Enum);
    return Result;
}

/* Finds the connected entry for Remote; the entry and its strings are copied into Buffer */
/* the strings of an entry live in the enumeration buffer: a copied entry keeps
 * pointing into it, so the pointers move with the copy */
static
VOID
RelocateEntry(
    _In_ LPNETRESOURCEW Entry,
    _In_reads_bytes_(16384) const BYTE *From,
    _In_reads_bytes_(16384) const BYTE *To)
{
    LPWSTR *Strings[4];
    UINT i;

    Strings[0] = &Entry->lpLocalName;
    Strings[1] = &Entry->lpRemoteName;
    Strings[2] = &Entry->lpComment;
    Strings[3] = &Entry->lpProvider;
    for (i = 0; i < 4; i++)
    {
        if (*Strings[i] && (const BYTE *)*Strings[i] >= From && (const BYTE *)*Strings[i] < From + 16384)
            *Strings[i] = (LPWSTR)((const BYTE *)*Strings[i] + (To - From));
    }
}

/* the connected entry of a local and a remote name (another connection to the same share
 * does not count); its strings are relocated into Buffer */
static
BOOL
FindConnected(
    _In_z_ LPCWSTR Local,
    _In_z_ LPCWSTR Remote,
    _Out_writes_bytes_(16384) LPBYTE Buffer)
{
    BYTE Temp[16384];
    HANDLE Enum;
    DWORD Size, Entries, i, Error;

    ZeroMemory(Buffer, 16384);
    if (WNetOpenEnumW(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &Enum) != NO_ERROR)
        return FALSE;
    for (;;)
    {
        Size = sizeof(Temp);
        Entries = 1;
        Error = WNetEnumResourceW(Enum, &Entries, Temp, &Size);
        if (Error != NO_ERROR)
            break;
        for (i = 0; i < Entries; i++)
        {
            LPNETRESOURCEW Entry = (LPNETRESOURCEW)Temp + i;
            if (Entry->lpRemoteName && _wcsicmp(Entry->lpRemoteName, Remote) == 0 &&
                Entry->lpLocalName && _wcsicmp(Entry->lpLocalName, Local) == 0)
            {
                CopyMemory(Buffer, Temp, sizeof(Temp));
                RelocateEntry((LPNETRESOURCEW)Buffer, Temp, Buffer);
                WNetCloseEnum(Enum);
                return TRUE;
            }
        }
    }
    WNetCloseEnum(Enum);
    return FALSE;
}

/* Whether the drive sees the share's files through the kernel32 path */
static
BOOL
DriveWorks(
    _In_ WCHAR Drive)
{
    WCHAR Path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Data;

    StringCchPrintfW(Path, _countof(Path), L"%c:\\hello.txt", Drive);
    return GetFileAttributesExW(Path, GetFileExInfoStandard, &Data) &&
           Data.nFileSizeHigh == 0 && Data.nFileSizeLow == UNC_HELLO_SIZE;
}

START_TEST(WNetEnum)
{
    static const WCHAR Provider[] = L"Microsoft Windows Network";
    WCHAR Root[MAX_PATH], Server[MAX_PATH], Local[3];
    BYTE Buffer[16384], RootBuffer[16384];
    LPNETRESOURCEW Resource, Found, ConnectedEntry;
    NETRESOURCEW Connected, ResourceToAdd;
    HANDLE Enum;
    DWORD Count, Size, Entries, Error;
    WCHAR Drive;
    BOOL Listed;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: the connected resources enumerate, with no entries or the mapped ones */
    ZeroMemory(Buffer, sizeof(Buffer));
    Enumerate(RESOURCE_CONNECTED, RESOURCETYPE_DISK, NULL, (DWORD)-1, L"RESOURCE_CONNECTED", &Count);

    /* M1a: the buffer semantics of WNetEnumResourceW */
    if (WNetOpenEnumW(RESOURCE_CONNECTED, RESOURCETYPE_DISK, 0, NULL, &Enum) == NO_ERROR)
    {
        Entries = 1;
        Size = 1;
        SetLastError(0xdeadbeef);
        Error = WNetEnumResourceW(Enum, &Entries, Buffer, &Size);
        trace("WNetEnumResourceW with a one-byte buffer returned %lu, size %lu\n", Error, Size);
        ok(Error == ERROR_MORE_DATA || Error == ERROR_NO_MORE_ITEMS, "WNetEnumResourceW with a one-byte buffer returned %lu, expected ERROR_MORE_DATA or ERROR_NO_MORE_ITEMS\n", Error);
        if (Error == ERROR_MORE_DATA)
            ok(Size > 1, "WNetEnumResourceW reported a needed size of %lu\n", Size);
        WNetCloseEnum(Enum);
    }

    /* M1a: a bad scope is ERROR_INVALID_PARAMETER */
    Error = WNetOpenEnumW(0x7fff, RESOURCETYPE_DISK, 0, NULL, &Enum);
    ok(Error == ERROR_INVALID_PARAMETER || Error == ERROR_BAD_DEV_TYPE || Error == ERROR_INVALID_FLAGS,
       "WNetOpenEnumW(bad scope) returned %lu, expected ERROR_INVALID_PARAMETER(87)\n", Error);
    if (Error == NO_ERROR)
        WNetCloseEnum(Enum);

    /* lane E: the global network lists the provider's root, then one SERVER per known server */
    Listed = Enumerate(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, NULL, RESOURCEDISPLAYTYPE_NETWORK, L"RESOURCE_GLOBALNET", &Count);
    if (!Listed || Count == 0)
    {
        skip("Network enumeration needs lane E (M1f): the global network lists nothing\n");
    }
    else
    {
        /* find the provider root entry and keep it in its own buffer */
        Resource = NULL;
        if (WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_ANY, 0, NULL, &Enum) == NO_ERROR)
        {
            for (;;)
            {
                Size = sizeof(RootBuffer);
                Entries = 1;
                if (WNetEnumResourceW(Enum, &Entries, RootBuffer, &Size) != NO_ERROR)
                    break;
                Found = (LPNETRESOURCEW)RootBuffer;
                if (Found->lpProvider && _wcsicmp(Found->lpProvider, Provider) == 0)
                {
                    Resource = Found;
                    break;
                }
            }
            WNetCloseEnum(Enum);
        }
        if (Resource == NULL)
            skip("Server discovery needs lanes B and E (M1c/M1f): the Microsoft Windows Network provider is not registered\n");
        if (Resource != NULL)
        {
            /* the server level of the provider: the root entry's strings stay in RootBuffer */
            CopyMemory(&Connected, Resource, sizeof(Connected));
            Listed = Enumerate(RESOURCE_GLOBALNET, RESOURCETYPE_DISK, &Connected, RESOURCEDISPLAYTYPE_SERVER, L"RESOURCE_GLOBALNET servers", &Count);
            if (!Listed || Count == 0)
                skip("Server discovery needs lane E (M1f): the provider lists no servers\n");
            else
            {
                /* the test server appears as a RESOURCEDISPLAYTYPE_SERVER entry */
                ok(UncServer(Server, _countof(Server)), "build the server part\n");
                Found = NULL;
                if (WNetOpenEnumW(RESOURCE_GLOBALNET, RESOURCETYPE_DISK, 0, &Connected, &Enum) == NO_ERROR)
                {
                    for (;;)
                    {
                        Size = sizeof(Buffer);
                        Entries = 1;
                        if (WNetEnumResourceW(Enum, &Entries, Buffer, &Size) != NO_ERROR)
                            break;
                        Found = (LPNETRESOURCEW)Buffer;
                        if (Found->lpRemoteName && _wcsicmp(Found->lpRemoteName, Server) == 0)
                            break;
                        Found = NULL;
                    }
                    WNetCloseEnum(Enum);
                }
                trace("the test server %ls is %lslisted\n", Server, Found ? L"" : L"not ");
                if (Found == NULL)
                    skip("Server discovery needs lane E (M1f): the test server is not listed\n");
                else
                    ok(Found->dwDisplayType == RESOURCEDISPLAYTYPE_SERVER, "the test server's display type is %lu, expected RESOURCEDISPLAYTYPE_SERVER(2)\n", Found->dwDisplayType);
            }
        }
    }

    /* lane B: RESOURCE_CONNECTED lists the share with its letter once mapped */
    Drive = 0;
    {
        DWORD Mask = GetLogicalDrives();
        WCHAR Letter;
        for (Letter = L'Z'; Letter >= L'D'; Letter--)
            if (!(Mask & (1UL << (Letter - L'A'))))
            {
                Drive = Letter;
                break;
            }
    }
    if (Drive == 0)
    {
        skip("No free drive letter\n");
        return;
    }
    StringCchPrintfW(Local, _countof(Local), L"%c:", Drive);
    ZeroMemory(&ResourceToAdd, sizeof(ResourceToAdd));
    ResourceToAdd.dwScope = RESOURCE_GLOBALNET;
    ResourceToAdd.dwType = RESOURCETYPE_DISK;
    ResourceToAdd.dwDisplayType = RESOURCEDISPLAYTYPE_SHARE;
    ResourceToAdd.dwUsage = RESOURCEUSAGE_CONNECTABLE;
    ResourceToAdd.lpRemoteName = Root;
    ResourceToAdd.lpLocalName = Local;
    Error = WNetAddConnection2W(&ResourceToAdd, NULL, NULL, 0);
    if (Error != NO_ERROR || !DriveWorks(Drive))
    {
        if (Error == NO_ERROR)
            WNetCancelConnection2W(Local, 0, FALSE);
        skip("Drive letters need lane B (M1c): WNetAddConnection2W returned %lu\n", Error);
        return;
    }

    Listed = FindConnected(Local, Root, RootBuffer);
    ok(Listed, "RESOURCE_CONNECTED does not list %ls\n", Root);
    ConnectedEntry = (LPNETRESOURCEW)RootBuffer;
    if (Listed)
    {
        ok(ConnectedEntry->lpLocalName != NULL && _wcsicmp(ConnectedEntry->lpLocalName, Local) == 0, "the connected entry's local name is \"%ls\", expected \"%ls\"\n", ConnectedEntry->lpLocalName ? ConnectedEntry->lpLocalName : L"(null)", Local);
        ok(ConnectedEntry->dwType == RESOURCETYPE_DISK, "the connected entry's type is %lu, expected RESOURCETYPE_DISK\n", ConnectedEntry->dwType);
        ok(ConnectedEntry->dwDisplayType == RESOURCEDISPLAYTYPE_SHARE, "the connected entry's display type is %lu, expected RESOURCEDISPLAYTYPE_SHARE(3)\n", ConnectedEntry->dwDisplayType);
        ok(ConnectedEntry->dwScope == RESOURCE_CONNECTED, "the connected entry's scope is %lu, expected RESOURCE_CONNECTED\n", ConnectedEntry->dwScope);
    }

    Error = WNetCancelConnection2W(Local, 0, FALSE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W(%ls) returned %lu, expected NO_ERROR\n", Local, Error);
    ok(!FindConnected(Local, Root, RootBuffer), "RESOURCE_CONNECTED still lists %ls after the cancel\n", Local);
}
