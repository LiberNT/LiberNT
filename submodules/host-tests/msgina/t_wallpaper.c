/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the lock screen wallpaper query through the real RegGetValueW
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shim.h"
#include "registry_flags.h"

typedef LONG LSTATUS, *PLONG;
typedef PCWSTR LPCWSTR;
typedef void *PVOID;
typedef struct { HKEY UserToken; } GINA_CONTEXT, *PGINA_CONTEXT;

#define WINAPI
#define MAX_PATH 260
#define REG_NONE 0
#define REG_EXPAND_SZ 2
#define REG_BINARY 3
#define REG_MULTI_SZ 7
#define REG_QWORD 11
#define ERROR_INVALID_PARAMETER 87
#define ERROR_MORE_DATA 234
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_DATATYPE_MISMATCH 1629
#define ERROR_UNSUPPORTED_TYPE 1630
#define INVALID_FILE_ATTRIBUTES (~0u)
#define HKEY_USERS ((HKEY)(intptr_t)0x80000003)
#define TRACE(...) ((void)0)
#define CopyMemory memcpy
#define ZeroMemory(dst, size) memset(dst, 0, size)
#define HeapAlloc(heap, flags, size) malloc(size)
#define HeapFree(heap, flags, ptr) free(ptr)

static int UserKey, DefaultKey, Reads, Expansions, OpenKeys;
static DWORD UseWallpaper = 1;
static PCWSTR UserPath = L"C:\\Pictures\\one.png";
static const WCHAR DefaultPath[] = L"%SystemRoot%\\Web\\Wallpaper\\BlueHorizon.png";
static const WCHAR Expanded[] = L"C:\\Windows\\Web\\Wallpaper\\BlueHorizon.png";

static LONG RegOpenLoggedOnHKCU(HKEY Token, DWORD Access, PHKEY Result)
{
    assert(Token == &UserKey && Access == KEY_QUERY_VALUE);
    *Result = Token;
    ++OpenKeys;
    return ERROR_SUCCESS;
}

LONG RegOpenKeyExW(HKEY Key, PCWSTR SubKey, DWORD Options, DWORD Access, PHKEY Result)
{
    assert(!Options && Access == KEY_QUERY_VALUE);
    if (Key == HKEY_USERS && !wcscmp(SubKey, L".DEFAULT"))
        *Result = &DefaultKey;
    else if (!wcscmp(SubKey, L"Control Panel\\Desktop") || !wcscmp(SubKey, L"Software\\LiberNT\\Personalization"))
        *Result = Key;
    else
        return ERROR_FILE_NOT_FOUND;
    ++OpenKeys;
    return ERROR_SUCCESS;
}

LONG RegCloseKey(HKEY Key)
{
    assert(Key == &UserKey || Key == &DefaultKey);
    --OpenKeys;
    return ERROR_SUCCESS;
}

LONG RegQueryValueExW(HKEY Key, PCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    PCWSTR Value = Key == &UserKey ? UserPath : DefaultPath;
    DWORD Bytes;

    assert(!Reserved);
    if (!wcscmp(Name, L"LockScreenUsesWallpaper"))
    {
        assert(Key == &UserKey && *Size == sizeof(UseWallpaper));
        *Type = REG_DWORD;
        memcpy(Data, &UseWallpaper, *Size);
        return ERROR_SUCCESS;
    }
    assert(!wcscmp(Name, L"Wallpaper"));
    ++Reads;
    *Type = Key == &UserKey ? REG_SZ : REG_EXPAND_SZ;
    Bytes = (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR));
    if (*Size < Bytes)
        return ERROR_MORE_DATA;
    *Size = Bytes;
    memcpy(Data, Value, Bytes);
    return ERROR_SUCCESS;
}

static DWORD ExpandEnvironmentStringsW(PCWSTR Source, PWSTR Target, DWORD Count)
{
    ++Expansions;
    assert(!wcscmp(Source, DefaultPath) && Count >= ARRAYSIZE(Expanded));
    wcscpy(Target, Expanded);
    return ARRAYSIZE(Expanded);
}

static DWORD GetFileAttributesW(PCWSTR Path)
{
    return !wcscmp(Path, L"missing") ? INVALID_FILE_ATTRIBUTES : 0;
}

#include "registry_query.h"
#include "wallpaper.h"

int main(void)
{
    GINA_CONTEXT Context = { &UserKey };
    WCHAR Path[MAX_PATH], LongPath[MAX_PATH + 1];

    if (!WallpaperPath(&Context, LockScreenUsesWallpaper(&Context), Path))
    {
        fprintf(stderr, "User wallpaper lookup failed after %d wallpaper reads\n", Reads);
        return 1;
    }
    assert(!wcscmp(Path, UserPath) && Reads == 1 && Expansions == 0);
    UserPath = L"C:\\Pictures\\%literal%.png";
    assert(WallpaperPath(&Context, TRUE, Path) && !wcscmp(Path, UserPath));
    UseWallpaper = 0;
    assert(WallpaperPath(&Context, LockScreenUsesWallpaper(&Context), Path));
    assert(!wcscmp(Path, Expanded) && Expansions == 1);
    UserPath = L"missing";
    assert(!WallpaperPath(&Context, TRUE, Path) && !Path[0]);
    UserPath = L"";
    assert(!WallpaperPath(&Context, TRUE, Path) && !Path[0]);
    wmemset(LongPath, L'A', MAX_PATH);
    LongPath[MAX_PATH] = UNICODE_NULL;
    UserPath = LongPath;
    assert(!WallpaperPath(&Context, TRUE, Path) && !Path[0]);
    LongPath[MAX_PATH - 1] = UNICODE_NULL;
    assert(WallpaperPath(&Context, TRUE, Path) && !wcscmp(Path, LongPath));
    assert(!OpenKeys);
    return 0;
}
