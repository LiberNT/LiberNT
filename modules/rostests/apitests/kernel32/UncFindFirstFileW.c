/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     FindFirstFileW and FindNextFileW on a network share
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)  - every check in this file: directories are only listed.
 *   The checks are: the names, sizes and attributes in the share root, a
 *   subdirectory, an empty subdirectory (ERROR_FILE_NOT_FOUND), a wildcard
 *   listing, an exact name, the end of the listing (ERROR_NO_MORE_FILES)
 *   and FindClose. A share listing has no "." and ".." entries.
 */

#include "precomp.h"
#include <uncshare.h>

typedef struct _ENTRY
{
    WCHAR Name[64];
    BOOL Filled;
    BOOL Seen;
    DWORD Attributes;
    DWORD Size;
} ENTRY, *PENTRY;

/* Finds or adds the entry for Name in the table */
static
PENTRY
FindEntry(
    _Inout_ PENTRY Entries,
    _In_ DWORD Count,
    _In_z_ PCWSTR Name)
{
    DWORD i, Free = Count;

    for (i = 0; i < Count; i++)
    {
        if (!Entries[i].Filled)
        {
            Free = min(Free, i);
            continue;
        }
        if (_wcsicmp(Entries[i].Name, Name) == 0)
            return &Entries[i];
    }
    if (Free == Count)
        return NULL;
    StringCchCopyW(Entries[Free].Name, _countof(Entries[Free].Name), Name);
    Entries[Free].Filled = TRUE;
    return &Entries[Free];
}

/* Adds a known name to the table before the listing */
static
VOID
KnowEntry(
    _Inout_ PENTRY Entries,
    _In_ DWORD Count,
    _In_z_ PCWSTR Name)
{
    FindEntry(Entries, Count, Name);
}

/* M1a: checks a listed file entry */
static
VOID
ExpectEntry(
    _In_ PENTRY Entries,
    _In_ DWORD Count,
    _In_z_ PCWSTR Display,
    _In_z_ PCWSTR Name,
    _In_ DWORD Size)
{
    PENTRY Entry = FindEntry(Entries, Count, Name);

    ok(Entry != NULL, "%ls: %ls has no table entry\n", Display, Name);
    if (Entry == NULL)
        return;
    ok(Entry->Seen, "%ls: %ls was not listed\n", Display, Name);
    if (!Entry->Seen)
        return;
    ok((Entry->Attributes & FILE_ATTRIBUTE_DIRECTORY) == 0, "%ls: %ls attributes %lx, expected a file\n", Display, Name, Entry->Attributes);
    if (Size != UNC_SIZE_UNKNOWN)
        ok(Entry->Size == Size, "%ls: %ls size %lu, expected %lu\n", Display, Name, Entry->Size, Size);
}

/* M1a: checks a listed directory entry */
static
VOID
ExpectDirectory(
    _In_ PENTRY Entries,
    _In_ DWORD Count,
    _In_z_ PCWSTR Display,
    _In_z_ PCWSTR Name)
{
    PENTRY Entry = FindEntry(Entries, Count, Name);

    ok(Entry != NULL, "%ls: %ls has no table entry\n", Display, Name);
    if (Entry == NULL)
        return;
    ok(Entry->Seen, "%ls: %ls was not listed\n", Display, Name);
    if (Entry->Seen)
        ok((Entry->Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0, "%ls: %ls attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY\n", Display, Name, Entry->Attributes);
}

/* Lists Root\Pattern; the table receives the entries found */
static
BOOL
ListDirectory(
    _In_z_ LPCWSTR Root,
    _In_z_ PCWSTR Pattern,
    _In_z_ PCWSTR Display,
    _Inout_ PENTRY Entries,
    _In_ DWORD Count,
    _Out_ LPDWORD DotEntries,
    _Out_ LPDWORD Total)
{
    WCHAR Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    PENTRY Entry;
    DWORD Error;

    *DotEntries = 0;
    *Total = 0;
    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Root, Pattern);

    ZeroMemory(&Data, sizeof(Data));
    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(Path, &Data);
    Error = GetLastError();
    ok(Find != INVALID_HANDLE_VALUE, "FindFirstFileW(%ls) failed: %lu\n", Display, Error);
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;

    do
    {
        (*Total)++;
        if (wcscmp(Data.cFileName, L".") == 0 || wcscmp(Data.cFileName, L"..") == 0)
        {
            (*DotEntries)++;
            continue;
        }
        Entry = FindEntry(Entries, Count, Data.cFileName);
        if (Entry != NULL)
        {
            Entry->Seen = TRUE;
            Entry->Attributes = Data.dwFileAttributes;
            Entry->Size = Data.nFileSizeHigh ? UNC_SIZE_UNKNOWN : Data.nFileSizeLow;
        }
    } while (FindNextFileW(Find, &Data));

    /* M1a: the listing ends with ERROR_NO_MORE_FILES */
    Error = GetLastError();
    ok(Error == ERROR_NO_MORE_FILES, "FindNextFileW(%ls) ended with error %lu, expected ERROR_NO_MORE_FILES(18)\n", Display, Error);

    /* M1a: a closed handle is invalid */
    SetLastError(0xdeadbeef);
    ok(FindClose(Find) != FALSE, "FindClose(%ls) failed: %lu\n", Display, GetLastError());
    SetLastError(0xdeadbeef);
    ok(FindNextFileW(Find, &Data) == FALSE, "FindNextFileW on a closed handle succeeded\n");
    Error = GetLastError();
    ok(Error == ERROR_INVALID_HANDLE, "FindNextFileW on a closed handle returned error %lu, expected ERROR_INVALID_HANDLE(6)\n", Error);
    return TRUE;
}

START_TEST(UncFindFirstFileW)
{
    static const struct { PCWSTR Name; DWORD Size; BOOL Directory; } Known[] =
    {
        { L"hello.txt", UNC_HELLO_SIZE, FALSE },
        { L"with spaces.txt", UNC_SIZE_UNKNOWN, FALSE },
        { L"random-1m.bin", UNC_RANDOM_1M_SIZE, FALSE },
        { L"random-100m.bin", UNC_SIZE_UNKNOWN, FALSE },
        { L"sha256sums.txt", UNC_SIZE_UNKNOWN, FALSE },
        { L"sub", 0, TRUE },
    };
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    WIN32_FIND_DATAW Data;
    ENTRY Entries[64];
    HANDLE Find;
    DWORD Dots, Total, i, Error;
    BOOL Listed;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: the share root lists the known entries with their sizes */
    ZeroMemory(Entries, sizeof(Entries));
    for (i = 0; i < _countof(Known); i++)
        KnowEntry(Entries, _countof(Entries), Known[i].Name);
    Listed = ListDirectory(Root, L"*", L"share root", Entries, _countof(Entries), &Dots, &Total);
    if (Listed)
    {
        trace("share root: %lu entries, %lu dot entries\n", Total, Dots);
        ok(Dots == 0, "share root listing has %lu \".\"/\"..\" entries, expected 0\n", Dots);
        for (i = 0; i < _countof(Known); i++)
        {
            if (Known[i].Directory)
                ExpectDirectory(Entries, _countof(Entries), L"share root", Known[i].Name);
            else
                ExpectEntry(Entries, _countof(Entries), L"share root", Known[i].Name, Known[i].Size);
        }
        ok(Total >= _countof(Known), "share root listed %lu entries, expected at least %lu\n", Total, (DWORD)_countof(Known));
    }

    /* M1a: a wildcard lists only the matching names */
    ZeroMemory(Entries, sizeof(Entries));
    KnowEntry(Entries, _countof(Entries), L"hello.txt");
    KnowEntry(Entries, _countof(Entries), L"with spaces.txt");
    KnowEntry(Entries, _countof(Entries), L"sha256sums.txt");
    Listed = ListDirectory(Root, L"*.txt", L"share root *.txt", Entries, _countof(Entries), &Dots, &Total);
    if (Listed)
    {
        for (i = 0; i < _countof(Entries); i++)
        {
            if (!Entries[i].Filled)
                continue;
            if (i < 3)
                ExpectEntry(Entries, _countof(Entries), L"share root *.txt", Entries[i].Name, UNC_SIZE_UNKNOWN);
            else
                ok(0, "share root *.txt listed %ls, which is not a known .txt file\n", Entries[i].Name);
        }
        ok(Total == 3, "share root *.txt listed %lu entries, expected 3\n", Total);
    }

    /* M1a: an exact name lists that entry alone */
    ZeroMemory(&Data, sizeof(Data));
    StringCchPrintfW(Path, _countof(Path), L"%s\\hello.txt", Root);
    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(Path, &Data);
    ok(Find != INVALID_HANDLE_VALUE, "FindFirstFileW(hello.txt) failed: %lu\n", GetLastError());
    if (Find != INVALID_HANDLE_VALUE)
    {
        ok(_wcsicmp(Data.cFileName, L"hello.txt") == 0, "FindFirstFileW(hello.txt) returned %ls\n", Data.cFileName);
        ok(Data.nFileSizeHigh == 0 && Data.nFileSizeLow == UNC_HELLO_SIZE, "hello.txt size %lu:%lu, expected %lu\n", Data.nFileSizeHigh, Data.nFileSizeLow, (DWORD)UNC_HELLO_SIZE);
        ok((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0, "hello.txt attributes %lx, expected a file\n", Data.dwFileAttributes);
        ok(FindNextFileW(Find, &Data) == FALSE, "FindNextFileW after the exact name returned another entry\n");
        Error = GetLastError();
        ok(Error == ERROR_NO_MORE_FILES, "FindNextFileW after the exact name returned error %lu, expected ERROR_NO_MORE_FILES(18)\n", Error);
        FindClose(Find);
    }

    /* M1a: a subdirectory lists its entries and no dot entries */
    ZeroMemory(Entries, sizeof(Entries));
    KnowEntry(Entries, _countof(Entries), L"note.txt");
    KnowEntry(Entries, _countof(Entries), L"empty-dir");
    StringCchPrintfW(Path, _countof(Path), L"%s\\sub", Root);
    Listed = ListDirectory(Path, L"*", L"sub", Entries, _countof(Entries), &Dots, &Total);
    if (Listed)
    {
        ok(Dots == 0, "sub listing has %lu \".\"/\"..\" entries, expected 0\n", Dots);
        ExpectEntry(Entries, _countof(Entries), L"sub", L"note.txt", UNC_SIZE_UNKNOWN);
        ExpectDirectory(Entries, _countof(Entries), L"sub", L"empty-dir");
        ok(Total == 2, "sub listed %lu entries, expected 2\n", Total);
    }

    /* M1a: an empty directory is ERROR_FILE_NOT_FOUND (2) */
    StringCchPrintfW(Path, _countof(Path), L"%s\\sub\\empty-dir\\*", Root);
    ZeroMemory(&Data, sizeof(Data));
    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(Path, &Data);
    Error = GetLastError();
    ok(Find == INVALID_HANDLE_VALUE, "FindFirstFileW(empty-dir\\*) succeeded\n");
    ok(Error == ERROR_FILE_NOT_FOUND, "FindFirstFileW(empty-dir\\*) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);

    /* M1a: a missing directory is ERROR_PATH_NOT_FOUND (3) */
    StringCchPrintfW(Path, _countof(Path), L"%s\\apitest-no-such-dir\\*", Root);
    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(Path, &Data);
    Error = GetLastError();
    ok(Find == INVALID_HANDLE_VALUE, "FindFirstFileW(missing dir\\*) succeeded\n");
    ok(Error == ERROR_PATH_NOT_FOUND, "FindFirstFileW(missing dir\\*) returned error %lu, expected ERROR_PATH_NOT_FOUND(3)\n", Error);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);

    /* M1a: a missing name is ERROR_FILE_NOT_FOUND (2) */
    StringCchPrintfW(Path, _countof(Path), L"%s\\apitest-no-such-file.txt", Root);
    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(Path, &Data);
    Error = GetLastError();
    ok(Find == INVALID_HANDLE_VALUE, "FindFirstFileW(missing file) succeeded\n");
    ok(Error == ERROR_FILE_NOT_FOUND, "FindFirstFileW(missing file) returned error %lu, expected ERROR_FILE_NOT_FOUND(2)\n", Error);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);
}
