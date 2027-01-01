/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the lock screen wallpaper query through the real RegGetValueW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <cmath>
#include "dll/win32/msgina/logonui.cpp"
#include <hostcheck.h>

static int UserKey, DefaultKey, Reads, Expansions, OpenKeys;
static DWORD UseWallpaper = 1;
static PCWSTR UserPath = L"C:\\Pictures\\one.png";
static const WCHAR DefaultPath[] = L"%SystemRoot%\\Web\\Wallpaper\\BlueHorizon.png";
static const WCHAR Expanded[] = L"C:\\Windows\\Web\\Wallpaper\\BlueHorizon.png";

LONG
RegOpenLoggedOnHKCU(HANDLE Token, REGSAM Access, PHKEY Result)
{
    HOST_CHECK(Token == &UserKey && Access == KEY_QUERY_VALUE);
    *Result = (HKEY)Token;
    ++OpenKeys;
    return ERROR_SUCCESS;
}

extern "C" {

LONG WINAPI
RegOpenKeyExW(HKEY Key, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Result)
{
    HOST_CHECK(!Options && Access == KEY_QUERY_VALUE);
    if (Key == HKEY_USERS && !wcscmp(SubKey, L".DEFAULT"))
        *Result = (HKEY)&DefaultKey;
    else if (!wcscmp(SubKey, L"Control Panel\\Desktop") || !wcscmp(SubKey, L"Software\\LiberNT\\Personalization"))
        *Result = Key;
    else
        return ERROR_FILE_NOT_FOUND;
    ++OpenKeys;
    return ERROR_SUCCESS;
}

LONG WINAPI
RegCloseKey(HKEY Key)
{
    HOST_CHECK(Key == (HKEY)&UserKey || Key == (HKEY)&DefaultKey);
    --OpenKeys;
    return ERROR_SUCCESS;
}

LONG WINAPI
RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    PCWSTR Value = Key == (HKEY)&UserKey ? UserPath : DefaultPath;
    DWORD Bytes;

    HOST_CHECK(!Reserved);
    if (!wcscmp(Name, L"LockScreenUsesWallpaper"))
    {
        HOST_CHECK(Key == (HKEY)&UserKey && *Size == sizeof(UseWallpaper));
        *Type = REG_DWORD;
        memcpy(Data, &UseWallpaper, *Size);
        return ERROR_SUCCESS;
    }
    HOST_CHECK(!wcscmp(Name, L"Wallpaper"));
    ++Reads;
    *Type = Key == (HKEY)&UserKey ? REG_SZ : REG_EXPAND_SZ;
    Bytes = (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR));
    if (*Size < Bytes)
        return ERROR_MORE_DATA;
    *Size = Bytes;
    memcpy(Data, Value, Bytes);
    return ERROR_SUCCESS;
}

DWORD WINAPI
ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Count)
{
    ++Expansions;
    HOST_CHECK(!wcscmp(Source, DefaultPath) && Count >= ARRAYSIZE(Expanded));
    wcscpy(Target, Expanded);
    return ARRAYSIZE(Expanded);
}

DWORD WINAPI
GetFileAttributesW(LPCWSTR Path)
{
    return !wcscmp(Path, L"missing") ? INVALID_FILE_ATTRIBUTES : 0;
}

}

int
main(void)
{
    GINA_CONTEXT Context = {};
    WCHAR Path[MAX_PATH], LongPath[MAX_PATH + 1];

    Context.UserToken = &UserKey;
    if (!WallpaperPath(&Context, LockScreenUsesWallpaper(&Context), Path))
    {
        HOST_CHECK_MSG(FALSE, "user wallpaper lookup failed after %d wallpaper reads", Reads);
        return HOST_CHECK_DONE();
    }
    HOST_CHECK(!wcscmp(Path, UserPath) && Reads == 1 && Expansions == 0);
    UserPath = L"C:\\Pictures\\%literal%.png";
    HOST_CHECK(WallpaperPath(&Context, TRUE, Path) && !wcscmp(Path, UserPath));
    UseWallpaper = 0;
    HOST_CHECK(WallpaperPath(&Context, LockScreenUsesWallpaper(&Context), Path));
    HOST_CHECK(!wcscmp(Path, Expanded) && Expansions == 1);
    UserPath = L"missing";
    HOST_CHECK(!WallpaperPath(&Context, TRUE, Path) && !Path[0]);
    UserPath = L"";
    HOST_CHECK(!WallpaperPath(&Context, TRUE, Path) && !Path[0]);
    wmemset(LongPath, L'A', MAX_PATH);
    LongPath[MAX_PATH] = UNICODE_NULL;
    UserPath = LongPath;
    HOST_CHECK(!WallpaperPath(&Context, TRUE, Path) && !Path[0]);
    LongPath[MAX_PATH - 1] = UNICODE_NULL;
    HOST_CHECK(WallpaperPath(&Context, TRUE, Path) && !wcscmp(Path, LongPath));
    HOST_CHECK(!OpenKeys);
    return HOST_CHECK_DONE();
}
