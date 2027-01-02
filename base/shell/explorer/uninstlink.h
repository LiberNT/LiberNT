/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find the installed app a Start menu item belongs to and link to its page in Settings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>

#define UNINSTALL_APPS L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall"

static inline BOOL
UninstallReadText(HKEY App, PCWSTR Value, PWSTR Text, DWORD Capacity)
{
    DWORD Size = Capacity * sizeof(WCHAR);

    Text[0] = UNICODE_NULL;
    return RegGetValueW(App, NULL, Value, RRF_RT_REG_SZ, NULL, Text, &Size) == ERROR_SUCCESS && Text[0];
}

static inline BOOL
UninstallIsSet(HKEY App, PCWSTR Value)
{
    DWORD Data = 0, Size = sizeof(Data);

    return RegGetValueW(App, NULL, Value, RRF_RT_REG_DWORD, NULL, &Data, &Size) == ERROR_SUCCESS && Data;
}

/* The apps Settings lists with an uninstall button */
static inline BOOL
UninstallIsOffered(HKEY App)
{
    WCHAR Text[MAX_PATH * 2];

    if (UninstallIsSet(App, L"SystemComponent") || UninstallIsSet(App, L"NoRemove") ||
        UninstallReadText(App, L"ParentKeyName", Text, _countof(Text)) ||
        !UninstallReadText(App, L"DisplayName", Text, _countof(Text)))
    {
        return FALSE;
    }
    if (UninstallReadText(App, L"ReleaseType", Text, _countof(Text)) &&
        (!lstrcmpiW(Text, L"Update") || !lstrcmpiW(Text, L"Hotfix") || !lstrcmpiW(Text, L"Security Update")))
    {
        return FALSE;
    }
    return UninstallReadText(App, L"UninstallString", Text, _countof(Text));
}

/* How much of the path is the app's own folder, or 0: many apps share the folders of the system and of all programs */
static inline UINT
UninstallFolderMatch(PCWSTR Folder, PCWSTR Target)
{
    static const int Shared[] = { CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86, CSIDL_PROGRAM_FILES_COMMON,
                                  CSIDL_PROGRAM_FILES_COMMONX86, CSIDL_LOCAL_APPDATA, CSIDL_APPDATA, CSIDL_COMMON_APPDATA,
                                  CSIDL_PROFILE };
    WCHAR Own[MAX_PATH], Other[MAX_PATH];
    UINT Index;

    if (FAILED(StringCchCopyW(Own, _countof(Own), Folder)))
        return 0;
    PathUnquoteSpacesW(Own);
    PathRemoveBackslashW(Own);
    if (PathIsRelativeW(Own) || PathIsRootW(Own) || !PathIsPrefixW(Own, Target))
        return 0;
    if (GetWindowsDirectoryW(Other, _countof(Other)) && PathIsPrefixW(Other, Own))
        return 0;
    for (Index = 0; Index < _countof(Shared); Index++)
    {
        if (SUCCEEDED(SHGetFolderPathW(NULL, Shared[Index], NULL, SHGFP_TYPE_CURRENT, Other)) && PathIsPrefixW(Own, Other))
            return 0;
    }
    return lstrlenW(Own);
}

/* Leaves the program of a command line, whose path may have spaces without quotes */
static inline void
UninstallKeepProgram(PWSTR Command)
{
    PWSTR End;

    if (Command[0] == L'"')
    {
        MoveMemory(Command, Command + 1, lstrlenW(Command) * sizeof(WCHAR));
        End = StrChrW(Command, L'"');
    }
    else
    {
        End = StrStrIW(Command, L".exe");
        if (End)
            End += 4;
    }
    if (End)
        *End = UNICODE_NULL;
}

static inline UINT
UninstallMatch(HKEY App, PCWSTR Target, PCWSTR Name)
{
    WCHAR Text[MAX_PATH * 2];
    UINT Best = 0;

    if (Target && UninstallReadText(App, L"DisplayIcon", Text, _countof(Text)))
    {
        PathParseIconLocationW(Text);
        PathUnquoteSpacesW(Text);
        if (!lstrcmpiW(Text, Target))
            return MAXUINT;
        PathRemoveFileSpecW(Text);
        Best = UninstallFolderMatch(Text, Target);
    }
    if (Target && UninstallReadText(App, L"InstallLocation", Text, _countof(Text)))
        Best = max(Best, UninstallFolderMatch(Text, Target));
    if (Target && UninstallReadText(App, L"UninstallString", Text, _countof(Text)))
    {
        UninstallKeepProgram(Text);
        PathRemoveFileSpecW(Text);
        Best = max(Best, UninstallFolderMatch(Text, Target));
    }
    if (!Best && Name && UninstallReadText(App, L"DisplayName", Text, _countof(Text)) && !lstrcmpiW(Text, Name))
        Best = 1;
    return Best;
}

/* The registration of the app that has the program, the Windows Installer product or, failing these, the name */
static inline BOOL
UninstallFindApp(PCWSTR Target, PCWSTR Name, PCWSTR Product, PWSTR Key, DWORD Capacity)
{
    static const struct { HKEY Root; REGSAM View; } Places[] =
    {
        { HKEY_LOCAL_MACHINE, 0 }, { HKEY_LOCAL_MACHINE, KEY_WOW64_32KEY }, { HKEY_CURRENT_USER, 0 }
    };
    UINT Place, Match, Best = 0;
    WCHAR Found[256];
    HKEY Apps, App;
    DWORD Index, Length;

    for (Place = 0; Place < _countof(Places); Place++)
    {
        if (RegOpenKeyExW(Places[Place].Root, UNINSTALL_APPS, 0, KEY_READ | Places[Place].View, &Apps) != ERROR_SUCCESS)
            continue;
        for (Index = 0; Best != MAXUINT; Index++)
        {
            Length = _countof(Found);
            if (RegEnumKeyExW(Apps, Index, Found, &Length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (RegOpenKeyExW(Apps, Found, 0, KEY_READ | Places[Place].View, &App) != ERROR_SUCCESS)
                continue;
            Match = !UninstallIsOffered(App) ? 0 :
                    Product && !lstrcmpiW(Found, Product) ? MAXUINT : UninstallMatch(App, Target, Name);
            RegCloseKey(App);
            if (Match > Best && SUCCEEDED(StringCchCopyW(Key, Capacity, Found)))
                Best = Match;
        }
        RegCloseKey(Apps);
    }
    return Best != 0;
}

static inline BOOL
UninstallPageLink(PCWSTR Key, PWSTR Link, DWORD Capacity)
{
    static const WCHAR Page[] = L"ms-settings:appsfeatures-app?";
    DWORD Length = Capacity - (_countof(Page) - 1);

    return Capacity > _countof(Page) && SUCCEEDED(StringCchCopyW(Link, Capacity, Page)) &&
           SUCCEEDED(UrlEscapeW(Key, Link + _countof(Page) - 1, &Length,
                                URL_ESCAPE_SEGMENT_ONLY | URL_ESCAPE_PERCENT | URL_ESCAPE_AS_UTF8));
}
