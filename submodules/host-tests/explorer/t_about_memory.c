/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the memory size displayed by ShellAbout
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <wchar.h>
#include <windef.h>
#include <winbase.h>
#include <winnls.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE _countof
#endif

static int ReadSeparator(LCID Locale, LCTYPE Type, LPWSTR Buffer, int Count, LPCWSTR Separator)
{
    HOST_CHECK(Locale == LOCALE_USER_DEFAULT);
    HOST_CHECK(Type == LOCALE_SDECIMAL);
    if (!Separator || Count <= (int)wcslen(Separator))
    {
        if (Count > 0)
            Buffer[0] = 0;
        return 0;
    }
    wcscpy(Buffer, Separator);
    return (int)wcslen(Separator) + 1;
}

#define GetLocaleInfoW(Locale, Type, Buffer, Count) ReadSeparator(Locale, Type, Buffer, Count, Separator)
#define swprintf(...) (Written = _snwprintf(__VA_ARGS__))
#define SetDlgItemTextW(Window, Control, Text) \
    Matches = Written >= 0 && (size_t)Written < _countof(Text) && !wcscmp(Text, Expected)

static void CheckMemory(ULONGLONG Bytes, LPCWSTR Separator, LPCWSTR Expected)
{
    MEMORYSTATUSEX MemStat;
    int Written = -2;
    BOOL Matches = FALSE;

    MemStat.ullTotalPhys = Bytes;
#include "about_memory.h"
    HOST_CHECK_MSG(Matches, "%llu bytes, %s", Bytes,
                   Written == -2 ? "not formatted" : Written < 0 ? "truncated" : "incorrect display");
}

int main(void)
{
    CheckMemory(1ULL << 30, NULL, L"1024 MB");
    CheckMemory(3ULL << 29, NULL, L"1.50 GB");
    CheckMemory(3ULL << 29, L",", L"1,50 GB");
    CheckMemory(2ULL << 40, NULL, L"2.00 TB");
    CheckMemory(MAXULONGLONG, L"...", L"16383...99 PB");
    return HOST_CHECK_DONE();
}
