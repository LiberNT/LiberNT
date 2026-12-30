/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Installed apps can use an advertised MSI product icon
 */

#include <apitest.h>
#include <windows.h>
#include <appreg.h>

START_TEST(InstalledAppIcon)
{
    static const WCHAR Product[] = L"{032A4CDD-21B3-4E9B-99AA-6C3D0C953746}";
    static const WCHAR Path[] = L"Software\\Microsoft\\Installer\\Products\\DDC4A2303B12B9E499AAC6D3C0597364";
    static const WCHAR Icon[] = L"C:\\Installer\\Product Icon.ico";
    static const WCHAR Explicit[] = L"C:\\Apps\\app.exe,1";
    DWORD Disposition, Enabled = 1;
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Path, 0, NULL, REG_OPTION_VOLATILE, KEY_READ | KEY_WRITE,
                            NULL, &Key, &Disposition);
    ok_long(Error, ERROR_SUCCESS);
    if (Error)
        return;
    if (Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(Key);
        skip("Private product key already exists\n");
        return;
    }

    ok_long(RegSetValueExW(Key, L"ProductIcon", 0, REG_SZ, (const BYTE *)Icon, sizeof(Icon)), ERROR_SUCCESS);
    ok(InstalledAppIcon(Key, Product).empty(), "Used an MSI icon for a non-MSI entry\n");
    ok_long(RegSetValueExW(Key, L"WindowsInstaller", 0, REG_DWORD, (const BYTE *)&Enabled, sizeof(Enabled)),
            ERROR_SUCCESS);
    ok(InstalledAppIcon(Key, Product) == Icon, "Did not find the advertised product icon\n");
    ok(InstalledAppIcon(Key, L"invalid").empty(), "Invalid product code returned an icon\n");
    ok_long(RegSetValueExW(Key, L"DisplayIcon", 0, REG_SZ, (const BYTE *)Explicit, sizeof(Explicit)), ERROR_SUCCESS);
    ok(InstalledAppIcon(Key, Product) == Explicit, "Overrode the explicit display icon\n");

    RegCloseKey(Key);
    ok_long(RegDeleteKeyW(HKEY_CURRENT_USER, Path), ERROR_SUCCESS);
}
