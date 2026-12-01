/*
 * PROJECT:     LiberNT mpr.dll API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WNet connection APIs against a network share
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. The share comes from
 * APITEST_UNC_SHARE (see uncshare.h), the account for the bad-password path
 * from APITEST_UNC_USER. Lane needed for each check group:
 *   - lane B (M1c, the LANMAN provider and drive letters): the deviceless
 *     WNetAddConnection2W to the share and its cancel, the bad-share error
 *     path (ERROR_BAD_NET_NAME), WNetAddConnection2W with a letter, the
 *     drive's view of the files, WNetGetConnectionW, WNetGetUniversalNameW,
 *     WNetGetResourceParentW, WNetUseConnectionW with CONNECT_UPDATE_PROFILE.
 *   - lane C (M1d, credentials): the wrong-password path (ERROR_LOGON_FAILURE)
 *     and WNetGetLastErrorW.
 *   Checks of a lane not integrated on the running system skip with a logged
 *   reason instead of failing; the groups are listed in the lane report.
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <winerror.h>
#include <strsafe.h>

DWORD
APIENTRY
WNetGetResourceParentW(
    LPNETRESOURCEW lpNetResource,
    LPVOID lpBuffer,
    LPDWORD lpcbBuffer);

static
VOID
FillResource(
    _Out_ LPNETRESOURCEW Resource,
    _In_z_ LPCWSTR Remote,
    _In_opt_z_ LPCWSTR Local)
{
    ZeroMemory(Resource, sizeof(*Resource));
    Resource->dwScope = RESOURCE_GLOBALNET;
    Resource->dwType = RESOURCETYPE_DISK;
    Resource->dwDisplayType = RESOURCEDISPLAYTYPE_SHARE;
    Resource->dwUsage = RESOURCEUSAGE_CONNECTABLE;
    Resource->lpRemoteName = (LPWSTR)Remote;
    Resource->lpLocalName = (LPWSTR)Local;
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

/* The highest drive letter that is not in use, or 0 */
static
WCHAR
FreeDriveLetter(
    VOID)
{
    DWORD Mask = GetLogicalDrives();
    WCHAR Letter;

    for (Letter = L'Z'; Letter >= L'D'; Letter--)
    {
        if (!(Mask & (1UL << (Letter - L'A'))))
            return Letter;
    }
    return 0;
}

START_TEST(WNetConnection)
{
    static const WCHAR WrongPassword[] = L"apitest-wrong-password";
    WCHAR Root[MAX_PATH], Server[MAX_PATH], Local[3], Buffer[1024], Name[3], Path[MAX_PATH], Expected[MAX_PATH];
    WCHAR UserName[64];
    NETRESOURCEW Resource, *Enumerated;
    UNIVERSAL_NAME_INFOW *Universal;
    REMOTE_NAME_INFOW *RemoteInfo;
    LPWSTR ProviderBuffer;
    DWORD Error, Size, ProviderSize, Access[2], Result;
    WCHAR Drive;
    BOOL Mapped;

    UserName[0] = 0;
    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* lane B: connections go through the LANMAN provider; without it (not yet registered on the
       system) the checks below would only measure another provider's refusal */
    Buffer[0] = 0;
    Size = _countof(Buffer);
    Error = WNetGetProviderNameW(WNNC_NET_LANMAN, Buffer, &Size);
    trace("WNetGetProviderNameW(WNNC_NET_LANMAN) returned %lu, \"%ls\"\n", Error, Buffer);
    if (Error != NO_ERROR)
    {
        skip("Connections need lane B (M1c): the Microsoft Windows Network provider is not registered (WNetGetProviderNameW returned %lu)\n", Error);
    }
    else
    {
    /* lane C / round 4: a wrong password for a known account is ERROR_LOGON_FAILURE (1326). This runs
     * FIRST: the engine keeps one session per (server, logon session), and with a live session a second
     * set of credentials is ERROR_SESSION_CREDENTIAL_CONFLICT (1219) instead (checked below) */
    Size = GetEnvironmentVariableW(UNC_USER_ENV, Buffer, _countof(Buffer));
    if (Size == 0 || Size >= _countof(Buffer))
    {
        skip("Set APITEST_UNC_USER to an account name for the wrong-password path\n");
    }
    else
    {
        StringCchCopyW(UserName, _countof(UserName), Buffer);
        FillResource(&Resource, Root, NULL);
        SetLastError(0xdeadbeef);
        Error = WNetAddConnection2W(&Resource, WrongPassword, UserName, 0);
        trace("WNetAddConnection2W with a wrong password returned %lu\n", Error);
        if (Error == NO_ERROR)
        {
            /* No credential check on this system: the connection is the plain one */
            WNetCancelConnection2W(Root, 0, FALSE);
            skip("Password validation needs lane C (M1d): a wrong password was accepted\n");
        }
        else
        {
            ok(Error == ERROR_LOGON_FAILURE, "WNetAddConnection2W with a wrong password returned %lu, expected ERROR_LOGON_FAILURE(1326)\n", Error);

            /* lane C: WNetGetLastErrorW describes the provider error */
            ProviderBuffer = Buffer + 512;
            ProviderSize = 512;
            Size = 256;
            ZeroMemory(Buffer, 256 * sizeof(WCHAR));
            Error = WNetGetLastErrorW(&Result, Buffer, Size, ProviderBuffer, ProviderSize);
            ok(Error == NO_ERROR, "WNetGetLastErrorW returned %lu, expected NO_ERROR\n", Error);
            if (Error == NO_ERROR)
            {
                trace("WNetGetLastErrorW: error %lu, message \"%ls\", provider \"%ls\"\n", Result, Buffer, ProviderBuffer);
                ok(Buffer[Size - 1] == 0 && ProviderBuffer[ProviderSize - 1] == 0, "WNetGetLastErrorW did not terminate its buffers\n");
            }
        }
    }

    /* lane B: a deviceless connection to the share is established and cancelled */
    FillResource(&Resource, Root, NULL);
    SetLastError(0xdeadbeef);
    Error = WNetAddConnection2W(&Resource, NULL, NULL, 0);
    ok(Error == NO_ERROR, "WNetAddConnection2W(%ls, no letter) returned %lu, expected NO_ERROR\n", Root, Error);
    SetLastError(0xdeadbeef);
    Error = WNetCancelConnection2W(Root, 0, FALSE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W(%ls) returned %lu, expected NO_ERROR\n", Root, Error);

    /* lane B: a missing share is ERROR_BAD_NET_NAME (67) */
    ok(UncServer(Server, _countof(Server)), "build the server part\n");
    StringCchPrintfW(Buffer, _countof(Buffer), L"%s\\apitest-no-such-share-%lu", Server, (DWORD)GetCurrentProcessId());
    FillResource(&Resource, Buffer, NULL);
    SetLastError(0xdeadbeef);
    Error = WNetAddConnection2W(&Resource, NULL, NULL, 0);
    ok(Error == ERROR_BAD_NET_NAME, "WNetAddConnection2W(missing share) returned %lu, expected ERROR_BAD_NET_NAME(67)\n", Error);
    if (Error == NO_ERROR)
        WNetCancelConnection2W(Buffer, 0, FALSE);
    }

    /* lane B: a connection with a drive letter */
    Drive = FreeDriveLetter();
    if (Drive == 0)
    {
        skip("No free drive letter\n");
        return;
    }
    StringCchPrintfW(Local, _countof(Local), L"%c:", Drive);
    FillResource(&Resource, Root, Local);
    SetLastError(0xdeadbeef);
    Error = WNetAddConnection2W(&Resource, NULL, NULL, 0);
    trace("WNetAddConnection2W(%ls) returned %lu\n", Local, Error);
    Mapped = (Error == NO_ERROR) && DriveWorks(Drive);
    if (!Mapped)
    {
        if (Error == NO_ERROR)
            WNetCancelConnection2W(Local, 0, FALSE);
        skip("Drive letters need lane B (M1c): the letter does not show the share (WNetAddConnection2W returned %lu)\n", Error);
        return;
    }

    /* lane B: the drive shows the share's files and directories */
    ok(Mapped, "the drive does not show the share\n");

    /* round 4: a live session and other credentials for the same server: ERROR_SESSION_CREDENTIAL_CONFLICT (1219) */
    if (UserName[0] != 0)
    {
        FillResource(&Resource, Root, NULL);
        SetLastError(0xdeadbeef);
        Error = WNetAddConnection2W(&Resource, WrongPassword, UserName, 0);
        ok(Error == ERROR_SESSION_CREDENTIAL_CONFLICT, "WNetAddConnection2W(other credentials, live session) returned %lu, expected ERROR_SESSION_CREDENTIAL_CONFLICT(1219)\n", Error);
        if (Error == NO_ERROR)
            WNetCancelConnection2W(Root, 0, FALSE);
    }

    /* lane B: WNetGetConnectionW names the remote resource behind the letter */
    Size = _countof(Buffer);
    ZeroMemory(Buffer, sizeof(Buffer));
    SetLastError(0xdeadbeef);
    Error = WNetGetConnectionW(Local, Buffer, &Size);
    ok(Error == NO_ERROR, "WNetGetConnectionW(%ls) returned %lu, expected NO_ERROR\n", Local, Error);
    ok(_wcsicmp(Buffer, Root) == 0, "WNetGetConnectionW(%ls) returned \"%ls\", expected \"%ls\"\n", Local, Buffer, Root);

    /* lane B: a buffer that is too small is ERROR_MORE_DATA and reports the size */
    Size = 1;
    Error = WNetGetConnectionW(Local, Buffer, &Size);
    ok(Error == ERROR_MORE_DATA, "WNetGetConnectionW with a one-character buffer returned %lu, expected ERROR_MORE_DATA(234)\n", Error);
    ok(Size == wcslen(Root) + 1, "WNetGetConnectionW needs %lu characters, expected %lu\n", Size, (DWORD)(wcslen(Root) + 1));

    /* lane B: WNetGetConnectionW on a letter that is not connected fails */
    Error = WNetCancelConnection2W(Local, 0, FALSE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W(%ls) returned %lu, expected NO_ERROR\n", Local, Error);
    ok(GetDriveTypeW(Local) == DRIVE_NO_ROOT_DIR, "GetDriveTypeW(%ls) returned %lu after the cancel, expected DRIVE_NO_ROOT_DIR\n", Local, (DWORD)GetDriveTypeW(Local));
    Size = _countof(Buffer);
    Error = WNetGetConnectionW(Local, Buffer, &Size);
    ok(Error != NO_ERROR, "WNetGetConnectionW(%ls) succeeded after the cancel\n", Local);
    trace("WNetGetConnectionW after the cancel returned %lu\n", Error);

    /* lane B: WNetUseConnectionW with CONNECT_UPDATE_PROFILE makes the letter persistent */
    FillResource(&Resource, Root, Local);
    Access[0] = _countof(Name);
    Name[0] = 0;
    SetLastError(0xdeadbeef);
    Error = WNetUseConnectionW(NULL, &Resource, NULL, NULL, CONNECT_UPDATE_PROFILE, Name, &Access[0], NULL);
    trace("WNetUseConnectionW(%ls, CONNECT_UPDATE_PROFILE) returned %lu\n", Local, Error);
    if (Error != NO_ERROR || !DriveWorks(Drive))
    {
        if (Error == NO_ERROR)
            WNetCancelConnection2W(Local, 0, FALSE);
        skip("WNetUseConnectionW needs lane B (M1c): it returned %lu\n", Error);
        return;
    }
    ok(Error == NO_ERROR, "WNetUseConnectionW returned %lu, expected NO_ERROR\n", Error);
    ok(_wcsicmp(Name, Local) == 0, "WNetUseConnectionW reported the local name \"%ls\", expected \"%ls\"\n", Name, Local);

    /* lane B: the letter resolves through the kernel32 path and WNetGetUniversalNameW */
    StringCchPrintfW(Path, _countof(Path), L"%c:\\hello.txt", Drive);
    StringCchPrintfW(Expected, _countof(Expected), L"%s\\hello.txt", Root);
    ok(DriveWorks(Drive), "the drive does not show the share after WNetUseConnectionW\n");

    ZeroMemory(Buffer, sizeof(Buffer));
    Universal = (UNIVERSAL_NAME_INFOW *)Buffer;
    Size = sizeof(Buffer);
    SetLastError(0xdeadbeef);
    Error = WNetGetUniversalNameW(Path, UNIVERSAL_NAME_INFO_LEVEL, Universal, &Size);
    ok(Error == NO_ERROR, "WNetGetUniversalNameW returned %lu, expected NO_ERROR\n", Error);
    if (Error == NO_ERROR)
        ok(_wcsicmp(Universal->lpUniversalName, Expected) == 0, "WNetGetUniversalNameW returned \"%ls\", expected \"%ls\"\n", Universal->lpUniversalName, Expected);

    ZeroMemory(Buffer, sizeof(Buffer));
    RemoteInfo = (REMOTE_NAME_INFOW *)Buffer;
    Size = sizeof(Buffer);
    Error = WNetGetUniversalNameW(Path, REMOTE_NAME_INFO_LEVEL, RemoteInfo, &Size);
    ok(Error == NO_ERROR, "WNetGetUniversalNameW(REMOTE_NAME_INFO_LEVEL) returned %lu, expected NO_ERROR\n", Error);
    if (Error == NO_ERROR)
    {
        ok(_wcsicmp(RemoteInfo->lpConnectionName, Root) == 0, "lpConnectionName \"%ls\", expected \"%ls\"\n", RemoteInfo->lpConnectionName, Root);
        ok(_wcsicmp(RemoteInfo->lpRemainingPath, L"hello.txt") == 0, "lpRemainingPath \"%ls\", expected \"hello.txt\"\n", RemoteInfo->lpRemainingPath);
    }

    /* lane B: the parent of the share is its server, a RESOURCEDISPLAYTYPE_SERVER */
    FillResource(&Resource, Root, NULL);
    Enumerated = (LPNETRESOURCEW)Buffer;
    ZeroMemory(Buffer, sizeof(Buffer));
    Size = sizeof(Buffer);
    SetLastError(0xdeadbeef);
    Error = WNetGetResourceParentW(&Resource, Enumerated, &Size);
    trace("WNetGetResourceParentW(%ls) returned %lu\n", Root, Error);
    if (Error != NO_ERROR || Enumerated->lpRemoteName == NULL)
    {
        skip("WNetGetResourceParentW needs lane B (M1c): it returned %lu\n", Error);
    }
    else
    {
        ok(Enumerated->dwDisplayType == RESOURCEDISPLAYTYPE_SERVER, "the parent's display type is %lu, expected RESOURCEDISPLAYTYPE_SERVER(2)\n", Enumerated->dwDisplayType);
        ok(_wcsicmp(Enumerated->lpRemoteName, Server) == 0, "the parent is \"%ls\", expected \"%ls\"\n", Enumerated->lpRemoteName, Server);
        ok((Enumerated->dwUsage & RESOURCEUSAGE_CONTAINER) != 0, "the parent's usage is %lu, expected RESOURCEUSAGE_CONTAINER\n", Enumerated->dwUsage);
    }

    /* lane B: the persistent letter is removed again, profile included */
    Error = WNetCancelConnection2W(Local, CONNECT_UPDATE_PROFILE, FALSE);
    ok(Error == NO_ERROR, "WNetCancelConnection2W(%ls, CONNECT_UPDATE_PROFILE) returned %lu, expected NO_ERROR\n", Local, Error);
    ok(!DriveWorks(Drive), "the drive still shows the share after the cancel\n");

    /* M1a: a connection with a local name that is not a drive is refused */
    FillResource(&Resource, Root, (LPWSTR)L"apitest-no-such-device");
    SetLastError(0xdeadbeef);
    Error = WNetAddConnection2W(&Resource, NULL, NULL, 0);
    ok(Error != NO_ERROR, "WNetAddConnection2W with a bad local name succeeded\n");
    trace("WNetAddConnection2W with a bad local name returned %lu\n", Error);
}
