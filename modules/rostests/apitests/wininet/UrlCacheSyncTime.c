/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that CACHE_ENTRY_SYNCTIME_FC stores the given last synchronisation time of a cache entry
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wininet.h>
#include <sddl.h>
#include <shellapi.h>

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

static BOOL WriteCacheFile(PCWSTR File)
{
    HANDLE Handle;
    DWORD Written = 0;
    BOOL Result;

    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "cannot create the cache file %ls: %lu\n", File, GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(Handle, Content, sizeof(Content) - 1, &Written, NULL);
    ok(Result && Written == sizeof(Content) - 1, "WriteFile returned %d after %lu bytes: %lu\n", Result, Written,
       GetLastError());
    CloseHandle(Handle);
    return Result && Written == sizeof(Content) - 1;
}

static INTERNET_CACHE_ENTRY_INFOW *GetEntry(PCWSTR Url)
{
    INTERNET_CACHE_ENTRY_INFOW *Info;
    DWORD Size = 0;
    BOOL Result;

    Result = GetUrlCacheEntryInfoW(Url, NULL, &Size);
    ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "the size query returned %d: %lu\n", Result,
       GetLastError());
    if (Result || !Size)
        return NULL;
    Info = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size);
    ok(Info != NULL, "out of memory\n");
    if (!Info)
        return NULL;
    Result = GetUrlCacheEntryInfoW(Url, Info, &Size);
    ok(Result, "GetUrlCacheEntryInfoW failed: %lu\n", GetLastError());
    if (!Result)
    {
        HeapFree(GetProcessHeap(), 0, Info);
        return NULL;
    }
    return Info;
}

static void TestSyncTime(PCWSTR Url)
{
    INTERNET_CACHE_ENTRY_INFOW Set, *Before, *After;
    BOOL Result;

    ZeroMemory(&Set, sizeof(Set));
    Set.dwStructSize = sizeof(Set);
    Result = MakeTime(2003, 4, 5, 12, &Set.LastSyncTime) && MakeTime(2011, 9, 10, 12, &Set.LastAccessTime);
    ok(Result, "cannot build the times\n");
    if (!Result)
        return;

    Before = GetEntry(Url);
    if (!Before)
        return;
    Result = SetUrlCacheEntryInfoW(Url, &Set, CACHE_ENTRY_SYNCTIME_FC);
    ok(Result, "SetUrlCacheEntryInfoW failed: %lu\n", GetLastError());
    After = Result ? GetEntry(Url) : NULL;
    if (After)
    {
        ok(SameDay(&After->LastSyncTime, 2003, 4, 5), "LastSyncTime is %08lx%08lx, not the 2003-04-05 that was set\n",
           After->LastSyncTime.dwHighDateTime, After->LastSyncTime.dwLowDateTime);
        ok(CompareFileTime(&After->LastAccessTime, &Before->LastAccessTime) == 0,
           "LastAccessTime changed from %08lx%08lx to %08lx%08lx\n", Before->LastAccessTime.dwHighDateTime,
           Before->LastAccessTime.dwLowDateTime, After->LastAccessTime.dwHighDateTime,
           After->LastAccessTime.dwLowDateTime);
        HeapFree(GetProcessHeap(), 0, After);
    }
    HeapFree(GetProcessHeap(), 0, Before);
}

START_TEST(UrlCacheSyncTime)
{
    WCHAR Url[128], File[MAX_PATH] = L"";
    FILETIME Zero = { 0 };
    LARGE_INTEGER Counter;
    BOOL Result;

    QueryPerformanceCounter(&Counter);
    wsprintfW(Url, L"http://www.libernt.test/urlcache-synctime-%lx-%08lx%08lx.html", GetCurrentProcessId(),
              Counter.HighPart, Counter.LowPart);
    Result = CreateUrlCacheEntryW(Url, 0, L"html", File, 0);
    ok(Result, "CreateUrlCacheEntryW failed: %lu\n", GetLastError());
    if (!Result)
        return;
    if (WriteCacheFile(File))
    {
        Result = CommitUrlCacheEntryW(Url, File, Zero, Zero, NORMAL_CACHE_ENTRY, NULL, 0, NULL, NULL);
        ok(Result, "CommitUrlCacheEntryW failed: %lu\n", GetLastError());
        if (Result)
        {
            TestSyncTime(Url);
            ok(DeleteUrlCacheEntryW(Url), "DeleteUrlCacheEntryW failed: %lu\n", GetLastError());
            return;
        }
    }
    ok(DeleteFileW(File), "cannot delete the cache file %ls: %lu\n", File, GetLastError());
}

static void CheckCacheMutex(PCWSTR Directory)
{
    SECURITY_ATTRIBUTES Attributes = {sizeof(Attributes)};
    WCHAR Name[MAX_PATH], File[MAX_PATH] = L"", *p;
    HANDLE Mutex, Other;
    HMODULE WinInet;
    BOOL (WINAPI *CreateEntry)(LPCWSTR, DWORD, LPCWSTR, LPWSTR, DWORD);
    BOOL Result;

    wsprintfW(Name, L"%s\\", Directory);
    CharLowerW(Name);
    for (p = Name; *p; p++)
        if (*p == L'\\') *p = L'!';
    Result = ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;0x00100000;;;WD)", SDDL_REVISION_1,
                                                                 &Attributes.lpSecurityDescriptor, NULL);
    ok(Result, "cannot build security descriptor, error %lu\n", GetLastError());
    if (!Result)
        return;

    Mutex = CreateMutexW(&Attributes, FALSE, Name);
    ok(Mutex && GetLastError() != ERROR_ALREADY_EXISTS, "cannot create private mutex, error %lu\n", GetLastError());
    LocalFree(Attributes.lpSecurityDescriptor);
    if (!Mutex)
        return;

    Other = CreateMutexW(NULL, FALSE, Name);
    ok(!Other && GetLastError() == ERROR_ACCESS_DENIED, "full access returned %p, error %lu\n", Other, GetLastError());
    if (Other) CloseHandle(Other);
    Other = OpenMutexW(SYNCHRONIZE, FALSE, Name);
    ok(Other != NULL, "synchronize access failed, error %lu\n", GetLastError());
    if (Other) CloseHandle(Other);

    WinInet = LoadLibraryW(L"wininet.dll");
    ok(WinInet != NULL, "cannot load wininet, error %lu\n", GetLastError());
    if (WinInet)
    {
        CreateEntry = (void *)GetProcAddress(WinInet, "CreateUrlCacheEntryW");
        ok(CreateEntry != NULL, "CreateUrlCacheEntryW is missing\n");
        if (CreateEntry)
        {
            Result = CreateEntry(L"http://www.libernt.test/cache-mutex.txt", 0, L"txt", File, 0);
            ok(Result && *File, "cannot create cache entry, error %lu\n", GetLastError());
            if (Result && *File)
                ok(DeleteFileW(File) || GetLastError() == ERROR_FILE_NOT_FOUND,
                   "cannot delete %ls, error %lu\n", File, GetLastError());
        }
        FreeLibrary(WinInet);
    }
    CloseHandle(Mutex);
}

START_TEST(UrlCacheMutex)
{
    static const WCHAR Folders[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\User Shell Folders";
    WCHAR Root[64], Temp[MAX_PATH], Directory[MAX_PATH + 1] = L"";
    SHFILEOPSTRUCTW Remove = {0};
    DWORD Length, Disposition;
    HKEY Profile;
    LONG Error;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    if (!Length || Length > MAX_PATH - 48)
    {
        skip("no room for a private cache\n");
        return;
    }
    wsprintfW(Directory, L"%sLntCache%lu", Temp, GetCurrentProcessId());
    if (!CreateDirectoryW(Directory, NULL))
    {
        ok(0, "cannot create %ls, error %lu\n", Directory, GetLastError());
        return;
    }

    wsprintfW(Root, L"Software\\LntCache%lu", GetCurrentProcessId());
    Error = RegCreateKeyExW(HKEY_CURRENT_USER, Root, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Profile, &Disposition);
    ok(!Error && Disposition == REG_CREATED_NEW_KEY, "cannot create private profile, error %ld\n", Error);
    if (!Error)
    {
        if (Disposition == REG_CREATED_NEW_KEY)
        {
            Error = RegSetKeyValueW(Profile, Folders, L"Cache", REG_SZ, Directory, (lstrlenW(Directory) + 1) * sizeof(WCHAR));
            if (!Error)
                Error = RegOverridePredefKey(HKEY_CURRENT_USER, Profile);
            ok(!Error, "cannot redirect cache, error %ld\n", Error);
            if (!Error)
            {
                CheckCacheMutex(Directory);
                ok_long(RegOverridePredefKey(HKEY_CURRENT_USER, NULL), ERROR_SUCCESS);
            }
            ok_long(RegDeleteTreeW(HKEY_CURRENT_USER, Root), ERROR_SUCCESS);
        }
        RegCloseKey(Profile);
    }
    Remove.wFunc = FO_DELETE;
    Remove.pFrom = Directory;
    Remove.fFlags = FOF_NO_UI;
    ok_int(SHFileOperationW(&Remove), 0);
}
