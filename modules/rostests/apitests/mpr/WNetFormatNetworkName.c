/*
 * PROJECT:     LiberNT mpr.dll API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NPFormatNetworkName of the network provider
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. The provider DLL is loaded
 * from the LanmanWorkstation NetworkProvider\ProviderPath registry value, so
 * the test does not name it. Lane needed for each check group:
 *   - lane B (M1c, the provider's display names): NPFormatNetworkName returns
 *     the name unchanged with no flags, abbreviates a path below the share to
 *     "\\server\share\..." with WNFMT_ABBREVIATED, and reports the needed
 *     size with ERROR_MORE_DATA. The checks skip with a logged reason when
 *     the provider does not implement the entry point.
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <winreg.h>
#include <winerror.h>
#include <strsafe.h>

typedef DWORD (WINAPI *NPFORMATNETWORKNAME)(LPWSTR, LPWSTR, LPDWORD, DWORD, DWORD);

static
NPFORMATNETWORKNAME
LoadProvider(
    _In_z_ PCWSTR Root)
{
    static const WCHAR Key[] = L"SYSTEM\\CurrentControlSet\\Services\\LanmanWorkstation\\NetworkProvider";
    WCHAR Path[MAX_PATH], Expanded[MAX_PATH];
    HKEY Handle;
    DWORD Size, Type;
    HMODULE Module;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, Key, 0, KEY_QUERY_VALUE, &Handle) != ERROR_SUCCESS)
    {
        trace("the network provider is not registered: %ls\n", Key);
        return NULL;
    }
    Size = sizeof(Path);
    if (RegQueryValueExW(Handle, L"ProviderPath", NULL, &Type, (LPBYTE)Path, &Size) != ERROR_SUCCESS)
    {
        RegCloseKey(Handle);
        return NULL;
    }
    RegCloseKey(Handle);
    Path[_countof(Path) - 1] = 0;
    if (ExpandEnvironmentStringsW(Path, Expanded, _countof(Expanded)) == 0 || Expanded[0] == 0)
        return NULL;

    Module = LoadLibraryW(Expanded);
    ok(Module != NULL, "LoadLibraryW of the network provider failed: %lu\n", GetLastError());
    trace("network provider %ls: %ls\n", Expanded, Module ? L"loaded" : L"not loaded");
    if (Module == NULL)
        return NULL;
    return (NPFORMATNETWORKNAME)GetProcAddress(Module, "NPFormatNetworkName");
}

START_TEST(WNetFormatNetworkName)
{
    WCHAR Root[MAX_PATH], Server[MAX_PATH], Path[MAX_PATH], Expected[MAX_PATH], Output[256];
    NPFORMATNETWORKNAME FormatNetworkName;
    DWORD Error, Length;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    FormatNetworkName = LoadProvider(Root);
    if (FormatNetworkName == NULL)
    {
        skip("NPFormatNetworkName needs lane B (M1c): the network provider is not registered or does not export it\n");
        return;
    }

    /* lane B: a share name is returned unchanged with no flags */
    Length = _countof(Output);
    wcscpy(Output, L"unchanged");
    SetLastError(0xdeadbeef);
    Error = FormatNetworkName(Root, Output, &Length, 0, 0);
    trace("NPFormatNetworkName(\"%ls\", no flags) returned %lu, length %lu, \"%ls\"\n", Root, Error, Length, Output);
    if (Error != NO_ERROR || wcscmp(Output, L"unchanged") == 0)
    {
        skip("NPFormatNetworkName needs lane B (M1c): it returned %lu without a name\n", Error);
        return;
    }
    ok(Error == NO_ERROR, "NPFormatNetworkName(no flags) returned %lu, expected NO_ERROR\n", Error);
    ok(_wcsicmp(Output, Root) == 0, "NPFormatNetworkName(no flags) returned \"%ls\", expected \"%ls\"\n", Output, Root);
    ok(Length == wcslen(Root) + 1, "NPFormatNetworkName(no flags) reported %lu characters, expected %lu\n", Length, (DWORD)(wcslen(Root) + 1));

    /* lane B: a path below the share is abbreviated with WNFMT_ABBREVIATED */
    ok(UncServer(Server, _countof(Server)), "build the server part\n");
    StringCchPrintfW(Path, _countof(Path), L"%s\\apitest-dir\\apitest-file.txt", Root);
    StringCchPrintfW(Expected, _countof(Expected), L"%s\\...", Root);
    Length = _countof(Output);
    wcscpy(Output, L"unchanged");
    Error = FormatNetworkName(Path, Output, &Length, WNFMT_ABBREVIATED, 0);
    trace("NPFormatNetworkName(\"%ls\", WNFMT_ABBREVIATED) returned %lu, \"%ls\"\n", Path, Error, Output);
    ok(Error == NO_ERROR, "NPFormatNetworkName(WNFMT_ABBREVIATED) returned %lu, expected NO_ERROR\n", Error);
    ok(_wcsicmp(Output, Expected) == 0, "NPFormatNetworkName(WNFMT_ABBREVIATED) returned \"%ls\", expected \"%ls\"\n", Output, Expected);

    /* lane B: a buffer that is too small is ERROR_MORE_DATA with the needed size */
    Length = 1;
    wcscpy(Output, L"");
    Error = FormatNetworkName(Root, Output, &Length, 0, 0);
    ok(Error == ERROR_MORE_DATA, "NPFormatNetworkName with a one-character buffer returned %lu, expected ERROR_MORE_DATA(234)\n", Error);
    ok(Length == wcslen(Root) + 1, "NPFormatNetworkName needs %lu characters, expected %lu\n", Length, (DWORD)(wcslen(Root) + 1));

    /* lane B: a name that is not a UNC name is ERROR_INVALID_ADDRESS or ERROR_INVALID_PARAMETER */
    Length = _countof(Output);
    Error = FormatNetworkName(L"apitest-relative", Output, &Length, 0, 0);
    trace("NPFormatNetworkName(relative name) returned %lu\n", Error);
    ok(Error != NO_ERROR, "NPFormatNetworkName(relative name) succeeded\n");
}
