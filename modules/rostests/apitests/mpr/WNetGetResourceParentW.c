/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The parent of a share and of what lies below it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <uncshare.h>
#include <winnetwk.h>

static WCHAR Lanman[] = L"Microsoft Windows Network";

static DWORD Ask(LPCWSTR Name, LPWSTR Provider, LPNETRESOURCEW Parent, LPDWORD Size)
{
    WCHAR Remote[MAX_PATH];
    NETRESOURCEW Resource = { 0 };

    StringCchCopyW(Remote, _countof(Remote), Name);
    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Remote;
    Resource.lpProvider = Provider;
    ZeroMemory(Parent, *Size);
    return WNetGetResourceParentW(&Resource, Parent, Size);
}

static void CheckParent(int Line, LPCWSTR Name, LPCWSTR Expected, DWORD Display, DWORD Usage)
{
    union { NETRESOURCEW Resource; BYTE Bytes[2048]; } Parent;
    DWORD Size = sizeof(Parent), Error;

    Error = Ask(Name, Lanman, &Parent.Resource, &Size);
    ok_(__FILE__, Line)(Error == NO_ERROR && Size == sizeof(Parent), "\"%ls\": %lu, %lu bytes\n", Name, Error, Size);
    if (Error != NO_ERROR)
        return;
    if (Expected)
        ok_(__FILE__, Line)(Parent.Resource.lpRemoteName && !_wcsicmp(Parent.Resource.lpRemoteName, Expected),
                            "\"%ls\": parent \"%ls\", expected \"%ls\"\n", Name, Parent.Resource.lpRemoteName, Expected);
    else
        ok_(__FILE__, Line)(Parent.Resource.lpRemoteName == NULL, "\"%ls\": parent \"%ls\"\n", Name, Parent.Resource.lpRemoteName);
    ok_(__FILE__, Line)(Parent.Resource.dwDisplayType == Display && Parent.Resource.dwUsage == Usage, "\"%ls\": display %lx, usage %lx\n",
                        Name, Parent.Resource.dwDisplayType, Parent.Resource.dwUsage);
    ok_(__FILE__, Line)(!Parent.Resource.dwScope && !Parent.Resource.dwType && !Parent.Resource.lpLocalName && !Parent.Resource.lpComment,
                        "\"%ls\": more than a name\n", Name);
    ok_(__FILE__, Line)(Parent.Resource.lpProvider && !wcscmp(Parent.Resource.lpProvider, Lanman), "\"%ls\": provider \"%ls\"\n",
                        Name, Parent.Resource.lpProvider);
}

static void CheckError(int Line, LPCWSTR Name, LPWSTR Provider, DWORD Expected)
{
    union { NETRESOURCEW Resource; BYTE Bytes[2048]; } Parent;
    DWORD Size = sizeof(Parent), Error;

    SetLastError(0xdeadbeef);
    Error = Ask(Name, Provider, &Parent.Resource, &Size);
    ok_(__FILE__, Line)(Error == Expected && GetLastError() == Expected && Size == sizeof(Parent), "\"%ls\": %lu, last error %lu, %lu bytes\n",
                        Name, Error, GetLastError(), Size);
}

START_TEST(WNetGetResourceParentW)
{
    WCHAR Root[MAX_PATH], Server[MAX_PATH], Path[MAX_PATH], Folder[MAX_PATH];
    union { NETRESOURCEW Resource; BYTE Bytes[2048]; } Parent;
    DWORD Size, Needed, Error;

    if (!UncHaveShare(Root, _countof(Root)) || !UncServer(Server, _countof(Server)))
        return;
    CheckParent(__LINE__, Root, Server, RESOURCEDISPLAYTYPE_SERVER, RESOURCEUSAGE_CONTAINER);
    StringCchPrintfW(Path, _countof(Path), L"%s\\", Root);
    CheckParent(__LINE__, Path, Server, RESOURCEDISPLAYTYPE_SERVER, RESOURCEUSAGE_CONTAINER);
    StringCchPrintfW(Folder, _countof(Folder), L"%s\\sub", Root);
    CheckParent(__LINE__, Folder, Root, RESOURCEDISPLAYTYPE_SHARE, RESOURCEUSAGE_CONNECTABLE | RESOURCEUSAGE_NOLOCALDEVICE);
    StringCchPrintfW(Path, _countof(Path), L"%s\\note.txt", Folder);
    CheckParent(__LINE__, Path, Folder, RESOURCEDISPLAYTYPE_DIRECTORY, 0);
    /* no server is asked */
    CheckParent(__LINE__, L"\\\\nosuchhost\\share", L"\\\\nosuchhost", RESOURCEDISPLAYTYPE_SERVER, RESOURCEUSAGE_CONTAINER);
    CheckParent(__LINE__, L"WORKGROUP", NULL, RESOURCEDISPLAYTYPE_NETWORK, RESOURCEUSAGE_CONTAINER);
    /* the workgroup of the server where that is known */
    Size = sizeof(Parent);
    Error = Ask(Server, Lanman, &Parent.Resource, &Size);
    ok(Error == NO_ERROR, "\"%ls\": %lu\n", Server, Error);
    if (Error == NO_ERROR)
    {
        ok(Parent.Resource.lpRemoteName && Parent.Resource.lpRemoteName[0] && Parent.Resource.lpRemoteName[0] != L'\\',
           "\"%ls\": parent \"%ls\"\n", Server, Parent.Resource.lpRemoteName);
        ok(Parent.Resource.dwDisplayType == RESOURCEDISPLAYTYPE_DOMAIN && Parent.Resource.dwUsage == RESOURCEUSAGE_CONTAINER,
           "\"%ls\": display %lx, usage %lx\n", Server, Parent.Resource.dwDisplayType, Parent.Resource.dwUsage);
    }

    CheckError(__LINE__, L"C:\\", Lanman, ERROR_BAD_NET_NAME);
    CheckError(__LINE__, L"", Lanman, ERROR_BAD_NET_NAME);
    CheckError(__LINE__, Root, NULL, ERROR_BAD_PROVIDER);
    CheckError(__LINE__, Root, (LPWSTR)L"No Such Network", ERROR_BAD_PROVIDER);

    Needed = sizeof(NETRESOURCEW);
    Error = Ask(Root, Lanman, &Parent.Resource, &Needed);
    ok(Error == ERROR_MORE_DATA && Needed > sizeof(NETRESOURCEW), "a small buffer: %lu, %lu bytes\n", Error, Needed);
    Size = Needed;
    Error = Ask(Root, Lanman, &Parent.Resource, &Size);
    ok(Error == NO_ERROR, "a buffer of %lu bytes: %lu\n", Needed, Error);
}
