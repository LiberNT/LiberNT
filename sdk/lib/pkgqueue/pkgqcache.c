/*
 * PROJECT:     LiberNT package queue
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Download cache shared by the installers: one folder per downloaded file
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <sddl.h>
#include <bcrypt.h>
#include <strsafe.h>
#include <assert.h>
#include <libernt/pkgqueue.h>

#define PKGQ_CACHE_READY L"ready"
#define PKGQ_KEY_CHARS 64
#define PKGQ_UNCOMMITTED_KEEP_DAYS 1

static const WCHAR PkgqCacheSecurity[] = L"D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";

static DWORD
PkgqCacheRoot(
    _Out_writes_(cchRoot) PWSTR Root,
    _In_ SIZE_T cchRoot)
{
    UINT Length = GetSystemWindowsDirectoryW(Root, (UINT)cchRoot);

    if (!Length || Length >= cchRoot)
        return ERROR_BUFFER_OVERFLOW;
    return SUCCEEDED(StringCchCatW(Root, cchRoot, L"\\Temp\\" PKGQ_CACHE_FOLDER)) ? ERROR_SUCCESS
                                                                                  : ERROR_BUFFER_OVERFLOW;
}

static DWORD
PkgqCacheKey(
    _In_ PCWSTR Url,
    _Out_writes_(PKGQ_KEY_CHARS + 1) PWSTR Key)
{
    static const WCHAR Hex[] = L"0123456789abcdef";
    BYTE Digest[32];
    NTSTATUS Status;
    ULONG Index;

    Status = BCryptHash(BCRYPT_SHA256_ALG_HANDLE, NULL, 0, (PUCHAR)Url, (ULONG)(wcslen(Url) * sizeof(WCHAR)), Digest,
                        sizeof(Digest));
    if (!BCRYPT_SUCCESS(Status))
        return ERROR_INVALID_FUNCTION;
    for (Index = 0; Index < sizeof(Digest); Index++)
    {
        Key[2 * Index] = Hex[Digest[Index] >> 4];
        Key[2 * Index + 1] = Hex[Digest[Index] & 15];
    }
    Key[PKGQ_KEY_CHARS] = UNICODE_NULL;
    return ERROR_SUCCESS;
}

static DWORD
PkgqCacheCreateRoot(
    _In_ PCWSTR Root)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    DWORD Error = ERROR_SUCCESS;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(PkgqCacheSecurity, SDDL_REVISION_1, &Descriptor, NULL))
        return GetLastError();
    Attributes.lpSecurityDescriptor = Descriptor;
    if (!CreateDirectoryW(Root, &Attributes))
    {
        Error = GetLastError();
        /* A folder made by anyone else gets the cache's protected access list before it is trusted */
        if (Error == ERROR_ALREADY_EXISTS)
            Error = SetFileSecurityW(Root, DACL_SECURITY_INFORMATION, Descriptor) ? ERROR_SUCCESS : GetLastError();
    }
    LocalFree(Descriptor);
    return Error;
}

static BOOLEAN
PkgqCacheFileNameValid(
    _In_ PCWSTR FileName)
{
    return FileName[0] != UNICODE_NULL && wcspbrk(FileName, L"\\/:*?\"<>|") == NULL && wcscmp(FileName, L".") != 0 &&
           wcscmp(FileName, L"..") != 0 && _wcsicmp(FileName, PKGQ_CACHE_READY) != 0;
}

/* The folder of the entry: Path up to its last separator. */
static DWORD
PkgqCacheEntry(
    _In_ PCWSTR Path,
    _Out_writes_(cchEntry) PWSTR Entry,
    _In_ SIZE_T cchEntry)
{
    PCWSTR Last = wcsrchr(Path, L'\\');

    if (!Last || Last == Path)
        return ERROR_INVALID_PARAMETER;
    return SUCCEEDED(StringCchCopyNW(Entry, cchEntry, Path, (SIZE_T)(Last - Path))) ? ERROR_SUCCESS
                                                                                     : ERROR_BUFFER_OVERFLOW;
}

DWORD
PkgqCachePath(
    _In_ PCWSTR Url,
    _In_ PCWSTR FileName,
    _Out_writes_(cchPath) PWSTR Path,
    _In_ SIZE_T cchPath)
{
    WCHAR Root[MAX_PATH], Key[PKGQ_KEY_CHARS + 1];
    DWORD Error;

    assert(Url != NULL);
    assert(FileName != NULL);
    assert(Path != NULL);
    if (cchPath)
        Path[0] = UNICODE_NULL;
    if (!Url[0] || !PkgqCacheFileNameValid(FileName))
        return ERROR_INVALID_PARAMETER;
    Error = PkgqCacheRoot(Root, ARRAYSIZE(Root));
    if (!Error)
        Error = PkgqCacheKey(Url, Key);
    if (!Error)
        Error = PkgqCacheCreateRoot(Root);
    if (!Error && FAILED(StringCchPrintfW(Path, cchPath, L"%s\\%s", Root, Key)))
        Error = ERROR_BUFFER_OVERFLOW;
    if (!Error && !CreateDirectoryW(Path, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        Error = GetLastError();
    if (!Error && (FAILED(StringCchCatW(Path, cchPath, L"\\")) || FAILED(StringCchCatW(Path, cchPath, FileName))))
        Error = ERROR_BUFFER_OVERFLOW;
    if (Error && cchPath)
        Path[0] = UNICODE_NULL;
    return Error;
}

BOOLEAN
PkgqCacheReady(
    _In_ PCWSTR Path)
{
    WCHAR Marker[MAX_PATH];

    assert(Path != NULL);
    if (PkgqCacheEntry(Path, Marker, ARRAYSIZE(Marker)) != ERROR_SUCCESS ||
        FAILED(StringCchCatW(Marker, ARRAYSIZE(Marker), L"\\" PKGQ_CACHE_READY)))
    {
        return FALSE;
    }
    return GetFileAttributesW(Marker) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

DWORD
PkgqCacheCommit(
    _In_ PCWSTR Path)
{
    WCHAR Marker[MAX_PATH];
    HANDLE File;
    DWORD Error;

    assert(Path != NULL);
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        return GetLastError();
    Error = PkgqCacheEntry(Path, Marker, ARRAYSIZE(Marker));
    if (!Error && FAILED(StringCchCatW(Marker, ARRAYSIZE(Marker), L"\\" PKGQ_CACHE_READY)))
        Error = ERROR_BUFFER_OVERFLOW;
    if (Error)
        return Error;
    File = CreateFileW(Marker, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    CloseHandle(File);
    return ERROR_SUCCESS;
}

static VOID
PkgqDeleteTree(
    _In_ PCWSTR Folder)
{
    WCHAR Pattern[MAX_PATH], Child[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    if (FAILED(StringCchPrintfW(Pattern, ARRAYSIZE(Pattern), L"%s\\*", Folder)))
        return;
    Find = FindFirstFileW(Pattern, &Data);
    if (Find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!wcscmp(Data.cFileName, L".") || !wcscmp(Data.cFileName, L"..") ||
                FAILED(StringCchPrintfW(Child, ARRAYSIZE(Child), L"%s\\%s", Folder, Data.cFileName)))
            {
                continue;
            }
            if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                PkgqDeleteTree(Child);
                continue;
            }
            SetFileAttributesW(Child, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(Child);
        } while (FindNextFileW(Find, &Data));
        FindClose(Find);
    }
    RemoveDirectoryW(Folder);
}

VOID
PkgqCacheDiscard(
    _In_ PCWSTR Path)
{
    WCHAR Root[MAX_PATH], Entry[MAX_PATH];
    SIZE_T RootLength;

    assert(Path != NULL);
    if (PkgqCacheRoot(Root, ARRAYSIZE(Root)) != ERROR_SUCCESS ||
        PkgqCacheEntry(Path, Entry, ARRAYSIZE(Entry)) != ERROR_SUCCESS)
    {
        return;
    }
    /* Only an entry of the cache itself is ever removed */
    RootLength = wcslen(Root);
    if (_wcsnicmp(Entry, Root, RootLength) != 0 || Entry[RootLength] != L'\\' ||
        wcslen(Entry + RootLength + 1) != PKGQ_KEY_CHARS || wcschr(Entry + RootLength + 1, L'\\') != NULL)
    {
        return;
    }
    PkgqDeleteTree(Entry);
}

VOID
PkgqCacheDiscardFolder(
    _In_ PCWSTR Folder)
{
    WCHAR Root[MAX_PATH];
    SIZE_T RootLength;
    PCWSTR Name;

    assert(Folder != NULL);
    if (PkgqCacheRoot(Root, ARRAYSIZE(Root)) != ERROR_SUCCESS)
        return;
    RootLength = wcslen(Root);
    if (_wcsnicmp(Folder, Root, RootLength) != 0 || Folder[RootLength] != L'\\' || wcsstr(Folder, L".."))
        return;
    Name = wcschr(Folder + RootLength + 1, L'\\');
    if (!Name || (SIZE_T)(Name - (Folder + RootLength + 1)) != PKGQ_KEY_CHARS || !Name[1] || wcschr(Name + 1, L'\\'))
        return;
    PkgqDeleteTree(Folder);
}

static ULONGLONG
PkgqDaysAgo(
    _In_ const FILETIME *Now,
    _In_ ULONG Days)
{
    ULARGE_INTEGER Time;

    Time.LowPart = Now->dwLowDateTime;
    Time.HighPart = Now->dwHighDateTime;
    return Time.QuadPart - (ULONGLONG)Days * 24 * 60 * 60 * 10000000ULL;
}

/* Removes entries older than Days, and entries a download left without its commit once a day old. */
VOID
PkgqCacheCleanup(
    _In_ ULONG Days)
{
    WCHAR Root[MAX_PATH], Pattern[MAX_PATH], Entry[MAX_PATH], Marker[MAX_PATH];
    WIN32_FIND_DATAW Data;
    ULARGE_INTEGER Written;
    ULONGLONG Limit, Uncommitted;
    FILETIME Now;
    HANDLE Find;

    if (PkgqCacheRoot(Root, ARRAYSIZE(Root)) != ERROR_SUCCESS ||
        FAILED(StringCchPrintfW(Pattern, ARRAYSIZE(Pattern), L"%s\\*", Root)))
    {
        return;
    }
    GetSystemTimeAsFileTime(&Now);
    Limit = PkgqDaysAgo(&Now, Days);
    Uncommitted = PkgqDaysAgo(&Now, min(Days, PKGQ_UNCOMMITTED_KEEP_DAYS));
    Find = FindFirstFileW(Pattern, &Data);
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        Written.LowPart = Data.ftLastWriteTime.dwLowDateTime;
        Written.HighPart = Data.ftLastWriteTime.dwHighDateTime;
        if (!(Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || wcslen(Data.cFileName) != PKGQ_KEY_CHARS ||
            Written.QuadPart >= Uncommitted ||
            FAILED(StringCchPrintfW(Entry, ARRAYSIZE(Entry), L"%s\\%s", Root, Data.cFileName)) ||
            FAILED(StringCchPrintfW(Marker, ARRAYSIZE(Marker), L"%s\\" PKGQ_CACHE_READY, Entry)))
        {
            continue;
        }
        if (Written.QuadPart < Limit || GetFileAttributesW(Marker) == INVALID_FILE_ATTRIBUTES)
            PkgqDeleteTree(Entry);
    } while (FindNextFileW(Find, &Data));
    FindClose(Find);
}
