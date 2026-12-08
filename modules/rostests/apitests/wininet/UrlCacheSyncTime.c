/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that CACHE_ENTRY_SYNCTIME_FC stores the given last synchronisation time of a cache entry
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wininet.h>

static const CHAR Content[] = "<html>sync</html>";

static BOOL MakeTime(WORD Year, WORD Month, WORD Day, WORD Hour, FILETIME *Time)
{
    SYSTEMTIME System = { Year, Month, 0, Day, Hour, 0, 0, 0 };

    return SystemTimeToFileTime(&System, Time);
}

static BOOL SameDay(const FILETIME *Time, WORD Year, WORD Month, WORD Day)
{
    SYSTEMTIME System;

    return FileTimeToSystemTime(Time, &System) && System.wYear == Year && System.wMonth == Month && System.wDay == Day;
}

START_TEST(UrlCacheSyncTime)
{
    static const WCHAR Url[] = L"http://www.libernt.test/urlcache-synctime.html";
    INTERNET_CACHE_ENTRY_INFOW Set, *Got;
    WCHAR File[MAX_PATH] = L"";
    FILETIME Zero = { 0 };
    HANDLE Handle;
    DWORD Written, Size = 0;

    DeleteUrlCacheEntryW(Url);
    ok(CreateUrlCacheEntryW(Url, 0, L"html", File, 0), "CreateUrlCacheEntryW failed: %lu\n", GetLastError());
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "cannot create the cache file %ls\n", File);
    if (Handle == INVALID_HANDLE_VALUE)
        return;
    WriteFile(Handle, Content, sizeof(Content) - 1, &Written, NULL);
    CloseHandle(Handle);
    ok(CommitUrlCacheEntryW(Url, File, Zero, Zero, NORMAL_CACHE_ENTRY, NULL, 0, NULL, NULL),
       "CommitUrlCacheEntryW failed: %lu\n", GetLastError());

    ZeroMemory(&Set, sizeof(Set));
    Set.dwStructSize = sizeof(Set);
    ok(MakeTime(2003, 4, 5, 12, &Set.LastSyncTime), "cannot build the sync time\n");
    ok(MakeTime(2011, 9, 10, 12, &Set.LastAccessTime), "cannot build the access time\n");
    ok(SetUrlCacheEntryInfoW(Url, &Set, CACHE_ENTRY_SYNCTIME_FC), "SetUrlCacheEntryInfoW failed: %lu\n", GetLastError());

    ok(!GetUrlCacheEntryInfoW(Url, NULL, &Size) && GetLastError() == ERROR_INSUFFICIENT_BUFFER,
       "GetUrlCacheEntryInfoW size query failed: %lu\n", GetLastError());
    Got = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    ok(Got != NULL, "out of memory\n");
    if (Got)
    {
        ok(GetUrlCacheEntryInfoW(Url, Got, &Size), "GetUrlCacheEntryInfoW failed: %lu\n", GetLastError());
        ok(SameDay(&Got->LastSyncTime, 2003, 4, 5), "LastSyncTime is %08lx%08lx, not the 2003-04-05 that was set\n",
           Got->LastSyncTime.dwHighDateTime, Got->LastSyncTime.dwLowDateTime);
        ok(!SameDay(&Got->LastAccessTime, 2003, 4, 5), "LastAccessTime took the sync time\n");
        HeapFree(GetProcessHeap(), 0, Got);
    }
    ok(DeleteUrlCacheEntryW(Url), "DeleteUrlCacheEntryW failed: %lu\n", GetLastError());
}
